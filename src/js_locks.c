/* Nordstjernen — Web Locks: named locks shared by the documents and workers of one process.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#include "js_internal.h"

#include <string.h>

typedef enum {
    NS_LOCK_GRANTED,
    NS_LOCK_UNAVAILABLE,
    NS_LOCK_STOLEN,
} ns_lock_outcome;

struct ns_lock_client {
    gint          ref_count;
    ns_js        *js;
    JSContext    *ctx;
    JSValue       deliver;
    GMainContext *context;
    char         *origin;
    char         *id;
    gint          undelivered;
};

typedef struct {
    char  *name;
    GQueue held;
    GQueue pending;
} ns_lock_resource;

typedef struct {
    ns_lock_client *client;
    gint64          id;
    guint64         seq;
    gboolean        shared;
} ns_lock_entry;

typedef struct {
    ns_lock_client *client;
    gint64          id;
    ns_lock_outcome outcome;
} ns_lock_event;

typedef struct {
    const ns_lock_resource *resource;
    const ns_lock_entry    *entry;
    gboolean                held;
} ns_lock_row;

static GMutex      g_locks_mutex;
static GHashTable *g_lock_origins;
static guint64     g_lock_seq;
static gint        g_lock_undelivered;

gboolean
ns_js_locks_undelivered(void)
{
    return g_atomic_int_get(&g_lock_undelivered) > 0;
}

static void
ns_lock_client_unref(ns_lock_client *client)
{
    if (!g_atomic_int_dec_and_test(&client->ref_count)) return;
    if (client->context) g_main_context_unref(client->context);
    g_free(client->origin);
    g_free(client->id);
    g_free(client);
}

static ns_lock_client *
ns_lock_client_ref(ns_lock_client *client)
{
    g_atomic_int_inc(&client->ref_count);
    return client;
}

static void
ns_lock_entry_free(gpointer data)
{
    ns_lock_entry *entry = data;
    ns_lock_client_unref(entry->client);
    g_free(entry);
}

static void
ns_lock_resource_free(gpointer data)
{
    ns_lock_resource *resource = data;
    g_queue_clear_full(&resource->held, ns_lock_entry_free);
    g_queue_clear_full(&resource->pending, ns_lock_entry_free);
    g_free(resource->name);
    g_free(resource);
}

static void
ns_lock_event_free(gpointer data)
{
    ns_lock_event *event = data;
    g_mutex_lock(&g_locks_mutex);
    if (event->client->undelivered > 0) {
        event->client->undelivered--;
        g_atomic_int_add(&g_lock_undelivered, -1);
    }
    g_mutex_unlock(&g_locks_mutex);
    ns_lock_client_unref(event->client);
    g_free(event);
}

static JSValue
ns_lock_deliver_job(JSContext *ctx, int argc, JSValueConst *argv)
{
    return JS_Call(ctx, argv[0], JS_UNDEFINED, argc - 1, argv + 1);
}

static gboolean
ns_lock_event_dispatch(gpointer data)
{
    ns_lock_event *event = data;
    ns_lock_client *client = event->client;
    if (!client->js) return G_SOURCE_REMOVE;
    JSValue id_val = JS_NewInt64(client->ctx, event->id);
    JSValue outcome_val = JS_NewInt32(client->ctx, event->outcome);
    JSValueConst args[3] = {
        client->deliver,
        id_val,
        outcome_val,
    };
    ns_js_queue_message_task(client->ctx, ns_lock_deliver_job, 3, args);
    JS_FreeValue(client->ctx, id_val);
    JS_FreeValue(client->ctx, outcome_val);
    ns_js_worker_note_work(client->js);
    return G_SOURCE_REMOVE;
}

static void
ns_lock_post(const ns_lock_entry *entry, ns_lock_outcome outcome)
{
    ns_lock_event *event = g_new0(ns_lock_event, 1);
    event->client = ns_lock_client_ref(entry->client);
    event->id = entry->id;
    event->outcome = outcome;
    event->client->undelivered++;
    g_atomic_int_inc(&g_lock_undelivered);
    GSource *source = g_idle_source_new();
    g_source_set_priority(source, G_PRIORITY_DEFAULT);
    g_source_set_callback(source, ns_lock_event_dispatch, event,
                          ns_lock_event_free);
    g_source_attach(source, entry->client->context);
    g_source_unref(source);
}

static ns_lock_resource *
ns_lock_resource_ensure(const char *origin, const char *name)
{
    if (!g_lock_origins)
        g_lock_origins = g_hash_table_new_full(g_str_hash, g_str_equal, g_free,
            (GDestroyNotify)g_hash_table_unref);
    GHashTable *resources = g_hash_table_lookup(g_lock_origins, origin);
    if (!resources) {
        resources = g_hash_table_new_full(g_str_hash, g_str_equal, NULL,
                                          ns_lock_resource_free);
        g_hash_table_insert(g_lock_origins, g_strdup(origin), resources);
    }
    ns_lock_resource *resource = g_hash_table_lookup(resources, name);
    if (!resource) {
        resource = g_new0(ns_lock_resource, 1);
        resource->name = g_strdup(name);
        g_queue_init(&resource->held);
        g_queue_init(&resource->pending);
        g_hash_table_insert(resources, resource->name, resource);
    }
    return resource;
}

static gboolean
ns_lock_grantable(const ns_lock_resource *resource, gboolean shared)
{
    const ns_lock_entry *holder = g_queue_peek_head((GQueue *)&resource->held);
    return !holder || (shared && holder->shared);
}

static void
ns_lock_resource_advance(ns_lock_resource *resource)
{
    ns_lock_entry *next;
    while ((next = g_queue_peek_head(&resource->pending)) &&
           ns_lock_grantable(resource, next->shared)) {
        g_queue_pop_head(&resource->pending);
        g_queue_push_tail(&resource->held, next);
        ns_lock_post(next, NS_LOCK_GRANTED);
    }
}

static gboolean
ns_lock_queue_remove(GQueue *queue, const ns_lock_client *client, gint64 id)
{
    GList *link = queue->head;
    while (link) {
        GList *next = link->next;
        ns_lock_entry *entry = link->data;
        if (entry->client == client && (id < 0 || entry->id == id)) {
            g_queue_delete_link(queue, link);
            ns_lock_entry_free(entry);
            if (id >= 0) return TRUE;
        }
        link = next;
    }
    return FALSE;
}

static gboolean
ns_lock_resource_forget(ns_lock_resource *resource,
                        const ns_lock_client *client, gint64 id)
{
    if (!ns_lock_queue_remove(&resource->held, client, id))
        ns_lock_queue_remove(&resource->pending, client, id);
    ns_lock_resource_advance(resource);
    return g_queue_is_empty(&resource->held) &&
           g_queue_is_empty(&resource->pending);
}

static void
ns_lock_client_close(ns_lock_client *client)
{
    JS_FreeValue(client->ctx, client->deliver);
    client->deliver = JS_UNDEFINED;
    client->js = NULL;
    client->ctx = NULL;
    g_mutex_lock(&g_locks_mutex);
    GHashTable *resources = g_lock_origins
        ? g_hash_table_lookup(g_lock_origins, client->origin) : NULL;
    if (resources) {
        GHashTableIter it;
        gpointer value;
        g_hash_table_iter_init(&it, resources);
        while (g_hash_table_iter_next(&it, NULL, &value))
            if (ns_lock_resource_forget(value, client, -1))
                g_hash_table_iter_remove(&it);
        if (g_hash_table_size(resources) == 0)
            g_hash_table_remove(g_lock_origins, client->origin);
    }
    g_atomic_int_add(&g_lock_undelivered, -client->undelivered);
    client->undelivered = 0;
    g_clear_pointer(&client->context, g_main_context_unref);
    g_mutex_unlock(&g_locks_mutex);
    ns_lock_client_unref(client);
}

void
ns_js_locks_drop_realm(ns_js *js, const JSContext *realm)
{
    if (!js->lock_clients) return;
    for (guint i = js->lock_clients->len; i-- > 0;) {
        ns_lock_client *client = g_ptr_array_index(js->lock_clients, i);
        if (realm && client->ctx != realm) continue;
        g_ptr_array_remove_index(js->lock_clients, i);
        ns_lock_client_close(client);
    }
    if (js->lock_clients->len == 0)
        g_clear_pointer(&js->lock_clients, g_ptr_array_unref);
}

static ns_lock_client *
ns_lock_client_of(ns_js *js, const JSContext *ctx)
{
    for (guint i = 0; js->lock_clients && i < js->lock_clients->len; i++) {
        ns_lock_client *client = g_ptr_array_index(js->lock_clients, i);
        if (client->ctx == ctx) return client;
    }
    return NULL;
}

static ns_lock_client *
ns_lock_client_ensure(ns_js *js, JSContext *ctx, const char *origin,
                      JSValueConst deliver)
{
    ns_lock_client *client = ns_lock_client_of(js, ctx);
    if (client && strcmp(client->origin, origin) == 0) return client;
    if (client) ns_js_locks_drop_realm(js, ctx);
    client = g_new0(ns_lock_client, 1);
    client->ref_count = 1;
    client->js = js;
    client->ctx = ctx;
    client->deliver = JS_DupValue(ctx, deliver);
    client->context = g_main_context_ref(js->main_context
        ? js->main_context : g_main_context_default());
    client->origin = g_strdup(origin);
    client->id = g_uuid_string_random();
    if (!js->lock_clients) js->lock_clients = g_ptr_array_new();
    g_ptr_array_add(js->lock_clients, client);
    return client;
}

static JSValue
ns_locks_scope(JSContext *ctx, JSValueConst this_val, int argc,
               JSValueConst *argv)
{
    (void)this_val; (void)argc; (void)argv;
    g_autofree char *origin = NULL;
    return JS_NewInt32(ctx, ns_js_realm_lock_scope(ctx, &origin));
}

static JSValue
ns_locks_request(JSContext *ctx, JSValueConst this_val, int argc,
                 JSValueConst *argv)
{
    (void)this_val;
    ns_js *js = JS_GetContextOpaque(ctx);
    gint64 id;
    if (!js) return JS_UNDEFINED;
    if (argc < 6) return JS_ThrowTypeError(ctx, "locks.request requires 6 arguments");
    if (JS_ToInt64(ctx, &id, argv[1]) < 0)
        return JS_EXCEPTION;
    g_autofree char *origin = NULL;
    if (ns_js_realm_lock_scope(ctx, &origin) != NS_LOCK_SCOPE_OK)
        return JS_UNDEFINED;
    const char *name = JS_ToCString(ctx, argv[2]);
    if (!name) return JS_EXCEPTION;
    gboolean if_available = JS_ToBool(ctx, argv[4]);
    gboolean steal = JS_ToBool(ctx, argv[5]);

    ns_lock_entry *entry = g_new0(ns_lock_entry, 1);
    entry->client = ns_lock_client_ref(
        ns_lock_client_ensure(js, ctx, origin, argv[0]));
    entry->id = id;
    entry->shared = JS_ToBool(ctx, argv[3]);

    g_mutex_lock(&g_locks_mutex);
    entry->seq = ++g_lock_seq;
    ns_lock_resource *resource = ns_lock_resource_ensure(origin, name);
    if (steal) {
        ns_lock_entry *holder;
        while ((holder = g_queue_pop_head(&resource->held))) {
            ns_lock_post(holder, NS_LOCK_STOLEN);
            ns_lock_entry_free(holder);
        }
        g_queue_push_head(&resource->pending, entry);
    } else if (if_available &&
               (!g_queue_is_empty(&resource->pending) ||
                !ns_lock_grantable(resource, entry->shared))) {
        ns_lock_post(entry, NS_LOCK_UNAVAILABLE);
        ns_lock_entry_free(entry);
    } else {
        g_queue_push_tail(&resource->pending, entry);
    }
    ns_lock_resource_advance(resource);
    g_mutex_unlock(&g_locks_mutex);
    JS_FreeCString(ctx, name);
    return JS_UNDEFINED;
}

static JSValue
ns_locks_release(JSContext *ctx, JSValueConst this_val, int argc,
                 JSValueConst *argv)
{
    (void)this_val;
    ns_js *js = JS_GetContextOpaque(ctx);
    gint64 id;
    if (!js) return JS_UNDEFINED;
    if (argc < 2) return JS_ThrowTypeError(ctx, "locks.release requires 2 arguments");
    if (JS_ToInt64(ctx, &id, argv[0]) < 0)
        return JS_EXCEPTION;
    ns_lock_client *client = ns_lock_client_of(js, ctx);
    if (!client) return JS_UNDEFINED;
    const char *name = JS_ToCString(ctx, argv[1]);
    if (!name) return JS_EXCEPTION;
    g_mutex_lock(&g_locks_mutex);
    GHashTable *resources = g_lock_origins
        ? g_hash_table_lookup(g_lock_origins, client->origin) : NULL;
    ns_lock_resource *resource = resources
        ? g_hash_table_lookup(resources, name) : NULL;
    if (resource && ns_lock_resource_forget(resource, client, id)) {
        g_hash_table_remove(resources, name);
        if (g_hash_table_size(resources) == 0)
            g_hash_table_remove(g_lock_origins, client->origin);
    }
    g_mutex_unlock(&g_locks_mutex);
    JS_FreeCString(ctx, name);
    return JS_UNDEFINED;
}

static void
ns_lock_rows_add(GArray *rows, const ns_lock_resource *resource,
                 const GQueue *queue, gboolean held)
{
    for (const GList *link = queue->head; link; link = link->next) {
        ns_lock_row row = { resource, link->data, held };
        g_array_append_val(rows, row);
    }
}

static gint
ns_lock_row_compare(gconstpointer a, gconstpointer b)
{
    guint64 left = ((const ns_lock_row *)a)->entry->seq;
    guint64 right = ((const ns_lock_row *)b)->entry->seq;
    return left < right ? -1 : left > right;
}

static JSValue
ns_lock_row_value(JSContext *ctx, const ns_lock_row *row)
{
    JSValue value = JS_NewArray(ctx);
    JS_SetPropertyUint32(ctx, value, 0, JS_NewBool(ctx, row->held));
    JS_SetPropertyUint32(ctx, value, 1, JS_NewString(ctx, row->resource->name));
    JS_SetPropertyUint32(ctx, value, 2, JS_NewBool(ctx, row->entry->shared));
    JS_SetPropertyUint32(ctx, value, 3,
                         JS_NewString(ctx, row->entry->client->id));
    return value;
}

static JSValue
ns_locks_query(JSContext *ctx, JSValueConst this_val, int argc,
               JSValueConst *argv)
{
    (void)this_val; (void)argc; (void)argv;
    JSValue out = JS_NewArray(ctx);
    g_autofree char *origin = NULL;
    if (ns_js_realm_lock_scope(ctx, &origin) != NS_LOCK_SCOPE_OK) return out;
    g_autoptr(GArray) rows = g_array_new(FALSE, FALSE, sizeof(ns_lock_row));
    g_mutex_lock(&g_locks_mutex);
    GHashTable *resources = g_lock_origins
        ? g_hash_table_lookup(g_lock_origins, origin) : NULL;
    if (resources) {
        GHashTableIter it;
        gpointer value;
        g_hash_table_iter_init(&it, resources);
        while (g_hash_table_iter_next(&it, NULL, &value)) {
            const ns_lock_resource *resource = value;
            ns_lock_rows_add(rows, resource, &resource->held, TRUE);
            ns_lock_rows_add(rows, resource, &resource->pending, FALSE);
        }
    }
    g_array_sort(rows, ns_lock_row_compare);
    for (guint i = 0; i < rows->len; i++)
        JS_SetPropertyUint32(ctx, out, i,
            ns_lock_row_value(ctx, &g_array_index(rows, ns_lock_row, i)));
    g_mutex_unlock(&g_locks_mutex);
    return out;
}

void
ns_js_locks_install(JSContext *ctx, JSValueConst global)
{
    JSValue native = JS_NewObject(ctx);
    ns_bind_fn(ctx, native, "scope", ns_locks_scope, 0);
    ns_bind_fn(ctx, native, "request", ns_locks_request, 6);
    ns_bind_fn(ctx, native, "release", ns_locks_release, 2);
    ns_bind_fn(ctx, native, "query", ns_locks_query, 0);
    JS_SetPropertyStr(ctx, global, "__ndLocks", native);
}
