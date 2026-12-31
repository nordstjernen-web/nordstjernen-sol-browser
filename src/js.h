/* Nordstjernen — JavaScript engine binding (QuickJS).
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#ifndef NS_JS_H
#define NS_JS_H

#include <glib.h>

#include <cairo.h>

#include "csp.h"
#include "dom.h"

G_BEGIN_DECLS

#define NS_JS_EVAL_BUDGET_MAX_MS 3600000

typedef struct ns_js ns_js;
struct JSContext;
typedef struct ns_js_drag_session ns_js_drag_session;

typedef void (*ns_js_log_cb)(const char *line, gpointer user_data);
typedef void (*ns_js_mutated_cb)(gpointer user_data);
typedef void (*ns_js_navigate_cb)(const char *url, gboolean reload, gpointer user_data);
typedef void (*ns_js_download_cb)(const char *url, const char *initiator,
                                  const char *filename, gpointer user_data);
typedef void (*ns_js_audio_cb)(const char *command, gpointer user_data);
typedef gboolean (*ns_js_media_seek_cb)(const void *node, double seconds,
                                        gpointer user_data);
typedef void (*ns_js_media_play_cb)(const void *node, gboolean play,
                                    gpointer user_data);
typedef void (*ns_js_media_source_cb)(const void *node, const char *url,
                                      gpointer user_data);
typedef void (*ns_js_media_forget_cb)(const void *node, gpointer user_data);
typedef void (*ns_js_media_muted_cb)(const void *node, gboolean muted,
                                     gpointer user_data);
typedef struct ns_texture *(*ns_js_media_frame_cb)(const void *node,
                                                   const char **out_url,
                                                   const char **out_cors,
                                                   gboolean *out_cors_creds,
                                                   gboolean *out_cors_requested,
                                                   gboolean *out_anonymous_fetch,
                                                   gpointer user_data);
typedef gboolean (*ns_js_mse_cb)(guint stream_id, char kind,
                                 const guint8 *data, gsize len, gboolean eos,
                                 gpointer user_data);
typedef double (*ns_js_mse_buffered_cb)(guint stream_id, char kind,
                                         int index, double *start,
                                         gpointer user_data);
typedef gboolean (*ns_js_mse_remove_cb)(guint stream_id, char kind,
                                        double start, double end,
                                        gpointer user_data);
typedef gsize (*ns_js_mse_bytes_cb)(guint stream_id, char kind,
                                    gpointer user_data);
typedef void (*ns_js_media_speed_cb)(const void *node, double speed,
                                     gboolean keep_pitch, gpointer user_data);
typedef void (*ns_js_media_volume_cb)(const void *node, double volume,
                                      gpointer user_data);
typedef void (*ns_js_scroll_to_cb)(const ns_node *target, gpointer user_data);
typedef void (*ns_js_fragment_nav_cb)(const char *url, gpointer user_data);
typedef void (*ns_js_form_submit_cb)(const ns_node *form, const ns_node *submitter,
                                     gpointer user_data);
typedef void (*ns_js_soft_nav_cb)(const char *url, gboolean replace, gpointer user_data);
typedef gboolean (*ns_js_popup_allowed_cb)(const char *url, const char *opener_url,
                                           gpointer user_data);
typedef void (*ns_js_repaint_cb)(gpointer user_data);
typedef void (*ns_js_layout_flush_cb)(gpointer user_data);
typedef void (*ns_js_viewport_scroll_cb)(double *x, double *y, gpointer user_data);
typedef char *(*ns_js_snapshot_cb)(gpointer user_data);
typedef gboolean (*ns_js_clipboard_write_cb)(const char *text, gpointer user_data);
typedef gboolean (*ns_js_selection_cmd_cb)(const char *command, gpointer user_data);
typedef void (*ns_js_window_action_cb)(const char *action, gpointer user_data);

typedef struct {
    gint64 origin_us;
    double origin_real_ms;
    double domain_lookup_start_ms;
    double domain_lookup_end_ms;
    double connect_start_ms;
    double connect_end_ms;
    double secure_connection_start_ms;
    double request_start_ms;
    double response_start_ms;
    double response_end_ms;
    double dom_loading_ms;
    double dom_interactive_ms;
    double dom_content_loaded_event_start_ms;
    double dom_content_loaded_event_end_ms;
    double dom_complete_ms;
    double load_event_start_ms;
    double load_event_end_ms;
} ns_js_navigation_timing;

const char *ns_js_engine_version(void);

ns_js *ns_js_new(ns_js_log_cb      log_cb,  gpointer log_user_data,
                 ns_js_mutated_cb  mut_cb,  gpointer mut_user_data,
                 ns_js_navigate_cb nav_cb,  gpointer nav_user_data,
                 const ns_js_navigation_timing *navigation_timing);



void   ns_js_set_form_submit_cb(ns_js *js, ns_js_form_submit_cb cb, gpointer user_data);
void   ns_js_set_download_cb(ns_js *js, ns_js_download_cb cb, gpointer user_data);
void   ns_js_set_repaint_cb(ns_js *js, ns_js_repaint_cb cb, gpointer user_data);
void   ns_js_set_selection(ns_js *js, const char *text, gboolean has_range,
                           double x, double y, double w, double h);
void   ns_js_set_clipboard_write_cb(ns_js *js, ns_js_clipboard_write_cb cb,
                                    gpointer user_data);
void   ns_js_set_selection_cmd_cb(ns_js *js, ns_js_selection_cmd_cb cb,
                                  gpointer user_data);
void   ns_js_set_audio_cb(ns_js *js, ns_js_audio_cb cb, gpointer user_data);
void   ns_js_set_media_seek_cb(ns_js *js, ns_js_media_seek_cb cb,
                               gpointer user_data);
void   ns_js_set_media_play_cb(ns_js *js, ns_js_media_play_cb cb,
                               gpointer user_data);
void   ns_js_set_media_source_cb(ns_js *js, ns_js_media_source_cb cb,
                                 gpointer user_data);
void   ns_js_set_media_forget_cb(ns_js *js, ns_js_media_forget_cb cb,
                                 gpointer user_data);
void   ns_js_set_media_muted_cb(ns_js *js, ns_js_media_muted_cb cb,
                                gpointer user_data);
void   ns_js_set_media_frame_cb(ns_js *js, ns_js_media_frame_cb cb,
                                gpointer user_data);
void   ns_js_set_mse_cb(ns_js *js, ns_js_mse_cb cb, gpointer user_data);
void   ns_js_set_mse_buffered_cb(ns_js *js, ns_js_mse_buffered_cb cb,
                                  gpointer user_data);
void   ns_js_set_mse_remove_cb(ns_js *js, ns_js_mse_remove_cb cb,
                               gpointer user_data);
void   ns_js_set_mse_bytes_cb(ns_js *js, ns_js_mse_bytes_cb cb,
                              gpointer user_data);
void   ns_js_set_media_speed_cb(ns_js *js, ns_js_media_speed_cb cb,
                                gpointer user_data);
void   ns_js_set_media_volume_cb(ns_js *js, ns_js_media_volume_cb cb,
                                 gpointer user_data);
void   ns_js_set_scroll_to_cb(ns_js *js, ns_js_scroll_to_cb cb,
                              gpointer user_data);
void   ns_js_set_fragment_nav_cb(ns_js *js, ns_js_fragment_nav_cb cb,
                                 gpointer user_data);
void   ns_js_set_soft_nav_cb(ns_js *js, ns_js_soft_nav_cb cb,
                             gpointer user_data);
void   ns_js_set_popup_allowed_cb(ns_js *js, ns_js_popup_allowed_cb cb,
                                  gpointer user_data);
void   ns_js_set_window_action_cb(ns_js *js, ns_js_window_action_cb cb,
                                  gpointer user_data);
void   ns_js_window_action_applied(ns_js *js);
void   ns_js_set_popups_supported(gboolean supported);
#define NS_WEBAUTHN_PLATFORM 1
void   ns_js_webauthn_set_support(int flags);
gboolean ns_js_webauthn_pending(void);
char  *ns_js_webauthn_take_outbox(void);
void   ns_js_webauthn_deliver(ns_js *js, const char *json);
void   ns_js_set_capability_state(int capability, const char *origin, int state);
void   ns_js_clear_capability_states(void);
void   ns_js_capability_resume(ns_js *js, int capability, gboolean allow);
char  *ns_js_take_pending_capabilities(void);
void   ns_js_set_opener(ns_js *js, const char *token, const char *origin);
gboolean ns_js_popup_pending(void);
char  *ns_js_popup_take_outbox(void);
void   ns_js_popup_deliver(ns_js *js, const char *json);
void   ns_js_video_event(ns_js *js, const void *node, const char *kind, double value);
void   ns_js_audio_feedback(ns_js *js, const char *line);
void   ns_js_set_layout_flush_cb(ns_js *js, ns_js_layout_flush_cb cb, gpointer user_data);
void   ns_js_set_style_flush_cb(ns_js *js, ns_js_layout_flush_cb cb);
void   ns_js_set_snapshot_cb(ns_js *js, ns_js_snapshot_cb cb, gpointer user_data);
void   ns_js_set_viewport_scroll_cb(ns_js *js, ns_js_viewport_scroll_cb cb,
                                    gpointer user_data);
void   ns_js_set_load_delay_cb(ns_js *js, gboolean (*cb)(gpointer), gpointer user_data);
void   ns_js_set_early_inject_src(ns_js *js, const char *src);
void   ns_js_add_csp_header(ns_js *js, const char *header_value);
void   ns_js_set_permissions_policy(ns_js *js, const char *header_value);
void   ns_js_set_cross_origin_isolated(ns_js *js, gboolean isolated);
void   ns_js_set_document_charset(ns_js *js, const char *charset);
void   ns_js_credit_wasm_time(struct JSContext *ctx, gint64 elapsed_us);
void   ns_js_set_connection_allowlist(ns_js *js, const char *document_url,
                                      const char *header_value);
gboolean ns_js_document_sandbox_blocks_scripts(const ns_js *js);
void   ns_js_set_document_sandbox(ns_js *js, ns_node *doc, const char *csp_header,
                                  gboolean untrusted_transport);
gboolean ns_js_csp_form_action_allowed(const ns_js *js, const ns_node *form,
                                       const char *action_url);
const char *ns_js_node_frame_url(const ns_js *js, const ns_node *form);
gboolean ns_js_form_dialog_submit(ns_js *js, const ns_node *form,
                                  const ns_node *submitter);
gboolean ns_js_sandbox_allows_top_navigation(ns_js *js, const ns_node *node,
                                             gboolean user_activated);
gboolean ns_js_sandbox_allows_form_navigation(ns_js *js, const ns_node *form,
                                              const char *target,
                                              gboolean user_activated);
gboolean ns_js_navigate_form_frame(ns_js *js, const ns_node *form, const char *url);
typedef struct ns_js_form_submission {
    gboolean is_post;
    gboolean is_dialog;
    char    *action;
    char    *target;
    char    *body;
    gsize    body_len;
    char    *content_type;
} ns_js_form_submission;

gboolean ns_js_form_prepare_submission(ns_js *js, const ns_node *form,
                                       const ns_node *submitter,
                                       ns_js_form_submission *out);
void     ns_js_form_submission_clear(ns_js_form_submission *sub);
char    *ns_js_form_get_action_url(const char *action, const char *query);
gboolean ns_js_form_submit_into_frame(ns_js *js, const ns_node *form,
                                      const char *target, const char *url,
                                      char *body, gsize body_len,
                                      const char *content_type);
ns_node *ns_js_named_frame(ns_js *js, const ns_node *from, const char *name);
void   ns_js_note_nav_initiator(ns_js *js, const ns_node *frame,
                                gboolean reload);
char  *ns_js_take_nav_initiator(ns_js *js);
const ns_node *ns_js_enclosing_frame(const ns_node *node);
char  *ns_js_link_url(ns_js *js, const ns_node *link);
char *ns_js_node_requester(ns_js *js, const ns_node *node);
unsigned ns_js_mark_document_sandbox(ns_node *doc, const char *csp_header,
                                     gboolean untrusted_transport);
char **ns_js_node_request_headers(const ns_node *node, const char *page_url,
                                  const char *const *base,
                                  const char **requester);
const char *ns_js_link_download_name(ns_js *js, const ns_node *link,
                                     const char *url);
gboolean ns_js_link_allows_downloads(ns_js *js, const ns_node *link);
gboolean ns_js_follow_link_in_frame(ns_js *js, const ns_node *link,
                                    gboolean user_activated, gboolean new_tab);
gboolean ns_js_navigate_frame(ns_js *js, const ns_node *initiator,
                              ns_node *frame, const char *url);
gboolean ns_js_post_frame(ns_js *js, const ns_node *initiator, ns_node *frame,
                          const char *url,
                          char *body, gsize body_len, const char *content_type);
gboolean ns_js_post_form_frame(ns_js *js, const ns_node *form, const char *url,
                               char *body, gsize body_len, const char *content_type);
char    *ns_js_base_url_for_document(ns_js *js, const ns_node *doc,
                                     const char *document_url);
const char *ns_js_current_url(const ns_js *js);
void ns_js_note_indexeddb_use(ns_js *js, struct JSContext *realm);
const char *ns_js_realm_storage_partition(ns_js *js, struct JSContext *realm);
void   ns_js_free(ns_js *js);

gboolean ns_js_in_pump(const ns_js *js);
gboolean ns_js_page_busy(const ns_js *js);

void     ns_js_run_scripts_in_doc(ns_js *js, ns_node *doc, const char *base_url);

gboolean ns_js_consume_mutated(ns_js *js);
gboolean ns_js_transform_patched(const ns_js *js);
void     ns_js_clear_transform_patched(ns_js *js);
guint64 ns_js_mutation_serial(const ns_js *js);

char  *ns_js_eval_source(ns_js *js, const char *src, const char *origin);
void   ns_js_extension_action(ns_js *js, const char *ext_id);
char  *ns_js_remote_call(ns_js *js, const char *request);
char  *ns_js_webdriver_call(ns_js *js, const char *request);

gboolean ns_js_dispatch_event(ns_js *js, const ns_node *target, const char *type,
                              gboolean *default_prevented);
gboolean ns_js_click_activate(ns_js *js, const ns_node *node);
gboolean ns_js_node_has_click_handler(ns_js *js, const ns_node *target);
gboolean ns_js_select_choose_option(ns_js *js, ns_node *option);
gboolean ns_js_select_toggle_option(ns_js *js, ns_node *option);
gboolean ns_js_select_step(ns_js *js, ns_node *select, int dir);
gboolean ns_js_select_edge(ns_js *js, ns_node *select, gboolean last);
gboolean ns_js_select_typeahead(ns_js *js, ns_node *select, const char *key);
void     ns_js_activate_element(ns_js *js, const ns_node *el);
gboolean ns_js_keyboard_activate(ns_js *js, const ns_node *el,
                                 const char *key, gboolean keyup);
gboolean ns_js_keyboard_activates(const ns_node *el, const char *key);
gboolean ns_js_dispatch_submit_event(ns_js *js, const ns_node *form,
                                     const ns_node *submitter,
                                     gboolean *default_prevented);
void     ns_js_form_reset(ns_js *js, ns_node *form);
gboolean ns_js_activate_summary(ns_js *js, const ns_node *el);


void           ns_js_set_focus(ns_js *js, const ns_node *el);
void           ns_js_set_focus_from_input(ns_js *js, const ns_node *el);
gboolean       ns_js_wants_pointer_rawupdate(ns_js *js, const ns_node *target);
void           ns_js_set_editable_selection(ns_js *js, const ns_node *host,
                                            gsize anchor_byte,
                                            gsize caret_byte,
                                            gboolean silent);
gboolean       ns_js_get_editable_selection(ns_js *js, const ns_node *host,
                                            gsize *anchor_byte,
                                            gsize *caret_byte);
void           ns_js_set_text_control_selection(ns_js *js,
                                                const ns_node *el,
                                                gsize anchor_byte,
                                                gsize caret_byte);
gboolean       ns_js_get_text_control_selection(ns_js *js,
                                                const ns_node *el,
                                                gsize *anchor_byte,
                                                gsize *caret_byte);
void           ns_js_note_user_edit(ns_js *js, const ns_node *el,
                                    const char *value_before);
void           ns_js_commit_change(ns_js *js, const ns_node *el);
void           ns_js_note_pointer_input(ns_js *js, gboolean pointer);
void           ns_js_set_focused_node(ns_js *js, const ns_node *el);
void           ns_js_activate(ns_js *js);
void           ns_js_set_editable_value(ns_js *js, ns_node *n, const char *value);
const ns_node *ns_js_focused_node(const ns_js *js);
void           ns_js_focus_from_pointer(ns_js *js, const ns_node *target);
const ns_node *ns_js_sequential_focus_target(ns_js *js, gboolean backward);
gboolean       ns_node_is_focusable(const ns_node *el);
gboolean       ns_js_process_close_request(ns_js *js);

void ns_js_details_toggle_open(ns_js *js, ns_node *details, gboolean open);

gboolean ns_js_run_animation_frame(ns_js *js);
void     ns_js_hold_animation_frames(ns_js *js, gboolean hold);
void     ns_js_set_page_hidden(ns_js *js, gboolean hidden);
void     ns_js_set_hover_node(ns_js *js, const ns_node *node);

gboolean ns_js_has_pending_animation_frame(const ns_js *js);
gboolean ns_js_wants_concealed_geometry(const ns_js *js);
gboolean ns_js_smooth_scroll_viewport(ns_js *js, double x, double y);
gboolean ns_js_needs_tick(const ns_js *js);
gboolean ns_js_needs_frame_tick(const ns_js *js);
gboolean ns_js_has_work_before(const ns_js *js, gint64 deadline_us);

void ns_js_dump_stats(ns_js *js, GString *out);

typedef struct ns_anim ns_anim;
void ns_js_dispatch_anim_events(ns_js *js, ns_anim *anim);
struct ns_smil;
void ns_js_dispatch_smil_events(ns_js *js, struct ns_smil *smil);

struct JSContext;
gboolean ns_js_ctx_is_cross_origin_isolated(struct JSContext *ctx);

void     ns_js_set_style_table(ns_js *js, GHashTable *styles);
typedef struct ns_js_session_area ns_js_session_area;
ns_js_session_area *ns_js_session_area_new(void);
void     ns_js_session_area_unref(ns_js_session_area *area);
GHashTable *ns_js_session_area_buckets(ns_js_session_area *area);
void     ns_js_set_next_session_storage_area(ns_js_session_area *area);
void     ns_js_storage_clear_origin(const char *origin);
guint64  ns_js_session_storage_generation(void);
void     ns_js_sync_window_metrics(ns_js *js);
void     ns_js_dispatch_resize(ns_js *js);
void     ns_js_reeval_media_queries(ns_js *js);
gboolean ns_js_observes_intersection_within(ns_js *js, GHashTable *nodes);
void     ns_js_note_viewport_scroll(ns_js *js, double x, double y);
void     ns_js_note_paint(ns_js *js, gboolean painted, gboolean contentful);

struct ns_box;
void     ns_js_set_layout_root(ns_js *js, const struct ns_box *root);
void     ns_js_fire_media_load_events(ns_js *js, const struct ns_box *layout);
void     ns_js_fire_page_transition(ns_js *js, const char *type,
                                    gboolean persisted);

cairo_surface_t *ns_js_canvas_surface(ns_js *js, const ns_node *n);

void ns_js_request_repaint(ns_js *js);

struct ns_image_cache;
struct ns_anim;
void ns_js_set_anim(ns_js *js, struct ns_anim *anim);
struct ns_image;
void ns_js_set_image_cache(ns_js *js, struct ns_image_cache *cache);
const struct ns_image *ns_js_image_for_node(ns_js *js, const ns_node *el);

gboolean ns_js_dispatch_key_event(ns_js *js, const ns_node *target,
                                  const char *type,
                                  const char *key, const char *code, int key_code,
                                  gboolean shift, gboolean ctrl,
                                  gboolean alt,   gboolean meta,
                                  gboolean *default_prevented);
gboolean ns_js_dispatch_key_event_full(ns_js *js, const ns_node *target,
                                       const char *type,
                                       const char *key, const char *code,
                                       int key_code, int char_code,
                                       gboolean shift, gboolean ctrl,
                                       gboolean alt,   gboolean meta,
                                       gboolean *default_prevented);
gboolean ns_js_dispatch_input_event(ns_js *js, const ns_node *target,
                                    const char *type, const char *input_type,
                                    const char *data,
                                    gboolean *default_prevented);
void     ns_js_set_composing(ns_js *js, gboolean composing);
gboolean ns_js_dispatch_composition_event(ns_js *js, const ns_node *target,
                                          const char *type, const char *data);
gboolean ns_js_dispatch_clipboard_event(ns_js *js, const ns_node *target,
                                        const char *type, const char *text,
                                        gboolean *default_prevented);

gboolean ns_js_dispatch_wheel(ns_js *js, const ns_node *target,
                              double client_x, double client_y,
                              double page_x, double page_y,
                              double dx, double dy,
                              gboolean shift, gboolean ctrl,
                              gboolean alt, gboolean meta,
                              gboolean *default_prevented);
gboolean ns_js_node_blocks_wheel(ns_js *js, const ns_node *node);
gboolean ns_js_document_blocks_wheel(ns_js *js);
gboolean ns_js_dispatch_mouse_event(ns_js *js, const ns_node *target,
                                    const char *type,
                                    double client_x, double client_y,
                                    double page_x, double page_y,
                                    int button, int buttons,
                                    gboolean shift, gboolean ctrl,
                                    gboolean alt,   gboolean meta,
                                    const ns_node *related,
                                    gboolean *default_prevented);
gboolean ns_js_dispatch_mouse_event_detail(ns_js *js, const ns_node *target,
                                           const char *type,
                                           double client_x, double client_y,
                                           double page_x, double page_y,
                                           int button, int buttons, int detail,
                                           gboolean shift, gboolean ctrl,
                                           gboolean alt, gboolean meta,
                                           const ns_node *related,
                                           gboolean *default_prevented);
const ns_node *ns_js_pointer_event_target(ns_js *js, const ns_node *hit);

typedef enum {
    NS_JS_TOUCH_START,
    NS_JS_TOUCH_MOVE,
    NS_JS_TOUCH_END,
    NS_JS_TOUCH_CANCEL,
} ns_js_touch_phase;

gboolean ns_js_dispatch_touch(ns_js *js, ns_js_touch_phase phase, int id,
                              const ns_node *hit,
                              double client_x, double client_y,
                              double page_x, double page_y,
                              gboolean *default_prevented);
void     ns_js_set_touch_compat(ns_js *js, gboolean compat);
gboolean       ns_js_pointer_locked(ns_js *js);
void           ns_js_set_locked_movement(ns_js *js, gboolean locked, int dx,
                                         int dy);
void           ns_js_release_pointer_capture(ns_js *js);

ns_js_drag_session *ns_js_drag_session_new(ns_js *js);
void                ns_js_drag_session_free(ns_js_drag_session *session);
void                ns_js_drag_session_set_data(ns_js_drag_session *session,
                                                const char *type,
                                                const char *data);
void                ns_js_drag_session_add_file(ns_js_drag_session *session,
                                                const char *path);
void                ns_js_drag_pointer_down(ns_js *js, const ns_node *target,
                                            double x, double y,
                                            double threshold);
gboolean            ns_js_drag_pointer_move(ns_js *js, const ns_node *target,
                                            double x, double y);
gboolean            ns_js_drag_pointer_up(ns_js *js, const ns_node *target,
                                          double x, double y);
gboolean            ns_js_drag_active(const ns_js *js);
gboolean            ns_js_dispatch_drag_event(ns_js *js, ns_js_drag_session *session,
                                              const ns_node *target,
                                              const char *type,
                                              double client_x, double client_y,
                                              double page_x, double page_y,
                                              int button, int buttons,
                                              gboolean shift, gboolean ctrl,
                                              gboolean alt, gboolean meta,
                                              const ns_node *related,
                                              gboolean *default_prevented);


G_END_DECLS

#endif
