/* Nordstjernen — synchronous fetch/cascade/layout/capture pipeline shared by drivers.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#ifndef NS_ENGINE_H
#define NS_ENGINE_H

#include <glib.h>

#include "anim.h"
#include "csp.h"
#include "dom.h"
#include "image.h"
#include "js.h"
#include "layout.h"
#include "net.h"

G_BEGIN_DECLS

struct ns_print_setup;

ns_response *ns_engine_fetch_blocking(const char *url, const char *top_url,
                                      GError **error);

void ns_engine_set_redirect_handoff(const char *origin);

ns_response *ns_engine_navigate_blocking(const char *url, const char *top_url,
                                         const char *initiator,
                                         gboolean user_activated,
                                         GError **error);

ns_response *ns_engine_reload_blocking(const char *url, const char *top_url,
                                       GError **error);

gboolean ns_engine_in_blocking_fetch(void);

ns_response *ns_engine_navigate_post_blocking(
    const char *url, const char *top_url, const char *initiator,
    const void *body, gsize body_len,
    const char *content_type, gboolean user_activated, GError **error);


char *ns_engine_linked_css_text(const char *url);
gboolean ns_engine_linked_css_known(const char *url);
typedef struct ns_engine_preload_result {
    long   status;
    gint64 start_us;
    gint64 end_us;
} ns_engine_preload_result;

gboolean ns_engine_preload_result_for(const char *url,
                                      ns_engine_preload_result *out);
gboolean ns_rel_has_token(const char *rel, const char *token);
ns_fetch_destination ns_engine_preload_destination(const char *rel,
                                                  const char *as);

typedef struct ns_engine_resource_timing {
    char               *top_url;
    char               *url;
    const char         *initiator;
    gint64              start_us, end_us;
    struct ns_response *resp;
    gboolean            render_blocking;
    gboolean            in_frame;
} ns_engine_resource_timing;

GPtrArray *ns_engine_take_resource_timings(const char *top_url);

gboolean ns_engine_prefetch_document(const char *url, const char *document_url);
void ns_engine_speculative_preload(ns_node *doc, const char *base_url,
                                   gboolean include_images);
void ns_engine_preload_script(const char *url, const char *top_url,
                              const char *const *headers);
#define NS_ENGINE_EARLY_HINTS_MAX 64
void ns_engine_early_hints(const char *document_url, GPtrArray *hints);

ns_js_navigation_timing ns_engine_navigation_timing(const ns_response *resp);

GHashTable *ns_engine_compute_cascade(ns_node *doc, const char *base_url,
                                      GHashTable *css_cache, ns_anim *anim);

GHashTable *ns_engine_restyle(ns_node *doc, const char *base_url,
                              int viewport_width, double viewport_height,
                              ns_image_cache *images, ns_anim *anim,
                              ns_js *js, GHashTable *css_cache,
                              const ns_node *focused, const ns_node *hover);
GHashTable *ns_engine_relayout(ns_node *doc, const char *base_url,
                               int viewport_width, double viewport_height,
                               ns_image_cache *images, ns_anim *anim,
                               ns_js *js, GHashTable *css_cache,
                               const ns_node *focused, const ns_node *hover,
                               gsize caret_byte,
                               gsize sel_anchor_byte, ns_box **out_layout);

void ns_engine_layout_perf(guint64 *relayouts, double *total_ms);
void ns_engine_blocking_perf(guint64 *waits, double *total_ms);
double ns_engine_encode_ms(void);

void ns_engine_load_keyframes(ns_anim *anim, ns_node *doc, const char *base_url,
                              GHashTable *css_cache);

void ns_engine_anim_observe(ns_anim *anim, GHashTable *styles, gint64 now_us);
void ns_engine_anim_track_layout(ns_anim *anim, ns_box **layout);
gboolean ns_engine_anim_scroll_sync(ns_anim *anim, const ns_box *layout,
                                    double vw, double vh,
                                    gboolean *out_layout);

const ns_node *ns_engine_policy_frame(const ns_node *n, const ns_csp **csp);
const char *ns_engine_policy_url(const ns_node *n, const char *top_url);
gboolean ns_engine_frame_csp_allows(const ns_node *n, ns_csp_kind kind,
                                    const char *abs_url, const char *top_url);
void ns_engine_fetch_images(ns_box *root, const char *base_url,
                            ns_image_cache *cache);

typedef struct ns_engine_img_session ns_engine_img_session;

ns_engine_img_session *ns_engine_fetch_images_start(
    ns_box *root, const char *base_url, const char *document_url,
    ns_image_cache *cache,
    GHashTable *requested, double scroll_y, double viewport_h,
    gboolean *deferred_any,
    void (*arrived_cb)(gpointer user_data), gpointer user_data);
int  ns_engine_img_session_outstanding(const ns_engine_img_session *s);
void ns_engine_img_session_close(ns_engine_img_session *s);

int ns_engine_write_png(const ns_box *root, const char *path);
GByteArray *ns_engine_png_bytes(const ns_box *root, double x, double y,
                                double width, double height, double scale,
                                int *out_width, int *out_height);
int ns_engine_write_pdf(const ns_box *root, const char *path);
typedef struct ns_engine_pdf {
    double content_scale;
    const char *title;
    const char *author;
    const char *creation_date;
    const char *url;
    const char *page_ranges;
    const char *header[3];
    const char *footer[3];
} ns_engine_pdf;

GByteArray *ns_engine_pdf_bytes(const ns_box *root,
                                const struct ns_print_setup *setup,
                                const ns_engine_pdf *job, int *out_pages);
int ns_engine_write_pdf_job(const ns_box *root, const char *path,
                            const struct ns_print_setup *setup,
                            const ns_engine_pdf *job);

GPtrArray *ns_engine_print_recordings(const ns_box *root,
                                      const struct ns_print_setup *setup);

void ns_engine_dump_text(const ns_box *root, GString *out);
void ns_engine_dump_layout(const ns_box *root, int indent, GString *out);

char *ns_engine_suffix_before_ext(const char *path, const char *suffix);

G_END_DECLS

#endif
