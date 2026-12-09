/* Nordstjernen — GTK view backed by the out-of-process renderer (thin client).
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#ifndef NORDSTJERNEN_GTK_PROCVIEW_H
#define NORDSTJERNEN_GTK_PROCVIEW_H

#include <gtk/gtk.h>

#include "capability.h"

G_BEGIN_DECLS

typedef struct NsProcView NsProcView;

const char *ns_app_self_exe(void);

void ns_popover_menu_fit(GtkWidget *popover);

typedef enum {
    NS_PROC_EVT_TITLE,
    NS_PROC_EVT_URL,
    NS_PROC_EVT_STATUS,
    NS_PROC_EVT_NEWTAB,
    NS_PROC_EVT_HISTORY,
    NS_PROC_EVT_LOADING,
    NS_PROC_EVT_DOWNLOAD,
    NS_PROC_EVT_FAVICON,
    NS_PROC_EVT_WEBGL,
    NS_PROC_EVT_FULLSCREEN,
    NS_PROC_EVT_ZOOM,
    NS_PROC_EVT_CONFIG,
    NS_PROC_EVT_POPUP,
    NS_PROC_EVT_HISTORY_CLEAR,
    NS_PROC_EVT_PLUGIN
} NsProcEvent;

typedef void (*NsProcNotify)(NsProcView *view, NsProcEvent evt,
                             const char *text, gpointer user_data);

char *ns_proc_renderer_path(void);
char *ns_proc_sibling_exe_path(const char *base);
char *ns_proc_url_origin(const char *url);
char *ns_proc_url_host(const char *url);
void  ns_proc_single_tab_enable(void);
gboolean ns_proc_single_tab(void);

NsProcView *ns_proc_view_new(void);
GtkWidget  *ns_proc_view_widget(NsProcView *view);
void        ns_proc_view_set_notify(NsProcView *view, NsProcNotify cb,
                                    gpointer user_data);

void        ns_proc_view_set_private(NsProcView *view, gboolean private_mode);
gboolean    ns_proc_view_is_private(NsProcView *view);

void ns_proc_view_load(NsProcView *view, const char *url);

typedef struct {
    const char *url;
    const char *title;
    int         scroll_x;
    int         scroll_y;
} NsProcHistoryEntry;

int         ns_proc_view_history_length(NsProcView *view);
int         ns_proc_view_history_index(NsProcView *view);
gboolean    ns_proc_view_history_entry(NsProcView *view, int index,
                                       NsProcHistoryEntry *out);
char       *ns_proc_view_session_storage(NsProcView *view);
guint       ns_proc_view_state_serial(NsProcView *view);
void        ns_proc_view_set_session_tab(NsProcView *view, gint64 id);
gint64      ns_proc_view_session_tab(NsProcView *view);
void        ns_proc_view_restore(NsProcView *view,
                                 const NsProcHistoryEntry *entries,
                                 int n_entries, int index,
                                 const char *session_storage);
void ns_proc_view_back(NsProcView *view);
void ns_proc_view_forward(NsProcView *view);
void ns_proc_view_reload(NsProcView *view);
void ns_proc_view_clear_cache(NsProcView *view);
void ns_proc_view_stop(NsProcView *view);
void ns_proc_view_toggle_console(NsProcView *view);
void ns_proc_view_exit_fullscreen(NsProcView *view);
void ns_proc_view_extension_action(NsProcView *view, const char *ext_id);

gboolean    ns_proc_view_can_back(NsProcView *view);
gboolean    ns_proc_view_can_forward(NsProcView *view);
const char *ns_proc_view_url(NsProcView *view);
const char *ns_proc_view_display_url(NsProcView *view);
const char *ns_proc_view_title(NsProcView *view);
gboolean    ns_proc_view_is_loading(NsProcView *view);

int         ns_proc_view_security(NsProcView *view);
const char *ns_proc_view_remote_ip(NsProcView *view);

GdkPaintable *ns_proc_view_favicon(NsProcView *view);

int         ns_proc_view_renderer_pid(NsProcView *view);
int         ns_proc_view_audio_pid(NsProcView *view);
int         ns_proc_view_parked_pid(NsProcView *view);
char       *ns_proc_view_parked_site(NsProcView *view);
void        ns_proc_view_drop_parked(NsProcView *view);
void        ns_proc_view_end_task(NsProcView *view);

void   ns_proc_view_print(NsProcView *view);
void   ns_proc_view_save_pdf(NsProcView *view);
void   ns_proc_view_save_image(NsProcView *view);
void        ns_proc_view_stop_audio(NsProcView *view);

void   ns_proc_view_zoom_in(NsProcView *view);
void   ns_proc_view_zoom_out(NsProcView *view);
void   ns_proc_view_zoom_reset(NsProcView *view);
int    ns_proc_view_zoom_percent(NsProcView *view);
void   ns_proc_view_focus(NsProcView *view);
void   ns_proc_view_find_open(NsProcView *view);
void   ns_proc_view_set_media_preferences(NsProcView *view, gboolean dark,
                                          gboolean reduce_motion);

typedef void (*NsProcViewTextFn)(const char *text, gpointer user_data);

void     ns_proc_view_remote_eval(NsProcView *view, const char *js,
                                  NsProcViewTextFn cb, gpointer user_data);
void     ns_proc_view_remote_call(NsProcView *view, const char *request,
                                  NsProcViewTextFn cb, gpointer user_data);
NsProcView *ns_proc_view_ref(NsProcView *view);
void     ns_proc_view_unref(NsProcView *view);
void ns_proc_view_set_opener(NsProcView *v, const char *token,
                             const char *origin);
void ns_proc_view_popup_deliver(NsProcView *v, const char *json);
void     ns_proc_view_download_start(NsProcView *view, const char *url,
                                     NsProcViewTextFn cb, gpointer user_data);
void     ns_proc_view_hold_event(NsProcView *view, ns_capability kind,
                                 NsProcEvent event, const char *text,
                                 const char *origin);

typedef enum {
    NS_PROC_DOWNLOAD_PASS,
    NS_PROC_DOWNLOAD_ASK,
    NS_PROC_DOWNLOAD_DROP,
} NsProcDownloadGate;

NsProcDownloadGate ns_proc_view_download_gate(NsProcView *view);
void     ns_proc_view_download_poll(NsProcView *view, long id,
                                    NsProcViewTextFn cb, gpointer user_data);
void     ns_proc_view_remote_console(NsProcView *view, NsProcViewTextFn cb,
                                     gpointer user_data);
gboolean ns_proc_view_remote_click(NsProcView *view, double x, double y,
                                   gboolean page_coords, int count, int mods);
gboolean ns_proc_view_remote_hover(NsProcView *view, double x, double y,
                                   gboolean page_coords);
gboolean ns_proc_view_remote_key(NsProcView *view, guint keyval,
                                 GdkModifierType state);
gboolean ns_proc_view_remote_text(NsProcView *view, const char *text);
gboolean ns_proc_view_remote_scroll(NsProcView *view, double x, double y,
                                    double dx, double dy);
gboolean ns_proc_view_remote_rendering(NsProcView *view);
void     ns_proc_view_remote_refresh(NsProcView *view);
void     ns_proc_view_remote_geometry(NsProcView *view, int *width,
                                      int *height, int *scroll_x,
                                      int *scroll_y, double *scale);
GBytes  *ns_proc_view_remote_screenshot(NsProcView *view, int *out_w,
                                        int *out_h);

G_END_DECLS

#endif
