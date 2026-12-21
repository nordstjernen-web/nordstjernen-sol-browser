/* Nordstjernen — link carrying frames from an OffscreenCanvas to its placeholder canvas.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#ifndef NS_OFFSCREEN_LINK_H
#define NS_OFFSCREEN_LINK_H

#include <glib.h>
#include <cairo.h>

G_BEGIN_DECLS

typedef struct ns_offscreen_link ns_offscreen_link;
typedef void (*ns_offscreen_link_notify)(gpointer user_data);

ns_offscreen_link *ns_offscreen_link_new(GMainContext *owner,
                                         ns_offscreen_link_notify notify,
                                         gpointer user_data);
ns_offscreen_link *ns_offscreen_link_ref(ns_offscreen_link *link);
void               ns_offscreen_link_unref(ns_offscreen_link *link);
guint64            ns_offscreen_link_id(const ns_offscreen_link *link);
ns_offscreen_link *ns_offscreen_link_find(guint64 id);
void               ns_offscreen_link_close(ns_offscreen_link *link);
void               ns_offscreen_link_push(ns_offscreen_link *link,
                                          cairo_surface_t *frame,
                                          gboolean tainted);
gboolean           ns_offscreen_link_is_tainted(ns_offscreen_link *link);
cairo_surface_t   *ns_offscreen_link_frame(ns_offscreen_link *link);

G_END_DECLS

#endif
