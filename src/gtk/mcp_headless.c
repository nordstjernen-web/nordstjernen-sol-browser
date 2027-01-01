/* Nordstjernen: the windowless backend of the MCP server: answers the control-channel commands with sandboxed renderers of its own. */

#include "mcp_headless.h"

#include <stdlib.h>
#include <string.h>

#include "../netutil.h"
#include "webdriver_core.h"

#define HL_LOAD_TIMEOUT_MS  60000
#define HL_PAGE_SETTLE_MS   200
#define HL_INPUT_SETTLE_MS  60
#define HL_MAX_TABS         16
#define HL_ACTIVE_US        (3 * G_USEC_PER_SEC)
#define HL_ACTIVE_STEP_US   4000
#define HL_IDLE_STEP_US     500000
#define HL_LINE_PX          60
#define HL_MOD_SHIFT        1
#define HL_MOD_CONTROL      2
#define HL_MOD_ALT          4
#define HL_MOD_META         8

typedef struct {
    ns_webdriver_opts opts;
    wd_session       *session;
    char             *clipboard;
    gint64            last_call_us;
} Headless;

static Headless hl;

typedef RjValue *(*HeadlessFn)(wd_window *w, const RjValue *req, char **error);

typedef struct {
    const char *cmd;
    HeadlessFn  fn;
} HeadlessCommand;

void
ns_mcp_headless_init(int viewport_width, int viewport_height)
{
    hl.opts.viewport_width = viewport_width;
    hl.opts.viewport_height = viewport_height;
    hl.opts.settle_ms = HL_PAGE_SETTLE_MS;
}

void
ns_mcp_headless_stop(void)
{
    g_clear_pointer(&hl.session, wd_session_free);
    g_clear_pointer(&hl.clipboard, g_free);
    wd_core_shutdown();
}

void
ns_mcp_headless_pump(int ms)
{
    if (hl.session)
        wd_pump(hl.session, ms);
    else
        g_usleep((gulong)ms * 1000);
}

gint64
ns_mcp_headless_idle(void)
{
    if (!hl.session)
        return -1;
    while (g_main_context_iteration(NULL, FALSE))
        ;
    wd_pump_step(hl.session);
    return g_get_monotonic_time() - hl.last_call_us < HL_ACTIVE_US
        ? HL_ACTIVE_STEP_US : HL_IDLE_STEP_US;
}

static gboolean
session_ensure(char **error)
{
    if (hl.session)
        return TRUE;
    if (!wd_core_init(&hl.opts)) {
        *error = g_strdup("the page renderer (nordstjernen-renderer) is "
                          "missing next to the browser. Reinstall Nordstjernen");
        return FALSE;
    }
    hl.session = wd_session_new(TRUE);
    hl.session->t_page_load = HL_LOAD_TIMEOUT_MS;
    hl.session->popups = TRUE;
    hl.session->current = wd_window_new(hl.session);
    if (!hl.session->current) {
        ns_mcp_headless_stop();
        *error = g_strdup("could not start a page renderer. Try again, or run "
                          "nordstjernen --headless --dump=text about:blank in "
                          "a terminal to see why");
        return FALSE;
    }
    return TRUE;
}

static wd_window *
window_by_id(int id)
{
    if (id <= 0)
        return hl.session->current;
    for (guint i = 0; i < hl.session->windows->len; i++) {
        wd_window *w = g_ptr_array_index(hl.session->windows, i);
        if (w->id == id)
            return w;
    }
    return NULL;
}

static RjValue *
window_state(wd_window *w)
{
    RjValue *info = wd_window_info(hl.session, w);
    const char *url = rj_get_str(info, "url");
    const char *title = rj_get_str(info, "title");
    const char *ready = rj_get_str(info, "readyState");
    if (!url || !*url)
        url = wd_history_current(w);
    RjValue *viewport = rj_new_obj();
    rj_obj_set(viewport, "width", rj_new_num(hl.session->vw));
    rj_obj_set(viewport, "height", rj_new_num(hl.session->vh));
    rj_obj_set(viewport, "scroll_x", rj_new_num(w->scroll_x));
    rj_obj_set(viewport, "scroll_y", rj_new_num(w->scroll_y));
    RjValue *state = rj_new_obj();
    rj_obj_set(state, "tab", rj_new_num(w->id));
    rj_obj_set(state, "url", rj_new_str(url ? url : ""));
    rj_obj_set(state, "title", rj_new_str(title ? title : ""));
    rj_obj_set(state, "loading",
               rj_new_bool(ready && strcmp(ready, "complete") != 0));
    rj_obj_set(state, "viewport", viewport);
    rj_obj_set(state, "zoom", rj_new_num(100));
    rj_free(info);
    return state;
}

