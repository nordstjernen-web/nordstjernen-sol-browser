/* Nordstjernen: the headless browsing core of the WebDriver server: sandboxed renderers without a window, shared with the MCP server. */

#ifndef NORDSTJERNEN_GTK_WEBDRIVER_CORE_H
#define NORDSTJERNEN_GTK_WEBDRIVER_CORE_H

#include <glib.h>

#include "../rproc_http.h"
#include "rjson.h"
#include "webdriver.h"

G_BEGIN_DECLS

typedef struct wd_window {
    char          *handle;
    int            id;
    ns_rproc_http *proc;
    GPtrArray     *history;
    int            hist_index;
    int            scroll_x;
    int            scroll_y;
    int            page_w;
    int            page_h;
    GPtrArray     *frame_path;
    gboolean       navigated;
    char          *initiator;
} wd_window;

typedef struct wd_session {
    char       *id;
    GPtrArray  *windows;
    wd_window  *current;
    int         next_window_id;
    int         vw;
    int         vh;
    int         win_x;
    int         win_y;
    int         settle_ms;
    gint64      t_script;
    gint64      t_page_load;
    gint64      t_implicit;
    char       *load_strategy;
    char       *prompt_behavior;
    gboolean    strict_file;
    gboolean    private_mode;
    gboolean    popups;
    RjValue    *proxy;
    GHashTable *issued;
    GPtrArray  *sources;
    gint64      next_frame_us;
} wd_session;

typedef struct wd_call {
    const char *method;
    char      **seg;
    int         nseg;
    RjValue    *body;
    RjValue    *value;
    char       *error;
    char       *message;
    char       *stacktrace;
} wd_call;

typedef struct {
    char        key[32];
    const char *code;
    int         keycode;
    gboolean    printable;
    gboolean    shifted;
    gboolean    modifier;
    int         modifier_bit;
} wd_key;

gboolean     wd_core_init(const ns_webdriver_opts *opts);
void         wd_core_shutdown(void);

wd_session  *wd_session_new(gboolean private_mode);
void         wd_session_free(wd_session *s);
wd_window   *wd_window_new(wd_session *s);
gboolean     wd_window_open(wd_session *s, wd_window *w, const char *url,
                            gboolean history_load, gboolean user_activated,
                            gboolean push);
gboolean     wd_window_render(wd_session *s, wd_window *w,
                              ns_rproc_http_frame *out);
gboolean     wd_window_reload(wd_session *s, wd_window *w, wd_call *c);
gboolean     wd_window_traverse(wd_session *s, wd_window *w, int delta,
                                wd_call *c);
GByteArray  *wd_window_screenshot(wd_session *s, wd_window *w, int *out_w,
                                  int *out_h);
void         wd_window_scroll_at(wd_session *s, wd_window *w, int x, int y,
                                 int dx, int dy, int mods);
const char  *wd_history_current(const wd_window *w);
gboolean     wd_renderer_nav_allowed(const char *from_url, const char *to_url);
gboolean     wd_wait_for_load(wd_session *s, wd_window *w, gint64 start_ms,
                              wd_call *c);
void         wd_settle_after_input(wd_session *s, wd_window *w, char *href,
                                   gint64 start_ms, wd_call *c);
void         wd_pump(wd_session *s, int ms);
void         wd_pump_step(wd_session *s);

RjValue     *wd_window_info(wd_session *s, wd_window *w);
void         wd_clear_error(wd_call *c);
gint64       wd_now_ms(void);

char        *wd_keep_nav(char *nav, char *more);
char        *wd_mouse_click(wd_session *s, wd_window *w, int px, int py,
                            int mods, int count);
void         wd_key_lookup(gunichar ch, gboolean shift_down, wd_key *k);
gboolean     wd_key_named(const char *name, gboolean shift_down, wd_key *k);
char        *wd_send_key_down(wd_window *w, const wd_key *k, int mods,
                              gboolean *out_prevented);
char        *wd_send_key_up(wd_window *w, const wd_key *k, int mods);

G_END_DECLS

#endif
