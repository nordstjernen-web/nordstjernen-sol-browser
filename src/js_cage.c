/* Nordstjernen — the browser's view of the QuickJS heap cage: runtime creation and the shared cage heap. */

#include "js_cage.h"

static void
ns_js_cage_log_once(void)
{
    static gsize logged;
    if (!g_once_init_enter(&logged)) return;
    if (JS_CageSize())
        g_info("js heap cage: %zu MiB reserved at %p",
               JS_CageSize() >> 20, (void *)JS_CageBase());
    else
        g_info("js heap cage: not available in this build; QuickJS uses the process heap");
    g_once_init_leave(&logged, 1);
}

typedef struct {
    void (*dup)(void *opaque);
    void (*release)(void *opaque);
    void *opaque;
    guint refs;
} ns_sab_entry;

static GMutex      g_sab_lock;
static GHashTable *g_sab_entries;

static void
ns_sab_entry_add(void *data, ns_sab_entry entry)
{
    ns_sab_entry *e = g_new(ns_sab_entry, 1);
    *e = entry;
    g_mutex_lock(&g_sab_lock);
    if (!g_sab_entries)
        g_sab_entries = g_hash_table_new_full(g_direct_hash, g_direct_equal,
                                              NULL, g_free);
    g_hash_table_replace(g_sab_entries, data, e);
    g_mutex_unlock(&g_sab_lock);
}

void
ns_js_sab_register_foreign(void *data, void (*dup)(void *opaque),
                           void (*release)(void *opaque), void *opaque)
{
    ns_sab_entry_add(data, (ns_sab_entry){ .dup = dup, .release = release,
                                           .opaque = opaque });
}

void
ns_js_sab_unregister_foreign(void *data)
{
    g_mutex_lock(&g_sab_lock);
    if (g_sab_entries) g_hash_table_remove(g_sab_entries, data);
    g_mutex_unlock(&g_sab_lock);
}

static void *
ns_sab_alloc(void *opaque, size_t size)
{
    (void)opaque;
    void *data = JS_CageMalloc(size);
    if (data) ns_sab_entry_add(data, (ns_sab_entry){ .refs = 1 });
    return data;
}

void
ns_js_sab_dup(void *ptr)
{
    if (!ptr) return;
    ns_sab_entry foreign = { 0 };
    g_mutex_lock(&g_sab_lock);
    ns_sab_entry *e = g_sab_entries ? g_hash_table_lookup(g_sab_entries, ptr)
                                    : NULL;
    if (e && e->dup) foreign = *e;
    else if (e) e->refs++;
    g_mutex_unlock(&g_sab_lock);
    if (foreign.dup) foreign.dup(foreign.opaque);
}

void
ns_js_sab_free(void *ptr)
{
    if (!ptr) return;
    ns_sab_entry foreign = { 0 };
    gboolean last = FALSE;
    g_mutex_lock(&g_sab_lock);
    ns_sab_entry *e = g_sab_entries ? g_hash_table_lookup(g_sab_entries, ptr)
                                    : NULL;
    if (e && e->release) {
        foreign = *e;
    } else if (e && --e->refs == 0) {
        g_hash_table_remove(g_sab_entries, ptr);
        last = TRUE;
    }
    g_mutex_unlock(&g_sab_lock);
    if (foreign.release) foreign.release(foreign.opaque);
    else if (last) JS_CageFree(ptr);
}

static void
ns_sab_dup_cb(void *opaque, void *ptr)
{
    (void)opaque;
    ns_js_sab_dup(ptr);
}

static void
ns_sab_free_cb(void *opaque, void *ptr)
{
    (void)opaque;
    ns_js_sab_free(ptr);
}

JSRuntime *
ns_js_runtime_new(void)
{
    JSRuntime *rt = JS_NewRuntime();
    ns_js_cage_log_once();
    if (!rt) {
        g_warning("js heap cage: could not create a QuickJS runtime");
        return NULL;
    }
    static const JSSharedArrayBufferFunctions sab_funcs = {
        .sab_alloc = ns_sab_alloc,
        .sab_free = ns_sab_free_cb,
        .sab_dup = ns_sab_dup_cb,
        .sab_opaque = NULL,
    };
    JS_SetSharedArrayBufferFunctions(rt, &sab_funcs);
    return rt;
}

void
ns_js_runtime_free(JSRuntime *rt)
{
    if (rt) JS_FreeRuntime(rt);
}

gboolean
ns_js_cage_enabled(void)
{
    return JS_CageSize() != 0;
}

gboolean
ns_js_cage_contains(const void *ptr)
{
    return JS_CageContains(ptr);
}

void *
ns_js_cage_shared_malloc(size_t size)
{
    return JS_CageMalloc(size);
}

void *
ns_js_cage_shared_realloc(void *ptr, size_t size)
{
    return JS_CageRealloc(ptr, size);
}

void
ns_js_cage_shared_free(void *ptr)
{
    JS_CageFree(ptr);
}

size_t
ns_js_cage_shared_usable_size(const void *ptr)
{
    return JS_CageUsableSize(ptr);
}