static void
wait_for_page(wd_window *w)
{
    wd_call c = { 0 };
    wd_wait_for_load(hl.session, w, wd_now_ms(), &c);
    wd_clear_error(&c);
}

static void
open_popups(wd_window *w)
{
    char *json = w->proc ? ns_rproc_http_popup_poll(w->proc) : NULL;
    RjValue *ops = json ? rj_parse(json, strlen(json)) : NULL;
    free(json);
    for (guint i = 0; ops && ops->type == RJ_ARR && i < ops->items->len; i++) {
        const RjValue *op = g_ptr_array_index(ops->items, i);
        const char *url = rj_get_str(op, "url");
        if (g_strcmp0(rj_get_str(op, "op"), "open") != 0 ||
            !wd_renderer_nav_allowed(wd_history_current(w), url) ||
            hl.session->windows->len >= HL_MAX_TABS)
            continue;
        wd_window *popup = wd_window_new(hl.session);
        if (popup) {
            const char *origin = rj_get_str(op, "origin");
            popup->initiator = g_strdup(origin && *origin ? origin : "null");
            wd_window_open(hl.session, popup, url, FALSE, FALSE, TRUE);
        }
    }
    rj_free(ops);
}

static RjValue *
settled_state(wd_window *w, char *nav)
{
    wd_call c = { 0 };
    guint tabs = hl.session->windows->len;
    wd_settle_after_input(hl.session, w, nav, wd_now_ms(), &c);
    wd_clear_error(&c);
    w->navigated = FALSE;
    wd_pump(hl.session, HL_INPUT_SETTLE_MS);
    if (w->navigated)
        wait_for_page(w);
    open_popups(w);
    if (hl.session->windows->len > tabs)
        wait_for_page(g_ptr_array_index(hl.session->windows,
                                        hl.session->windows->len - 1));
    return window_state(w);
}

static char *
resolve_address(const char *text)
{
    char *trimmed = g_strstrip(g_strdup(text ? text : ""));
    if (!*trimmed || g_str_has_prefix(trimmed, "about:") ||
        g_str_has_prefix(trimmed, "file:") ||
        g_str_has_prefix(trimmed, "data:") || strstr(trimmed, "://"))
        return trimmed;
    char *out = ns_url_from_local_path(trimmed);
    if (!out)
        out = ns_address_is_search(trimmed)
            ? ns_search_url_for(trimmed) : g_strconcat("https://", trimmed, NULL);
    g_free(trimmed);
    return out;
}

static gboolean
window_load(wd_window *w, const char *address, char **error)
{
    char *url = resolve_address(address);
    gboolean ok = wd_window_open(hl.session, w, url, FALSE, TRUE, TRUE);
    if (ok) {
        wd_window_render(hl.session, w, NULL);
        wait_for_page(w);
    } else {
        *error = g_strdup_printf("the page renderer stopped while it loaded "
                                 "%s. Call navigate again to retry", url);
    }
    g_free(url);
    return ok;
}

static RjValue *
text_result(char *text, char **error)
{
    if (!text) {
        *error = g_strdup("the page did not answer: its renderer stopped or "
                          "it is still busy. Call reload to load it again");
        return NULL;
    }
    RjValue *out = rj_new_obj();
    rj_obj_set(out, "text", rj_new_str_take(g_utf8_make_valid(text, -1)));
    free(text);
    return out;
}

static void
page_point(const wd_window *w, const RjValue *req, int *x, int *y)
{
    double px = 0, py = 0;
    rj_get_num(req, "x", &px);
    rj_get_num(req, "y", &py);
    gboolean page = rj_get_bool(req, "page", FALSE);
    *x = (int)px + (page ? 0 : w->scroll_x);
    *y = (int)py + (page ? 0 : w->scroll_y);
}

static RjValue *
cmd_hello(wd_window *w, const RjValue *req, char **error)
{
    (void)w; (void)req; (void)error;
    return rj_new_obj();
}

static RjValue *
cmd_state(wd_window *w, const RjValue *req, char **error)
{
    (void)req; (void)error;
    return window_state(w);
}

static RjValue *
cmd_refresh(wd_window *w, const RjValue *req, char **error)
{
    (void)req; (void)error;
    wd_window_render(hl.session, w, NULL);
    return window_state(w);
}

static RjValue *
cmd_wait_load(wd_window *w, const RjValue *req, char **error)
{
    (void)req; (void)error;
    wait_for_page(w);
    return window_state(w);
}

