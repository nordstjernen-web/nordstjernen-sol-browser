/* Nordstjernen — link carrying frames from an OffscreenCanvas to its placeholder canvas.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#include "offscreen_link.h"

struct ns_offscreen_link {
    gatomicrefcount          refs;
    guint64                  id;
    GMutex                   lock;
    GMainContext            *owner;
    ns_offscreen_link_notify notify;
    gpointer                 user_data;
    cairo_surface_t         *pending;
    cairo_surface_t         *shown;
    gboolean                 notify_queued;
    gboolean                 closed;
    gboolean                 tainted;
};

static GMutex      g_links_lock;
static GHashTable *g_links;
static guint64     g_links_next_id;

ns_offscreen_link *
ns_offscreen_link_new(GMainContext *owner, ns_offscreen_link_notify notify,
                      gpointer user_data)
{
    ns_offscreen_link *link = g_new0(ns_offscreen_link, 1);
    g_atomic_ref_count_init(&link->refs);
    g_mutex_init(&link->lock);
    link->owner = owner ? g_main_context_ref(owner) : NULL;
    link->notify = notify;
    link->user_data = user_data;
    g_mutex_lock(&g_links_lock);
    if (!g_links) g_links = g_hash_table_new(g_int64_hash, g_int64_equal);
    link->id = ++g_links_next_id;
    g_hash_table_insert(g_links, &link->id, link);
    g_mutex_unlock(&g_links_lock);
    return link;
}

static ns_offscreen_link *
ns_offscreen_link_ref(ns_offscreen_link *link)
{
    if (link) g_atomic_ref_count_inc(&link->refs);
    return link;
}

void
ns_offscreen_link_unref(ns_offscreen_link *link)
{
    if (!link) return;
    g_mutex_lock(&g_links_lock);
    gboolean last = g_atomic_ref_count_dec(&link->refs);
    if (last) g_hash_table_remove(g_links, &link->id);
    g_mutex_unlock(&g_links_lock);
    if (!last) return;
    if (link->pending) cairo_surface_destroy(link->pending);
    if (link->shown) cairo_surface_destroy(link->shown);
    if (link->owner) g_main_context_unref(link->owner);
    g_mutex_clear(&link->lock);
    g_free(link);
}

guint64
ns_offscreen_link_id(const ns_offscreen_link *link)
{
    return link ? link->id : 0;
}

ns_offscreen_link *
ns_offscreen_link_find(guint64 id)
{
    g_mutex_lock(&g_links_lock);
    ns_offscreen_link *link = g_links ? g_hash_table_lookup(g_links, &id) : NULL;
    if (link) g_atomic_ref_count_inc(&link->refs);
    g_mutex_unlock(&g_links_lock);
    return link;
}

void
ns_offscreen_link_close(ns_offscreen_link *link)
{
    if (!link) return;
    g_mutex_lock(&link->lock);
    link->closed = TRUE;
    link->notify = NULL;
    link->user_data = NULL;
    g_mutex_unlock(&link->lock);
}

static gboolean
ns_offscreen_link_notify_owner(gpointer data)
{
    ns_offscreen_link *link = data;
    g_mutex_lock(&link->lock);
    link->notify_queued = FALSE;
    ns_offscreen_link_notify notify = link->closed ? NULL : link->notify;
    gpointer user_data = link->user_data;
    g_mutex_unlock(&link->lock);
    if (notify) notify(user_data);
    ns_offscreen_link_unref(link);
    return G_SOURCE_REMOVE;
}

void
ns_offscreen_link_push(ns_offscreen_link *link, cairo_surface_t *frame,
                       gboolean tainted)
{
    if (!link || !frame) return;
    g_mutex_lock(&link->lock);
    if (link->closed) {
        g_mutex_unlock(&link->lock);
        cairo_surface_destroy(frame);
        return;
    }
    if (tainted) link->tainted = TRUE;
    cairo_surface_t *dropped = link->pending;
    link->pending = frame;
    gboolean queue = !link->notify_queued;
    link->notify_queued = TRUE;
    g_mutex_unlock(&link->lock);
    if (dropped) cairo_surface_destroy(dropped);
    if (queue)
        g_main_context_invoke(link->owner, ns_offscreen_link_notify_owner,
                              ns_offscreen_link_ref(link));
}

gboolean
ns_offscreen_link_is_tainted(ns_offscreen_link *link)
{
    if (!link) return FALSE;
    g_mutex_lock(&link->lock);
    gboolean tainted = link->tainted;
    g_mutex_unlock(&link->lock);
    return tainted;
}

cairo_surface_t *
ns_offscreen_link_frame(ns_offscreen_link *link)
{
    if (!link) return NULL;
    g_mutex_lock(&link->lock);
    cairo_surface_t *fresh = link->pending;
    link->pending = NULL;
    g_mutex_unlock(&link->lock);
    if (fresh) {
        if (link->shown) cairo_surface_destroy(link->shown);
        link->shown = fresh;
    }
    return link->shown;
}