static RjValue *
cmd_tabs(wd_window *current, const RjValue *req, char **error)
{
    (void)req; (void)error;
    open_popups(current);
    RjValue *tabs = rj_new_arr();
    for (guint i = 0; i < hl.session->windows->len; i++) {
        wd_window *w = g_ptr_array_index(hl.session->windows, i);
        RjValue *state = window_state(w);
        rj_obj_set(state, "window", rj_new_num(1));
        rj_obj_set(state, "active", rj_new_bool(w == hl.session->current));
        rj_obj_set(state, "private", rj_new_bool(TRUE));
        rj_arr_add(tabs, state);
    }
    RjValue *out = rj_new_obj();
    rj_obj_set(out, "tabs", tabs);
    return out;
}

static RjValue *
cmd_tab_new(wd_window *current, const RjValue *req, char **error)
{
    (void)current;
    if (hl.session->windows->len >= HL_MAX_TABS) {
        *error = g_strdup_printf("%d tabs are open, which is the limit without "
                                 "a window. Close one with tabs_close first",
                                 HL_MAX_TABS);
        return NULL;
    }
    wd_window *w = wd_window_new(hl.session);
    if (!w) {
        *error = g_strdup("could not start a renderer for the new tab. Close "
                          "a tab and try again");
        return NULL;
    }
    hl.session->current = w;
    const char *url = rj_get_str(req, "url");
    if (url && *url && strcmp(url, "about:blank") != 0 &&
        !window_load(w, url, error))
        return NULL;
    return window_state(w);
}

static RjValue *
cmd_tab_close(wd_window *w, const RjValue *req, char **error)
{
    (void)req;
    GPtrArray *windows = hl.session->windows;
    if (windows->len < 2) {
        *error = g_strdup("cannot close the last tab. Use navigate to open "
                          "another page in it");
        return NULL;
    }
    guint at = 0;
    g_ptr_array_find(windows, w, &at);
    gboolean was_current = hl.session->current == w;
    g_ptr_array_remove_index(windows, at);
    if (was_current)
        hl.session->current = g_ptr_array_index(windows,
                                                MIN(at, windows->len - 1));
    return rj_new_obj();
}

static RjValue *
cmd_tab_select(wd_window *w, const RjValue *req, char **error)
{
    (void)req; (void)error;
    hl.session->current = w;
    return window_state(w);
}

static RjValue *
cmd_navigate(wd_window *w, const RjValue *req, char **error)
{
    const char *url = rj_get_str(req, "url");
    if (!url || !*url) {
        *error = g_strdup("missing url");
        return NULL;
    }
    gboolean back = !g_ascii_strcasecmp(url, "back");
    gboolean forward = !g_ascii_strcasecmp(url, "forward");
    if (back || forward || !g_ascii_strcasecmp(url, "reload")) {
        wd_call c = { 0 };
        gboolean moved = back || forward
            ? wd_window_traverse(hl.session, w, back ? -1 : 1, &c)
            : wd_window_reload(hl.session, w, &c);
        wd_clear_error(&c);
        if (!moved) {
            *error = g_strdup_printf("no %s page in this tab's history",
                                     back ? "earlier" : "later");
            return NULL;
        }
    } else if (!window_load(w, url, error)) {
        return NULL;
    }
    return window_state(w);
}

static RjValue *
cmd_eval(wd_window *w, const RjValue *req, char **error)
{
    const char *js = rj_get_str(req, "js");
    return text_result(w->proc && js ? ns_rproc_http_eval(w->proc, js) : NULL,
                       error);
}

static RjValue *
cmd_remote_call(wd_window *w, const RjValue *req, char **error)
{
    const char *request = rj_get_str(req, "request");
    return text_result(w->proc && request
                           ? ns_rproc_http_remote_call(w->proc, request) : NULL,
                       error);
}

static RjValue *
cmd_console(wd_window *w, const RjValue *req, char **error)
{
    (void)req;
    return text_result(w->proc ? ns_rproc_http_console_poll(w->proc) : NULL,
                       error);
}

static RjValue *
cmd_network(wd_window *w, const RjValue *req, char **error)
{
    (void)req;
    return text_result(w->proc ? ns_rproc_http_dump(w->proc, "network") : NULL,
                       error);
}

static RjValue *
cmd_screenshot(wd_window *w, const RjValue *req, char **error)
{
    (void)req;
    int width = 0, height = 0;
    GByteArray *png = wd_window_screenshot(hl.session, w, &width, &height);
    if (!png) {
        *error = g_strdup("the page could not be drawn: its renderer stopped. "
                          "Call reload and try again");
        return NULL;
    }
    RjValue *out = window_state(w);
    rj_obj_set(out, "width", rj_new_num(width));
    rj_obj_set(out, "height", rj_new_num(height));
    rj_obj_set(out, "png",
               rj_new_str_take(g_base64_encode(png->data, png->len)));
    g_byte_array_unref(png);
    return out;
}

static RjValue *
cmd_click(wd_window *w, const RjValue *req, char **error)
{
    (void)error;
    double count = 1, mods = 0;
    rj_get_num(req, "count", &count);
    rj_get_num(req, "mods", &mods);
    char *nav = NULL;
    if (!wd_window_render(hl.session, w, NULL)) {
        int x, y;
        page_point(w, req, &x, &y);
        nav = wd_mouse_click(hl.session, w, x, y, (int)mods,
                             CLAMP((int)count, 1, 3));
    }
    return settled_state(w, nav);
}

static RjValue *
cmd_hover(wd_window *w, const RjValue *req, char **error)
{
    (void)error;
    if (!wd_window_render(hl.session, w, NULL) && w->proc) {
        int x, y;
        page_point(w, req, &x, &y);
        ns_rproc_http_hover_buttons(w->proc, x, y, 0, 0, NULL, NULL);
    }
    return settled_state(w, NULL);
}

static RjValue *
cmd_scroll(wd_window *w, const RjValue *req, char **error)
{
    (void)error;
    double x = 0, y = 0, dx = 0, dy = 0;
    rj_get_num(req, "x", &x);
    rj_get_num(req, "y", &y);
    rj_get_num(req, "dx", &dx);
    rj_get_num(req, "dy", &dy);
    wd_window_render(hl.session, w, NULL);
    wd_window_scroll_at(hl.session, w, (int)x, (int)y, (int)dx, (int)dy, 0);
    return window_state(w);
}

static char *
insert_text(wd_window *w, const char *text)
{
    return w->proc && *text
        ? ns_rproc_http_key_full(w->proc, 2, text, "", 0, 0, NULL) : NULL;
}

static char *
press_key(wd_window *w, const wd_key *k, int mods, gboolean *prevented)
{
    char *nav = wd_send_key_down(w, k, mods, prevented);
    return wd_keep_nav(nav, wd_send_key_up(w, k, mods));
}

static char *
type_lines(wd_window *w, const char *text)
{
    char **lines = g_strsplit(text, "\n", -1);
    char *nav = NULL;
    for (int i = 0; lines[i] && !(nav && *nav); i++) {
        if (i > 0) {
            wd_key enter;
            wd_key_named("Enter", FALSE, &enter);
            nav = wd_keep_nav(nav, press_key(w, &enter, 0, NULL));
        }
        gsize len = strlen(lines[i]);
        if (len > 0 && lines[i][len - 1] == '\r')
            lines[i][len - 1] = '\0';
        nav = wd_keep_nav(nav, insert_text(w, lines[i]));
    }
    g_strfreev(lines);
    return nav;
}

static RjValue *
cmd_text(wd_window *w, const RjValue *req, char **error)
{
    const char *text = rj_get_str(req, "text");
    if (!text) {
        *error = g_strdup("missing text");
        return NULL;
    }
    return settled_state(w, type_lines(w, text));
}

static gboolean
edit_shortcut(wd_window *w, const wd_key *k, int mods, char **nav)
{
    if (!w->proc || (mods != HL_MOD_CONTROL && mods != HL_MOD_META))
        return FALSE;
    enum { SELECT_ALL = 3, COPY = 4, CUT = 7 };
    switch (k->keycode) {
    case 'A':
        free(ns_rproc_http_select(w->proc, SELECT_ALL, 0, 0));
        return TRUE;
    case 'C':
    case 'X': {
        char *text = ns_rproc_http_select(w->proc, k->keycode == 'C' ? COPY : CUT,
                                          0, 0);
        if (text && *text) {
            g_free(hl.clipboard);
            hl.clipboard = g_strdup(text);
        }
        free(text);
        return TRUE;
    }
    case 'V':
        if (hl.clipboard)
            *nav = wd_keep_nav(*nav, insert_text(w, hl.clipboard));
        return TRUE;
    default:
        return FALSE;
    }
}

static void
scroll_with_key(wd_window *w, const char *key)
{
    int page = MAX(hl.session->vh - HL_LINE_PX, HL_LINE_PX);
    if (!strcmp(key, "PageDown"))        w->scroll_y += page;
    else if (!strcmp(key, "PageUp"))     w->scroll_y -= page;
    else if (!strcmp(key, "ArrowDown"))  w->scroll_y += HL_LINE_PX;
    else if (!strcmp(key, "ArrowUp"))    w->scroll_y -= HL_LINE_PX;
    else if (!strcmp(key, "ArrowRight")) w->scroll_x += HL_LINE_PX;
    else if (!strcmp(key, "ArrowLeft"))  w->scroll_x -= HL_LINE_PX;
    else if (!strcmp(key, "Home"))       w->scroll_y = 0;
    else if (!strcmp(key, "End"))        w->scroll_y = w->page_h;
    else return;
    w->scroll_x = MAX(w->scroll_x, 0);
    w->scroll_y = CLAMP(w->scroll_y, 0, MAX(w->page_h - hl.session->vh, 0));
}

static gboolean
send_combo(wd_window *w, const char *combo, char **nav, char **error)
{
    char **words = g_strsplit(combo, "+", -1);
    const char *key = NULL;
    int mods = 0;
    for (int i = 0; words[i] && !*error; i++) {
        if (words[i + 1] && *words[i]) {
            wd_key mod;
            const char *name = !g_ascii_strcasecmp(words[i], "command") ||
                               !g_ascii_strcasecmp(words[i], "super") ||
                               !g_ascii_strcasecmp(words[i], "win")
                ? "Meta" : words[i];
            if (wd_key_named(name, FALSE, &mod) && mod.modifier)
                mods |= mod.modifier_bit;
            else
                *error = g_strdup_printf("unknown modifier '%s'. Use ctrl, "
                                         "shift, alt or meta", words[i]);
        } else if (*words[i]) {
            key = words[i];
        }
    }
    if (!key)
        key = "+";
    wd_key k;
    if (!*error && !wd_key_named(key, (mods & HL_MOD_SHIFT) != 0, &k))
        *error = g_strdup_printf("unknown key '%s'. Use names such as Enter, "
                                 "Tab, Escape, ArrowDown, PageDown or F5", key);
    if (!*error && !strcmp(k.key, "F5")) {
        wd_call c = { 0 };
        wd_window_reload(hl.session, w, &c);
        wd_clear_error(&c);
    } else if (!*error) {
        gboolean prevented = FALSE;
        *nav = wd_keep_nav(*nav, press_key(w, &k, mods, &prevented));
        if (!prevented && !edit_shortcut(w, &k, mods, nav) && mods == 0 &&
            w->proc && !ns_rproc_http_focused_editable(w->proc))
            scroll_with_key(w, k.key);
    }
    g_strfreev(words);
    return *error == NULL;
}

static RjValue *
cmd_key(wd_window *w, const RjValue *req, char **error)
{
    const char *keys = rj_get_str(req, "keys");
    char **combos = g_strsplit(keys ? keys : "", " ", -1);
    char *nav = NULL;
    wd_window_render(hl.session, w, NULL);
    for (int i = 0; combos[i] && !(nav && *nav); i++)
        if (*combos[i] && !send_combo(w, combos[i], &nav, error))
            break;
    g_strfreev(combos);
    if (*error) {
        free(nav);
        return NULL;
    }
    return settled_state(w, nav);
}

static const HeadlessCommand commands[] = {
    { "hello", cmd_hello },           { "state", cmd_state },
    { "refresh", cmd_refresh },       { "wait_load", cmd_wait_load },
    { "tabs", cmd_tabs },             { "tab_new", cmd_tab_new },
    { "tab_close", cmd_tab_close },   { "tab_select", cmd_tab_select },
    { "navigate", cmd_navigate },     { "eval", cmd_eval },
    { "remote_call", cmd_remote_call }, { "console", cmd_console },
    { "network", cmd_network },       { "screenshot", cmd_screenshot },
    { "click", cmd_click },           { "hover", cmd_hover },
    { "scroll", cmd_scroll },         { "text", cmd_text },
    { "key", cmd_key },
};

RjValue *
ns_mcp_headless_call(const char *cmd, int tab, const RjValue *req, char **error)
{
    if (!session_ensure(error))
        return NULL;
    wd_window *w = window_by_id(tab);
    if (!w) {
        *error = g_strdup_printf("no tab with tab_id %d. Call tabs_list for "
                                 "the open tabs", tab);
        return NULL;
    }
    wd_pump_step(hl.session);
    RjValue *result = NULL;
    for (gsize i = 0; i < G_N_ELEMENTS(commands); i++)
        if (!strcmp(commands[i].cmd, cmd))
            result = commands[i].fn(w, req, error);
    hl.last_call_us = g_get_monotonic_time();
    if (!result) {
        if (!*error)
            *error = g_strdup_printf("unknown command '%s'", cmd);
        return NULL;
    }
    RjValue *resp = rj_new_obj();
    rj_obj_set(resp, "result", result);
    return resp;
}
