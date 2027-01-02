/* Nordstjernen — public C embedding API implementation.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#include "libnordstjernen.h"
#include "media_os.h"
#include "layers.h"

#include <cairo.h>
#include <gio/gio.h>
#include <glib.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "anim.h"
#include "smil.h"
#include "bytecode_cache.h"
#include "cache.h"
#include "debuglog.h"
#include "history.h"
#include "config.h"
#include "css.h"
#include "datetime.h"
#include "dom.h"
#include "download.h"
#include "engine.h"
#include "font.h"
#include "forms.h"
#include "html.h"
#include "image.h"
#include "js.h"
#include "layout.h"
#include "mic.h"
#include "motion_path.h"
#include "net.h"
#include "ns_trace.h"
#include "spellcheck.h"
#include "paint.h"
#include "print.h"
#include "pdf.h"
#include "render.h"
#include "safebrowsing.h"
#include "safebrowsing_google.h"
#include "security.h"
#include "selection.h"
#include "svg_external.h"
#include "video.h"
#include "camera.h"
#include "capability.h"
#include "webgl.h"
#include "glctx.h"

#define NS_IMAGE_RELAYOUT_BATCH 8

typedef struct {
    GHashTable *deferred;
    gboolean    was_near;
    guint       checked_seq;
    double      checked_scroll_y;
    gint64      checked_us;
} near_gate;

static void
near_gate_init(near_gate *g)
{
    g->deferred = g_hash_table_new(g_direct_hash, g_direct_equal);
    g->was_near = TRUE;
}

static void
near_gate_clear(near_gate *g)
{
    g_clear_pointer(&g->deferred, g_hash_table_destroy);
}

struct ns_browser {
    ns_node        *doc;
    ns_box         *layout;
    GHashTable     *styles;
    GHashTable     *retired_styles;
    guint64         styles_serial;
    ns_js          *js;
    ns_anim        *anim;
    ns_smil        *smil;
    ns_image_cache *images;
    ns_video_cache *videos;
    GHashTable     *css_cache;
    char           *base_url;
    char           *doc_charset;
    char           *doc_language;
    int             vw;
    double          vh;
    gboolean        images_fetched;
    gboolean        has_deferred_lazy;
    gboolean        bfcache_ok;
    char           *referrer_policy;
    char           *connection_allowlist;
    gboolean        cross_origin_isolated;
    double          cur_scroll_x;
    double          cur_scroll_y;
    double          js_scroll_x;
    double          js_scroll_y;
    double          cur_viewport_h;
    int             pending_scroll_x;
    int             pending_scroll_y;
    gboolean        pending_scroll;
    const ns_node  *scroll_anchor;
    int             scroll_anchor_y;
    GPtrArray      *img_sessions;
    guint           image_arrivals_since_layout;
    guint           media_events_source;
    gboolean        images_arrived_since_layout;
    gint64          load_delay_deadline_us;
    GHashTable     *img_requested;
    gboolean        dirty;
    gboolean        repaint_requested;
    double          dppx;
    gboolean        cascade_dirty;
    gboolean        anim_paint_dirty;
    near_gate       anim_gate;
    gboolean        anim_deferred_layout;
    near_gate       video_gate;
    gboolean        scroll_pass;
    gboolean        size_pass;
    gboolean        relaying;
    char           *pending_nav;
    char           *pending_nav_initiator;
    gboolean        soft_nav_pushed;
    char           *pending_download;
    char           *pending_clipboard;
    char           *pending_window_action;
    GString        *pending_audio;
    char           *refresh_url;
    gint64          refresh_due_us;
    char           *pending_post_body;
    gsize           pending_post_len;
    char           *pending_post_ct;
    gsize           caret_byte;
    gsize           sel_anchor_byte;
    const ns_node  *composition_node;
    gsize           composition_start;
    char           *composition_text;
    const ns_node  *field_drag;
    const ns_node  *caret_blink_node;
    gsize           caret_blink_byte;
    gsize           caret_blink_anchor;
    gint64          caret_blink_epoch_us;
    gboolean        caret_blink_active;
    gboolean        caret_paint_visible;
    const ns_node  *caret_reveal_node;
    gsize           caret_reveal_byte;
    ns_selection    selection;
    gboolean        selection_dragged;
    const ns_node  *hover_node;
    const ns_node  *open_select;
    gboolean        datalist_suppressed;
    const ns_node  *date_picker_input;
    int             date_picker_year;
    int             date_picker_month;
    const ns_node  *date_entry_input;
    char            date_entry_digits[16];
    const ns_node  *press_node;
    ns_node        *range_drag;
    char           *range_drag_start;
    double          range_shift_x, range_shift_y;
    int             press_x;
    int             press_y;
    int             press_mods;
    gboolean        press_active;
    int             buttons_down;
    const ns_node  *aux_press_node;
    int             aux_press_button;
    int             aux_press_mods;
    gboolean        touch_compat;
    gboolean        touch_blocked;
    gboolean        keydown_prevented;
    gboolean        key_text_suppressed;
    char           *search_query;
    gboolean        search_case;
    const ns_box   *search_active;
    GString        *console_buf;
    guint64         layout_sig[2];
    int             layout_osc;
    gboolean        relayout_unforced;
    gint64          last_layout_us;
    gint64          damp_until_us;
    gboolean        damp_logged;
    gint64          hover_relayout_us;
    gint64          relayout_cost_us;
    guint           layout_seq;
    guint           page_size_seq;
    int             page_size_vw;
    double          page_size_vh;
    int             page_size_w;
    int             page_size_h;
    guint           videos_noted_seq;
    guint64         svg_external_seen;
    guint           fonts_laid_out;
    gint64          fonts_arrived_us;
    gboolean        hover_restyle_pending;
    ns_box         *sb_box;
    const ns_node  *sb_node;
    double          sb_grab;
    gboolean        sb_dragging;
    ns_node        *resize_node;
    gboolean        resize_x, resize_y, resize_rtl;
    gboolean        resize_calibrated;
    double          resize_from_x, resize_from_y;
    double          resize_from_w, resize_from_h;
    double          resize_extra_w, resize_extra_h;
    int             security;
    gboolean        interstitial;
    char           *remote_ip;
};

#define NS_LAYOUT_OSC_THRESHOLD 6
#define NS_LAYOUT_RAPID_US (250 * 1000)
#define NS_LAYOUT_DAMP_US (700 * 1000)
#define NS_LAYOUT_BACKGROUND_MIN_US (16 * 1000)
#define NS_BROWSER_DRAG_THRESHOLD_PX 8.0
#define NS_LAYOUT_BACKGROUND_MAX_US (120 * 1000)
#define NS_LAYOUT_TRANSFORM_CATCHUP_US (1000 * 1000)
#define NS_CARET_BLINK_US (530 * 1000)
#define NS_CARET_BLINK_TIMEOUT_US (10 * G_USEC_PER_SEC)

static gboolean
browser_doc_has_node(const ns_node *root, const ns_node *target)
{
    for (const ns_node *n = root; n; n = ns_node_next_in_subtree(n, root, TRUE))
        if (n == target) return TRUE;
    return FALSE;
}

static gboolean
browser_node_alive(const ns_browser *browser, const ns_node *node)
{
    if (!node || !browser || !browser->doc) return FALSE;
    return browser_doc_has_node(browser->doc, node);
}

static void
browser_prune_cached_nodes(ns_browser *browser)
{
    if (!browser || !browser->doc) return;
    if (browser->press_node && !browser_node_alive(browser, browser->press_node))
        browser->press_node = NULL;
    if (browser->hover_node && !browser_node_alive(browser, browser->hover_node)) {
        browser->hover_node = NULL;
        ns_js_set_hover_node(browser->js, NULL);
    }
    if (browser->aux_press_node &&
        !browser_node_alive(browser, browser->aux_press_node))
        browser->aux_press_node = NULL;
    if (browser->open_select && !browser_node_alive(browser, browser->open_select))
        browser->open_select = NULL;
    if (browser->range_drag && !browser_node_alive(browser, browser->range_drag)) {
        browser->range_drag = NULL;
        g_clear_pointer(&browser->range_drag_start, g_free);
    }
    if (browser->resize_node && !browser_node_alive(browser, browser->resize_node))
        browser->resize_node = NULL;
}

static guint64
layout_signature_walk(const ns_box *b, guint64 h)
{
    if (!b) return h;
    gint32 q[4] = {
        (gint32)(b->x * 4), (gint32)(b->y * 4),
        (gint32)(b->content_width * 4), (gint32)(b->content_height * 4),
    };
    const guchar *bytes = (const guchar *)q;
    h ^= (guint64)b->kind;
    h *= 0x100000001b3ULL;
    for (gsize i = 0; i < sizeof q; i++) {
        h ^= bytes[i];
        h *= 0x100000001b3ULL;
    }
    for (const ns_box *c = b->first_child; c; c = c->next_sibling)
        h = layout_signature_walk(c, h);
    if (b->inline_atomics)
        for (guint i = 0; i < b->inline_atomics->len; i++)
            h = layout_signature_walk(
                g_array_index(b->inline_atomics, ns_inline_atomic, i).box, h);
    return h;
}

static guint64
layout_signature(const ns_box *root)
{
    return layout_signature_walk(root, 0xcbf29ce484222325ULL);
}

static void
browser_damp_reset(ns_browser *b)
{
    b->layout_osc = 0;
    b->damp_until_us = 0;
    b->damp_logged = FALSE;
}

static void browser_ensure_images(ns_browser *browser);
static void browser_schedule_media_events(ns_browser *b);
static void browser_relayout_scroll_pass(ns_browser *b);
static void browser_relayout_size_pass(ns_browser *b);
static void browser_paint_begin(ns_browser *browser);
static void browser_paint_end(void);
static void browser_paint_presented(ns_browser *browser);

static const ns_box *browser_box_for_node(const ns_box *box,
                                          const ns_node *target);

static void
browser_reveal_textarea_caret(ns_browser *b)
{
    const ns_node *focused = b->js ? ns_js_focused_node(b->js) : NULL;
    if (focused == b->caret_reveal_node && b->caret_byte == b->caret_reveal_byte)
        return;
    b->caret_reveal_node = focused;
    b->caret_reveal_byte = b->caret_byte;
    if (focused && ns_node_is_tag(focused, NS_TAG_TEXTAREA))
        ns_box_reveal_caret((ns_box *)browser_box_for_node(b->layout, focused));
}

static gboolean
browser_composing(const ns_browser *b)
{
    if (!b->composition_text || !b->js ||
        ns_js_focused_node(b->js) != b->composition_node)
        return FALSE;
    const char *value = ns_node_editable_value(b->composition_node);
    return value && b->composition_start <= strlen(value) &&
           g_str_has_prefix(value + b->composition_start, b->composition_text);
}

static void
browser_relayout(ns_browser *b)
{
    if (b->relaying) { b->dirty = TRUE; return; }
    b->relaying = TRUE;
    b->fonts_laid_out = ns_font_generation();
    b->fonts_arrived_us = 0;
    b->cascade_dirty = FALSE;
    b->anim_paint_dirty = FALSE;
    if (b->js) {
        (void)ns_js_consume_mutated(b->js);
        ns_js_clear_transform_patched(b->js);
    }
    b->image_arrivals_since_layout = 0;
    GHashTable *scroll_save = ns_box_scroll_save(b->layout);
    ns_css_set_viewport((double)b->vw, b->vh);
    ns_css_set_doc_language(b->doc_language);
    if (b->js) ns_js_sync_window_metrics(b->js);
    b->search_active = NULL;
    ns_selection_mark selection_mark;
    ns_selection_save(b->layout, &b->selection, &selection_mark);
    ns_selection_clear(&b->selection);
    if (b->js && b->layout) ns_js_set_layout_root(b->js, NULL);
    if (b->layout) {
        ns_paint_3d_invalidate();
        ns_box_free(b->layout);
        b->layout = NULL;
        b->sb_box = NULL;
        b->sb_node = NULL;
        b->sb_dragging = FALSE;
    }
    g_clear_pointer(&b->retired_styles, g_hash_table_destroy);
    if (b->js && b->styles) ns_js_set_style_table(b->js, NULL);
    if (b->styles) { g_hash_table_destroy(b->styles); b->styles = NULL; }
    browser_prune_cached_nodes(b);
    ns_layout_set_open_select(b->open_select);
    ns_layout_set_concealed_content(ns_js_wants_concealed_geometry(b->js));
    {
        const ns_node *fn = b->js ? ns_js_focused_node(b->js) : NULL;
        gboolean dl_open = !b->datalist_suppressed && fn &&
                           ns_node_is_tag(fn, NS_TAG_INPUT) &&
                           ns_element_get_attr(fn, "list") != NULL;
        ns_layout_set_datalist_open(dl_open);
        if (b->date_picker_input != fn) b->date_picker_input = NULL;
        ns_layout_set_date_picker(b->date_picker_input, b->date_picker_year,
                                  b->date_picker_month);
        if (b->date_entry_input != fn) {
            b->date_entry_input = NULL;
            b->date_entry_digits[0] = '\0';
        }
        ns_layout_set_date_entry(b->date_entry_input, b->date_entry_digits);
    }
    ns_layout_set_composition(b->composition_start,
                              browser_composing(b) ? strlen(b->composition_text)
                                                   : 0);
    gint64 relayout_t0 = g_get_monotonic_time();
    b->styles = ns_engine_relayout(b->doc, b->base_url, b->vw, b->vh,
                                   b->images, b->anim, b->js,
                                   b->css_cache,
                                   b->js ? ns_js_focused_node(b->js) : NULL,
                                   b->hover_node,
                                   b->caret_byte, b->sel_anchor_byte,
                                   &b->layout);
    b->relayout_cost_us = g_get_monotonic_time() - relayout_t0;
    b->layout_seq++;
    b->relaying = FALSE;
    b->styles_serial = b->js ? ns_js_mutation_serial(b->js) : 0;
    ns_box_scroll_restore(b->layout, scroll_save);
    browser_reveal_textarea_caret(b);
    ns_selection_restore(b->layout, &selection_mark, &b->selection);
    b->images_fetched = FALSE;
    b->has_deferred_lazy = FALSE;
    b->images_arrived_since_layout = FALSE;
    if (b->js) {
        ns_js_set_style_table(b->js, b->styles);
        ns_js_set_layout_root(b->js, b->layout);
        browser_ensure_images(b);
        browser_schedule_media_events(b);
    }

    gint64 now = g_get_monotonic_time();
    gboolean rapid = now - b->last_layout_us < NS_LAYOUT_RAPID_US;
    b->last_layout_us = now;
    guint64 sig = layout_signature(b->layout);
    if (sig == b->layout_sig[0] || sig == b->layout_sig[1]) {
        if (rapid && b->relayout_unforced && b->layout_osc < G_MAXINT)
            b->layout_osc++;
    } else {
        browser_damp_reset(b);
    }
    b->layout_sig[1] = b->layout_sig[0];
    b->layout_sig[0] = sig;
    browser_relayout_scroll_pass(b);
    browser_relayout_size_pass(b);
}

static gboolean
browser_sync_scroll_timelines(ns_browser *b)
{
    gboolean layout = FALSE;
    double view_h = b->cur_viewport_h > 0.0 ? b->cur_viewport_h : b->vh;
    if (!ns_engine_anim_scroll_sync(b->anim, b->layout, b->vw, view_h, &layout))
        return FALSE;
    b->anim_paint_dirty = TRUE;
    b->dirty = b->dirty || layout;
    return TRUE;
}

static void
browser_scrolled(ns_browser *b)
{
    ns_box_note_scroll();
    browser_sync_scroll_timelines(b);
}

static void
browser_relayout_scroll_pass(ns_browser *b)
{
    if (b->scroll_pass || !ns_anim_scroll_fresh(b->anim) ||
        !browser_sync_scroll_timelines(b))
        return;
    b->scroll_pass = TRUE;
    browser_relayout(b);
    b->scroll_pass = FALSE;
}

static void
browser_relayout_size_pass(ns_browser *b)
{
    if (b->size_pass || !ns_anim_resolve_pending_sizes(b->anim)) return;
    b->size_pass = TRUE;
    b->cascade_dirty = TRUE;
    browser_relayout(b);
    b->size_pass = FALSE;
}

static void
browser_note_anim_tick(ns_browser *b)
{
    if (ns_anim_paint_only(b->anim))
        b->anim_paint_dirty = TRUE;
    else
        b->cascade_dirty = TRUE;
}

static gboolean
browser_tick_smil(ns_browser *b, gint64 now)
{
    guint64 serial = (b->js ? ns_js_mutation_serial(b->js) : 0) + b->layout_seq;
    gboolean changed = ns_smil_tick(b->smil, serial, now);
    ns_js_dispatch_smil_events(b->js, b->smil);
    ns_paint_set_svg_image_clock(now);
    if (ns_paint_svg_images_animating(now)) changed = TRUE;
    if (changed) b->repaint_requested = TRUE;
    return changed;
}

#define NS_FONT_BATCH_US (150 * 1000)

static gboolean
browser_mutation_relayout_due(ns_browser *b)
{
    if (!b->layout || b->last_layout_us <= 0) return TRUE;
    gint64 min_gap = b->relayout_cost_us;
    if (min_gap < NS_LAYOUT_BACKGROUND_MIN_US)
        min_gap = NS_LAYOUT_BACKGROUND_MIN_US;
    if (min_gap > NS_LAYOUT_BACKGROUND_MAX_US)
        min_gap = NS_LAYOUT_BACKGROUND_MAX_US;
    return g_get_monotonic_time() - b->last_layout_us >= min_gap;
}

static gboolean
browser_fonts_outstanding(const ns_browser *b)
{
    return ns_font_pending_count() > 0 ||
           (b->layout && b->fonts_laid_out != ns_font_generation());
}

static void
browser_use_arrived_fonts(ns_browser *b, gint64 now)
{
    if (!b->layout || b->fonts_laid_out == ns_font_generation()) return;
    if (b->fonts_arrived_us == 0) b->fonts_arrived_us = now;
    if (ns_font_pending_count() == 0 ||
        now - b->fonts_arrived_us >= NS_FONT_BATCH_US)
        b->dirty = TRUE;
}

static gboolean
browser_transform_catchup_due(ns_browser *b)
{
    return b->js && b->layout && ns_js_transform_patched(b->js) &&
           g_get_monotonic_time() - b->last_layout_us >=
               NS_LAYOUT_TRANSFORM_CATCHUP_US;
}

static gboolean
browser_relayout_from_mutation(ns_browser *b)
{
    if (b->layout && b->layout_osc >= NS_LAYOUT_OSC_THRESHOLD) {
        gint64 now = g_get_monotonic_time();
        if (now < b->damp_until_us) {
            b->dirty = TRUE;
            return FALSE;
        }
        b->damp_until_us = now + NS_LAYOUT_DAMP_US;
        if (!b->damp_logged) {
            b->damp_logged = TRUE;
            g_message("nordstjernen: layout dampener engaged "
                      "(script reflow loop with no user input)");
        }
    }
    b->relayout_unforced = TRUE;
    browser_relayout(b);
    b->relayout_unforced = FALSE;
    return TRUE;
}

static gboolean
overflow_keyword_hidden(const char *kw)
{
    return kw && (g_ascii_strcasecmp(kw, "hidden") == 0 ||
                  g_ascii_strcasecmp(kw, "clip") == 0);
}

static gboolean
box_axis_overflow_hidden(const ns_box *b, ns_css_prop axis)
{
    if (!b || !b->style) return FALSE;
    const char *kw = ns_style_keyword(b->style, axis);
    if (!kw) kw = ns_style_keyword(b->style, NS_CSS_OVERFLOW);
    return overflow_keyword_hidden(kw);
}

static gboolean
box_overflow_visible(const ns_box *b)
{
    if (!b || !b->style) return TRUE;
    const ns_css_prop axes[] = { NS_CSS_OVERFLOW_X, NS_CSS_OVERFLOW_Y };
    for (size_t i = 0; i < G_N_ELEMENTS(axes); i++) {
        const char *kw = ns_style_keyword(b->style, axes[i]);
        if (!kw) kw = ns_style_keyword(b->style, NS_CSS_OVERFLOW);
        if (kw && g_ascii_strcasecmp(kw, "visible") != 0) return FALSE;
    }
    return TRUE;
}

static const ns_box *
find_element_box(const ns_box *b, const char *name)
{
    if (!b) return NULL;
    if (b->dom && b->dom->name && strcmp(b->dom->name, name) == 0) return b;
    for (const ns_box *c = b->first_child; c; c = c->next_sibling) {
        const ns_box *found = find_element_box(c, name);
        if (found) return found;
    }
    return NULL;
}

static gboolean
root_axis_overflow_hidden(const ns_box *b, ns_css_prop axis)
{
    const ns_box *root = find_element_box(b, "html");
    if (root && !box_overflow_visible(root))
        return box_axis_overflow_hidden(root, axis);
    const ns_box *body = find_element_box(root ? root : b, "body");
    return box_axis_overflow_hidden(body, axis);
}

static int browser_images_outstanding(ns_browser *browser);

static gboolean
browser_fire_media_events(gpointer user_data)
{
    ns_browser *b = user_data;
    b->media_events_source = 0;
    if (b->js && b->layout) ns_js_fire_media_load_events(b->js, b->layout);
    return G_SOURCE_REMOVE;
}

static void
browser_schedule_media_events(ns_browser *b)
{
    if (!b->media_events_source)
        b->media_events_source =
            g_timeout_add(0, browser_fire_media_events, b);
}

static void browser_flush(gpointer user_data);

static gboolean
browser_load_waits_for_images(gpointer user_data)
{
    ns_browser *b = user_data;
    if (g_get_monotonic_time() >= b->load_delay_deadline_us) return FALSE;
    if (ns_js_consume_mutated(b->js)) b->dirty = TRUE;
    if (!b->relaying && (!b->layout || b->dirty)) browser_flush(b);
    return b->media_events_source != 0 || b->images_arrived_since_layout ||
           browser_images_outstanding(b) > 0;
}

static void
browser_image_arrived(gpointer user_data)
{
    ns_browser *b = user_data;
    if (!b) return;
    b->images_arrived_since_layout = TRUE;
    b->image_arrivals_since_layout++;
    if (b->image_arrivals_since_layout >= NS_IMAGE_RELAYOUT_BATCH ||
        browser_images_outstanding(b) == 0) {
        b->image_arrivals_since_layout = 0;
        b->dirty = TRUE;
    }
}

static int
browser_images_outstanding(ns_browser *browser)
{
    if (!browser->img_sessions) return 0;
    int total = 0;
    for (guint i = 0; i < browser->img_sessions->len; ) {
        ns_engine_img_session *s = g_ptr_array_index(browser->img_sessions, i);
        int o = ns_engine_img_session_outstanding(s);
        if (o == 0) {
            ns_engine_img_session_close(s);
            g_ptr_array_remove_index_fast(browser->img_sessions, i);
            continue;
        }
        total += o;
        i++;
    }
    return total;
}

static char *
browser_document_base(const ns_browser *b)
{
    return ns_js_base_url_for_document(b->js, b->doc, b->base_url);
}

static void
browser_ensure_images(ns_browser *browser)
{
    if (browser->images_fetched && !browser->has_deferred_lazy) return;
    if (!browser->img_requested)
        browser->img_requested = g_hash_table_new_full(g_str_hash, g_str_equal,
                                                       g_free, NULL);
    if (!browser->img_sessions)
        browser->img_sessions = g_ptr_array_new();
    double vp_h = browser->cur_viewport_h > 0.0 ? browser->cur_viewport_h
                                                : browser->vh;
    gboolean deferred = FALSE;
    g_autofree char *img_base = browser_document_base(browser);
    ns_engine_img_session *s =
        ns_engine_fetch_images_start(browser->layout,
                                     img_base ? img_base : browser->base_url,
                                     browser->base_url,
                                     browser->images, browser->img_requested,
                                     browser->cur_scroll_y, vp_h, &deferred,
                                     browser_image_arrived, browser);
    if (s) g_ptr_array_add(browser->img_sessions, s);
    browser->images_fetched = TRUE;
    browser->has_deferred_lazy = deferred;
}

static void
browser_wait_images(ns_browser *browser)
{
    browser_ensure_images(browser);
    gint64 deadline = g_get_monotonic_time() + (gint64)15 * G_USEC_PER_SEC;
    while (browser_images_outstanding(browser) > 0 &&
           g_get_monotonic_time() < deadline) {
        int dispatched = 0;
        while (g_main_context_pending(NULL) && dispatched++ < 64)
            g_main_context_iteration(NULL, FALSE);
        if (dispatched == 0) g_usleep(1000);
    }
    if (browser->dirty) {
        browser_relayout(browser);
        browser->dirty = FALSE;
    }
}

static void
browser_flush(gpointer user_data)
{
    ns_browser *b = user_data;
    if (!b || !b->js) return;
    if (ns_js_consume_mutated(b->js))
        b->dirty = TRUE;
    if (!b->layout || b->dirty || b->cascade_dirty) {
        browser_relayout(b);
        b->dirty = FALSE;
        b->repaint_requested = TRUE;
    }
}

static void
browser_flush_style(gpointer user_data)
{
    ns_browser *b = user_data;
    if (!b || !b->js || b->relaying) return;
    if (!b->layout || !b->styles) {
        browser_flush(user_data);
        return;
    }
    if (ns_js_consume_mutated(b->js))
        b->dirty = TRUE;
    if (!b->cascade_dirty && !b->anim_paint_dirty &&
        b->styles_serial == ns_js_mutation_serial(b->js))
        return;
    b->relaying = TRUE;
    ns_css_set_viewport((double)b->vw, b->vh);
    ns_css_set_doc_language(b->doc_language);
    GHashTable *fresh = ns_engine_restyle(b->doc, b->base_url, b->vw, b->vh,
                                          b->images, b->anim, b->js,
                                          b->css_cache,
                                          ns_js_focused_node(b->js),
                                          b->hover_node);
    b->relaying = FALSE;
    if (!fresh) return;
    if (b->retired_styles)
        g_hash_table_destroy(b->styles);
    else
        b->retired_styles = b->styles;
    b->styles = fresh;
    b->styles_serial = ns_js_mutation_serial(b->js);
    b->cascade_dirty = FALSE;
    b->anim_paint_dirty = FALSE;
    b->dirty = TRUE;
}

static char *
browser_url_fragment(const char *url, gboolean *has_fragment)
{
    const char *hash = url ? strchr(url, '#') : NULL;
    if (has_fragment) *has_fragment = hash != NULL;
    if (!hash) return NULL;
    char *decoded = g_uri_unescape_string(hash + 1, NULL);
    return decoded ? decoded : g_strdup(hash + 1);
}

static gboolean
browser_reveal_fragment_target(ns_browser *browser, ns_node *target)
{
    gboolean changed = FALSE;
    for (ns_node *cur = target; cur; cur = cur->parent) {
        if (ns_element_hidden_until_found(cur)) {
            ns_element_remove_attr(cur, "hidden");
            changed = TRUE;
        }
        if (cur->parent && ns_details_fragment_needs_open(cur->parent, cur) &&
            !ns_element_get_attr(cur->parent, "open")) {
            ns_element_set_attr(cur->parent, "open", "");
            changed = TRUE;
        }
        if (cur == browser->doc) break;
    }
    return changed;
}

static const ns_box *
browser_box_for_node(const ns_box *box, const ns_node *target)
{
    if (!box || !target) return NULL;
    if (box->dom == target) return box;
    for (const ns_box *child = box->first_child; child;
         child = child->next_sibling) {
        const ns_box *found = browser_box_for_node(child, target);
        if (found) return found;
    }
    if (box->inline_atomics)
        for (guint i = 0; i < box->inline_atomics->len; i++) {
            const ns_inline_atomic *atomic = &g_array_index(
                box->inline_atomics, ns_inline_atomic, i);
            const ns_box *found = browser_box_for_node(atomic->box, target);
            if (found) return found;
        }
    return NULL;
}

static gboolean
browser_target_scroll_y(ns_browser *browser, const ns_node *target, int *out_y)
{
    if (!browser || !browser->layout || !target) return FALSE;
    const ns_box *box = browser_box_for_node(browser->layout, target);
    double y = 0;
    if (box) {
        y = box->y + box->margin.top;
    } else {
        double x = 0, w = 0, h = 0;
        if (!ns_box_inline_rect_for_dom(browser->layout, target,
                                        &x, &y, &w, &h))
            return FALSE;
    }
    if (browser->styles) {
        const ns_node *root = ns_node_find_first_element(browser->doc, "html");
        double view_h = browser->cur_viewport_h > 0.0 ? browser->cur_viewport_h
                                                      : browser->vh;
        y -= ns_style_scroll_margin(g_hash_table_lookup(browser->styles, target),
                                    browser->vw, view_h).top +
             ns_style_scroll_padding(root ? g_hash_table_lookup(browser->styles,
                                                                root) : NULL,
                                     browser->vw, view_h).top;
    }
    *out_y = (int)floor(MAX(0.0, y));
    return TRUE;
}

static void
browser_queue_scroll_to(ns_browser *browser, const ns_node *target,
                        gboolean reveal, gboolean animate)
{
    if (!browser || !target) return;
    if (reveal && browser_reveal_fragment_target(browser, (ns_node *)target))
        browser->dirty = TRUE;
    browser_flush(browser);
    int y = 0;
    if (!browser_target_scroll_y(browser, target, &y)) return;
    if (animate && ns_js_smooth_scroll_viewport(browser->js, browser->cur_scroll_x, y))
        return;
    browser->pending_scroll_y = y;
    browser->pending_scroll = TRUE;
    if (reveal) {
        browser->scroll_anchor = target;
        browser->scroll_anchor_y = y;
    }
}

static void
browser_follow_scroll_anchor(ns_browser *browser)
{
    if (!browser || !browser->scroll_anchor) return;
    if (fabs(browser->cur_scroll_y - (double)browser->scroll_anchor_y) > 1.0 &&
        !browser->pending_scroll) {
        browser->scroll_anchor = NULL;
        return;
    }
    int y = 0;
    if (browser_target_scroll_y(browser, browser->scroll_anchor, &y) &&
        y != browser->scroll_anchor_y) {
        browser->scroll_anchor_y = y;
        browser->pending_scroll_y = y;
        browser->pending_scroll = TRUE;
    }
    if (!ns_browser_animating(browser) && !browser->pending_scroll)
        browser->scroll_anchor = NULL;
}

static void
browser_js_viewport_scroll(double *x, double *y, gpointer user_data)
{
    ns_browser *b = user_data;
    if (!b) return;
    browser_flush(b);
    int page_w = 0, page_h = 0;
    ns_browser_page_size(b, &page_w, &page_h);
    double view_h = b->cur_viewport_h > 0.0 ? b->cur_viewport_h : b->vh;
    double max_x = MAX((double)page_w - (double)b->vw, 0.0);
    double max_y = MAX((double)page_h - view_h, 0.0);
    *x = round(CLAMP(*x, 0.0, max_x));
    *y = round(CLAMP(*y, 0.0, max_y));
    b->pending_scroll_x = (int)*x;
    b->pending_scroll_y = (int)*y;
    b->pending_scroll = TRUE;
    b->js_scroll_x = *x;
    b->js_scroll_y = *y;
    b->scroll_anchor = NULL;
}

static void
browser_js_scroll_to(const ns_node *target, gpointer user_data)
{
    ns_browser *browser = user_data;
    if (browser) browser->scroll_anchor = NULL;
    browser_queue_scroll_to(browser, target, FALSE, FALSE);
}

static void
browser_js_soft_navigate(const char *url, gboolean replace, gpointer user_data)
{
    ns_browser *browser = user_data;
    if (!browser || !url) return;
    if (!replace) browser->soft_nav_pushed = TRUE;
    gboolean has_fragment = FALSE;
    g_autofree char *fragment = browser_url_fragment(url, &has_fragment);
    ns_css_set_target_fragment(has_fragment && fragment && *fragment
                                   ? fragment : NULL);
    g_free(browser->base_url);
    browser->base_url = g_strdup(url);
    browser->dirty = TRUE;
}

#define NS_VIEW_SNAPSHOT_MAX_PIXELS (8.0 * 1024 * 1024)

static char *
browser_js_snapshot(gpointer user_data)
{
    ns_browser *b = user_data;
    double view_h = b->cur_viewport_h > 0.0 ? b->cur_viewport_h : b->vh;
    if (!b->layout || !(b->vw > 0) || !(view_h > 0) ||
        b->vw * view_h > NS_VIEW_SNAPSHOT_MAX_PIXELS)
        return NULL;
    ns_paint_set_js(b->js);
    ns_paint_set_anim(b->anim);
    GByteArray *png = ns_engine_png_bytes(b->layout, b->cur_scroll_x,
                                          b->cur_scroll_y, b->vw, view_h, 1.0,
                                          NULL, NULL);
    ns_paint_set_anim(NULL);
    ns_paint_set_js(NULL);
    if (!png) return NULL;
    g_autofree char *encoded = g_base64_encode(png->data, png->len);
    g_byte_array_free(png, TRUE);
    return g_strconcat("data:image/png;base64,", encoded, NULL);
}

static void
browser_js_fragment_navigate(const char *url, gpointer user_data)
{
    ns_browser *browser = user_data;
    if (!browser || !url) return;
    gboolean has_fragment = FALSE;
    g_autofree char *fragment = browser_url_fragment(url, &has_fragment);
    if (!has_fragment) return;
    ns_css_set_target_fragment(fragment && *fragment ? fragment : NULL);
    browser->dirty = TRUE;
    browser->scroll_anchor = NULL;
    if (!fragment || !*fragment) {
        browser->pending_scroll_y = 0;
        browser->pending_scroll = TRUE;
        return;
    }
    ns_node *target = ns_node_find_fragment_target(browser->doc, fragment);
    if (target) browser_queue_scroll_to(browser, target, TRUE, TRUE);
}

static gboolean
settle_quit_cb(gpointer user_data)
{
    g_main_loop_quit(user_data);
    return G_SOURCE_CONTINUE;
}

typedef struct settle_ctx {
    ns_browser *b;
    GMainLoop  *loop;
    int         quiet_ticks;
    int         frame_ticks;
    gint64      deadline_us;
} settle_ctx;

#define NS_SETTLE_QUIET_TICKS 3
#define NS_SETTLE_FRAME_TICKS 10

static gboolean
browser_settle_quiet(ns_browser *b, gint64 deadline_us)
{
    if (b->dirty) return FALSE;
    if (browser_fonts_outstanding(b)) return FALSE;
    if (b->js && ns_js_has_work_before(b->js, deadline_us)) return FALSE;
    if (b->images && ns_image_cache_has_pending(b->images)) return FALSE;
    if (b->videos && ns_video_cache_has_pending(b->videos)) return FALSE;
    if (ns_svg_external_pending() > 0) return FALSE;
    if (g_main_context_pending(NULL)) return FALSE;
    return TRUE;
}

static gboolean
browser_frame_callbacks_pending(const ns_browser *b)
{
    return b->js && ns_js_has_pending_animation_frame(b->js);
}

static gboolean
settle_held_by_frame_callbacks(settle_ctx *ctx)
{
    if (!browser_frame_callbacks_pending(ctx->b)) return FALSE;
    return ++ctx->frame_ticks <= NS_SETTLE_FRAME_TICKS;
}

static gboolean
settle_tick_skipped(settle_ctx *ctx, gint64 now)
{
    if (now >= ctx->deadline_us) {
        g_main_loop_quit(ctx->loop);
        return TRUE;
    }
    return ns_js_page_busy(ctx->b->js);
}

static gboolean
settle_tick_cb(gpointer user_data)
{
    settle_ctx *ctx = user_data;
    ns_browser *b = ctx->b;
    gint64 now = g_get_monotonic_time();
    if (settle_tick_skipped(ctx, now)) return G_SOURCE_CONTINUE;
    if (b->images) ns_image_cache_tick(b->images, now);
    if (b->videos && b->layout) {
        if (b->videos_noted_seq != b->layout_seq) {
            ns_video_cache_discover(b->videos, b->layout, b->doc, now);
            ns_video_cache_note_layout(b->videos, b->layout);
            b->videos_noted_seq = b->layout_seq;
        }
        ns_video_cache_tick(b->videos, now, NULL);
    }
    browser_sync_scroll_timelines(b);
    if (b->anim && ns_anim_tick(b->anim, now)) {
        browser_note_anim_tick(b);
        if (ns_anim_needs_layout(b->anim)) b->dirty = TRUE;
    }
    browser_tick_smil(b, now);
    if (b->anim && b->js) ns_js_dispatch_anim_events(b->js, b->anim);
    if (b->js) ns_js_run_animation_frame(b->js);
    if (b->js && ns_js_consume_mutated(b->js))
        b->dirty = TRUE;
    if (browser_transform_catchup_due(b))
        b->dirty = TRUE;
    browser_use_arrived_fonts(b, now);
    browser_sync_scroll_timelines(b);
    if (b->dirty && browser_mutation_relayout_due(b)) {
        if (browser_relayout_from_mutation(b))
            b->dirty = FALSE;
    }
    if (browser_settle_quiet(b, ctx->deadline_us) &&
        !settle_held_by_frame_callbacks(ctx)) {
        if (++ctx->quiet_ticks >= NS_SETTLE_QUIET_TICKS) {
            g_main_loop_quit(ctx->loop);
            return G_SOURCE_CONTINUE;
        }
    } else {
        ctx->quiet_ticks = 0;
    }
    return G_SOURCE_CONTINUE;
}

#define NS_SETTLE_DRAIN_MAX 64

static gboolean
browser_settle_drained_quiet(ns_browser *b, gint64 deadline_us)
{
    for (int i = 0; i < NS_SETTLE_DRAIN_MAX && g_main_context_pending(NULL); i++)
        g_main_context_iteration(NULL, FALSE);
    if (b->js && ns_js_consume_mutated(b->js))
        b->dirty = TRUE;
    if (b->js && (ns_js_needs_frame_tick(b->js) || ns_js_page_busy(b->js) ||
                  ns_js_transform_patched(b->js)))
        return FALSE;
    if (b->anim && (ns_anim_has_active(b->anim) || ns_anim_needs_frames(b->anim) ||
                    ns_anim_scroll_has_sources(b->anim)))
        return FALSE;
    if (b->smil && ns_smil_has_active(b->smil))
        return FALSE;
    return browser_settle_quiet(b, deadline_us);
}

static void
browser_settle(ns_browser *b, int settle_ms)
{
    if (settle_ms <= 0) return;
    if (b->videos && b->layout) {
        ns_video_cache_discover(b->videos, b->layout, b->doc, g_get_monotonic_time());
        ns_video_cache_note_layout(b->videos, b->layout);
    }
    gint64 deadline_us = g_get_monotonic_time() + (gint64)settle_ms * 1000;
    if (!browser_frame_callbacks_pending(b) &&
        browser_settle_quiet(b, deadline_us)) return;
    if (browser_settle_drained_quiet(b, deadline_us)) return;
    GMainLoop *loop = g_main_loop_new(NULL, FALSE);
    settle_ctx ctx = {
        .b = b,
        .loop = loop,
        .deadline_us = deadline_us,
    };
    guint quit = g_timeout_add(settle_ms, settle_quit_cb, loop);
    guint tick = g_timeout_add(16, settle_tick_cb, &ctx);
    g_main_loop_run(loop);
    g_source_remove(tick);
    g_source_remove(quit);
    g_main_loop_unref(loop);
}

static void
browser_js_log(const char *line, gpointer ud)
{
    ns_browser *b = ud;
    if (!b || !line) return;
    ns_debug_log_emit(NS_DLOG_JS, "console", "%s", line);
    if (!b->console_buf) b->console_buf = g_string_new(NULL);
    if (b->console_buf->len > 256u * 1024u)
        g_string_erase(b->console_buf, 0,
                       (gssize)(b->console_buf->len - 192u * 1024u));
    g_string_append(b->console_buf, line);
    g_string_append_c(b->console_buf, '\n');
}
static void browser_js_mutated(gpointer ud) { ns_browser *b = ud; if (b) b->dirty = TRUE; }

static gboolean
browser_url_is_privileged_page(const char *url)
{
    if (!url) return FALSE;
    if (g_ascii_strncasecmp(url, "view-source:", 12) == 0) return TRUE;
    return ns_net_url_is_privileged_page(url);
}

static gboolean
browser_url_is_http(const char *url)
{
    return g_ascii_strncasecmp(url, "http://", 7) == 0 ||
           g_ascii_strncasecmp(url, "https://", 8) == 0;
}

static gboolean
browser_url_continues_interstitial(const char *url, const char *from)
{
    const char *rest = url + strlen(NS_UNSAFE_CONTINUE_SCHEME);
    if (!browser_url_is_http(rest)) return FALSE;
    g_autofree char *target_host = ns_url_host_from(rest);
    g_autofree char *from_host = from ? ns_url_host_from(from) : NULL;
    return target_host && from_host && *target_host &&
           g_ascii_strcasecmp(target_host, from_host) == 0;
}

static gboolean
browser_allows_navigation_from(const char *from, const char *url,
                               gboolean from_interstitial)
{
    if (!url) return TRUE;
    if (g_ascii_strncasecmp(url, "file:", 5) == 0)
        return from && g_ascii_strncasecmp(from, "file:", 5) == 0;
    if (browser_url_is_privileged_page(url))
        return ns_net_url_is_chrome_page(from) ||
               (from_interstitial &&
                g_ascii_strcasecmp(url, NS_SB_BACK_URL) == 0);
    if (g_str_has_prefix(url, NS_UNSAFE_CONTINUE_SCHEME))
        return from_interstitial &&
               browser_url_continues_interstitial(url, from);
    return TRUE;
}

static gboolean
browser_allows_navigation_url(ns_browser *b, const char *url)
{
    return browser_allows_navigation_from(
        b ? b->base_url : NULL, url, b && b->interstitial);
}

static gboolean
browser_opens_data_document(const char *from, const char *url)
{
    if (!url || g_ascii_strncasecmp(url, "data:", 5) != 0) return FALSE;
    if (!from) return TRUE;
    gsize len = strcspn(url, "#");
    return !ns_net_url_is_chrome_page(from) &&
           (strcspn(from, "#") != len || strncmp(from, url, len) != 0);
}

static gboolean
browser_js_popup_allowed(const char *url, const char *opener_url, gpointer ud)
{
    ns_browser *b = ud;
    const char *from = opener_url ? opener_url : (b ? b->base_url : NULL);
    return browser_allows_navigation_from(from, url, FALSE) &&
           !browser_opens_data_document(from, url);
}

static char *
browser_resolve_navigation(ns_browser *b, const char *href)
{
    if (!b || !href) return NULL;
    g_autofree char *base = browser_document_base(b);
    char *abs = ns_url_resolve(base ? base : b->base_url, href);
    if (!browser_allows_navigation_url(b, abs)) {
        g_free(abs);
        return NULL;
    }
    return abs;
}

static void
browser_set_pending_nav(ns_browser *b, char *url)
{
    if (browser_opens_data_document(b->base_url, url))
        g_clear_pointer(&url, g_free);
    g_free(b->pending_nav);
    b->pending_nav = url;
    g_free(b->pending_nav_initiator);
    b->pending_nav_initiator = ns_js_take_nav_initiator(b->js);
}

static void browser_js_navigate(const char *url, gboolean reload, gpointer ud)
{
    (void)reload;
    ns_browser *b = ud;
    if (!b || !url || !*url) return;
    browser_set_pending_nav(b, browser_resolve_navigation(b, url));
}

static void browser_js_download(const char *url, const char *initiator,
                                const char *filename, gpointer ud)
{
    ns_browser *b = ud;
    if (!b || !url || !*url) return;
    g_autofree char *base = browser_document_base(b);
    char *abs = ns_url_resolve(base ? base : b->base_url, url);
    const char *target = abs ? abs : url;
    if (!browser_allows_navigation_url(b, target)) {
        g_free(abs);
        return;
    }
    ns_download_note_request(target, initiator);
    g_free(b->pending_download);
    b->pending_download = g_strdup_printf("%s\t%s", target,
                                          filename ? filename : "");
    g_free(abs);
}

static char *g_opener_token;
static char *g_opener_origin;
static char *g_redirect_handoff;

static void
browser_js_window_action(const char *action, gpointer ud)
{
    ns_browser *b = ud;
    if (!b || !action || !*action) return;
    g_free(b->pending_window_action);
    b->pending_window_action = g_strdup(action);
}

#define NS_PENDING_CLIPBOARD_MAX 1048576

static gboolean
browser_js_clipboard_write(const char *text, gpointer ud)
{
    ns_browser *b = ud;
    if (!b || !text) return FALSE;
    if (strlen(text) > NS_PENDING_CLIPBOARD_MAX) return FALSE;
    g_free(b->pending_clipboard);
    b->pending_clipboard = g_strdup(text);
    return TRUE;
}

static void browser_sync_js_selection(ns_browser *browser);

static gboolean
browser_js_selection_cmd(const char *command, gpointer ud)
{
    ns_browser *b = ud;
    if (!b || !command || !b->layout) return FALSE;
    gboolean ok = FALSE;
    if (strcmp(command, "selectAll") == 0)
        ok = ns_selection_select_all(&b->selection, b->layout);
    else if (strcmp(command, "unselect") == 0) {
        ns_selection_clear(&b->selection);
        ok = TRUE;
    }
    if (ok) {
        browser_sync_js_selection(b);
        b->dirty = TRUE;
    }
    return ok;
}

#define NS_PENDING_AUDIO_MAX 16000

static void
browser_drop_pending_pcm(GString *pending)
{
    for (gsize at = 0; at < pending->len; ) {
        const char *line = pending->str + at;
        gsize len = strcspn(line, "\n") + 1;
        if (g_str_has_prefix(line, "pcm "))
            g_string_erase(pending, (gssize)at, (gssize)len);
        else
            at += len;
    }
}

static void
browser_js_audio(const char *command, gpointer ud)
{
    ns_browser *b = ud;
    if (!b || !command || !*command) return;
    if (g_getenv("NS_DBG_AUDIO"))
        g_printerr("[audio-cmd] %s\n", command);
    if (!b->pending_audio) b->pending_audio = g_string_new(NULL);
    gsize need = strlen(command) + 1;
    if (b->pending_audio->len + need > NS_PENDING_AUDIO_MAX) {
        if (g_str_has_prefix(command, "pcm ")) return;
        browser_drop_pending_pcm(b->pending_audio);
        if (b->pending_audio->len + need > NS_PENDING_AUDIO_MAX) return;
    }
    g_string_append(b->pending_audio, command);
    g_string_append_c(b->pending_audio, '\n');
}

static void
browser_js_video(const void *node, const char *kind, double value, gpointer ud)
{
    ns_browser *b = ud;
    if (!b || !b->js) return;
    ns_js_video_event(b->js, node, kind, value);
}

static gboolean
browser_media_seek(const void *node, double seconds, gpointer ud)
{
    ns_browser *b = ud;
    if (g_getenv("NS_DBG_AUDIO"))
        g_printerr("[media-seek] to=%.3f\n", seconds);
    if (!b || !b->videos) return FALSE;
    return ns_video_cache_seek_node(b->videos, node, seconds,
                                    g_get_monotonic_time());
}

static ns_texture *
browser_media_frame(const void *node, const char **out_url,
                    const char **out_cors, gboolean *out_cors_creds,
                    gboolean *out_cors_requested,
                    gboolean *out_anonymous_fetch, gpointer ud)
{
    ns_browser *b = ud;
    if (!b || !b->videos) return NULL;
    return ns_video_cache_frame_for_node(b->videos, node, out_url, out_cors,
                                         out_cors_creds, out_cors_requested,
                                         out_anonymous_fetch);
}

static void
browser_js_repaint(gpointer ud)
{
    ns_browser *b = ud;
    if (b) b->repaint_requested = TRUE;
}

static void
browser_media_play(const void *node, gboolean play, gpointer ud)
{
    ns_browser *b = ud;
    if (!b || !b->videos) return;
    ns_video_cache_set_node_playing(b->videos, node, play,
                                    g_get_monotonic_time());
    if (b->js) ns_js_request_repaint(b->js);
}

static void
browser_media_source(const void *node, const char *url, gpointer ud)
{
    ns_browser *b = ud;
    if (!b || !b->videos) return;
    ns_video_cache_set_node_source(b->videos, node, url);
    if (b->js) ns_js_request_repaint(b->js);
}

static void
browser_media_forget(const void *node, gpointer ud)
{
    ns_browser *b = ud;
    if (b && b->videos) ns_video_cache_forget_node(b->videos, node);
}

static void
browser_media_muted(const void *node, gboolean muted, gpointer ud)
{
    ns_browser *b = ud;
    if (!b || !b->videos) return;
    ns_video_cache_set_node_muted(b->videos, node, muted);
    if (b->js) ns_js_request_repaint(b->js);
}

static void
browser_media_speed(const void *node, double speed, gboolean keep_pitch,
                    gpointer ud)
{
    ns_browser *b = ud;
    if (b && b->videos)
        ns_video_cache_set_node_speed(b->videos, node, speed, keep_pitch,
                                      g_get_monotonic_time());
}

static void
browser_media_volume(const void *node, double volume, gpointer ud)
{
    ns_browser *b = ud;
    if (!b || !b->videos) return;
    ns_video_cache_set_node_volume(b->videos, node, volume);
    if (b->js) ns_js_request_repaint(b->js);
}

static gboolean
browser_mse_data(guint stream_id, char kind, const guint8 *data, gsize len,
                 gboolean eos, gpointer ud)
{
    ns_browser *b = ud;
    if (!b || !b->videos) return FALSE;
    if (eos) {
        ns_video_cache_mse_eos(b->videos, stream_id);
        return TRUE;
    }
    return ns_video_cache_mse_append(b->videos, stream_id, kind, data, len);
}

static double
browser_mse_buffered(guint stream_id, char kind, int index, double *start,
                     gpointer ud)
{
    ns_browser *b = ud;
    if (!b || !b->videos) {
        if (start) *start = 0.0;
        return 0.0;
    }
    return ns_video_cache_mse_buffered(b->videos, stream_id, kind, index,
                                       start);
}

static gboolean
browser_mse_remove(guint stream_id, char kind, double start, double end,
                   gpointer ud)
{
    ns_browser *b = ud;
    if (!b || !b->videos) return FALSE;
    return ns_video_cache_mse_remove(b->videos, stream_id, kind, start, end);
}

static gsize
browser_mse_bytes(guint stream_id, char kind, gpointer ud)
{
    ns_browser *b = ud;
    if (!b || !b->videos) return 0;
    return ns_video_cache_mse_bytes(b->videos, stream_id, kind);
}

char *
ns_browser_take_pending_audio(ns_browser *browser)
{
    if (!browser || !browser->pending_audio ||
        browser->pending_audio->len == 0)
        return NULL;
    char *out = g_strdup(browser->pending_audio->str);
    g_string_truncate(browser->pending_audio, 0);
    return out;
}

int
ns_browser_init(void)
{
    ns_config_init();
    if (ns_config_get()->harden_allocator)
        ns_security_harden_allocator();
    ns_net_init();
    ns_net_set_early_hints_handler(ns_engine_early_hints);
#ifndef __ANDROID__
    ns_net_set_allow_file_urls(TRUE);
#endif
    ns_cache_init();
    ns_bytecode_cache_init();
    ns_font_init();
    ns_spell_init();
    if (ns_sbg_available())
        ns_sbg_start();
    return 0;
}

static gboolean
browser_gpu_apis_enabled(void)
{
    const ns_config *cfg = ns_config_get();
    const char *webgpu_forced = g_getenv("NS_WEBGPU_ALLOW");
    return cfg->webgl_enabled || cfg->webgpu_enabled ||
           (webgpu_forced && webgpu_forced[0] == '1');
}

void
ns_browser_sandbox(const char *self_exe)
{
    gboolean gpu_apis = browser_gpu_apis_enabled();
    if (!gpu_apis)
        g_setenv("ORC_CODE", "backup", TRUE);
    ns_os_media_preinit();
    ns_security_win32_mitigations_init(FALSE);
    if (gpu_apis)
        ns_security_allow_gpu_devices();
    ns_security_runtime_dir_read_only();
    ns_security_deny_process_exec();
    ns_security_landlock_scope_abstract_sockets();
    ns_security_sandbox_init(self_exe);
    if (ns_config_get()->webgl_enabled)
        ns_gl_prepare_for_sandbox();
    ns_security_seccomp_deny_unix_sockets();
    ns_security_seccomp_deny_sysv_ipc();
    ns_security_seccomp_deny_inotify_xattr();
    if (!gpu_apis) {
        ns_mic_preload();
        ns_spell_init();
        ns_security_seccomp_deny_exec_memory();
        ns_security_seccomp_deny_memfd();
    }
    ns_security_seccomp_init();
}

void
ns_browser_shutdown(void)
{
    ns_font_shutdown();
    ns_bytecode_cache_shutdown();
    ns_cache_shutdown();
    ns_net_shutdown();
    if (ns_sbg_stop())
        ns_config_shutdown();
}

static char *
resolve_local_path(const char *url)
{
    if (!url || strstr(url, "://") ||
        g_str_has_prefix(url, "about:") || g_str_has_prefix(url, "data:") ||
        !g_file_test(url, G_FILE_TEST_EXISTS))
        return NULL;
    char *abs = g_canonicalize_filename(url, NULL);
    char *file_url = g_filename_to_uri(abs, NULL, NULL);
    g_free(abs);
    return file_url;
}

static const char *
browser_find_meta_refresh(const ns_node *n, int depth)
{
    if (!n || depth > 1024) return NULL;
    if (ns_node_is_tag(n, NS_TAG_META)) {
        const char *equiv = ns_element_get_attr(n, "http-equiv");
        if (equiv && g_ascii_strcasecmp(equiv, "refresh") == 0) {
            const char *content = ns_element_get_attr(n, "content");
            if (content && *content) return content;
        }
    }
    for (const ns_node *c = n->first_child; c; c = c->next_sibling) {
        const char *found = browser_find_meta_refresh(c, depth + 1);
        if (found) return found;
    }
    return NULL;
}

static void
browser_arm_declarative_refresh(ns_browser *b, const char *header_value)
{
    double seconds = 0.0;
    char *target = NULL;
    gboolean armed = header_value &&
        ns_net_parse_refresh(header_value, &seconds, &target);
    if (!armed) {
        const char *meta = browser_find_meta_refresh(b->doc, 0);
        armed = meta && ns_net_parse_refresh(meta, &seconds, &target);
    }
    if (!armed) return;
    if (target) {
        b->refresh_url = browser_resolve_navigation(b, target);
        if (browser_opens_data_document(b->base_url, b->refresh_url))
            g_clear_pointer(&b->refresh_url, g_free);
        g_free(target);
        if (!b->refresh_url) return;
    } else {
        b->refresh_url = g_strdup(b->base_url);
    }
    b->refresh_due_us = g_get_monotonic_time() + (gint64)(seconds * 1e6);
}

static void
browser_collect_meta_csp(GPtrArray *out, const ns_node *node, int depth)
{
    if (depth > 1024) return;
    for (const ns_node *c = node ? node->first_child : NULL; c;
         c = c->next_sibling) {
        if (c->kind == NS_NODE_ELEMENT && c->name &&
            g_ascii_strcasecmp(c->name, "meta") == 0) {
            const char *he = ns_element_get_attr(c, "http-equiv");
            const char *content = ns_element_get_attr(c, "content");
            if (he && g_ascii_strcasecmp(he, "content-security-policy") == 0 &&
                content && *content)
                g_ptr_array_add(out, (gpointer)content);
        }
        browser_collect_meta_csp(out, c, depth + 1);
    }
}

static void
browser_register_early_csp(const ns_node *doc, const char *url,
                           const char *csp_header)
{
    GPtrArray *headers = g_ptr_array_new();
    if (csp_header && *csp_header)
        g_ptr_array_add(headers, (gpointer)csp_header);
    browser_collect_meta_csp(headers, doc, 0);
    g_ptr_array_add(headers, NULL);
    if (headers->len > 1)
        ns_net_csp_register(doc, url, (const char *const *)headers->pdata);
    g_ptr_array_free(headers, TRUE);
}

static void
browser_apply_meta_csp(ns_js *js, const ns_node *node, int depth)
{
    if (depth > 1024) return;
    for (const ns_node *c = node ? node->first_child : NULL; c;
         c = c->next_sibling) {
        if (c->kind == NS_NODE_ELEMENT && c->name &&
            g_ascii_strcasecmp(c->name, "meta") == 0) {
            const char *he = ns_element_get_attr(c, "http-equiv");
            if (he && g_ascii_strcasecmp(he, "content-security-policy") == 0) {
                const char *content = ns_element_get_attr(c, "content");
                if (content && *content)
                    ns_js_add_csp_header(js, content);
            }
        }
        browser_apply_meta_csp(js, c, depth + 1);
    }
}

static gboolean
headers_have_no_store(const char *raw)
{
    if (!raw) return FALSE;
    char *low = g_ascii_strdown(raw, -1);
    gboolean found = strstr(low, "no-store") != NULL;
    g_free(low);
    return found;
}

static void browser_js_form_submit(const ns_node *form, const ns_node *submitter,
                                   gpointer user_data);

static char *g_pending_permissions_policy;
static char *g_pending_connection_allowlist;
static gboolean g_pending_untrusted_transport;
static char *g_pending_referrer_policy;
static gboolean g_pending_cross_origin_isolated;

static const char *
browser_find_meta_referrer(const ns_node *node, int depth)
{
    if (depth > 64) return NULL;
    const char *found = NULL;
    for (const ns_node *c = node ? node->first_child : NULL; c;
         c = c->next_sibling) {
        if (c->kind == NS_NODE_ELEMENT && c->name &&
            g_ascii_strcasecmp(c->name, "meta") == 0) {
            const char *name = ns_element_get_attr(c, "name");
            const char *content = ns_element_get_attr(c, "content");
            if (name && g_ascii_strcasecmp(name, "referrer") == 0 &&
                content && *content)
                found = content;
        }
        const char *nested = browser_find_meta_referrer(c, depth + 1);
        if (nested) found = nested;
    }
    return found;
}

static char *
browser_register_referrer_policy(const ns_node *doc, const char *url)
{
    g_autofree char *header = g_steal_pointer(&g_pending_referrer_policy);
    const char *meta = browser_find_meta_referrer(doc, 0);
    char *combined = g_strjoin(",", header ? header : "", meta ? meta : "",
                               NULL);
    ns_net_referrer_policy_register(doc, url, combined);
    return combined;
}

static GSList *g_parked_browsers;

static void
browser_forget_policies(gpointer data, gpointer unused)
{
    (void)unused;
    ns_browser *b = data;
    ns_net_csp_unregister(b->doc);
    if (b->js) ns_net_csp_unregister(b->js);
    ns_net_referrer_policy_unregister(b->doc);
    ns_net_coep_unregister(b->doc);
}

static void
browser_restore_policies(ns_browser *b)
{
    g_slist_foreach(g_parked_browsers, browser_forget_policies, NULL);
    ns_js_register_csp(b->js);
    ns_net_referrer_policy_register(b->doc, b->base_url, b->referrer_policy);
    if (b->cross_origin_isolated) ns_net_coep_register(b->doc, b->base_url);
    if (b->js && b->connection_allowlist)
        ns_net_connection_allowlist_register(b->js, b->base_url,
                                             b->connection_allowlist, TRUE);
}

void
ns_browser_set_system_text_antialias(int follow)
{
    ns_paint_set_system_text_antialias(follow != 0);
}

static ns_browser *
browser_build_from_doc(ns_node *doc, char *base, int viewport_width,
                       double viewport_height, int settle_ms,
                       gboolean bfcache_ok, char *refresh_hdr,
                       char *doc_language, char *csp_header, char *doc_charset,
                       const char *url,
                       const ns_js_navigation_timing *navigation_timing)
{
    int vw = viewport_width > 0 ? viewport_width : 1000;
    double vh = viewport_height > 0.0
        ? viewport_height
        : (double)vw * 0.75;
    ns_css_set_viewport((double)vw, vh);
    gboolean has_fragment = FALSE;
    g_autofree char *fragment = browser_url_fragment(url, &has_fragment);
    ns_css_set_target_fragment(has_fragment && fragment && *fragment
                                   ? fragment : NULL);

    g_slist_foreach(g_parked_browsers, browser_forget_policies, NULL);
    browser_register_early_csp(doc, url, csp_header);
    char *referrer_policy = browser_register_referrer_policy(doc, url);
    gboolean cross_origin_isolated = g_pending_cross_origin_isolated;
    g_pending_cross_origin_isolated = FALSE;
    if (cross_origin_isolated)
        ns_net_coep_register(doc, url);
    ns_js_mark_document_sandbox(doc, csp_header,
                                g_pending_untrusted_transport);
    if (ns_config_get()->speculative_preload)
        ns_engine_speculative_preload(doc, base, FALSE);

    ns_browser *b = g_new0(ns_browser, 1);
    b->pending_scroll_x = -1;
    b->dppx = ns_css_device_pixel_ratio();
    b->doc = doc;
    b->doc_charset = doc_charset;
    b->doc_language = doc_language;
    b->base_url = base;
    ns_css_set_doc_language(b->doc_language);
    b->vw = vw;
    b->vh = vh;
    b->bfcache_ok = bfcache_ok;
    b->referrer_policy = referrer_policy;
    b->cross_origin_isolated = cross_origin_isolated;
    b->caret_paint_visible = TRUE;
    b->css_cache = g_hash_table_new_full(g_str_hash, g_str_equal, g_free,
                                         (GDestroyNotify)g_bytes_unref);
    b->images = ns_image_cache_new();
    b->videos = ns_video_cache_new();
    ns_video_cache_set_base(b->videos, base);
    b->styles = ns_engine_compute_cascade(doc, base, b->css_cache, NULL);

    b->anim = ns_anim_new();
    near_gate_init(&b->anim_gate);
    near_gate_init(&b->video_gate);
    ns_engine_anim_track_layout(b->anim, &b->layout);
    ns_engine_load_keyframes(b->anim, doc, base, b->css_cache);
    ns_engine_anim_observe(b->anim, b->styles, g_get_monotonic_time());
    b->smil = ns_smil_new(doc, g_get_monotonic_time());

    b->js = ns_js_new(browser_js_log, b,
                      browser_js_mutated, b,
                      browser_js_navigate, b,
                      navigation_timing);
    if (b->js) {
        b->load_delay_deadline_us =
            g_get_monotonic_time() + (gint64)10 * G_USEC_PER_SEC;
        ns_js_set_load_delay_cb(b->js, browser_load_waits_for_images, b);
        ns_js_set_style_table(b->js, b->styles);
        ns_js_set_image_cache(b->js, b->images);
        ns_js_set_anim(b->js, b->anim);
        ns_js_set_form_submit_cb(b->js, browser_js_form_submit, b);
        ns_js_set_repaint_cb(b->js, browser_js_repaint, b);
        ns_js_set_layout_flush_cb(b->js, browser_flush, b);
        ns_js_set_style_flush_cb(b->js, browser_flush_style);
        ns_js_set_viewport_scroll_cb(b->js, browser_js_viewport_scroll, b);
        ns_js_set_snapshot_cb(b->js, browser_js_snapshot, b);
        ns_js_set_scroll_to_cb(b->js, browser_js_scroll_to, b);
        ns_js_set_fragment_nav_cb(b->js, browser_js_fragment_navigate, b);
        ns_js_set_soft_nav_cb(b->js, browser_js_soft_navigate, b);
        ns_js_set_popup_allowed_cb(b->js, browser_js_popup_allowed, b);
        ns_js_set_download_cb(b->js, browser_js_download, b);
        ns_js_set_clipboard_write_cb(b->js, browser_js_clipboard_write, b);
        ns_js_set_selection_cmd_cb(b->js, browser_js_selection_cmd, b);
        ns_js_set_audio_cb(b->js, browser_js_audio, b);
        ns_js_set_media_seek_cb(b->js, browser_media_seek, b);
        ns_js_set_media_play_cb(b->js, browser_media_play, b);
        ns_video_cache_set_js(b->videos, b->js);
        ns_js_set_media_source_cb(b->js, browser_media_source, b);
        ns_js_set_media_forget_cb(b->js, browser_media_forget, b);
        ns_js_set_media_muted_cb(b->js, browser_media_muted, b);
        ns_js_set_media_frame_cb(b->js, browser_media_frame, b);
        ns_js_set_mse_cb(b->js, browser_mse_data, b);
        ns_js_set_mse_buffered_cb(b->js, browser_mse_buffered, b);
        ns_js_set_mse_remove_cb(b->js, browser_mse_remove, b);
        ns_js_set_mse_bytes_cb(b->js, browser_mse_bytes, b);
        ns_js_set_media_speed_cb(b->js, browser_media_speed, b);
        ns_js_set_media_volume_cb(b->js, browser_media_volume, b);
        ns_js_set_window_action_cb(b->js, browser_js_window_action, b);
        if (g_opener_token)
            ns_js_set_opener(b->js, g_opener_token, g_opener_origin);
        ns_js_add_csp_header(b->js, csp_header);
        ns_js_set_permissions_policy(b->js, g_pending_permissions_policy);
        ns_js_set_cross_origin_isolated(b->js, cross_origin_isolated);
        ns_js_set_document_charset(b->js, b->doc_charset);
        g_clear_pointer(&g_pending_permissions_policy, g_free);
        ns_js_set_connection_allowlist(b->js, base,
                                       g_pending_connection_allowlist);
        b->connection_allowlist =
            g_steal_pointer(&g_pending_connection_allowlist);
        ns_js_set_document_sandbox(b->js, doc, csp_header,
                                   g_pending_untrusted_transport);
        browser_apply_meta_csp(b->js, doc, 0);
        const ns_config *run_cfg = ns_config_get();
        if ((!run_cfg || run_cfg->javascript_enabled) &&
            !ns_js_document_sandbox_blocks_scripts(b->js))
            ns_js_run_scripts_in_doc(b->js, doc, base);
    }
    g_free(csp_header);
    if (b->videos) {
        ns_video_cache_set_js_cb(b->videos, browser_js_video, b);
        ns_video_cache_set_audio_cb(b->videos, browser_js_audio, b);
    }

    browser_arm_declarative_refresh(b, refresh_hdr);
    g_free(refresh_hdr);

    if (!b->layout || b->dirty)
        browser_relayout(b);
    browser_settle(b, settle_ms);
    if (!b->layout || b->dirty)
        browser_relayout(b);
    ns_node *fragment_target = fragment && *fragment
        ? ns_node_find_fragment_target(b->doc, fragment) : NULL;
    if (fragment_target) browser_queue_scroll_to(b, fragment_target, TRUE, FALSE);
    else if (has_fragment && (!fragment || !*fragment)) {
        b->pending_scroll_y = 0;
        b->pending_scroll = TRUE;
    }
    return b;
}

static char *g_pending_referrer;
static char *g_pending_initiator;
static int g_pending_user_activated = -1;
static gboolean g_pending_reload;

ns_session_storage *
ns_session_storage_new(void)
{
    return (ns_session_storage *)ns_js_session_area_new();
}

void
ns_session_storage_free(ns_session_storage *storage)
{
    ns_js_session_area_unref((ns_js_session_area *)storage);
}

unsigned long
ns_session_storage_generation(void)
{
    return (unsigned long)ns_js_session_storage_generation();
}

char *
ns_session_storage_serialize(ns_session_storage *storage)
{
    GString *out = g_string_new(NULL);
    GHashTableIter outer;
    gpointer origin, bucket;
    if (storage) {
        g_hash_table_iter_init(&outer, ns_js_session_area_buckets(
                                           (ns_js_session_area *)storage));
        while (g_hash_table_iter_next(&outer, &origin, &bucket)) {
            char *eo = g_strescape(origin, NULL);
            GHashTableIter inner;
            gpointer k, v;
            g_hash_table_iter_init(&inner, bucket);
            while (g_hash_table_iter_next(&inner, &k, &v)) {
                char *ek = g_strescape(k, NULL);
                char *ev = g_strescape(v, NULL);
                g_string_append_printf(out, "%s\t%s\t%s\n", eo, ek, ev);
                g_free(ek);
                g_free(ev);
            }
            g_free(eo);
        }
    }
    char *result = strdup(out->str);
    g_string_free(out, TRUE);
    return result;
}

int
ns_session_storage_load(ns_session_storage *storage, const char *text)
{
    if (!storage) return -1;
    GHashTable *area =
        ns_js_session_area_buckets((ns_js_session_area *)storage);
    g_hash_table_remove_all(area);
    char **lines = g_strsplit(text ? text : "", "\n", -1);
    for (int i = 0; lines[i]; i++) {
        char **f = g_strsplit(lines[i], "\t", 3);
        if (g_strv_length(f) == 3) {
            char *origin = g_strcompress(f[0]);
            GHashTable *bucket = g_hash_table_lookup(area, origin);
            if (!bucket) {
                bucket = g_hash_table_new_full(g_str_hash, g_str_equal,
                                               g_free, g_free);
                g_hash_table_replace(area, g_strdup(origin), bucket);
            }
            g_hash_table_replace(bucket, g_strcompress(f[1]),
                                 g_strcompress(f[2]));
            g_free(origin);
        }
        g_strfreev(f);
    }
    g_strfreev(lines);
    return 0;
}

void
ns_browser_set_next_session_storage(ns_session_storage *storage)
{
    ns_js_set_next_session_storage_area((ns_js_session_area *)storage);
}

void
ns_browser_set_next_referrer(const char *url)
{
    g_free(g_pending_referrer);
    g_pending_referrer = (url && *url) ? g_strdup(url) : NULL;
}

void
ns_browser_set_next_initiator(const char *url)
{
    g_free(g_pending_initiator);
    g_pending_initiator = (url && *url) ? g_strdup(url) : NULL;
}

void
ns_browser_set_next_user_activated(int user_activated)
{
    g_pending_user_activated = user_activated ? 1 : 0;
}

void
ns_browser_set_next_reload(int reload)
{
    g_pending_reload = reload != 0;
}

void
ns_browser_set_popups_supported(int supported)
{
    ns_js_set_popups_supported(supported != 0);
}

void
ns_browser_set_opener(const char *token, const char *origin)
{
    if (!token || !*token) return;
    g_free(g_opener_token);
    g_free(g_opener_origin);
    g_opener_token = g_strdup(token);
    g_opener_origin = g_strdup(origin ? origin : "");
    ns_engine_set_redirect_handoff(g_opener_origin);
}

char *
ns_browser_take_redirect_handoff(void)
{
    char *out = g_redirect_handoff ? strdup(g_redirect_handoff) : NULL;
    g_clear_pointer(&g_redirect_handoff, g_free);
    return out;
}

int
ns_browser_popup_pending(void)
{
    return ns_js_popup_pending() ? 1 : 0;
}

char *
ns_browser_popup_take(void)
{
    char *json = ns_js_popup_take_outbox();
    char *out = json ? strdup(json) : NULL;
    g_free(json);
    return out;
}

void
ns_browser_popup_deliver(ns_browser *b, const char *json)
{
    if (!b || !b->js || !json) return;
    ns_js_popup_deliver(b->js, json);
    b->dirty = TRUE;
}

void
ns_browser_set_webauthn_support(int flags)
{
    ns_js_webauthn_set_support(flags);
}

int
ns_browser_webauthn_pending(void)
{
    return ns_js_webauthn_pending() ? 1 : 0;
}

char *
ns_browser_webauthn_take(void)
{
    char *json = ns_js_webauthn_take_outbox();
    char *out = json ? strdup(json) : NULL;
    g_free(json);
    return out;
}

void
ns_browser_webauthn_deliver(ns_browser *b, const char *json)
{
    if (!b || !b->js || !json) return;
    ns_js_webauthn_deliver(b->js, json);
    b->dirty = TRUE;
}

void
ns_browser_set_color_scheme(int dark)
{
    ns_css_set_color_scheme(dark ? NS_CSS_COLOR_SCHEME_DARK
                                 : NS_CSS_COLOR_SCHEME_LIGHT);
}

void
ns_browser_set_reduced_motion(int reduce)
{
    ns_css_set_reduced_motion(reduce ? NS_CSS_REDUCED_MOTION_REDUCE
                                     : NS_CSS_REDUCED_MOTION_NO_PREFERENCE);
}

static ns_browser *
browser_open_blocked(const char *url, const char *host, ns_sb_verdict verdict,
                     int viewport_width, double viewport_height, int settle_ms)
{
    char *html = ns_safebrowsing_interstitial(url, host, verdict);
    ns_node *doc = ns_html_parse(html, html ? (gssize)strlen(html) : 0);
    g_free(html);
    ns_browser *b = browser_build_from_doc(doc, g_strdup(url), viewport_width,
                                           viewport_height, settle_ms, FALSE,
                                           NULL, NULL, NULL, g_strdup("UTF-8"),
                                           url, NULL);
    if (b) {
        b->interstitial = TRUE;
        b->security = NS_SEC_DANGEROUS;
    }
    return b;
}

static ns_browser *
browser_open_common(const char *url, int viewport_width, double viewport_height,
                    int settle_ms,
                    const void *body, size_t body_len, const char *content_type)
{
    if (!url || !*url) return NULL;

    g_autofree char *referrer = g_pending_referrer;
    g_pending_referrer = NULL;
    g_autofree char *initiator = g_pending_initiator;
    g_pending_initiator = NULL;
    int pending_user_activated = g_pending_user_activated;
    g_pending_user_activated = -1;
    gboolean reload = g_pending_reload;
    g_pending_reload = FALSE;

    if (g_str_has_prefix(url, NS_UNSAFE_CONTINUE_SCHEME)) {
        const char *rest = url;
        while (g_str_has_prefix(rest, NS_UNSAFE_CONTINUE_SCHEME))
            rest += strlen(NS_UNSAFE_CONTINUE_SCHEME);
        if (!browser_url_is_http(rest)) return NULL;
        char *real = g_strdup(rest);
        char *host = ns_url_host_from(real);
        if (host) {
            ns_safebrowsing_allow_host(host);
            g_free(host);
        }
        g_pending_referrer = g_steal_pointer(&referrer);
        g_pending_initiator = g_steal_pointer(&initiator);
        g_pending_user_activated = pending_user_activated;
        g_pending_reload = reload;
        ns_browser *b = browser_open_common(real, viewport_width,
                                            viewport_height, settle_ms,
                                            body, body_len, content_type);
        g_free(real);
        return b;
    }

    {
        char *host = ns_url_host_from(url);
        ns_sb_verdict verdict = host ? ns_safebrowsing_check_url(url)
                                     : NS_SB_SAFE;
        if (verdict != NS_SB_SAFE) {
            ns_browser *b = browser_open_blocked(url, host, verdict,
                                                 viewport_width,
                                                 viewport_height, settle_ms);
            g_free(host);
            return b;
        }
        g_free(host);
    }

    char *file_url = resolve_local_path(url);
    const char *fetch_url = file_url ? file_url : url;

    char *stripped_url = body ? NULL : ns_url_strip_tracking_params(fetch_url);
    if (stripped_url)
        fetch_url = stripped_url;

    char *https_url = body ? NULL : ns_net_https_first_upgrade(fetch_url);

    GError *err = NULL;
    ns_response *resp = NULL;
    gboolean user_activated = pending_user_activated >= 0
        ? pending_user_activated != 0 : referrer == NULL && initiator == NULL;
    if (https_url) {
        resp = reload ? ns_engine_reload_blocking(https_url, referrer, &err)
                      : ns_engine_navigate_blocking(https_url, referrer,
                                                    initiator,
                                                    user_activated, &err);
        if (resp && !resp->error && resp->body) {
            fetch_url = https_url;
        } else {
            if (resp) ns_response_free(resp);
            resp = NULL;
            g_clear_error(&err);
        }
    }
    if (!resp && body)
        resp = ns_engine_navigate_post_blocking(fetch_url, referrer,
                                                initiator, body,
                                                body_len, content_type,
                                                user_activated, &err);
    else if (!resp && reload)
        resp = ns_engine_reload_blocking(fetch_url, referrer, &err);
    else if (!resp)
        resp = ns_engine_navigate_blocking(fetch_url, referrer, initiator,
                                           user_activated, &err);
    char *landed_host = resp && resp->final_url
        ? ns_url_host_from(resp->final_url) : NULL;
    ns_sb_verdict landed_verdict = landed_host
        ? ns_safebrowsing_check_url(resp->final_url) : NS_SB_SAFE;
    if (landed_verdict != NS_SB_SAFE) {
        char *landed = g_strdup(resp->final_url);
        ns_response_free(resp);
        g_clear_error(&err);
        g_free(file_url);
        g_free(stripped_url);
        g_free(https_url);
        ns_browser *b = browser_open_blocked(landed, landed_host,
                                             landed_verdict,
                                             viewport_width, viewport_height,
                                             settle_ms);
        g_free(landed);
        g_free(landed_host);
        return b;
    }
    g_free(landed_host);
    if (resp && resp->handoff_url) {
        g_free(g_redirect_handoff);
        g_redirect_handoff = g_steal_pointer(&resp->handoff_url);
        ns_response_free(resp);
        g_clear_error(&err);
        g_free(file_url);
        g_free(stripped_url);
        g_free(https_url);
        return NULL;
    }
    if (resp && !body && (resp->error || resp->status >= 400) &&
        (!resp->body || resp->body->len == 0)) {
        gboolean tls_failure = resp->error &&
            g_str_has_prefix(fetch_url, "https://");
        char *html = ns_build_error_page(fetch_url,
                                         resp->error ? 0 : resp->status,
                                         resp->error);
        if (html) {
            if (!resp->body)
                resp->body = g_byte_array_new();
            g_byte_array_set_size(resp->body, 0);
            g_byte_array_append(resp->body, (const guint8 *)html, strlen(html));
            g_free(html);
            g_free(resp->error);
            resp->error = NULL;
            g_free(resp->content_type);
            resp->content_type = g_strdup("text/html; charset=utf-8");
            g_free(resp->final_url);
            resp->final_url = g_strdup(fetch_url);
            if (tls_failure)
                resp->security = NS_SEC_INVALID;
        }
    }
    if (!resp || resp->error || !resp->body) {
        if (resp) ns_response_free(resp);
        g_clear_error(&err);
        g_free(file_url);
        g_free(stripped_url);
        g_free(https_url);
        return NULL;
    }
    g_clear_error(&err);

    char *base = g_strdup(resp->final_url ? resp->final_url : fetch_url);
    if (!body) {
        char *base_stripped = ns_url_strip_tracking_params(base);
        if (base_stripped) {
            g_free(base);
            base = base_stripped;
        }
    }
    gboolean bfcache_ok = !body &&
        (g_str_has_prefix(base, "http://") ||
         g_str_has_prefix(base, "https://")) &&
        resp->status >= 200 && resp->status < 400 &&
        !headers_have_no_store(resp->raw_headers);
    char *refresh_hdr = g_strdup(resp->refresh);
    char *doc_language = g_strdup(resp->content_language);
    g_free(file_url);
    g_free(stripped_url);
    g_free(https_url);
    ns_html_prepare_document_response(resp);
    char *csp_header = g_strdup(resp->csp_header);
    g_free(g_pending_permissions_policy);
    g_pending_permissions_policy =
        ns_net_raw_header_values(resp->raw_headers, "Permissions-Policy");
    g_free(g_pending_connection_allowlist);
    g_pending_connection_allowlist =
        ns_net_raw_header_values(resp->raw_headers, "Connection-Allowlist");
    g_pending_cross_origin_isolated =
        ns_net_document_cross_origin_isolated(
            resp->final_url ? resp->final_url : url, resp->raw_headers);
    g_free(g_pending_referrer_policy);
    g_pending_referrer_policy =
        ns_net_raw_header_values(resp->raw_headers, "Referrer-Policy");

    char *doc_charset = NULL;
    const ns_config *parse_cfg = ns_config_get();
    gboolean scripting_on = !parse_cfg || parse_cfg->javascript_enabled;
    ns_node *doc = ns_html_take_loaded_document(resp, scripting_on);
    if (doc) {
        doc_charset = g_strdup("UTF-8");
    } else {
        gsize decoded_len = 0;
        char *decoded = ns_html_decode_body_len(
            (const char *)resp->body->data, resp->body->len,
            resp->content_type, &doc_charset, &decoded_len);
        doc = ns_parse_document_for_type(
            decoded ? decoded : "", decoded ? (gssize)decoded_len : 0,
            resp->content_type, scripting_on);
        g_free(decoded);
    }
    int sec = resp->security;
    if (sec == NS_SEC_NONE) {
        const char *u = resp->final_url ? resp->final_url : fetch_url;
        if (g_str_has_prefix(u, "https://"))
            sec = NS_SEC_SECURE;
        else if (g_str_has_prefix(u, "http://"))
            sec = NS_SEC_PLAIN;
    }
    char *ip = g_strdup(resp->remote_ip);
    ns_js_navigation_timing navigation_timing =
        ns_engine_navigation_timing(resp);
    ns_response_free(resp);

    g_pending_untrusted_transport = sec == NS_SEC_INVALID;
    ns_browser *b = browser_build_from_doc(doc, base, viewport_width,
                                           viewport_height, settle_ms,
                                           bfcache_ok, refresh_hdr, doc_language,
                                           csp_header, doc_charset, url,
                                           &navigation_timing);
    g_pending_untrusted_transport = FALSE;
    if (b) {
        b->security = sec;
        b->remote_ip = ip;
    } else {
        g_free(ip);
    }
    return b;
}

ns_browser *
ns_browser_open(const char *url, int viewport_width, int settle_ms)
{
    return browser_open_common(url, viewport_width, 0.0, settle_ms,
                               NULL, 0, NULL);
}

ns_browser *
ns_browser_open_viewport(const char *url, int viewport_width,
                         double viewport_height, int settle_ms)
{
    return browser_open_common(url, viewport_width, viewport_height, settle_ms,
                               NULL, 0, NULL);
}

ns_browser *
ns_browser_open_post_viewport(const char *url, int viewport_width,
                              double viewport_height, int settle_ms,
                              const void *body, size_t body_len,
                              const char *content_type)
{
    return browser_open_common(url, viewport_width, viewport_height, settle_ms,
                               body, body_len, content_type);
}

ns_browser *
ns_browser_open_html(const char *html, const char *base_url,
                     int viewport_width, double viewport_height,
                     int settle_ms)
{
    if (!html) return NULL;
    g_clear_pointer(&g_pending_referrer, g_free);
    g_clear_pointer(&g_pending_initiator, g_free);
    g_pending_user_activated = -1;
    g_pending_reload = FALSE;
    const char *url = base_url && *base_url ? base_url : "about:blank";
    g_autofree char *valid = g_utf8_validate(html, -1, NULL)
        ? NULL : g_utf8_make_valid(html, -1);
    const char *text = valid ? valid : html;
    const ns_config *cfg = ns_config_get();
    ns_node *doc = ns_html_parse_with_scripting(
        text, (gssize)strlen(text), !cfg || cfg->javascript_enabled);
    return browser_build_from_doc(doc, g_strdup(url), viewport_width,
                                  viewport_height, settle_ms, FALSE,
                                  NULL, NULL, NULL, g_strdup("UTF-8"),
                                  url, NULL);
}

char *
ns_browser_render_text(ns_browser *browser)
{
    if (!browser || !browser->layout) return NULL;
    GString *out = g_string_new(NULL);
    ns_engine_dump_text(browser->layout, out);
    char *text = malloc(out->len + 1);
    if (text) {
        memcpy(text, out->str, out->len);
        text[out->len] = '\0';
    }
    g_string_free(out, TRUE);
    return text;
}

char *
ns_browser_dump_dom(ns_browser *browser)
{
    if (!browser || !browser->doc) return NULL;
    GString *out = ns_node_dump(browser->doc);
    return out ? g_string_free(out, FALSE) : NULL;
}

char *
ns_browser_dump_layout(ns_browser *browser)
{
    if (!browser || !browser->layout) return NULL;
    GString *out = g_string_new(NULL);
    ns_engine_dump_layout(browser->layout, 0, out);
    return g_string_free(out, FALSE);
}

static int
node_count_walk(const ns_node *n, int depth)
{
    if (depth > 1024) return 0;
    int c = 0;
    for (; n; n = n->next_sibling)
        c += 1 + node_count_walk(n->first_child, depth + 1);
    return c;
}

static int
box_count_walk(const ns_box *b)
{
    int c = 0;
    for (; b; b = b->next_sibling)
        c += 1 + box_count_walk(b->first_child);
    return c;
}

static void
perf_dump_threads(GString *out)
{
    g_string_append(out, "Threads\n");
#if defined(__linux__)
    GError *err = NULL;
    GDir *dir = g_dir_open("/proc/self/task", 0, &err);
    if (!dir) {
        g_string_append_printf(out, "  (unavailable: %s)\n",
                               err ? err->message : "?");
        g_clear_error(&err);
        return;
    }
    const char *tid;
    int n = 0;
    while ((tid = g_dir_read_name(dir))) {
        char *path = g_strdup_printf("/proc/self/task/%s/comm", tid);
        char *comm = NULL;
        if (g_file_get_contents(path, &comm, NULL, NULL) && comm) {
            g_string_append_printf(out, "  [%s] %s", tid, g_strchomp(comm));
            g_string_append_c(out, '\n');
            n++;
        }
        g_free(comm);
        g_free(path);
    }
    g_dir_close(dir);
    g_string_append_printf(out, "  %d thread%s total\n", n, n == 1 ? "" : "s");
#else
    g_string_append(out, "  (thread enumeration is Linux-only)\n");
#endif
}

char *
ns_browser_dump_performance(ns_browser *browser)
{
    if (!browser) return NULL;
    GString *out = g_string_new(NULL);

    int pw = 0, ph = 0;
    ns_browser_page_size(browser, &pw, &ph);

    g_string_append(out, "Document\n");
    g_string_append_printf(out, "  url         %s\n",
                           browser->base_url ? browser->base_url : "");
    g_string_append_printf(out, "  charset     %s\n",
                           browser->doc_charset ? browser->doc_charset : "");
    g_string_append_printf(out, "  DOM nodes   %d\n",
                           node_count_walk(browser->doc, 0));
    g_string_append_printf(out, "  layout boxes %d\n",
                           box_count_walk(browser->layout));
    g_string_append_printf(out, "  page size   %d x %d px\n", pw, ph);

    g_string_append(out, "\nLayout\n");
    g_string_append_printf(out, "  viewport    %d x %.0f px\n",
                           browser->vw, browser->vh);
    g_string_append_printf(out, "  last reflow %.2f ms\n",
                           browser->relayout_cost_us / 1000.0);
    g_string_append_printf(out, "  oscillation %d\n", browser->layout_osc);

    g_string_append_c(out, '\n');
    if (browser->js)
        ns_js_dump_stats(browser->js, out);

    g_string_append_c(out, '\n');
    perf_dump_threads(out);

    return g_string_free(out, FALSE);
}

int
ns_browser_render_image(ns_browser *browser, const char *path)
{
    if (!browser || !browser->layout || !path) return -1;

    browser_wait_images(browser);

    ns_paint_set_js(browser->js);
    ns_paint_set_anim(browser->anim);

    int rc;
    gsize len = strlen(path);
    if (len >= 4 && g_ascii_strcasecmp(path + len - 4, ".pdf") == 0)
        rc = ns_engine_write_pdf(browser->layout, path);
    else
        rc = ns_engine_write_png(browser->layout, path);

    ns_paint_set_anim(NULL);
    ns_paint_set_js(NULL);
    return rc;
}

unsigned char *
ns_browser_render_png(ns_browser *browser, double x, double y, double width,
                      double height, double scale, size_t *out_len,
                      int *out_width, int *out_height)
{
    if (out_len) *out_len = 0;
    if (!browser || !browser->layout || !out_len) return NULL;
    int page_w = 0, page_h = 0;
    if (ns_browser_page_size(browser, &page_w, &page_h) != 0) return NULL;
    if (!(x > 0)) x = 0;
    if (!(y > 0)) y = 0;
    if (!(width > 0)) width = (double)page_w - x;
    if (!(height > 0)) height = (double)page_h - y;
    if (!(width > 0) || !(height > 0)) return NULL;

    browser_wait_images(browser);

    ns_paint_set_js(browser->js);
    ns_paint_set_anim(browser->anim);
    GByteArray *png = ns_engine_png_bytes(browser->layout, x, y, width, height,
                                          scale, out_width, out_height);
    ns_paint_set_anim(NULL);
    ns_paint_set_js(NULL);
    if (!png) return NULL;

    unsigned char *out = malloc(png->len ? png->len : 1);
    if (out) {
        memcpy(out, png->data, png->len);
        *out_len = png->len;
    }
    g_byte_array_free(png, TRUE);
    return out;
}

void
ns_pdf_options_init(ns_pdf_options *options)
{
    if (!options) return;
    memset(options, 0, sizeof *options);
    options->margin_top = -1;
    options->margin_right = -1;
    options->margin_bottom = -1;
    options->margin_left = -1;
    options->scale = 1.0;
}

static void
browser_pdf_setup(const ns_pdf_options *o, ns_print_setup *setup)
{
    ns_print_setup_default(setup);
    if (o->width > 1 && o->height > 1) {
        setup->width = o->width;
        setup->height = o->height;
    }
    if (o->landscape && setup->height > setup->width) {
        double w = setup->width;
        setup->width = setup->height;
        setup->height = w;
    }
    if (o->margin_top >= 0) setup->margin_top = o->margin_top;
    if (o->margin_right >= 0) setup->margin_right = o->margin_right;
    if (o->margin_bottom >= 0) setup->margin_bottom = o->margin_bottom;
    if (o->margin_left >= 0) setup->margin_left = o->margin_left;
}

static gboolean
browser_pdf_layout(ns_browser *browser, const ns_print_setup *setup,
                   double scale)
{
    double w = (setup->width - setup->margin_left - setup->margin_right) / scale;
    double h = (setup->height - setup->margin_top - setup->margin_bottom) / scale;
    if (!(w >= 1) || !(h >= 1)) return FALSE;
    gboolean changed = (int)w != browser->vw || h != browser->vh;
    browser->vw = (int)w;
    browser->vh = h;
    return changed;
}

static void
browser_pdf_lay_out(ns_browser *browser, const ns_pdf_options *o,
                    ns_print_setup *setup, double scale)
{
    if (!o->screen_media) ns_css_set_print_media(TRUE);
    browser_pdf_layout(browser, setup, scale);
    browser_relayout(browser);
    const ns_css_page_rule *rule =
        o->ignore_css_page_size ? NULL : ns_render_page_rule();
    if (rule) {
        ns_print_setup_apply_page_rule(setup, rule);
        if (browser_pdf_layout(browser, setup, scale))
            browser_relayout(browser);
    }
    browser_wait_images(browser);
}

static unsigned char *
browser_take_bytes(GByteArray *bytes, size_t *out_len)
{
    if (!bytes) return NULL;
    unsigned char *out = malloc(bytes->len ? bytes->len : 1);
    if (out) {
        memcpy(out, bytes->data, bytes->len);
        *out_len = bytes->len;
    }
    g_byte_array_free(bytes, TRUE);
    return out;
}

unsigned char *
ns_browser_render_pdf(ns_browser *browser, const ns_pdf_options *options,
                      size_t *out_len, int *out_pages)
{
    if (out_len) *out_len = 0;
    if (out_pages) *out_pages = 0;
    if (!browser || !browser->doc || !out_len) return NULL;
    ns_pdf_options defaults;
    ns_pdf_options_init(&defaults);
    const ns_pdf_options *o = options ? options : &defaults;
    double scale = o->scale >= 0.1 && o->scale <= 10 ? o->scale : 1.0;

    free(ns_browser_eval(browser, "window.dispatchEvent(new Event('beforeprint'))"));
    browser_wait_images(browser);

    ns_print_setup setup;
    browser_pdf_setup(o, &setup);
    int saved_vw = browser->vw;
    double saved_vh = browser->vh;

    browser_pdf_lay_out(browser, o, &setup, scale);

    char *title = o->title ? NULL : ns_browser_title(browser);
    char *url = ns_browser_url(browser);
    ns_engine_pdf job = {
        .content_scale = scale,
        .title = o->title ? o->title : title,
        .author = o->author,
        .creation_date = o->creation_date,
        .url = url,
        .page_ranges = o->page_ranges,
        .header = { o->header_left, o->header_center, o->header_right },
        .footer = { o->footer_left, o->footer_center, o->footer_right },
    };
    GByteArray *pdf = NULL;
    if (browser->layout) {
        ns_paint_set_js(browser->js);
        ns_paint_set_anim(browser->anim);
        pdf = ns_engine_pdf_bytes(browser->layout, &setup, &job, out_pages);
        ns_paint_set_anim(NULL);
        ns_paint_set_js(NULL);
    }
    free(title);
    free(url);

    ns_css_set_print_media(FALSE);
    browser->vw = saved_vw;
    browser->vh = saved_vh;
    browser_relayout(browser);
    free(ns_browser_eval(browser, "window.dispatchEvent(new Event('afterprint'))"));

    return browser_take_bytes(pdf, out_len);
}

GPtrArray *
ns_browser_print_pages(ns_browser *browser, ns_print_setup *out_setup)
{
    if (!browser || !browser->doc || !out_setup) return NULL;

    browser_wait_images(browser);

    ns_print_setup setup;
    ns_print_setup_default(&setup);

    int saved_vw = browser->vw;
    double saved_vh = browser->vh;

    ns_css_set_print_media(TRUE);
    browser->vw = (int)(setup.width - setup.margin_left - setup.margin_right);
    browser->vh = setup.height - setup.margin_top - setup.margin_bottom;
    browser_relayout(browser);

    const ns_css_page_rule *rule = ns_render_page_rule();
    if (rule) {
        ns_print_setup_apply_page_rule(&setup, rule);
        int w = (int)(setup.width - setup.margin_left - setup.margin_right);
        if (w > 0 && w != browser->vw) {
            browser->vw = w;
            browser->vh = setup.height - setup.margin_top - setup.margin_bottom;
            browser_relayout(browser);
        }
    }

    ns_paint_set_js(browser->js);
    ns_paint_set_anim(browser->anim);
    GPtrArray *pages = ns_engine_print_recordings(browser->layout, &setup);
    ns_paint_set_anim(NULL);
    ns_paint_set_js(NULL);

    ns_css_set_print_media(FALSE);
    browser->vw = saved_vw;
    browser->vh = saved_vh;
    browser_relayout(browser);

    *out_setup = setup;
    return pages;
}

static gboolean
box_style_moves_on_screen(const ns_style *st)
{
    if (!st) return FALSE;
    const char *pos = ns_style_keyword(st, NS_CSS_POSITION);
    if (pos && (g_ascii_strcasecmp(pos, "fixed") == 0 ||
                g_ascii_strcasecmp(pos, "sticky") == 0))
        return TRUE;
    const ns_css_prop moving[] = { NS_CSS_TRANSFORM, NS_CSS_TRANSLATE,
                                   NS_CSS_ROTATE, NS_CSS_SCALE };
    for (size_t i = 0; i < G_N_ELEMENTS(moving); i++) {
        const ns_css_value *v = st->values[moving[i]];
        if (v && !ns_css_keyword_is(v, "none")) return TRUE;
    }
    return FALSE;
}

static gboolean
box_page_position_uncertain(const ns_box *b)
{
    for (const ns_box *a = b; a; a = a->parent) {
        if (a->parent && a->scrolls) return TRUE;
        if (ns_box_is_fixed(a) || box_style_moves_on_screen(a->style))
            return TRUE;
    }
    return FALSE;
}

typedef struct {
    GHashTable *advanced;
    GHashTable *found;
    ns_js      *js;
    double      x0, y0, x1, y1;
    gboolean    visible;
} image_onscreen_scan;

static void
image_onscreen_note(image_onscreen_scan *scan, const ns_box *b,
                    const void *img)
{
    if (!img || !g_hash_table_contains(scan->advanced, img)) return;
    g_hash_table_add(scan->found, (gpointer)img);
    if (box_page_position_uncertain(b)) {
        scan->visible = TRUE;
        return;
    }
    double x = b->x + b->margin.left, y = b->y + b->margin.top;
    double w = b->content_width + b->padding.left + b->padding.right +
               b->border.left + b->border.right;
    double h = b->content_height + b->padding.top + b->padding.bottom +
               b->border.top + b->border.bottom;
    if (x <= scan->x1 && x + w >= scan->x0 && y <= scan->y1 && y + h >= scan->y0)
        scan->visible = TRUE;
}

static void
image_onscreen_note_list(image_onscreen_scan *scan, const ns_box *b,
                         const GPtrArray *images)
{
    if (!images) return;
    for (guint i = 0; i < images->len && !scan->visible; i++)
        image_onscreen_note(scan, b, g_ptr_array_index(images, i));
}

static void
image_onscreen_walk(image_onscreen_scan *scan, const ns_box *b, int depth)
{
    if (!b || scan->visible || depth > 4096) return;
    if (b->dom && scan->js && ns_node_is_tag(b->dom, NS_TAG_IMG))
        image_onscreen_note(scan, b, ns_js_image_for_node(scan->js, b->dom));
    const ns_box_media *m = b->media;
    if (m) {
        image_onscreen_note(scan, b, m->image);
        image_onscreen_note(scan, b, m->bg_image);
        image_onscreen_note(scan, b, m->marker_image);
        image_onscreen_note(scan, b, m->border_image);
        image_onscreen_note(scan, b, m->mask_image);
        image_onscreen_note_list(scan, b, m->bg_layer_images);
        image_onscreen_note_list(scan, b, m->svg_images);
    }
    for (const ns_box *c = b->first_child; c; c = c->next_sibling)
        image_onscreen_walk(scan, c, depth + 1);
    if (b->inline_atomics)
        for (guint i = 0; i < b->inline_atomics->len; i++)
            image_onscreen_walk(scan,
                g_array_index(b->inline_atomics, ns_inline_atomic, i).box,
                depth + 1);
}

static gboolean
browser_advanced_images_onscreen(ns_browser *b, GHashTable *advanced)
{
    if (g_hash_table_size(advanced) == 0) return FALSE;
    if (!b->layout) return TRUE;
    double view_h = b->cur_viewport_h > 0.0 ? b->cur_viewport_h : b->vh;
    image_onscreen_scan scan = {
        .advanced = advanced,
        .found = g_hash_table_new(g_direct_hash, g_direct_equal),
        .js = b->js,
        .x0 = b->cur_scroll_x - b->vw, .x1 = b->cur_scroll_x + 2.0 * b->vw,
        .y0 = b->cur_scroll_y - view_h, .y1 = b->cur_scroll_y + 2.0 * view_h,
    };
    image_onscreen_walk(&scan, b->layout, 0);
    gboolean visible = scan.visible ||
        g_hash_table_size(scan.found) < g_hash_table_size(advanced);
    g_hash_table_destroy(scan.found);
    return visible;
}

typedef struct {
    ns_browser *b;
    GHashTable *nodes;
    GHashTable *videos;
    GHashTable *found;
    double      y0, y1;
    gboolean    in_range;
} anim_near_scan;

#define NS_NEAR_RECHECK_US (G_USEC_PER_SEC / 2)

typedef struct {
    ns_mat4  to_page;
    double   reach;
    gboolean moved;
    gboolean uncertain;
} anim_near_state;

static void G_GNUC_NO_INLINE
anim_near_apply_transform(const anim_near_scan *scan, const ns_box *b,
                          double x, double y, double w, double h,
                          anim_near_state *st)
{
    static const ns_css_prop longhands[] = {
        NS_CSS_TRANSLATE, NS_CSS_ROTATE, NS_CSS_SCALE,
    };
    gconstpointer key = ns_anim_box_key(b);
    const ns_css_transform *live = ns_anim_get_transform(scan->b->anim, key);
    ns_style style;
    ns_box shown;
    const ns_box *source = b;
    for (guint i = 0; b->style && i < G_N_ELEMENTS(longhands); i++) {
        const ns_css_value *v =
            ns_anim_live_value(scan->b->anim, key, longhands[i]);
        if (!v) continue;
        if (source == b) {
            style = *b->style;
            shown = *b;
            shown.style = &style;
            source = &shown;
        }
        style.values[longhands[i]] = (ns_css_value *)v;
    }
    if (!live && !ns_box_has_transform_values(source)) return;
    if (b->style && b->style->values[NS_CSS_OFFSET_PATH]) st->uncertain = TRUE;
    ns_css_transform eff;
    eff.n_ops = 0;
    ns_box_effective_transform(source, live, &eff);
    if (eff.n_ops == 0) return;
    ns_mat4 tm;
    ns_css_transform_to_mat4(&eff, w, h, &tm);
    if (!ns_mat4_is_affine2d(&tm)) {
        st->uncertain = TRUE;
        return;
    }
    double ox = x + w / 2.0, oy = y + h / 2.0;
    const ns_css_value *origin =
        b->style ? b->style->values[NS_CSS_TRANSFORM_ORIGIN] : NULL;
    if (origin && origin->kind == NS_CSS_V_TRANSFORM &&
        origin->u.transform->n_ops > 0) {
        const ns_css_transform_op *o = &origin->u.transform->ops[0];
        ox = x + (o->a_is_percent ? o->a / 100.0 * w : o->a);
        oy = y + (o->b_is_percent ? o->b / 100.0 * h : o->b);
    }
    ns_mat4_translate(&st->to_page, ox, oy, 0);
    ns_mat4_multiply(&st->to_page, &tm, &st->to_page);
    ns_mat4_translate(&st->to_page, -ox, -oy, 0);
}

static gboolean
anim_near_in_page_space(const anim_near_state *st)
{
    ns_mat4 identity;
    ns_mat4_identity(&identity);
    return memcmp(&identity, &st->to_page, sizeof(identity)) == 0;
}

static gboolean
anim_near_rect(const anim_near_scan *scan, const anim_near_state *st,
               double x, double y, double w, double h)
{
    double top = INFINITY, bottom = -INFINITY;
    for (int i = 0; i < 4; i++) {
        double px, py, pz, pw;
        ns_mat4_apply(&st->to_page, i & 1 ? x + w : x, i & 2 ? y + h : y, 0,
                      &px, &py, &pz, &pw);
        if (!isfinite(py)) return TRUE;
        top = MIN(top, py);
        bottom = MAX(bottom, py);
    }
    return top - st->reach <= scan->y1 && bottom + st->reach >= scan->y0;
}

static double
style_shadow_reach(const ns_style *style, int prop)
{
    const ns_css_value *v = style ? style->values[prop] : NULL;
    if (!v || v->kind != NS_CSS_V_SHADOW || !v->u.shadow) return 0.0;
    double reach = 0.0;
    for (int i = 0; i < v->u.shadow->n; i++) {
        const ns_css_shadow *s = &v->u.shadow->s[i];
        for (int k = 0; k < 4; k++)
            if (s->em[k] != 0.0 || s->rem[k] != 0.0) return INFINITY;
        reach = MAX(reach, fabs(s->x) + fabs(s->y) + 2.0 * fabs(s->blur) +
                           fabs(s->spread));
    }
    return reach;
}

static double
style_filter_reach(const ns_style *style)
{
    const ns_css_value *v = style ? style->values[NS_CSS_FILTER] : NULL;
    if (!v || v->kind != NS_CSS_V_KEYWORD || !v->u.keyword) return 0.0;
    if (strstr(v->u.keyword, "url(")) return INFINITY;
    double reach = 0.0;
    for (const char *p = v->u.keyword; *p;) {
        char *end;
        double n = g_ascii_isdigit(*p) ? g_ascii_strtod(p, &end) : 0.0;
        if (g_ascii_isdigit(*p)) {
            if (g_ascii_strncasecmp(end, "em", 2) == 0 ||
                g_ascii_strncasecmp(end, "rem", 3) == 0)
                n *= 100.0;
            reach += 3.0 * n;
            p = end;
        } else {
            p++;
        }
    }
    return reach;
}

static gboolean
anim_near_escaped_parent_moves(const anim_near_scan *scan, const ns_box *b)
{
    if (!scan->nodes || !b->dom || !b->parent) return FALSE;
    for (const ns_node *n = ns_layout_flat_parent(b->dom);
         n && n != b->parent->dom; n = ns_layout_flat_parent(n))
        if (g_hash_table_contains(scan->nodes, n)) return TRUE;
    return FALSE;
}

static void
anim_near_walk(anim_near_scan *scan, const ns_box *b, anim_near_state st,
               int depth)
{
    if (!b || scan->in_range) return;
    if (depth > 4096) {
        scan->in_range = TRUE;
        return;
    }
    gconstpointer key = ns_anim_box_key(b);
    gpointer video = b->media ? b->media->video : NULL;
    if (video && scan->videos && g_hash_table_contains(scan->videos, video)) {
        g_hash_table_add(scan->found, video);
        st.moved = TRUE;
    }
    if (key && scan->nodes && g_hash_table_contains(scan->nodes, key)) {
        g_hash_table_add(scan->found, (gpointer)key);
        st.moved = TRUE;
        if (!b->parent || ns_node_is_tag(b->dom, NS_TAG_HTML) ||
            ns_node_is_tag(b->dom, NS_TAG_BODY))
            st.uncertain = TRUE;
    }
    const char *pos = b->style ? ns_style_keyword(b->style, NS_CSS_POSITION)
                               : NULL;
    if (pos && g_ascii_strcasecmp(pos, "sticky") == 0) st.uncertain = TRUE;
    if (ns_box_is_fixed(b)) {
        if (anim_near_in_page_space(&st) && !ns_box_in_frame(b))
            ns_mat4_translate(&st.to_page, scan->b->cur_scroll_x,
                              scan->b->cur_scroll_y, 0);
        else
            st.uncertain = TRUE;
    }
    if (!st.moved && pos &&
        (ns_box_is_fixed(b) || g_ascii_strcasecmp(pos, "absolute") == 0))
        st.moved = anim_near_escaped_parent_moves(scan, b);
    double x = b->x + b->margin.left, y = b->y + b->margin.top;
    double w = b->content_width + b->padding.left + b->padding.right +
               b->border.left + b->border.right;
    double h = b->content_height + b->padding.top + b->padding.bottom +
               b->border.top + b->border.bottom;
    anim_near_apply_transform(scan, b, x, y, w, h, &st);
    double page_scale = fabs(st.to_page.m[4]) + fabs(st.to_page.m[5]);
    double filter_reach = style_filter_reach(b->style);
    if (isinf(filter_reach)) st.uncertain = TRUE;
    else st.reach += page_scale * filter_reach;
    double inherited_reach = st.reach;
    double shadow_reach = MAX(style_shadow_reach(b->style, NS_CSS_BOX_SHADOW),
                              style_shadow_reach(b->style, NS_CSS_TEXT_SHADOW));
    if (isinf(shadow_reach)) st.uncertain = TRUE;
    else st.reach += page_scale * shadow_reach;
    if (st.moved &&
        (st.uncertain || (b->text && fabs(st.to_page.m[4]) > 1e-9) ||
         anim_near_rect(scan, &st, x, y, w, h))) {
        scan->in_range = TRUE;
        return;
    }
    st.reach = inherited_reach;
    if (b->column_sets) st.uncertain = TRUE;
    double scroll_x, scroll_y;
    if (ns_paint_box_scroll_offset(b, &scroll_x, &scroll_y))
        ns_mat4_translate(&st.to_page, -scroll_x, -scroll_y, 0);
    for (const ns_box *c = b->first_child; c; c = c->next_sibling)
        anim_near_walk(scan, c, st, depth + 1);
    for (guint i = 0; b->inline_atomics && i < b->inline_atomics->len; i++) {
        const ns_inline_atomic *at =
            &g_array_index(b->inline_atomics, ns_inline_atomic, i);
        if (!at->box) continue;
        anim_near_state inner = st;
        ns_mat4_translate(&inner.to_page,
                          b->x + at->owner_offset_x + at->box->rel_dx - at->box->x,
                          b->y + at->owner_offset_y + at->box->rel_dy - at->box->y,
                          0);
        anim_near_walk(scan, at->box, inner, depth + 1);
    }
}

static gboolean
browser_boxes_near(ns_browser *b, GHashTable *nodes, GHashTable *videos)
{
    if (!b->layout) return TRUE;
    double view_h = b->cur_viewport_h > 0.0 ? b->cur_viewport_h : b->vh;
    anim_near_scan scan = {
        .b = b,
        .nodes = nodes,
        .videos = videos,
        .found = g_hash_table_new(g_direct_hash, g_direct_equal),
        .y0 = b->cur_scroll_y - 2.0 * view_h,
        .y1 = b->cur_scroll_y + 3.0 * view_h,
    };
    anim_near_state st = { .moved = FALSE };
    ns_mat4_identity(&st.to_page);
    anim_near_walk(&scan, b->layout, st, 0);
    gboolean in_range = scan.in_range || g_hash_table_size(scan.found) <
                                     g_hash_table_size(nodes ? nodes : videos);
    g_hash_table_destroy(scan.found);
    return in_range;
}

static gboolean
browser_deferred_anims_near(ns_browser *b)
{
    GHashTableIter it;
    gpointer key;
    g_hash_table_iter_init(&it, b->anim_gate.deferred);
    while (g_hash_table_iter_next(&it, &key, NULL))
        if (!ns_anim_keeps_flow(b->anim, key)) return TRUE;
    return browser_boxes_near(b, b->anim_gate.deferred, NULL) ||
        (b->anim_deferred_layout &&
         ns_js_observes_intersection_within(b->js, b->anim_gate.deferred));
}

static gboolean
browser_deferred_videos_near(ns_browser *b)
{
    return browser_boxes_near(b, NULL, b->video_gate.deferred);
}

static gboolean
near_gate_up_to_date(const near_gate *g, const ns_browser *b)
{
    return g_hash_table_size(g->deferred) == 0 ||
           (g->checked_seq == b->layout_seq &&
            g->checked_scroll_y == b->cur_scroll_y);
}

static gboolean
near_gate_opens(near_gate *g, ns_browser *b, gint64 now,
                gboolean (*deferred_near)(ns_browser *))
{
    gboolean scrolled = g->checked_scroll_y != b->cur_scroll_y;
    gboolean still_near = g->was_near && !scrolled &&
                          g->checked_seq == b->layout_seq &&
                          now - g->checked_us < NS_NEAR_RECHECK_US;
    if (!still_near) g->checked_us = now;
    gboolean in_range = still_near || deferred_near(b);
    gboolean opens = in_range || g->was_near || scrolled;
    g->was_near = in_range;
    g->checked_seq = b->layout_seq;
    g->checked_scroll_y = b->cur_scroll_y;
    if (opens) g_hash_table_remove_all(g->deferred);
    return opens;
}

static gboolean
browser_tick_anim(ns_browser *b, gint64 now)
{
    if (!b->anim) return FALSE;
    if (ns_anim_tick_changed(b->anim, now, b->anim_gate.deferred)) {
        browser_note_anim_tick(b);
        b->anim_deferred_layout |= ns_anim_needs_layout(b->anim);
    } else if (g_hash_table_size(b->anim_gate.deferred) == 0 ||
               (!b->anim_deferred_layout &&
                near_gate_up_to_date(&b->anim_gate, b))) {
        return FALSE;
    }
    if (!near_gate_opens(&b->anim_gate, b, now, browser_deferred_anims_near))
        return FALSE;
    if (b->anim_deferred_layout) b->dirty = TRUE;
    b->anim_deferred_layout = FALSE;
    return TRUE;
}

static gboolean
browser_tick_videos(ns_browser *b, gint64 now)
{
    if (!ns_video_cache_tick(b->videos, now, b->video_gate.deferred) &&
        near_gate_up_to_date(&b->video_gate, b))
        return FALSE;
    return near_gate_opens(&b->video_gate, b, now,
                           browser_deferred_videos_near);
}

static gboolean
browser_tick_images(ns_browser *b, gint64 now)
{
    GHashTable *advanced = g_hash_table_new(g_direct_hash, g_direct_equal);
    gboolean changed = ns_image_cache_tick_frames(b->images, now, advanced) &&
                       browser_advanced_images_onscreen(b, advanced);
    g_hash_table_destroy(advanced);
    return changed;
}

int
ns_browser_tick(ns_browser *browser, int budget_ms)
{
    if (!browser) return -1;
    if (budget_ms < 0) budget_ms = 0;

    if (browser->refresh_due_us && !browser->pending_nav &&
        g_get_monotonic_time() >= browser->refresh_due_us) {
        browser->refresh_due_us = 0;
        browser->pending_nav = browser->refresh_url;
        g_clear_pointer(&browser->pending_nav_initiator, g_free);
        browser->refresh_url = NULL;
    }

    gint64 deadline = g_get_monotonic_time() + (gint64)budget_ms * 1000;
    gboolean changed = FALSE;
    gboolean video_changed = FALSE;
    gboolean other_changed = FALSE;
    int guard = 0;
    if (browser->js &&
        !browser->pending_scroll &&
        (fabs(browser->cur_scroll_x - browser->js_scroll_x) > 0.5 ||
         fabs(browser->cur_scroll_y - browser->js_scroll_y) > 0.5)) {
        browser->js_scroll_x = browser->cur_scroll_x;
        browser->js_scroll_y = browser->cur_scroll_y;
        ns_js_note_viewport_scroll(browser->js, browser->cur_scroll_x,
                                   browser->cur_scroll_y);
    }
    if (browser->hover_restyle_pending) {
        gint64 now = g_get_monotonic_time();
        gint64 min_gap = browser->relayout_cost_us * 2;
        if (min_gap < 60000) min_gap = 60000;
        if (now - browser->hover_relayout_us >= min_gap) {
            browser->hover_restyle_pending = FALSE;
            browser->hover_relayout_us = now;
            browser_relayout(browser);
            browser->dirty = FALSE;
            changed = TRUE;
        }
    }
    changed |= browser_sync_scroll_timelines(browser);
    for (;;) {
        gint64 now = g_get_monotonic_time();
        if (browser->images && browser_tick_images(browser, now)) {
            changed = TRUE;
            other_changed = TRUE;
        }
        if (browser->videos && browser->layout) {
            if (browser->videos_noted_seq != browser->layout_seq) {
                ns_video_cache_discover(browser->videos, browser->layout,
                                        browser->doc, now);
                ns_video_cache_note_layout(browser->videos, browser->layout);
                browser->videos_noted_seq = browser->layout_seq;
            }
            if (browser_tick_videos(browser, now)) {
                changed = TRUE;
                video_changed = TRUE;
            }
        }
        if (browser_tick_anim(browser, now)) {
            changed = TRUE;
            other_changed = TRUE;
        }
        if (browser_tick_smil(browser, now)) {
            changed = TRUE;
            other_changed = TRUE;
        }
        if (browser->anim && browser->js)
            ns_js_dispatch_anim_events(browser->js, browser->anim);
        if (browser->js && ns_js_run_animation_frame(browser->js)) {
            changed = TRUE;
            other_changed = TRUE;
        }
        ns_js_hold_animation_frames(browser->js, TRUE);

        gboolean did_iter = FALSE;
        int it = 0;
        while (g_main_context_pending(NULL) && it++ < 64 &&
               g_get_monotonic_time() < deadline) {
            g_main_context_iteration(NULL, FALSE);
            did_iter = TRUE;
        }

        if (!did_iter) break;
        if (++guard >= 4096) break;
        if (g_get_monotonic_time() >= deadline) break;
    }
    ns_js_hold_animation_frames(browser->js, FALSE);
    if (browser->svg_external_seen != ns_svg_external_generation()) {
        browser->svg_external_seen = ns_svg_external_generation();
        changed = TRUE;
        other_changed = TRUE;
    }
    changed |= browser_sync_scroll_timelines(browser);
    if (browser->js && ns_js_consume_mutated(browser->js))
        browser->dirty = TRUE;
    if (browser_transform_catchup_due(browser))
        browser->dirty = TRUE;
    browser_use_arrived_fonts(browser, g_get_monotonic_time());
    if (browser->dirty && browser_mutation_relayout_due(browser)) {
        if (browser_relayout_from_mutation(browser)) {
            changed = TRUE;
            other_changed = TRUE;
            browser->dirty = FALSE;
            if (browser->videos && browser->layout) {
                ns_video_cache_discover(browser->videos, browser->layout,
                                        browser->doc, g_get_monotonic_time());
                ns_video_cache_note_layout(browser->videos, browser->layout);
            }
        }
    }
    browser_follow_scroll_anchor(browser);
    if (browser->pending_scroll) changed = TRUE;
    if (browser->repaint_requested) {
        browser->repaint_requested = FALSE;
        changed = TRUE;
    }
    (void)video_changed;
    (void)other_changed;
    if (!changed && browser->videos &&
        ns_video_cache_waiting_growth(browser->videos))
        changed = TRUE;
    return changed ? 1 : 0;
}

void
ns_browser_set_page_hidden(ns_browser *browser, int hidden)
{
    if (browser) ns_js_set_page_hidden(browser->js, hidden != 0);
}

int
ns_browser_animating(ns_browser *browser)
{
    if (!browser) return 0;
    if (browser->dirty) return 1;
    if (browser->hover_restyle_pending) return 1;
    if (browser->repaint_requested) return 1;
    if (browser->refresh_due_us || browser->refresh_url) return 1;
    if (browser_images_outstanding(browser) > 0) return 1;
    if (browser->js && ns_js_has_pending_animation_frame(browser->js))
        return 1;
    if (browser->js && ns_js_needs_tick(browser->js))
        return 1;
    if (browser->anim && ns_anim_has_active(browser->anim))
        return 1;
    if (ns_smil_has_active(browser->smil))
        return 1;
    if (ns_paint_svg_images_animating(g_get_monotonic_time()))
        return 1;
    if (browser->images && ns_image_cache_animating(browser->images))
        return 1;
    if (browser->videos && ns_video_cache_animating(browser->videos))
        return 1;
    if (ns_svg_external_pending() > 0)
        return 1;
    if (browser_fonts_outstanding(browser))
        return 1;
    return 0;
}

static gboolean
browser_needs_frame_tick(ns_browser *browser)
{
    return browser->dirty || browser->hover_restyle_pending ||
           browser->repaint_requested ||
           (browser->refresh_url && !browser->refresh_due_us) ||
           browser_images_outstanding(browser) > 0 ||
           (browser->js && ns_js_needs_frame_tick(browser->js)) ||
           (browser->anim && ns_anim_needs_frames(browser->anim)) ||
           ns_smil_has_active(browser->smil) ||
           ns_paint_svg_images_animating(g_get_monotonic_time()) ||
           (browser->videos && ns_video_cache_animating(browser->videos)) ||
           ns_svg_external_pending() > 0 || browser_fonts_outstanding(browser);
}

static int
browser_main_context_timeout_ms(void)
{
    GMainContext *ctx = g_main_context_default();
    if (!g_main_context_acquire(ctx)) return 0;
    int max_priority = G_PRIORITY_DEFAULT;
    int timeout = 0;
    if (!g_main_context_prepare(ctx, &max_priority)) {
        GPollFD fds[32];
        g_main_context_query(ctx, max_priority, &timeout, fds,
                             G_N_ELEMENTS(fds));
    }
    g_main_context_release(ctx);
    return timeout;
}

static gint64
browser_earliest(gint64 a, gint64 b)
{
    if (a < 0) return b;
    if (b < 0) return a;
    return a < b ? a : b;
}

int
ns_browser_wake_ms(ns_browser *browser)
{
    if (!browser || !ns_browser_animating(browser)) return -1;
    if (browser_needs_frame_tick(browser)) return 0;
    gint64 now = g_get_monotonic_time();
    gint64 due = browser->refresh_due_us > 0 ? browser->refresh_due_us : -1;
    if (browser->images)
        due = browser_earliest(due,
                               ns_image_cache_next_frame_us(browser->images,
                                                            now));
    if (browser->anim)
        due = browser_earliest(due, ns_anim_next_due_us(browser->anim, now));
    int timeout = browser_main_context_timeout_ms();
    if (timeout >= 0)
        due = browser_earliest(due, now + (gint64)timeout * 1000);
    if (due <= now) return 0;
    gint64 ms = (due - now + 999) / 1000;
    return ms > G_MAXINT ? G_MAXINT : (int)ms;
}

int
ns_browser_set_viewport(ns_browser *browser, int css_width, double css_height)
{
    if (!browser || !browser->doc || css_width <= 0) return -1;
    if (css_height <= 0.0) css_height = (double)css_width * 0.75;
    if (css_width == browser->vw && css_height == browser->vh) return 0;
    browser->vw = css_width;
    browser->vh = css_height;
    ns_css_set_viewport((double)browser->vw, browser->vh);
    if (browser->js) {
        ns_js_sync_window_metrics(browser->js);
        ns_js_dispatch_resize(browser->js);
    }
    browser_damp_reset(browser);
    browser_relayout(browser);
    return 0;
}

int
ns_browser_set_device_pixel_ratio(ns_browser *browser, double dppx)
{
    if (!(dppx > 0)) return -1;
    ns_css_set_device_pixel_ratio(dppx);
    if (!browser || !browser->doc || browser->dppx == dppx) return 0;
    browser->dppx = dppx;
    ns_css_mark_subtree_dirty(browser->doc);
    if (browser->js) {
        ns_js_sync_window_metrics(browser->js);
        ns_js_reeval_media_queries(browser->js);
    }
    browser_relayout(browser);
    return 1;
}

void
ns_browser_window_action_applied(ns_browser *browser)
{
    if (browser && browser->js)
        ns_js_window_action_applied(browser->js);
}

int
ns_browser_page_size(ns_browser *browser, int *out_width, int *out_height)
{
    if (!browser || !browser->layout) return -1;
    if (browser->page_size_seq == browser->layout_seq &&
        browser->page_size_vw == browser->vw &&
        browser->page_size_vh == browser->vh) {
        if (out_width)  *out_width  = browser->page_size_w;
        if (out_height) *out_height = browser->page_size_h;
        return 0;
    }
    gboolean hide_x = root_axis_overflow_hidden(browser->layout,
                                                NS_CSS_OVERFLOW_X);
    gboolean hide_y = root_axis_overflow_hidden(browser->layout,
                                                NS_CSS_OVERFLOW_Y);
    double w = hide_x ? browser->vw : browser->layout->content_width;
    if (!(w > 0)) w = browser->vw;
    double bottom = hide_y ? browser->vh : browser->layout->content_height;
    if (!hide_y)
        bottom = ns_box_max_bottom(browser->layout, bottom);
    if (!(bottom > 0)) bottom = 0;
    int ypad = (!hide_y && bottom > browser->vh + 0.5) ? 32 : 0;
    browser->page_size_seq = browser->layout_seq;
    browser->page_size_vw = browser->vw;
    browser->page_size_vh = browser->vh;
    browser->page_size_w = (int)w;
    browser->page_size_h = (int)bottom + ypad;
    if (out_width)  *out_width  = browser->page_size_w;
    if (out_height) *out_height = browser->page_size_h;
    return 0;
}

int
ns_browser_render_rgba(ns_browser *browser, int scroll_x, int scroll_y,
                       int width, int height, double scale,
                       unsigned char *out, int stride)
{
    if (!browser || !browser->layout || !out) return -1;
    if (width <= 0 || height <= 0 || stride < width * 4) return -1;
    if (!(scale > 0)) scale = 1.0;

    browser->cur_scroll_x = (double)scroll_x;
    browser->cur_scroll_y = (double)scroll_y;
    browser->cur_viewport_h = (double)height / scale;
    browser_ensure_images(browser);
    if (browser->videos && browser->layout) {
        gint64 now = g_get_monotonic_time();
        ns_video_cache_discover(browser->videos, browser->layout,
                                browser->doc, now);
        ns_video_cache_note_layout(browser->videos, browser->layout);
    }

    cairo_surface_t *surf =
        cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    if (cairo_surface_status(surf) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surf);
        return -1;
    }
    cairo_t *cr = cairo_create(surf);
    cairo_set_tolerance(cr, scale > 0 ? 0.5 / scale : 0.5);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_FAST);
    cairo_rectangle(cr, 0, 0, width, height);
    cairo_clip(cr);
    cairo_scale(cr, scale, scale);
    cairo_translate(cr, -(double)scroll_x, -(double)scroll_y);

    browser_paint_begin(browser);
    const char *highlight = browser->search_query;
    if (ns_selection_has_range(&browser->selection))
        ns_paint_with_selection(cr, browser->layout, highlight,
                                &browser->selection);
    else
        ns_paint(cr, browser->layout, highlight);
    browser_paint_end();
    browser_paint_presented(browser);

    cairo_destroy(cr);
    cairo_surface_flush(surf);

    const unsigned char *src = cairo_image_surface_get_data(surf);
    int src_stride = cairo_image_surface_get_stride(surf);
    for (int y = 0; y < height; y++) {
        const unsigned char *srow = src + (size_t)y * src_stride;
        unsigned char *drow = out + (size_t)y * stride;
        for (int x = 0; x < width; x++) {
            uint32_t px;
            memcpy(&px, srow + x * 4, sizeof px);
            drow[x * 4 + 0] = (unsigned char)((px >> 16) & 0xFF);
            drow[x * 4 + 1] = (unsigned char)((px >> 8) & 0xFF);
            drow[x * 4 + 2] = (unsigned char)(px & 0xFF);
            drow[x * 4 + 3] = (unsigned char)((px >> 24) & 0xFF);
        }
    }
    cairo_surface_destroy(surf);
    return 0;
}

static const ns_style *
viewport_snap_style(ns_browser *browser)
{
    static const char *const sources[] = { "html", "body" };
    if (!browser->doc || !browser->styles) return NULL;
    for (gsize i = 0; i < G_N_ELEMENTS(sources); i++) {
        const ns_node *n = ns_node_find_first_element(browser->doc, sources[i]);
        const ns_style *s = n ? g_hash_table_lookup(browser->styles, n) : NULL;
        const char *type = s ? ns_style_keyword(s, NS_CSS_SCROLL_SNAP_TYPE)
                             : NULL;
        if (type && strcmp(type, "none") != 0) return s;
    }
    return NULL;
}

int
ns_browser_snap_document(ns_browser *browser, double viewport_w,
                         double viewport_h, int prev_x, int prev_y,
                         int *scroll_x, int *scroll_y)
{
    if (!browser || !browser->layout || !scroll_x || !scroll_y) return 0;
    const ns_style *s = viewport_snap_style(browser);
    if (!s) return 0;

    int page_w = 0, page_h = 0;
    if (ns_browser_page_size(browser, &page_w, &page_h) != 0) return 0;
    double max_x = page_w - viewport_w;
    double max_y = page_h - viewport_h;
    if (max_x < 0) max_x = 0;
    if (max_y < 0) max_y = 0;

    double x = *scroll_x, y = *scroll_y;
    if (!ns_box_scroll_snap_viewport(browser->layout, s, viewport_w, viewport_h,
                                     max_x, max_y, prev_x, prev_y, &x, &y))
        return 0;

    int nx = (int)(x + 0.5), ny = (int)(y + 0.5);
    if (nx == *scroll_x && ny == *scroll_y) return 0;
    *scroll_x = nx;
    *scroll_y = ny;
    return 1;
}

static void
browser_note_viewport(ns_browser *browser, int scroll_x, int scroll_y,
                      int height, double scale)
{
    browser->cur_scroll_x = (double)scroll_x;
    browser->cur_scroll_y = (double)scroll_y;
    browser->cur_viewport_h = (double)height / scale;
    ns_box_set_hit_viewport(browser->cur_scroll_x, browser->cur_scroll_y);
    browser_sync_scroll_timelines(browser);
    browser_ensure_images(browser);
    if (browser->videos && browser->layout) {
        gint64 now = g_get_monotonic_time();
        ns_video_cache_discover(browser->videos, browser->layout,
                                browser->doc, now);
        ns_video_cache_note_layout(browser->videos, browser->layout);
    }
}

static cairo_t *
browser_paint_context(unsigned char *out, int width, int height, int stride,
                      double scale)
{
    cairo_surface_t *surf =
        cairo_image_surface_create_for_data(out, CAIRO_FORMAT_ARGB32,
                                            width, height, stride);
    if (cairo_surface_status(surf) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surf);
        return NULL;
    }
    cairo_t *cr = cairo_create(surf);
    cairo_surface_destroy(surf);
    cairo_set_tolerance(cr, scale > 0 ? 0.5 / scale : 0.5);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_FAST);
    cairo_rectangle(cr, 0, 0, width, height);
    cairo_clip(cr);
    return cr;
}

static void
browser_paint_context_done(cairo_t *cr)
{
    cairo_surface_t *surf = cairo_surface_reference(cairo_get_target(cr));
    cairo_destroy(cr);
    cairo_surface_flush(surf);
    cairo_surface_destroy(surf);
}

static void
browser_paint_begin(ns_browser *browser)
{
    ns_paint_take_marks(NULL, NULL);
    ns_paint_set_js(browser->js);
    ns_paint_set_anim(browser->anim);
    ns_paint_set_search(browser->search_case, browser->search_active);
    ns_paint_set_caret_visible(browser->caret_paint_visible);
}

static void
browser_paint_end(void)
{
    ns_paint_set_caret_visible(TRUE);
    ns_paint_set_search(FALSE, NULL);
    ns_paint_set_anim(NULL);
    ns_paint_set_js(NULL);
}

static void
browser_paint_presented(ns_browser *browser)
{
    gboolean painted, contentful;
    ns_paint_take_marks(&painted, &contentful);
    ns_js_note_paint(browser->js, painted, contentful);
}

static const ns_selection *
browser_paint_selection(ns_browser *browser)
{
    return ns_selection_has_range(&browser->selection) ? &browser->selection
                                                       : NULL;
}

static void
browser_dump_frame(cairo_surface_t *surf)
{
    const char *dump_dir = g_getenv("NS_FRAME_DUMP");
    if (!dump_dir) return;
    static int frame_no;
    if (frame_no % 30 == 0) {
        char *path = g_strdup_printf("%s/frame-%05d.png", dump_dir, frame_no);
        cairo_surface_write_to_png(surf, path);
        g_free(path);
    }
    frame_no++;
}

int
ns_browser_render_argb32(ns_browser *browser, int scroll_x, int scroll_y,
                         int width, int height, double scale,
                         unsigned char *out, int stride)
{
    if (!browser || !browser->layout || !out) return -1;
    if (width <= 0 || height <= 0 || stride < width * 4) return -1;
    if (!(scale > 0)) scale = 1.0;

    browser_note_viewport(browser, scroll_x, scroll_y, height, scale);
    cairo_t *cr = browser_paint_context(out, width, height, stride, scale);
    if (!cr) return -1;
    cairo_scale(cr, scale, scale);
    cairo_translate(cr, -(double)scroll_x, -(double)scroll_y);

    browser_paint_begin(browser);
    NS_TRACE_RENDER_BEGIN(paint);
    const ns_selection *sel = browser_paint_selection(browser);
    if (sel)
        ns_paint_with_selection(cr, browser->layout, browser->search_query,
                                sel);
    else
        ns_paint(cr, browser->layout, browser->search_query);
    NS_TRACE_RENDER_END(paint, "width", width, "height", height);
    browser_paint_end();
    browser_paint_presented(browser);

    cairo_surface_t *surf = cairo_surface_reference(cairo_get_target(cr));
    browser_paint_context_done(cr);
    browser_dump_frame(surf);
    cairo_surface_destroy(surf);
    return 0;
}

void
ns_browser_note_viewport(ns_browser *browser, int scroll_x, int scroll_y,
                         int height, double scale)
{
    if (!browser || !browser->layout) return;
    browser_note_viewport(browser, scroll_x, scroll_y, height,
                          scale > 0 ? scale : 1.0);
}

int
ns_browser_layers_prepare(ns_browser *browser, int scroll_x, int scroll_y,
                          int width, int height, double scale,
                          ns_paint_layer_plan *plan)
{
    if (!browser || !browser->layout || !plan || width <= 0 || height <= 0)
        return -1;
    if (!(scale > 0)) scale = 1.0;
    browser_note_viewport(browser, scroll_x, scroll_y, height, scale);
    unsigned char *row = g_malloc((size_t)width * 4u);
    cairo_t *cr = browser_paint_context(row, width, 1, width * 4, scale);
    if (!cr) {
        g_free(row);
        return -1;
    }
    cairo_scale(cr, scale, scale);
    cairo_translate(cr, -(double)scroll_x, -(double)scroll_y);
    browser_paint_begin(browser);
    ns_paint_plan_layers(cr, browser->layout, plan);
    browser_paint_end();
    browser_paint_context_done(cr);
    g_free(row);
    return plan->dynamic ? -1 : 0;
}

typedef struct doc_tile_paint {
    unsigned char *const *bufs;
    cairo_t             **upper;
    gboolean             *used;
    int                   width, height, stride;
    int                   scroll_x, tile_y;
    double                scale;
} doc_tile_paint;

static void
doc_tile_transform(cairo_t *cr, const doc_tile_paint *p)
{
    cairo_translate(cr, 0, -(double)p->tile_y);
    cairo_scale(cr, p->scale, p->scale);
    cairo_translate(cr, -(double)p->scroll_x, 0);
}

static cairo_t *
doc_tile_upper(int index, gpointer data)
{
    doc_tile_paint *p = data;
    if (p->upper[index]) return p->upper[index];
    memset(p->bufs[index + 1], 0, (size_t)p->stride * (size_t)p->height);
    p->upper[index] = browser_paint_context(p->bufs[index + 1], p->width,
                                            p->height, p->stride, p->scale);
    if (p->upper[index]) doc_tile_transform(p->upper[index], p);
    p->used[index] = p->upper[index] != NULL;
    return p->upper[index];
}

static gboolean
layer_target_ok(const ns_browser *browser, const ns_paint_layer_plan *plan,
                int width, int height, int stride)
{
    return browser && browser->layout && plan && width > 0 && height > 0 &&
           stride >= width * 4;
}

int
ns_browser_render_doc_tile(ns_browser *browser,
                           const ns_paint_layer_plan *plan, int scroll_x,
                           int tile_y, int width, int height, double scale,
                           unsigned char *const *bufs, int stride,
                           gboolean *upper_used)
{
    if (!bufs || !layer_target_ok(browser, plan, width, height, stride))
        return -1;
    if (!(scale > 0)) scale = 1.0;
    int n_upper = (int)plan->vp->len;
    doc_tile_paint p = { bufs, g_new0(cairo_t *, MAX(n_upper, 1)),
                         upper_used, width, height, stride, scroll_x, tile_y,
                         scale };
    for (int i = 0; i < n_upper; i++) upper_used[i] = FALSE;
    cairo_t *cr = browser_paint_context(bufs[0], width, height, stride,
                                        scale);
    if (!cr) {
        g_free(p.upper);
        return -1;
    }
    doc_tile_transform(cr, &p);
    browser_paint_begin(browser);
    ns_paint_set_video_layer(ns_video_cache_layer_gen(browser->videos),
                             (double)tile_y);
    gboolean ok = ns_paint_doc_layers(cr, doc_tile_upper, &p, browser->layout,
                                      browser->search_query,
                                      browser_paint_selection(browser), plan);
    ns_paint_set_video_layer(0, 0);
    browser_paint_end();
    browser_paint_presented(browser);
    for (int i = 0; i < n_upper; i++)
        if (p.upper[i]) browser_paint_context_done(p.upper[i]);
    g_free(p.upper);
    browser_paint_context_done(cr);
    return ok ? 0 : -2;
}

void
ns_browser_set_video_layer_gen(ns_browser *browser, guint gen)
{
    if (browser) ns_video_cache_set_layer_gen(browser->videos, gen);
}

gboolean
ns_browser_video_layer_frames_pending(ns_browser *browser)
{
    return browser && ns_video_cache_layer_frames_pending(browser->videos);
}

typedef struct video_layer_visit {
    void   (*fn)(const ns_video_layer *layer, gpointer data);
    gpointer data;
} video_layer_visit;

static void
video_layer_visit_one(ns_video *v, gpointer data)
{
    video_layer_visit *visit = data;
    ns_video_layer layer = { .id = v->seq, .x = v->layer_x, .y = v->layer_y,
                             .w = v->layer_w, .h = v->layer_h,
                             .slot = v->layer_slot,
                             .sent_serial = &v->layer_sent_serial };
    layer.n_frames = ns_video_layer_frames(v, layer.frames,
                                           NS_VIDEO_LAYER_FRAMES);
    if (layer.n_frames > 0) visit->fn(&layer, visit->data);
}

void
ns_browser_foreach_video_layer(ns_browser *browser,
                               void (*fn)(const ns_video_layer *layer,
                                          gpointer data),
                               gpointer data)
{
    if (!browser || !fn) return;
    video_layer_visit visit = { fn, data };
    ns_video_cache_foreach_layered(browser->videos, video_layer_visit_one,
                                   &visit);
}

static const ns_paint_vp_capture *
plan_capture(const ns_paint_layer_plan *plan, int index)
{
    if (!plan || index < 0 || index >= (int)plan->vp->len) return NULL;
    return &g_array_index(plan->vp, ns_paint_vp_capture, index);
}

static double
browser_viewport_css_h(const ns_browser *browser)
{
    return browser->cur_viewport_h > 0 ? browser->cur_viewport_h
                                       : browser->vh;
}

static int
fixed_layer_info(const ns_box *box, double vh, ns_vp_layer_info *out)
{
    gboolean exact = ns_box_subtree_extent_y(box, &out->top, &out->bottom);
    out->top = exact ? MAX(out->top - NS_VP_LAYER_PAD, 0) : 0;
    out->bottom = exact ? MIN(out->bottom + NS_VP_LAYER_PAD, vh) : vh;
    if (out->bottom <= out->top) out->top = out->bottom = 0;
    return 0;
}

static int
sticky_layer_info(const ns_box *box, double vh, ns_vp_layer_info *out)
{
    gboolean exact = ns_box_subtree_extent_y(box, &out->top, &out->bottom);
    if (!ns_box_sticky_y_model(box, vh, &out->sticky)) return -1;
    double pad = exact ? NS_VP_LAYER_PAD : vh / 2;
    out->top -= pad;
    out->bottom += pad;
    return out->bottom - out->top <= vh * 4 ? 0 : -1;
}

int
ns_browser_vp_layer_info(ns_browser *browser, const ns_paint_layer_plan *plan,
                         int index, ns_vp_layer_info *out)
{
    memset(out, 0, sizeof *out);
    const ns_paint_vp_capture *cap = plan_capture(plan, index);
    if (!browser || !browser->layout || !cap) return -1;
    out->kind = cap->kind;
    out->clip_x0 = out->clip_y0 = -NS_VP_LAYER_UNCLIPPED;
    out->clip_x1 = out->clip_y1 = NS_VP_LAYER_UNCLIPPED;
    if (cap->clipped) {
        out->clip_x0 = MAX(cap->clip_x0, out->clip_x0);
        out->clip_y0 = MAX(cap->clip_y0, out->clip_y0);
        out->clip_x1 = MIN(cap->clip_x1, out->clip_x1);
        out->clip_y1 = MIN(cap->clip_y1, out->clip_y1);
    }
    double vh = browser_viewport_css_h(browser);
    return cap->kind == NS_PAINT_VP_STICKY
        ? sticky_layer_info(cap->box, vh, out)
        : fixed_layer_info(cap->box, vh, out);
}

static double
sticky_layer_x_offset(const ns_browser *browser, const ns_box *box,
                      double scroll_x, double scroll_y)
{
    double dx = 0, dy = 0;
    ns_box_sticky_offset(box, scroll_x, scroll_y, scroll_x + browser->vw,
                         scroll_y + browser_viewport_css_h(browser),
                         &dx, &dy);
    return dx;
}

int
ns_browser_render_vp_layer(ns_browser *browser,
                           const ns_paint_layer_plan *plan, int index,
                           int scroll_x, int scroll_y, int origin_y,
                           int width, int height, double scale,
                           unsigned char *out, int stride)
{
    const ns_paint_vp_capture *cap = plan_capture(plan, index);
    if (!out || !cap || !layer_target_ok(browser, plan, width, height, stride))
        return -1;
    if (!(scale > 0)) scale = 1.0;
    memset(out, 0, (size_t)stride * (size_t)height);
    cairo_t *cr = browser_paint_context(out, width, height, stride, scale);
    if (!cr) return -1;
    cairo_translate(cr, 0, -(double)origin_y);
    cairo_scale(cr, scale, scale);
    if (cap->kind == NS_PAINT_VP_STICKY)
        cairo_translate(cr, sticky_layer_x_offset(browser, cap->box, scroll_x,
                                                  scroll_y) - scroll_x, 0);
    else
        cairo_translate(cr, -(double)scroll_x, -(double)scroll_y);
    browser_paint_begin(browser);
    ns_paint_vp_layer(cr, browser->layout, cap, scroll_x, scroll_y,
                      browser->search_query, browser_paint_selection(browser));
    browser_paint_end();
    browser_paint_presented(browser);
    browser_paint_context_done(cr);
    return 0;
}

static gboolean
box_under_fixed(const ns_box *b)
{
    for (const ns_box *a = b; a; a = a->parent)
        if (ns_box_is_fixed(a)) return TRUE;
    return FALSE;
}

typedef struct scroller_walk {
    double vx, vy;
    GString *out;
    int left;
    ns_js *js;
    int wheel_left;
} scroller_walk;

static void
scroller_rect_emit(const ns_box *b, double ox, double oy, scroller_walk *w)
{
    gboolean fixed = box_under_fixed(b);
    double x = b->x + b->margin.left + b->border.left + ox;
    double y = b->y + b->margin.top + b->border.top + oy;
    double bw = b->content_width + b->padding.left + b->padding.right;
    double bh = b->content_height + b->padding.top + b->padding.bottom;
    if (fixed) {
        x -= w->vx;
        y -= w->vy;
    }
    if (!(bw > 0 && bh > 0 && isfinite(x) && isfinite(y))) return;
    int axes = (b->scroll_max_x > 0 ? 1 : 0) | (b->scroll_max_y > 0 ? 2 : 0);
    g_string_append_printf(w->out, "sr %d %d %d %d %d %d\n", (int)floor(x),
                           (int)floor(y), (int)ceil(bw), (int)ceil(bh), axes,
                           fixed ? 1 : 0);
    w->left--;
}

static void
wheel_rect_emit(const ns_box *b, double ox, double oy, scroller_walk *w)
{
    gboolean fixed = box_under_fixed(b);
    double x = b->x + b->margin.left + ox;
    double y = b->y + b->margin.top + oy;
    double bw = b->content_width + b->padding.left + b->padding.right +
                b->border.left + b->border.right;
    double bh = b->content_height + b->padding.top + b->padding.bottom +
                b->border.top + b->border.bottom;
    if (fixed) {
        x -= w->vx;
        y -= w->vy;
    }
    if (!(bw > 0 && bh > 0 && isfinite(x) && isfinite(y))) return;
    g_string_append_printf(w->out, "wr %d %d %d %d %d\n", (int)floor(x),
                           (int)floor(y), (int)ceil(bw), (int)ceil(bh),
                           fixed ? 1 : 0);
    w->wheel_left--;
}

static void
scroller_rects_walk(const ns_box *b, double ox, double oy, scroller_walk *w)
{
    if (!b || w->left <= 0) return;
    double hx = 0, hy = 0;
    ns_box_hit_offset(b, &hx, &hy);
    ox += hx;
    oy += hy;
    if (b->scrolls && (b->scroll_max_x > 0 || b->scroll_max_y > 0))
        scroller_rect_emit(b, ox, oy, w);
    if (w->wheel_left > 0 && b->dom && ns_js_node_blocks_wheel(w->js, b->dom))
        wheel_rect_emit(b, ox, oy, w);
    double cx = ox - b->scroll_x, cy = oy - b->scroll_y;
    for (const ns_box *c = b->first_child; c; c = c->next_sibling)
        scroller_rects_walk(c, cx, cy, w);
}

void
ns_browser_scroller_rects(ns_browser *browser, GString *out, int max_rects)
{
    if (!browser || !browser->layout || !out) return;
    gboolean wheel_all = ns_js_document_blocks_wheel(browser->js);
    scroller_walk w = { browser->cur_scroll_x, browser->cur_scroll_y, out,
                        max_rects, browser->js, wheel_all ? 0 : max_rects };
    scroller_rects_walk(browser->layout, 0, 0, &w);
    if (w.left <= 0)
        g_string_append(out, "sr-all\n");
    if (wheel_all || w.wheel_left <= 0)
        g_string_append(out, "wr-all\n");
}

int
ns_browser_wheel_event(ns_browser *browser, int x, int y, int dx, int dy,
                       int mods, int *out_changed)
{
    if (out_changed) *out_changed = 0;
    if (!browser || !browser->layout || !browser->js) return 0;
    const ns_node *node = ns_box_hit_node(browser->layout, (double)x, (double)y);
    if (!node) return 0;
    gboolean prevented = FALSE;
    ns_js_dispatch_wheel(browser->js, node,
                         (double)x - browser->cur_scroll_x,
                         (double)y - browser->cur_scroll_y,
                         (double)x, (double)y, (double)dx, (double)dy,
                         (mods & 1) != 0, (mods & 2) != 0, (mods & 4) != 0,
                         (mods & 8) != 0, &prevented);
    if (ns_js_consume_mutated(browser->js)) {
        browser_relayout(browser);
        browser->dirty = FALSE;
        if (out_changed) *out_changed = 1;
    }
    return prevented ? 1 : 0;
}

gboolean
ns_browser_canvas_color(ns_browser *browser, double rgba_out[4])
{
    return browser && browser->layout &&
           ns_paint_canvas_color(browser->layout, rgba_out);
}

static const ns_node *browser_hit_node(ns_browser *browser, int x, int y);

static gboolean
browser_node_is_hyperlink(const ns_node *n)
{
    return ns_node_is_tag(n, NS_TAG_A) ||
           ns_node_is_tag(n, NS_TAG_AREA);
}

static char *
browser_link_near(ns_browser *browser, int x, int y, int probes)
{
    if (!browser || !browser->layout) return NULL;

    static const int kR = 6;
    static const int probe[][2] = {
        { 0, 0 },
        { 0, -kR }, { 0, kR }, { -kR, 0 }, { kR, 0 },
        { -kR, -kR }, { kR, -kR }, { -kR, kR }, { kR, kR },
    };
    for (int i = 0; i < probes; i++) {
        int px = x + probe[i][0], py = y + probe[i][1];
        const char *href = ns_box_hit_link(browser->layout,
                                           (double)px, (double)py);
        if (!href || !*href) {
            const ns_node *node = browser_hit_node(browser, px, py);
            for (const ns_node *a = node; a && (!href || !*href); a = a->parent)
                if (browser_node_is_hyperlink(a))
                    href = ns_element_get_attr(a, "href");
        }
        if (href && *href) return browser_resolve_navigation(browser, href);
    }
    return NULL;
}

char *
ns_browser_link_at(ns_browser *browser, int x, int y)
{
    return browser_link_near(browser, x, y, 9);
}

char *
ns_browser_link_under(ns_browser *browser, int x, int y)
{
    return browser_link_near(browser, x, y, 1);
}

char *
ns_browser_cursor_at(ns_browser *browser, int x, int y)
{
    static const char *const known[] = {
        "default", "none", "context-menu", "help", "pointer", "progress",
        "wait", "cell", "crosshair", "text", "vertical-text", "alias",
        "copy", "move", "no-drop", "not-allowed", "grab", "grabbing",
        "all-scroll", "col-resize", "row-resize", "n-resize", "e-resize",
        "s-resize", "w-resize", "ne-resize", "nw-resize", "se-resize",
        "sw-resize", "ew-resize", "ns-resize", "nesw-resize", "nwse-resize",
        "zoom-in", "zoom-out",
    };
    if (!browser || !browser->layout || !browser->styles) return NULL;

    const ns_node *node = browser_hit_node(browser, x, y);
    const ns_node *form_node =
        ns_box_hit_form_dom(browser->layout, (double)x, (double)y);

    const ns_style *style = NULL;
    for (const ns_node *n = node; n && !style; n = n->parent)
        style = g_hash_table_lookup(browser->styles, n);
    if (!style) return NULL;

    const ns_css_value *v = style->values[NS_CSS_CURSOR];
    char *match = NULL;
    if (v && v->kind == NS_CSS_V_KEYWORD && v->u.keyword) {
        char **tokens = g_strsplit_set(v->u.keyword, ", \t", -1);
        for (int i = 0; tokens && tokens[i]; i++) {
            if (!tokens[i][0]) continue;
            for (gsize k = 0; k < G_N_ELEMENTS(known); k++)
                if (g_ascii_strcasecmp(tokens[i], known[k]) == 0) {
                    g_free(match);
                    match = g_strdup(known[k]);
                }
        }
        g_strfreev(tokens);
    }
    if (match) return match;

    if (ns_box_hit_link(browser->layout, (double)x, (double)y)) return NULL;
    for (const ns_node *n = node; n; n = n->parent)
        if (browser_node_is_hyperlink(n) &&
            ns_element_get_attr(n, "href")) return NULL;
    if (form_node)
        return ns_node_is_text_input(form_node) ? g_strdup("text") : NULL;
    for (const ns_node *n = node; n; n = n->parent)
        if (ns_node_is_contenteditable_host(n)) return g_strdup("text");
    if (ns_selection_text_at(browser->layout, (double)x, (double)y))
        return g_strdup("text");
    return NULL;
}

static gsize
browser_utf8_boundary(const char *s, gsize off)
{
    gsize len = s ? strlen(s) : 0;
    if (off >= len)
        return len;
    while (off > 0 && (((unsigned char)s[off] & 0xc0) == 0x80))
        off--;
    return off;
}

static ns_node *
browser_focused_field(ns_browser *b)
{
    const ns_node *f = b->js ? ns_js_focused_node(b->js) : NULL;
    return ns_node_is_editable(f) ? (ns_node *)f : NULL;
}

static gboolean
browser_field_writable(const ns_node *field)
{
    if (!ns_node_is_editable(field)) return FALSE;
    if (ns_node_is_contenteditable_host(field)) return TRUE;
    return !ns_element_get_attr(field, "readonly") &&
           !ns_element_get_attr(field, "disabled");
}

static gboolean
browser_field_copyable(const ns_node *field)
{
    if (!ns_node_is_tag(field, NS_TAG_INPUT)) return TRUE;
    const char *type = ns_element_get_attr(field, "type");
    return !type || g_ascii_strcasecmp(type, "password") != 0;
}

static gboolean
browser_field_selection(ns_browser *b, const ns_node *field, gsize *lo,
                        gsize *hi)
{
    const char *cur = ns_node_editable_value(field);
    gsize caret = browser_utf8_boundary(cur, b->caret_byte);
    gsize anchor = browser_utf8_boundary(cur, b->sel_anchor_byte);
    *lo = MIN(caret, anchor);
    *hi = MAX(caret, anchor);
    return *lo < *hi;
}

static char *
browser_field_selected_text(ns_browser *b, const ns_node *field)
{
    gsize lo, hi;
    if (!browser_field_selection(b, field, &lo, &hi) ||
        !browser_field_copyable(field))
        return NULL;
    return g_strndup(ns_node_editable_value(field) + lo, hi - lo);
}

static int
browser_field_edit_state(ns_browser *b, const ns_node *field)
{
    gsize lo, hi;
    int state = NS_BROWSER_EDIT_FIELD;
    if (browser_field_writable(field))
        state |= NS_BROWSER_EDIT_WRITABLE;
    if (browser_field_selection(b, field, &lo, &hi) &&
        browser_field_copyable(field))
        state |= NS_BROWSER_EDIT_SELECTION;
    return state;
}

static void browser_input_replace(ns_browser *b, ns_node *node, gsize del_start,
                                  gsize del_end, const char *insert,
                                  const char *input_type);

static void
browser_sync_js_selection(ns_browser *browser)
{
    if (!browser || !browser->js) return;
    char *text = ns_selection_collect_text(browser->layout,
                                           &browser->selection);
    double x = 0, y = 0, w = 0, h = 0;
    if (ns_selection_bounds(browser->layout, &browser->selection,
                            &x, &y, &w, &h)) {
        x -= browser->cur_scroll_x;
        y -= browser->cur_scroll_y;
    }
    ns_js_set_selection(browser->js, text,
                        ns_selection_has_range(&browser->selection),
                        x, y, w, h);
    g_free(text);
}

static void
browser_field_select_all(ns_browser *b, const ns_node *field)
{
    b->sel_anchor_byte = 0;
    b->caret_byte = strlen(ns_node_editable_value(field));
    browser_relayout(b);
    b->dirty = FALSE;
}

static gboolean
browser_takes_typed_text(const ns_node *n)
{
    if (!n || n->kind != NS_NODE_ELEMENT) return FALSE;
    if (ns_node_is_tag(n, NS_TAG_TEXTAREA) ||
        ns_node_is_contenteditable_host(n))
        return TRUE;
    if (!ns_node_is_tag(n, NS_TAG_INPUT)) return FALSE;
    static const char *const untyped[] = {
        "button", "submit", "reset", "image", "checkbox", "radio", "file",
        "hidden", "range", "color",
    };
    const char *type = ns_element_get_attr(n, "type");
    if (type)
        for (guint i = 0; i < G_N_ELEMENTS(untyped); i++)
            if (g_ascii_strcasecmp(type, untyped[i]) == 0) return FALSE;
    return TRUE;
}

static const ns_node *
browser_editable_at(ns_browser *b, int x, int y)
{
    if (!b->layout) return NULL;
    for (const ns_node *n = browser_hit_node(b, x, y); n; n = n->parent)
        if (ns_node_is_editable(n) || ns_node_is_contenteditable_host(n))
            return n;
    const ns_node *form = ns_box_hit_form_dom(b->layout, (double)x, (double)y);
    return ns_node_is_editable(form) ? form : NULL;
}

static void
browser_sync_field_selection(ns_browser *b)
{
    const ns_node *field = b->js ? ns_js_focused_node(b->js) : NULL;
    if (field && ns_node_is_contenteditable_host(field))
        ns_js_set_editable_selection(b->js, field, b->sel_anchor_byte,
                                     b->caret_byte, FALSE);
    else if (field && ns_node_editable_value(field))
        ns_js_set_text_control_selection(b->js, field, b->sel_anchor_byte,
                                         b->caret_byte);
}

static void
browser_adopt_page_selection(ns_browser *b)
{
    const ns_node *field = b->js ? ns_js_focused_node(b->js) : NULL;
    gsize anchor = 0, caret = 0;
    if (!field || !ns_js_get_editable_selection(b->js, field, &anchor, &caret))
        return;
    if (anchor == b->sel_anchor_byte && caret == b->caret_byte) return;
    b->sel_anchor_byte = anchor;
    b->caret_byte = caret;
    b->dirty = TRUE;
}

static int
browser_word_class(gunichar c)
{
    if (c == '\n' || c == '\r') return 0;
    if (g_unichar_isalnum(c) || c == '_') return 1;
    if (g_unichar_isspace(c)) return 2;
    return 3;
}

static void
browser_field_select_word(ns_browser *b, const ns_node *field, gsize at)
{
    const char *v = ns_node_editable_value(field);
    gsize len = strlen(v);
    if (at > len) at = len;
    if (at == len && at > 0)
        at = (gsize)(g_utf8_prev_char(v + at) - v);
    b->sel_anchor_byte = b->caret_byte = at;
    if (at >= len) return;
    int cls = browser_word_class(g_utf8_get_char(v + at));
    gsize lo = at;
    gsize hi = (gsize)(g_utf8_next_char(v + at) - v);
    while (lo > 0) {
        const char *prev = g_utf8_prev_char(v + lo);
        if (browser_word_class(g_utf8_get_char(prev)) != cls) break;
        lo = (gsize)(prev - v);
    }
    while (hi < len && browser_word_class(g_utf8_get_char(v + hi)) == cls)
        hi = (gsize)(g_utf8_next_char(v + hi) - v);
    b->sel_anchor_byte = lo;
    b->caret_byte = hi;
}

static gboolean
browser_field_gesture(ns_browser *b, int kind, int x, int y)
{
    const ns_node *focused = b->js ? ns_js_focused_node(b->js) : NULL;
    if (!focused || !ns_node_editable_value(focused)) return FALSE;
    const ns_node *field = kind == 1 && b->field_drag == focused
        ? focused : browser_editable_at(b, x, y);
    gsize offset = 0;
    if (field != focused ||
        !ns_box_field_value_offset_at(b->layout, field, (double)x, (double)y,
                                      &offset))
        return FALSE;
    switch (kind) {
    case 0:
        b->field_drag = field;
        b->sel_anchor_byte = b->caret_byte = offset;
        break;
    case 1:
        b->caret_byte = offset;
        break;
    case 5:
        browser_field_select_word(b, field, offset);
        break;
    case 6:
        b->sel_anchor_byte = 0;
        b->caret_byte = strlen(ns_node_editable_value(field));
        break;
    default:
        return FALSE;
    }
    ns_selection_clear(&b->selection);
    browser_sync_js_selection(b);
    browser_sync_field_selection(b);
    browser_relayout(b);
    b->dirty = FALSE;
    return TRUE;
}

static char *
browser_field_cut(ns_browser *b, ns_node *field)
{
    gsize lo, hi;
    char *text = browser_field_writable(field)
               ? browser_field_selected_text(b, field) : NULL;
    if (!text) return NULL;
    browser_field_selection(b, field, &lo, &hi);
    browser_input_replace(b, field, lo, hi, NULL, "deleteByCut");
    browser_relayout(b);
    b->dirty = FALSE;
    return text;
}

static char *
browser_copy_text(ns_browser *b)
{
    ns_node *field = browser_focused_field(b);
    gsize lo, hi;
    if (field && browser_field_selection(b, field, &lo, &hi))
        return browser_field_selected_text(b, field);
    return ns_selection_collect_text(b->layout, &b->selection);
}

static gboolean
browser_node_is_range(const ns_node *n)
{
    if (!ns_node_is_tag(n, NS_TAG_INPUT)) return FALSE;
    const char *type = ns_element_get_attr(n, "type");
    return type && g_ascii_strcasecmp(type, "range") == 0 &&
           !ns_element_effectively_disabled(n);
}

static double
browser_range_attr(const ns_node *n, const char *name, double fallback)
{
    const char *v = ns_element_get_attr(n, name);
    if (!v || !*v) return fallback;
    char *end = NULL;
    double d = g_ascii_strtod(v, &end);
    return end && end != v && isfinite(d) ? d : fallback;
}

static void
browser_range_set_from_point(ns_browser *b, ns_node *n, int x, int y)
{
    const ns_box *box = browser_box_for_node(b->layout, n);
    if (!ns_box_is_range(box)) return;
    double lo = browser_range_attr(n, "min", 0);
    double hi = browser_range_attr(n, "max", 100);
    if (hi < lo) hi = lo;
    double frac = ns_box_range_fraction_at(box, x - b->range_shift_x,
                                           y - b->range_shift_y);
    double v = lo + frac * (hi - lo);
    const char *step_attr = ns_element_get_attr(n, "step");
    gboolean any = step_attr && g_ascii_strcasecmp(step_attr, "any") == 0;
    double step = any ? 0 : browser_range_attr(n, "step", 1);
    if (step > 0) {
        v = lo + round((v - lo) / step) * step;
        while (v > hi + 1e-9) v -= step;
        if (v < lo) v = lo;
    }
    char buf[G_ASCII_DTOSTR_BUF_SIZE];
    g_ascii_formatd(buf, sizeof buf, "%.10g", v);
    if (g_strcmp0(ns_node_editable_value(n), buf) == 0) return;
    ns_js_set_editable_value(b->js, n, buf);
    if (b->js) {
        ns_js_dispatch_event(b->js, n, "input", NULL);
        (void)ns_js_consume_mutated(b->js);
    }
    b->dirty = TRUE;
}

static void
browser_range_drag_end(ns_browser *b)
{
    ns_node *n = b->range_drag;
    b->range_drag = NULL;
    if (n && b->js &&
        g_strcmp0(ns_node_editable_value(n), b->range_drag_start) != 0) {
        ns_js_dispatch_event(b->js, n, "change", NULL);
        if (ns_js_consume_mutated(b->js)) b->dirty = TRUE;
    }
    g_clear_pointer(&b->range_drag_start, g_free);
}

char *
ns_browser_select(ns_browser *browser, int kind, int x, int y)
{
    if (!browser || !browser->layout) return NULL;
    if (kind == 1 && ns_js_drag_active(browser->js)) return NULL;
    if (browser->range_drag && kind == 1) {
        browser_range_set_from_point(browser, browser->range_drag, x, y);
        if (browser->dirty) {
            browser_relayout(browser);
            browser->dirty = FALSE;
        }
        return NULL;
    }
    if (kind == 0 || kind == 2) browser->field_drag = NULL;
    if ((kind == 0 || kind == 1 || kind == 5 || kind == 6) &&
        browser_field_gesture(browser, kind, x, y))
        return NULL;
    ns_node *field = browser_focused_field(browser);
    switch (kind) {
    case 0: ns_selection_anchor_at(&browser->selection, browser->layout,
                                   (double)x, (double)y); break;
    case 1: ns_selection_extend_to(&browser->selection, browser->layout,
                                   (double)x, (double)y);
            browser->selection_dragged = TRUE; break;
    case 2: ns_selection_clear(&browser->selection); break;
    case 3: if (field) {
                browser_field_select_all(browser, field);
                return NULL;
            }
            ns_selection_select_all(&browser->selection, browser->layout);
            break;
    case 4: return browser_copy_text(browser);
    case 7: return field ? browser_field_cut(browser, field) : NULL;
    case 5: ns_selection_select_word_at(&browser->selection, browser->layout,
                                        (double)x, (double)y);
            browser->selection_dragged = TRUE; break;
    case 6: ns_selection_select_block_at(&browser->selection, browser->layout,
                                         (double)x, (double)y);
            browser->selection_dragged = TRUE; break;
    default: break;
    }
    browser_sync_js_selection(browser);
    return NULL;
}

static int
browser_button_bit(int button)
{
    switch (button) {
    case 0:  return 1;
    case 1:  return 4;
    case 2:  return 2;
    case 3:  return 8;
    case 4:  return 16;
    default: return 0;
    }
}

static void
browser_mouse_dispatch(ns_browser *b, const ns_node *target, const char *type,
                       int x, int y, int button, int detail, int mods,
                       const ns_node *related, gboolean *prevented)
{
    if (b->touch_compat && g_str_has_prefix(type, "pointer")) return;
    ns_js_dispatch_mouse_event_detail(b->js, target, type,
                                      (double)x - b->cur_scroll_x,
                                      (double)y - b->cur_scroll_y,
                                      (double)x, (double)y, button,
                                      b->buttons_down, detail,
                                      (mods & 1) != 0, (mods & 2) != 0,
                                      (mods & 4) != 0, (mods & 8) != 0,
                                      related, prevented);
}

static void
browser_hover_dispatch(ns_browser *b, const ns_node *target, int x, int y,
                       const char *ptr_type, const char *mouse_type,
                       const ns_node *related, int mods)
{
    if (!b->js || !target) return;
    browser_mouse_dispatch(b, target, ptr_type, x, y, 0, -1, mods, related,
                           NULL);
    browser_mouse_dispatch(b, target, mouse_type, x, y, 0, -1, mods, related,
                           NULL);
}

static void
browser_hover_boundaries(ns_browser *b, const ns_node *prev,
                         const ns_node *node, int x, int y, int mods)
{
    static const struct {
        gboolean leaving;
        const char *type;
    } order[] = {
        { TRUE,  "pointerout" },  { TRUE,  "pointerleave" },
        { FALSE, "pointerover" }, { FALSE, "pointerenter" },
        { TRUE,  "mouseout" },    { TRUE,  "mouseleave" },
        { FALSE, "mouseover" },   { FALSE, "mouseenter" },
    };
    for (gsize i = 0; i < G_N_ELEMENTS(order); i++) {
        const ns_node *target = order[i].leaving ? prev : node;
        const ns_node *related = order[i].leaving ? node : prev;
        if (b->js && target)
            browser_mouse_dispatch(b, target, order[i].type, x, y, 0, -1,
                                   mods, related, NULL);
    }
}

int
ns_browser_hover(ns_browser *browser, int x, int y)
{
    return ns_browser_hover_full(browser, x, y, 0, -1);
}

int
ns_browser_hover_locked(ns_browser *browser, int x, int y, int mods,
                        int buttons, int dx, int dy)
{
    if (!browser || !browser->js)
        return ns_browser_hover_full(browser, x, y, mods, buttons);
    ns_js_set_locked_movement(browser->js, TRUE, dx, dy);
    int changed = ns_browser_hover_full(browser, x, y, mods, buttons);
    ns_js_set_locked_movement(browser->js, FALSE, 0, 0);
    return changed;
}

int
ns_browser_pointer_locked(ns_browser *browser)
{
    return browser && browser->js && ns_js_pointer_locked(browser->js);
}

int
ns_browser_hover_full(ns_browser *browser, int x, int y, int mods,
                      int buttons)
{
    if (!browser || !browser->layout) return -1;
    if (buttons >= 0) browser->buttons_down = buttons;

    const ns_node *node = browser_hit_node(browser, x, y);
    if (browser->js) node = ns_js_pointer_event_target(browser->js, node);

    browser_prune_cached_nodes(browser);
    if (browser->js && (browser->buttons_down & browser_button_bit(0)) &&
        ns_js_drag_pointer_move(browser->js, node, x, y)) {
        if (ns_selection_has_range(&browser->selection)) {
            ns_selection_clear(&browser->selection);
            browser_sync_js_selection(browser);
            browser->dirty = TRUE;
        }
        browser->selection_dragged = FALSE;
        if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
        if (!browser->dirty) return 0;
        browser_relayout(browser);
        browser->dirty = FALSE;
        return 1;
    }
    if (browser->range_drag) {
        browser_range_set_from_point(browser, browser->range_drag, x, y);
        if (browser->dirty) {
            browser_relayout(browser);
            browser->dirty = FALSE;
            return 1;
        }
    }
    const ns_node *prev = browser->hover_node;
    gboolean changed = node != prev;
    browser->hover_node = node;
    ns_js_set_hover_node(browser->js, node);

    gboolean dirty = FALSE;
    if (browser->js) {
        gboolean was_dirty = browser->dirty;
        if (node && ns_js_wants_pointer_rawupdate(browser->js, node))
            browser_mouse_dispatch(browser, node, "pointerrawupdate", x, y, 0,
                                   -1, mods, NULL, NULL);
        if (changed)
            browser_hover_boundaries(browser, prev, node, x, y, mods);
        browser_hover_dispatch(browser, node, x, y, "pointermove",
                               "mousemove", NULL, mods);
        if (ns_js_consume_mutated(browser->js)) dirty = TRUE;
        if (browser->dirty && !was_dirty) dirty = TRUE;
    }

    gboolean hover_restyle = changed && ns_render_page_uses_hover() &&
                             !ns_selection_has_range(&browser->selection);
    if (dirty) {
        browser_relayout(browser);
        browser->dirty = FALSE;
        return 1;
    }
    if (hover_restyle) {
        gint64 now = g_get_monotonic_time();
        gint64 min_gap = browser->relayout_cost_us * 2;
        if (min_gap < 60000) min_gap = 60000;
        if (now - browser->hover_relayout_us >= min_gap) {
            browser->hover_relayout_us = now;
            browser->hover_restyle_pending = FALSE;
            browser_relayout(browser);
            browser->dirty = FALSE;
            return 1;
        }
        browser->hover_restyle_pending = TRUE;
    }
    return 0;
}

static gboolean
box_contains_overscroll(const ns_box *box, int prop)
{
    const ns_css_value *v = box->style ? box->style->values[prop] : NULL;
    return ns_css_keyword_is(v, "contain") || ns_css_keyword_is(v, "none");
}

static gboolean
box_swallows_overscroll(const ns_box *box, int dx, int dy)
{
    if (dy != 0 && box_contains_overscroll(box, NS_CSS_OVERSCROLL_BEHAVIOR_Y))
        return TRUE;
    return dx != 0 && dy == 0 &&
           box_contains_overscroll(box, NS_CSS_OVERSCROLL_BEHAVIOR_X);
}

int
ns_browser_scroll_at(ns_browser *browser, int x, int y, int dx, int dy)
{
    return ns_browser_scroll_at_full(browser, x, y, dx, dy, NULL);
}

int
ns_browser_scroll_at_full(ns_browser *browser, int x, int y, int dx, int dy,
                          int *out_snapped)
{
    if (out_snapped) *out_snapped = 0;
    if (!browser || !browser->layout) return 0;

    ns_box *box = ns_box_hit_scrollable(browser->layout, (double)x, (double)y);
    if (!box) return 0;

    double prev_x = box->scroll_x, prev_y = box->scroll_y;
    int consumed = 0;
    if (dy != 0 && box->scroll_max_y > 0) {
        double ny = box->scroll_y + dy;
        if (ny < 0) ny = 0;
        if (ny > box->scroll_max_y) ny = box->scroll_max_y;
        if (ny != box->scroll_y) { box->scroll_y = ny; consumed = 1; }
    }
    if (dx != 0 && box->scroll_max_x > 0) {
        double nx = box->scroll_x + dx;
        if (nx < 0) nx = 0;
        if (nx > box->scroll_max_x) nx = box->scroll_max_x;
        if (nx != box->scroll_x) { box->scroll_x = nx; consumed = 1; }
    }

    if (consumed) {
        double moved_x = box->scroll_x, moved_y = box->scroll_y;
        ns_box_scroll_snap_from(box, prev_x, prev_y);
        if (out_snapped)
            *out_snapped = box->scroll_x != moved_x ||
                           box->scroll_y != moved_y;
        if (browser->js && box->dom)
            ns_js_dispatch_event(browser->js, box->dom, "scroll", NULL);
        browser_scrolled(browser);
    }
    return consumed || box_swallows_overscroll(box, dx, dy);
}

static gboolean
sb_vgeom(const ns_box *b, double *track_x, double *track_w,
         double *track_y, double *track_h, double *thumb_y, double *thumb_h)
{
    if (!b || b->scroll_max_y <= 0) return FALSE;
    if (ns_style_has_custom_scrollbars(b->style)) {
        ns_scrollbar_geometry g;
        if (!ns_box_custom_scrollbar_geometry(b, NS_CSS_SCROLLBAR_VERTICAL, &g))
            return FALSE;
        *track_x = g.x;
        *track_w = g.w;
        *track_y = g.y + g.track_start;
        *track_h = g.track_length;
        *thumb_y = g.y + g.thumb_start;
        *thumb_h = g.thumb_length;
        return TRUE;
    }
    double py = b->y + b->margin.top + b->border.top;
    double ph = b->content_height + b->padding.top + b->padding.bottom;
    if (ph <= 16.0) return FALSE;
    double px = b->x + b->margin.left + b->border.left;
    double pw = b->content_width + b->padding.left + b->padding.right;
    double tw = 8.0;
    double th = ph - 2.0;
    double total = ph + b->scroll_max_y;
    double thh = th * (ph / total);
    if (thh < 16.0) thh = 16.0;
    if (thh > th) thh = th;
    *track_x = px + pw - tw - 1.0;
    *track_w = tw;
    *track_y = py + 1.0;
    *track_h = th;
    *thumb_h = thh;
    *thumb_y = *track_y + (th - thh) * (b->scroll_y / b->scroll_max_y);
    return TRUE;
}

static ns_box *
box_find_scrollable_by_dom(ns_box *root, const ns_node *node)
{
    if (!root || !node) return NULL;
    if (root->dom == node && root->scrolls) return root;
    for (ns_box *c = root->first_child; c; c = c->next_sibling) {
        ns_box *m = box_find_scrollable_by_dom(c, node);
        if (m) return m;
    }
    return NULL;
}

#define NS_RESIZE_GRIP_PX 16.0
#define NS_RESIZE_MIN_PX 16.0

static gboolean
browser_node_border_rect(ns_browser *browser, const ns_node *node,
                         double *x, double *y, double *w, double *h)
{
    const ns_box *box = browser_box_for_node(browser->layout, node);
    if (!box)
        return ns_box_inline_rect_for_dom(browser->layout, node, x, y, w, h);
    *x = box->x + box->margin.left;
    *y = box->y + box->margin.top;
    *w = box->content_width + box->padding.left + box->padding.right +
         box->border.left + box->border.right;
    *h = box->content_height + box->padding.top + box->padding.bottom +
         box->border.top + box->border.bottom;
    return TRUE;
}

static gboolean
browser_node_resize_axes(ns_browser *browser, const ns_node *node,
                         gboolean *horizontal, gboolean *vertical)
{
    const ns_style *s = browser->styles
        ? g_hash_table_lookup(browser->styles, node) : NULL;
    const ns_css_value *v = s ? s->values[NS_CSS_RESIZE] : NULL;
    if (!v || ns_css_keyword_is(v, "none")) return FALSE;
    if (!ns_node_is_tag(node, NS_TAG_TEXTAREA) &&
        ns_css_keyword_is(s->values[NS_CSS_OVERFLOW_X], "visible") &&
        ns_css_keyword_is(s->values[NS_CSS_OVERFLOW_Y], "visible"))
        return FALSE;
    gboolean both = ns_css_keyword_is(v, "both");
    *horizontal = both || ns_css_keyword_is(v, "horizontal") ||
                  ns_css_keyword_is(v, "inline");
    *vertical = both || ns_css_keyword_is(v, "vertical") ||
                ns_css_keyword_is(v, "block");
    return *horizontal || *vertical;
}

static gboolean
browser_resize_press(ns_browser *browser, int x, int y)
{
    for (const ns_node *n = browser_hit_node(browser, x, y); n; n = n->parent) {
        gboolean horizontal = FALSE, vertical = FALSE;
        double rx, ry, rw, rh;
        if (n->kind != NS_NODE_ELEMENT ||
            !browser_node_resize_axes(browser, n, &horizontal, &vertical) ||
            !browser_node_border_rect(browser, n, &rx, &ry, &rw, &rh))
            continue;
        const ns_style *s = g_hash_table_lookup(browser->styles, n);
        gboolean rtl = ns_css_keyword_is(s->values[NS_CSS_DIRECTION], "rtl");
        double grip_x = rtl ? rx : rx + rw - NS_RESIZE_GRIP_PX;
        if (x < grip_x || x > grip_x + NS_RESIZE_GRIP_PX ||
            y < ry + rh - NS_RESIZE_GRIP_PX || y > ry + rh)
            continue;
        browser->resize_node = (ns_node *)n;
        browser->resize_x = horizontal;
        browser->resize_y = vertical;
        browser->resize_rtl = rtl;
        browser->resize_calibrated = FALSE;
        browser->resize_from_x = x;
        browser->resize_from_y = y;
        browser->resize_from_w = rw;
        browser->resize_from_h = rh;
        browser->resize_extra_w = browser->resize_extra_h = 0;
        return TRUE;
    }
    return FALSE;
}

static void
browser_resize_apply(ns_browser *browser, double border_w, double border_h)
{
    ns_node *node = browser->resize_node;
    const char *old = ns_element_get_attr(node, "style");
    g_auto(GStrv) decls = g_strsplit(old ? old : "", ";", -1);
    g_autoptr(GString) style = g_string_new(NULL);
    for (int i = 0; decls[i]; i++) {
        g_autofree char *decl = g_strstrip(g_strdup(decls[i]));
        if (!*decl) continue;
        if (browser->resize_x && g_ascii_strncasecmp(decl, "width", 5) == 0 &&
            strchr(": \t", decl[5]))
            continue;
        if (browser->resize_y && g_ascii_strncasecmp(decl, "height", 6) == 0 &&
            strchr(": \t", decl[6]))
            continue;
        g_string_append_printf(style, "%s; ", decl);
    }
    char num[G_ASCII_DTOSTR_BUF_SIZE];
    if (browser->resize_x)
        g_string_append_printf(style, "width: %spx; ",
            g_ascii_formatd(num, sizeof num, "%.0f",
                            MAX(border_w - browser->resize_extra_w, 1.0)));
    if (browser->resize_y)
        g_string_append_printf(style, "height: %spx; ",
            g_ascii_formatd(num, sizeof num, "%.0f",
                            MAX(border_h - browser->resize_extra_h, 1.0)));
    ns_element_set_attr(node, "style", style->str);
    node->flags |= NS_NODE_STYLE_ATTR_TRUSTED;
    browser->dirty = TRUE;
}

static int
browser_resize_drag(ns_browser *browser, int x, int y)
{
    double dx = x - browser->resize_from_x;
    double w = MAX(browser->resize_from_w + (browser->resize_rtl ? -dx : dx),
                   NS_RESIZE_MIN_PX);
    double h = MAX(browser->resize_from_h + y - browser->resize_from_y,
                   NS_RESIZE_MIN_PX);
    browser_resize_apply(browser, w, h);
    if (browser->resize_calibrated) return 1;
    browser_flush(browser);
    if (!browser_node_alive(browser, browser->resize_node)) {
        browser->resize_node = NULL;
        return 1;
    }
    double rx, ry, rw, rh;
    if (browser_node_border_rect(browser, browser->resize_node,
                                 &rx, &ry, &rw, &rh)) {
        browser->resize_extra_w = rw - w;
        browser->resize_extra_h = rh - h;
        browser_resize_apply(browser, w, h);
    }
    browser->resize_calibrated = TRUE;
    return 1;
}

int
ns_browser_scrollbar_press(ns_browser *browser, int x, int y)
{
    if (!browser || !browser->layout) return 0;
    if (browser_resize_press(browser, x, y)) return 1;
    double lx = 0, ly = 0;
    ns_box *box = ns_box_hit_scrollbar(browser->layout, (double)x, (double)y,
                                       &lx, &ly);
    if (!box) return 0;

    double tx, tw, ty, th, thy, thh;
    if (!sb_vgeom(box, &tx, &tw, &ty, &th, &thy, &thh)) return 0;
    if (lx < tx - 3.0 || lx > tx + tw + 3.0 || ly < ty || ly > ty + th)
        return 0;

    const ns_node *box_dom = box->dom;
    double grab;
    if (ly >= thy && ly <= thy + thh) {
        grab = ly - thy;
    } else {
        grab = thh / 2.0;
        double ns = (th > thh)
            ? (ly - ty - grab) / (th - thh) * box->scroll_max_y : 0.0;
        if (ns < 0) ns = 0;
        if (ns > box->scroll_max_y) ns = box->scroll_max_y;
        box->scroll_y = ns;
        browser_scrolled(browser);
        if (box_dom && browser->js) {
            ns_js_dispatch_event(browser->js, box_dom, "scroll", NULL);
            box = box_find_scrollable_by_dom(browser->layout, box_dom);
        }
    }

    browser->sb_dragging = TRUE;
    browser->sb_box = box;
    browser->sb_node = box_dom;
    browser->sb_grab = grab;
    return 1;
}

int
ns_browser_scrollbar_drag(ns_browser *browser, int x, int y)
{
    if (browser && browser->resize_node) {
        if (!browser_node_alive(browser, browser->resize_node)) {
            browser->resize_node = NULL;
            return 0;
        }
        return browser_resize_drag(browser, x, y);
    }
    if (!browser || !browser->sb_dragging) return 0;
    ns_box *box = browser->sb_box;
    if (browser->sb_node)
        box = box_find_scrollable_by_dom(browser->layout, browser->sb_node);
    if (!box) {
        browser->sb_dragging = FALSE;
        browser->sb_box = NULL;
        return 0;
    }
    browser->sb_box = box;

    double tx, tw, ty, th, thy, thh;
    if (!sb_vgeom(box, &tx, &tw, &ty, &th, &thy, &thh) || th <= thh)
        return 0;
    double ns = ((double)y - ty - browser->sb_grab) / (th - thh)
              * box->scroll_max_y;
    if (ns < 0) ns = 0;
    if (ns > box->scroll_max_y) ns = box->scroll_max_y;
    if (ns == box->scroll_y) return 0;
    box->scroll_y = ns;
    browser_scrolled(browser);
    if (box->dom && browser->js)
        ns_js_dispatch_event(browser->js, box->dom, "scroll", NULL);
    return 1;
}

void
ns_browser_scrollbar_release(ns_browser *browser)
{
    if (!browser) return;
    browser->sb_dragging = FALSE;
    browser->sb_box = NULL;
    browser->sb_node = NULL;
    browser->resize_node = NULL;
}

int
ns_browser_drop_files(ns_browser *browser, int x, int y,
                      const char *const *paths, int n_paths)
{
    if (!browser || !browser->js || !browser->layout || !paths || n_paths <= 0)
        return 0;

    const ns_box *hit = ns_box_hit_test(browser->layout, (double)x, (double)y);
    const ns_node *target = hit ? hit->dom : NULL;
    if (!target && browser->doc)
        target = ns_node_find_first_element(browser->doc, "body");
    if (!target) target = browser->doc;
    if (!target) return 0;

    ns_js_drag_session *session = ns_js_drag_session_new(browser->js);
    if (!session) return 0;
    for (int i = 0; i < n_paths; i++)
        if (paths[i]) ns_js_drag_session_add_file(session, paths[i]);

    gboolean accept = FALSE;
    gboolean prevented = FALSE;
    ns_js_dispatch_drag_event(browser->js, session, target, "dragenter",
                              x, y, x, y, 0, 0, FALSE, FALSE, FALSE, FALSE,
                              NULL, &prevented);
    if (prevented) accept = TRUE;
    prevented = FALSE;
    ns_js_dispatch_drag_event(browser->js, session, target, "dragover",
                              x, y, x, y, 0, 0, FALSE, FALSE, FALSE, FALSE,
                              NULL, &prevented);
    if (prevented) accept = TRUE;
    if (accept)
        ns_js_dispatch_drag_event(browser->js, session, target, "drop",
                                  x, y, x, y, 0, 0, FALSE, FALSE, FALSE, FALSE,
                                  NULL, &prevented);
    else
        ns_js_dispatch_drag_event(browser->js, session, target, "dragleave",
                                  x, y, x, y, 0, 0, FALSE, FALSE, FALSE, FALSE,
                                  NULL, &prevented);
    ns_js_drag_session_free(session);

    if (ns_js_consume_mutated(browser->js)) {
        browser_relayout(browser);
        browser->dirty = FALSE;
        return 1;
    }
    return 0;
}

char *
ns_browser_console_drain(ns_browser *browser)
{
    if (!browser || !browser->console_buf || browser->console_buf->len == 0)
        return NULL;
    char *out = g_strdup(browser->console_buf->str);
    g_string_truncate(browser->console_buf, 0);
    return out;
}

static void
browser_settle_eval(ns_browser *browser)
{
    if (ns_js_run_animation_frame(browser->js)) browser->dirty = TRUE;
    if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
    if (browser->dirty) {
        browser_relayout(browser);
        browser->dirty = FALSE;
    }
}

char *
ns_browser_eval(ns_browser *browser, const char *src)
{
    if (!browser || !browser->js || !src) return NULL;
    browser_damp_reset(browser);
    char *res = ns_js_eval_source(browser->js, src, "devtools-console");
    browser_settle_eval(browser);
    return res;
}

void
ns_browser_extension_action(ns_browser *browser, const char *ext_id)
{
    if (!browser || !browser->js) return;
    browser_damp_reset(browser);
    ns_js_extension_action(browser->js, ext_id);
    browser_settle_eval(browser);
}

char *
ns_browser_remote_call(ns_browser *browser, const char *request)
{
    if (!browser || !browser->js || !request) return NULL;
    browser_damp_reset(browser);
    char *res = ns_js_remote_call(browser->js, request);
    browser_settle_eval(browser);
    return res;
}

char *
ns_browser_webdriver_call(ns_browser *browser, const char *request)
{
    if (!browser || !browser->js || !request) return NULL;
    browser_damp_reset(browser);
    char *res = ns_js_webdriver_call(browser->js, request);
    browser_settle_eval(browser);
    return res;
}

static int
browser_context_field(ns_browser *browser, int x, int y)
{
    const ns_node *field = browser_editable_at(browser, x, y);
    if (!field) return 0;
    if (ns_js_focused_node(browser->js) != field) {
        ns_js_set_focus(browser->js, field);
        browser->dirty = TRUE;
        if (ns_js_focused_node(browser->js) != field) return 0;
        browser->caret_byte = strlen(ns_node_editable_value(field));
        browser->sel_anchor_byte = browser->caret_byte;
    }
    return browser_field_edit_state(browser, field);
}

int
ns_browser_touch(ns_browser *browser, int phase, int id, int x, int y)
{
    if (!browser || !browser->layout || !browser->js) return 0;
    if (phase < NS_JS_TOUCH_START || phase > NS_JS_TOUCH_CANCEL) return 0;
    ns_js_note_pointer_input(browser->js, TRUE);
    const ns_node *hit = phase == NS_JS_TOUCH_START
        ? browser_hit_node(browser, x, y) : NULL;
    gboolean prevented = FALSE;
    gboolean primary_start = phase == NS_JS_TOUCH_START && id == 0;
    if (primary_start) browser->touch_blocked = FALSE;
    ns_js_dispatch_touch(browser->js, (ns_js_touch_phase)phase, id, hit,
                         (double)x - browser->cur_scroll_x,
                         (double)y - browser->cur_scroll_y,
                         (double)x, (double)y, &prevented);
    if (prevented && id == 0) browser->touch_blocked = TRUE;
    if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
    if (ns_js_run_animation_frame(browser->js)) browser->dirty = TRUE;
    if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
    if (browser->dirty) {
        browser_relayout(browser);
        browser->dirty = FALSE;
    }
    return prevented ? 1 : 0;
}

int
ns_browser_touch_blocks_mouse(const ns_browser *browser)
{
    return browser && browser->touch_blocked;
}

void
ns_browser_set_touch_compat(ns_browser *browser, int compat)
{
    if (!browser) return;
    browser->touch_compat = compat != 0;
    ns_js_set_touch_compat(browser->js, compat != 0);
}

int
ns_browser_contextmenu_full(ns_browser *browser, int x, int y, int *out_edit)
{
    if (out_edit) *out_edit = 0;
    if (!browser || !browser->layout || !browser->js) return 0;
    const ns_node *node = browser_hit_node(browser, x, y);
    if (!node) return 0;
    gboolean prevented = FALSE;
    browser_mouse_dispatch(browser, node, "contextmenu", x, y, 2, -1,
                           browser->aux_press_mods, NULL, &prevented);
    if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
    if (browser->dirty) {
        browser_relayout(browser);
        browser->dirty = FALSE;
    }
    int edit = prevented ? 0 : browser_context_field(browser, x, y);
    if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
    if (ns_js_run_animation_frame(browser->js)) browser->dirty = TRUE;
    if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
    if (browser->dirty) {
        browser_relayout(browser);
        browser->dirty = FALSE;
    }
    if (out_edit) *out_edit = edit;
    return prevented ? 1 : 0;
}

int
ns_browser_audio_feedback(ns_browser *browser, const char *line)
{
    if (!browser || !browser->js) return 0;
    if (ns_video_cache_audio_feedback(browser->videos, line,
                                      g_get_monotonic_time())) {
        if (!ns_js_consume_mutated(browser->js)) return 0;
        browser->dirty = TRUE;
        browser->repaint_requested = TRUE;
        return 1;
    }
    ns_js_audio_feedback(browser->js, line);
    if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
    browser->repaint_requested = TRUE;
    return 1;
}

char *
ns_browser_media_at(ns_browser *browser, int x, int y, int *out_is_video,
                    int *out_stream)
{
    if (out_is_video) *out_is_video = 0;
    if (out_stream) *out_stream = 0;
    if (!browser || !browser->layout) return NULL;

    const ns_box *hit = ns_box_hit_test(browser->layout, (double)x, (double)y);
    const ns_box *media = NULL;
    for (const ns_box *b = hit; b; b = b->parent) {
        gboolean has_media_url =
            b->media && (b->media->video_src || b->media->video_audio_src);
        gboolean has_internal_video =
            b->dom && b->dom->kind == NS_NODE_ELEMENT &&
            (ns_element_get_attr(b->dom, NS_MEDIA_SRC_ATTR) != NULL ||
             ns_element_get_attr(b->dom, NS_MEDIA_STREAM_ATTR) != NULL);
        if (b->dom && (ns_node_is_tag(b->dom, NS_TAG_VIDEO) ||
                       ns_node_is_tag(b->dom, NS_TAG_AUDIO) ||
                       has_media_url || has_internal_video)) {
            media = b;
            break;
        }
    }
    if (!media || !media->dom) return NULL;

    if (media->media && media->media->video) {
        ns_video *iv = media->media->video;
        if (iv->is_live)
            return NULL;
        if (iv->player) {
            ns_video_cache_toggle(browser->videos, iv, g_get_monotonic_time());
            return NULL;
        }
    }
    if (media->dom->kind == NS_NODE_ELEMENT) {
        const char *stream_kind = ns_element_get_attr(media->dom, NS_MEDIA_STREAM_ATTR);
        if (stream_kind && g_strcmp0(stream_kind, "camera") == 0)
            return NULL;
    }

    gboolean is_video =
        ns_node_is_tag(media->dom, NS_TAG_VIDEO) ||
        (media->media && media->media->video_src) ||
        (media->dom->kind == NS_NODE_ELEMENT &&
         (ns_element_get_attr(media->dom, NS_MEDIA_SRC_ATTR) != NULL ||
          ns_element_get_attr(media->dom, NS_MEDIA_STREAM_ATTR) != NULL));
    gboolean force_stream =
        media->dom->kind == NS_NODE_ELEMENT &&
        ns_element_get_attr(media->dom, NS_MEDIA_STREAM_ATTR) != NULL;
    const char *msrc = NULL;
    if (media->media) {
        if (is_video) {
            msrc = media->media->video_src;
            if (!msrc) msrc = media->media->video_audio_src;
        } else {
            msrc = media->media->video_audio_src;
        }
    }
    if ((!msrc || !*msrc) && media->dom->kind == NS_NODE_ELEMENT)
        msrc = ns_element_get_attr(media->dom, NS_MEDIA_SRC_ATTR);
    g_autofree char *base = browser_document_base(browser);
    char *abs = (!force_stream && msrc)
        ? ns_url_resolve(base ? base : browser->base_url, msrc) : NULL;
    gboolean stream = force_stream || !abs || g_str_has_prefix(abs, "blob:") ||
                      g_str_has_prefix(abs, "data:");
    if (!stream && is_video && abs && ns_video_url_is_inline(abs)) {
        g_free(abs);
        return NULL;
    }
    if (stream) {
        g_free(abs);
        abs = browser->base_url ? g_strdup(browser->base_url) : NULL;
    }
    if (!abs) return NULL;
    if (g_ascii_strncasecmp(abs, "file:", 5) == 0 &&
        (!browser->base_url ||
         g_ascii_strncasecmp(browser->base_url, "file:", 5) != 0)) {
        g_free(abs);
        return NULL;
    }
    if (out_is_video) *out_is_video = is_video ? 1 : 0;
    if (out_stream) *out_stream = stream ? 1 : 0;
    return abs;
}

int
ns_browser_find(ns_browser *browser, const char *query, int case_sensitive,
                int direction, int from_y, int *out_total, int *out_current,
                int *out_y)
{
    if (out_total) *out_total = 0;
    if (out_current) *out_current = 0;
    if (out_y) *out_y = 0;
    if (!browser || !browser->layout) return -1;

    gboolean cs = case_sensitive != 0;
    if (!query || !*query) {
        g_clear_pointer(&browser->search_query, g_free);
        browser->search_active = NULL;
        browser->search_case = cs;
        return 0;
    }

    if (!browser->search_query || strcmp(browser->search_query, query) != 0 ||
        browser->search_case != cs) {
        g_free(browser->search_query);
        browser->search_query = g_strdup(query);
        browser->search_active = NULL;
    }
    browser->search_case = cs;

    guint total = ns_box_count_matches(browser->layout, query, cs);
    if (out_total) *out_total = (int)total;
    if (total == 0) {
        browser->search_active = NULL;
        return 0;
    }

    double cur_y = browser->search_active ? browser->search_active->y
                                          : (double)from_y;
    const ns_box *target = NULL;
    if (direction == 2) {
        target = ns_box_first_match_above(browser->layout, query, cur_y, cs);
        if (!target)
            target = ns_box_first_match_above(browser->layout, query,
                                              G_MAXDOUBLE, cs);
    } else if (direction == 1) {
        target = ns_box_first_match_below(browser->layout, query, cur_y + 2,
                                          cs);
        if (!target)
            target = ns_box_first_match_below(browser->layout, query, -1, cs);
    } else {
        target = ns_box_first_match_below(browser->layout, query,
                                          (double)from_y - 1, cs);
        if (!target)
            target = ns_box_first_match_below(browser->layout, query, -1, cs);
    }

    browser->search_active = target;
    if (target) {
        if (out_y) *out_y = (int)target->y;
        if (out_current)
            *out_current = (int)ns_box_match_ordinal(browser->layout, query,
                                                     target, cs);
    }
    return 0;
}

char *
ns_browser_take_post(ns_browser *browser, size_t *out_len, char **out_ct)
{
    if (out_len) *out_len = 0;
    if (out_ct) *out_ct = NULL;
    if (!browser || !browser->pending_post_body) return NULL;
    char *body = browser->pending_post_body;
    browser->pending_post_body = NULL;
    if (out_len) *out_len = browser->pending_post_len;
    browser->pending_post_len = 0;
    if (out_ct) *out_ct = browser->pending_post_ct;
    else        g_free(browser->pending_post_ct);
    browser->pending_post_ct = NULL;
    return body;
}

static gboolean
browser_legacy_form_submission(ns_browser *b, const ns_node *form,
                               const ns_node *clicked,
                               ns_js_form_submission *sub)
{
    memset(sub, 0, sizeof *sub);
    gboolean from_text = clicked && ns_node_is_text_input(clicked);
    const char *method = ns_element_get_attr(form, "method");
    const char *formmethod = (clicked && !from_text)
                             ? ns_element_get_attr(clicked, "formmethod") : NULL;
    if (formmethod && *formmethod) method = formmethod;
    sub->is_post = method && g_ascii_strcasecmp(method, "post") == 0;
    const char *action = ns_element_get_attr(form, "action");
    const char *formaction = (clicked && !from_text)
                             ? ns_element_get_attr(clicked, "formaction") : NULL;
    sub->action = g_strdup(formaction && *formaction ? formaction : action);
    const char *target = ns_element_get_attr(form, "target");
    const char *formtarget = (clicked && !from_text)
                             ? ns_element_get_attr(clicked, "formtarget") : NULL;
    sub->target = g_strdup(formtarget && *formtarget ? formtarget : target);
    GString *pairs = g_string_new(NULL);
    gboolean first = TRUE;
    ns_form_set_submission_charset(b->doc_charset);
    ns_form_collect_inputs(form, b->doc, b->doc, pairs, &first, clicked);
    ns_form_set_submission_charset(NULL);
    sub->body_len = pairs->len;
    sub->body = g_string_free(pairs, FALSE);
    sub->content_type = g_strdup("application/x-www-form-urlencoded");
    return TRUE;
}

static void
browser_perform_form_navigation(ns_browser *b, const ns_node *form,
                                const ns_node *clicked,
                                gboolean user_activated)
{
    if (!b || !form || !b->doc) return;
    gboolean from_text = clicked && ns_node_is_text_input(clicked);
    const char *method = ns_element_get_attr(form, "method");
    const char *formmethod = (clicked && !from_text)
                             ? ns_element_get_attr(clicked, "formmethod") : NULL;
    if (formmethod && *formmethod) method = formmethod;
    if (method && g_ascii_strcasecmp(method, "dialog") == 0) {
        if (b->js && ns_js_form_dialog_submit(b->js, form, clicked))
            b->dirty = TRUE;
        return;
    }

    ns_js_form_submission sub;
    gboolean prepared = b->js
        ? ns_js_form_prepare_submission(b->js, form, clicked, &sub)
        : browser_legacy_form_submission(b, form, clicked, &sub);
    if (!prepared || sub.is_dialog) {
        ns_js_form_submission_clear(&sub);
        return;
    }
    if (b->js && !ns_js_sandbox_allows_form_navigation(b->js, form, sub.target,
                                                       user_activated)) {
        ns_js_form_submission_clear(&sub);
        return;
    }
    const char *frame_url = b->js ? ns_js_node_frame_url(b->js, form) : NULL;
    g_autofree char *base = frame_url ? NULL : browser_document_base(b);
    const char *doc_url = frame_url ? frame_url : b->base_url;
    const char *resolve_base = base ? base : doc_url;
    if (!resolve_base || g_str_has_prefix(resolve_base, "about:"))
        resolve_base = b->base_url;
    char *abs_action = (sub.action && *sub.action)
        ? ns_url_resolve(resolve_base, sub.action)
        : g_strdup(doc_url);
    if (!abs_action || !browser_allows_navigation_url(b, abs_action) ||
        (b->js && !ns_js_csp_form_action_allowed(b->js, form, abs_action))) {
        g_free(abs_action);
        ns_js_form_submission_clear(&sub);
        return;
    }

    if (sub.is_post) {
        if (b->js && ns_js_form_submit_into_frame(b->js, form, sub.target,
                                                  abs_action, sub.body,
                                                  sub.body_len,
                                                  sub.content_type)) {
            sub.body = NULL;
            g_free(abs_action);
            ns_js_form_submission_clear(&sub);
            b->dirty = TRUE;
            return;
        }
        ns_js_note_nav_initiator(b->js, ns_js_enclosing_frame(form), FALSE);
        browser_set_pending_nav(b, abs_action);
        if (b->pending_nav) {
            g_free(b->pending_post_body);
            g_free(b->pending_post_ct);
            b->pending_post_len = sub.body_len;
            b->pending_post_body = g_steal_pointer(&sub.body);
            b->pending_post_ct = g_steal_pointer(&sub.content_type);
        }
        ns_js_form_submission_clear(&sub);
        return;
    }

    char *full = ns_js_form_get_action_url(abs_action, sub.body);
    g_free(abs_action);
    if (b->js && ns_js_form_submit_into_frame(b->js, form, sub.target, full,
                                              NULL, 0, NULL)) {
        g_free(full);
        ns_js_form_submission_clear(&sub);
        b->dirty = TRUE;
        return;
    }
    ns_js_form_submission_clear(&sub);
    ns_js_note_nav_initiator(b->js, ns_js_enclosing_frame(form), FALSE);
    browser_set_pending_nav(b, full);
}

static void
browser_js_form_submit(const ns_node *form, const ns_node *submitter,
                       gpointer user_data)
{
    ns_browser *b = user_data;
    if (!b || !form) return;
    browser_perform_form_navigation(b, form, submitter ? submitter : form,
                                    FALSE);
}

static void
browser_submit_form(ns_browser *b, const ns_node *clicked)
{
    if (!clicked || !b->doc) return;
    gboolean from_text = ns_node_is_text_input(clicked);
    gboolean from_form = ns_node_is_tag(clicked, NS_TAG_FORM);
    if (!from_text && !from_form && !ns_form_is_submit_trigger(clicked))
        return;
    const ns_node *form = from_form ? clicked : ns_form_owner(clicked, b->doc);
    if (!form) return;
    if (from_text) {
        const ns_node *def = ns_form_default_button(form, b->doc);
        if (def) {
            if (ns_element_effectively_disabled(def)) return;
            clicked = def;
        }
    }

    if (!ns_element_get_attr(form, "novalidate") &&
        !ns_element_get_attr(clicked, "formnovalidate")) {
        const ns_node *bad = ns_form_first_invalid(form, b->doc, b->doc);
        if (bad) {
            if (b->js) ns_js_dispatch_event(b->js, bad, "invalid", NULL);
            return;
        }
    }

    if (b->js) {
        gboolean prevented = FALSE;
        ns_js_dispatch_submit_event(b->js, form, clicked, &prevented);
        if (ns_js_consume_mutated(b->js)) b->dirty = TRUE;
        if (prevented) return;
    }

    browser_perform_form_navigation(b, form, clicked, TRUE);
}

static const ns_node *
browser_hit_node(ns_browser *browser, int x, int y)
{
    return ns_box_hit_node(browser->layout, (double)x, (double)y);
}

static char *
browser_finish_pointer_input(ns_browser *browser, int *out_changed)
{
    if (browser->js) {
        if (ns_js_run_animation_frame(browser->js)) browser->dirty = TRUE;
        if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
    }
    if (browser->dirty) {
        browser_relayout(browser);
        browser->dirty = FALSE;
        if (out_changed) *out_changed = 1;
    }
    char *nav = browser->pending_nav;
    browser->pending_nav = NULL;
    return nav;
}

static char *
browser_press_aux(ns_browser *browser, int x, int y, int mods, int button,
                  int clicks)
{
    ns_js_note_pointer_input(browser->js, TRUE);
    browser_damp_reset(browser);
    g_clear_pointer(&browser->pending_nav, g_free);
    const ns_node *node = browser_hit_node(browser, x, y);
    if (browser->js) node = ns_js_pointer_event_target(browser->js, node);
    gboolean first = browser->buttons_down == 0;
    browser->buttons_down |= browser_button_bit(button);
    browser->aux_press_node = node;
    browser->aux_press_button = button;
    browser->aux_press_mods = mods;
    if (browser->js && node) {
        if (first)
            browser_mouse_dispatch(browser, node, "pointerdown", x, y, button,
                                   -1, mods, NULL, NULL);
        browser_mouse_dispatch(browser, node, "mousedown", x, y, button,
                               clicks, mods, NULL, NULL);
        if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
    }
    return browser_finish_pointer_input(browser, NULL);
}

char *
ns_browser_press(ns_browser *browser, int x, int y, int mods)
{
    return ns_browser_press_full(browser, x, y, mods, 0, 1);
}

static void browser_end_composition(ns_browser *b);

char *
ns_browser_press_full(ns_browser *browser, int x, int y, int mods, int button,
                      int clicks)
{
    if (!browser || !browser->layout) return NULL;
    if (button != 0)
        return browser_press_aux(browser, x, y, mods, button, clicks);
    ns_js_note_pointer_input(browser->js, TRUE);
    browser_damp_reset(browser);
    g_clear_pointer(&browser->pending_nav, g_free);
    browser_end_composition(browser);
    gboolean extending = (mods & 1) != 0 &&
                         ns_selection_has_range(&browser->selection);
    if (!extending) {
        ns_selection_clear(&browser->selection);
        browser_sync_js_selection(browser);
    }
    browser->selection_dragged = FALSE;

    const ns_node *node = browser_hit_node(browser, x, y);
    browser->press_node = node;
    browser->press_x = x;
    browser->press_y = y;
    browser->press_mods = mods;
    browser->press_active = node != NULL;

    ns_css_set_active_node(node);
    if (node && ns_render_page_uses_active()) {
        browser_relayout(browser);
        browser->dirty = FALSE;
    }

    gboolean first = browser->buttons_down == 0;
    browser->buttons_down |= browser_button_bit(0);
    const ns_node *target = browser->js
        ? ns_js_pointer_event_target(browser->js, node) : node;
    gboolean mousedown_prevented = FALSE;
    if (browser->js && target) {
        if (first)
            browser_mouse_dispatch(browser, target, "pointerdown", x, y, 0,
                                   -1, mods, NULL, NULL);
        browser_mouse_dispatch(browser, target, "mousedown", x, y, 0,
                               clicks, mods, NULL, &mousedown_prevented);
        if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
        if (!mousedown_prevented && clicks < 2)
            ns_js_drag_pointer_down(browser->js, target, x, y,
                                    NS_BROWSER_DRAG_THRESHOLD_PX);
    }

    gboolean in_datalist = FALSE;
    for (const ns_node *a = node; a; a = a->parent)
        if (ns_node_is_tag(a, NS_TAG_DATALIST)) { in_datalist = TRUE; break; }
    if (browser->js && !in_datalist && !mousedown_prevented) {
        const ns_node *focus = NULL;
        for (const ns_node *a = node; a; a = a->parent)
            if (ns_node_is_focusable(a)) { focus = a; break; }
        const ns_node *focused_before = ns_js_focused_node(browser->js);
        ns_js_focus_from_pointer(browser->js, node);
        const ns_node *field = browser_editable_at(browser, x, y);
        gsize offset = 0;
        if (field && field == ns_js_focused_node(browser->js) &&
            ns_box_field_value_offset_at(browser->layout, field, (double)x,
                                         (double)y, &offset)) {
            browser->caret_byte = offset;
            if (!(mods & 1) || field != focused_before)
                browser->sel_anchor_byte = offset;
            browser_sync_field_selection(browser);
        } else {
            const char *val = focus ? ns_node_editable_value(focus) : NULL;
            browser->caret_byte = val ? strlen(val) : 0;
            browser->sel_anchor_byte = browser->caret_byte;
        }
        browser->datalist_suppressed =
            !(focus && ns_node_is_tag(focus, NS_TAG_INPUT) &&
              ns_element_get_attr(focus, "list") != NULL);
        if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
    }

    browser_range_drag_end(browser);
    const ns_node *range = ns_box_hit_form_dom(browser->layout, (double)x,
                                               (double)y);
    if (browser_node_is_range(range)) {
        browser->range_drag = (ns_node *)range;
        browser->range_drag_start =
            g_strdup(ns_node_editable_value(browser->range_drag));
        const ns_box *hit = NULL;
        double local_x = x, local_y = y;
        ns_box_hit_element(browser->layout, (double)x, (double)y, &hit,
                           &local_x, &local_y);
        browser->range_shift_x = hit ? x - local_x : 0;
        browser->range_shift_y = hit ? y - local_y : 0;
        browser_range_set_from_point(browser, browser->range_drag, x, y);
    }

    if (browser->js) {
        if (ns_js_run_animation_frame(browser->js)) browser->dirty = TRUE;
        if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
    }
    if (browser->dirty) {
        browser_relayout(browser);
        browser->dirty = FALSE;
    }

    char *nav = browser->pending_nav;
    browser->pending_nav = NULL;
    return nav;
}

static gboolean
ns_is_dropdown_select(const ns_node *n)
{
    if (!ns_node_is_tag(n, NS_TAG_SELECT)) return FALSE;
    if (ns_element_get_attr(n, "multiple")) return FALSE;
    const char *sz = ns_element_get_attr(n, "size");
    if (sz && atoi(sz) > 1) return FALSE;
    return TRUE;
}

static gboolean
browser_datalist_click(ns_browser *browser, const ns_node *node)
{
    const ns_node *option = NULL, *dl = NULL;
    for (const ns_node *a = node; a; a = a->parent) {
        if (!option && ns_node_is_tag(a, NS_TAG_OPTION)) option = a;
        if (ns_node_is_tag(a, NS_TAG_DATALIST)) { dl = a; break; }
        if (ns_node_is_tag(a, NS_TAG_SELECT)) return FALSE;
    }
    if (!option || !dl || !browser->js) return FALSE;
    ns_node *inp = (ns_node *)ns_js_focused_node(browser->js);
    if (!inp || !ns_node_is_tag(inp, NS_TAG_INPUT)) return FALSE;
    const char *ov = ns_element_get_attr(option, "value");
    char *val = (ov && *ov) ? g_strdup(ov) : ns_option_label_dup(option);
    const char *cur = ns_node_editable_value(inp);
    browser_input_replace(browser, inp, 0, cur ? strlen(cur) : 0,
                          val ? val : "", "insertReplacementText");
    ns_js_commit_change(browser->js, inp);
    ns_js_consume_mutated(browser->js);
    g_free(val);
    browser->datalist_suppressed = TRUE;
    browser->dirty = TRUE;
    return TRUE;
}

static gboolean
browser_input_takes_date_picker(const ns_node *node)
{
    const char *type = node && ns_node_is_tag(node, NS_TAG_INPUT)
        ? ns_element_get_attr(node, "type") : NULL;
    return type && g_ascii_strcasecmp(type, "date") == 0 &&
           !ns_element_effectively_disabled(node) &&
           !ns_element_get_attr(node, "readonly");
}

static void
browser_date_picker_open(ns_browser *browser, const ns_node *input)
{
    int year = 0, month = 0, day = 0;
    const char *value = ns_input_used_value(input);
    if (!value || sscanf(value, "%d-%d-%d", &year, &month, &day) != 3 ||
        !g_date_valid_dmy((GDateDay)day, (GDateMonth)month, (GDateYear)year)) {
        GDateTime *now = g_date_time_new_now_local();
        year = g_date_time_get_year(now);
        month = g_date_time_get_month(now);
        g_date_time_unref(now);
    }
    browser->date_picker_input = input;
    browser->date_picker_year = year;
    browser->date_picker_month = month;
}

static void
browser_date_picker_turn_page(ns_browser *browser, int months)
{
    int index = browser->date_picker_year * 12 + browser->date_picker_month -
                1 + months;
    if (index < 12 || index >= 10000 * 12) return;
    browser->date_picker_year = index / 12;
    browser->date_picker_month = index % 12 + 1;
}

static gboolean
browser_date_picker_click(ns_browser *browser, const ns_node *node,
                          int x, int y)
{
    if (!browser_input_takes_date_picker(node)) return FALSE;
    int code = browser->date_picker_input == node && browser->layout
        ? ns_layout_date_picker_hit(browser->layout, (double)x, (double)y, node)
        : 0;
    browser->dirty = TRUE;
    if (code == 0) {
        if (browser->date_picker_input == node)
            browser->date_picker_input = NULL;
        else
            browser_date_picker_open(browser, node);
        return FALSE;
    }
    if (code == NS_DATE_PICKER_PREVIOUS || code == NS_DATE_PICKER_NEXT) {
        browser_date_picker_turn_page(browser,
                                      code == NS_DATE_PICKER_NEXT ? 1 : -1);
        return TRUE;
    }
    char iso[16];
    g_snprintf(iso, sizeof iso, "%04d-%02d-%02d", code / 10000,
               code / 100 % 100, code % 100);
    ns_node *input = (ns_node *)node;
    const char *current = ns_node_editable_value(input);
    browser_input_replace(browser, input, 0, current ? strlen(current) : 0,
                          iso, "insertReplacementText");
    if (browser->js) {
        ns_js_commit_change(browser->js, input);
        ns_js_consume_mutated(browser->js);
    }
    browser->date_picker_input = NULL;
    return TRUE;
}

static void
browser_date_entry_type(ns_browser *b, ns_node *input, const char *text)
{
    if (b->date_entry_input != input) {
        b->date_entry_input = input;
        b->date_entry_digits[0] = '\0';
    }
    char **langs = ns_net_navigator_languages();
    for (const char *p = text; *p; p++)
        if (g_ascii_isdigit(*p) || g_ascii_ispunct(*p) || *p == ' ')
            ns_dt_date_entry_push(b->date_entry_digits,
                                  sizeof b->date_entry_digits, *p, langs[0]);
    char iso[16];
    if (ns_dt_date_entry_iso(b->date_entry_digits, langs[0], iso, sizeof iso)) {
        const char *current = ns_node_editable_value(input);
        browser_input_replace(b, input, 0, current ? strlen(current) : 0,
                              iso, "insertText");
        if (b->js) {
            ns_js_commit_change(b->js, input);
            ns_js_consume_mutated(b->js);
        }
        b->date_entry_digits[0] = '\0';
    } else if (strlen(b->date_entry_digits) >= 8) {
        b->date_entry_digits[0] = '\0';
    }
    g_strfreev(langs);
    b->date_picker_input = NULL;
    b->dirty = TRUE;
}

static gboolean
browser_date_entry_key(ns_browser *b, ns_node *input, const char *key)
{
    if (!key || (strcmp(key, "Backspace") != 0 && strcmp(key, "Delete") != 0))
        return FALSE;
    gsize n = b->date_entry_input == input ? strlen(b->date_entry_digits) : 0;
    if (n > 0) {
        b->date_entry_digits[n - 1] = '\0';
    } else {
        const char *current = ns_node_editable_value(input);
        if (current && *current) {
            browser_input_replace(b, input, 0, strlen(current), NULL,
                                  "deleteContentBackward");
            if (b->js) {
                ns_js_commit_change(b->js, input);
                ns_js_consume_mutated(b->js);
            }
        }
    }
    return TRUE;
}

static gboolean
browser_dropdown_click(ns_browser *browser, const ns_node *node)
{
    if (browser_datalist_click(browser, node)) return TRUE;
    const ns_node *option = NULL, *select = NULL;
    for (const ns_node *a = node; a; a = a->parent) {
        if (!option && ns_node_is_tag(a, NS_TAG_OPTION)) option = a;
        if (ns_node_is_tag(a, NS_TAG_SELECT)) { select = a; break; }
    }
    if (select && option && !ns_is_dropdown_select(select) &&
        !ns_element_effectively_disabled(select)) {
        gboolean multiple = ns_element_get_attr(select, "multiple") != NULL;
        gboolean toggle = multiple && (browser->press_mods & 2) != 0;
        if (browser->js) {
            if (toggle)
                ns_js_select_toggle_option(browser->js, (ns_node *)option);
            else
                ns_js_select_choose_option(browser->js, (ns_node *)option);
            ns_js_consume_mutated(browser->js);
        }
        browser->dirty = TRUE;
        return TRUE;
    }
    if (browser->open_select && option && select == browser->open_select) {
        if (browser->js &&
            ns_js_select_choose_option(browser->js, (ns_node *)option)) {
            ns_js_consume_mutated(browser->js);
            browser->open_select = NULL;
        }
        browser->dirty = TRUE;
        return TRUE;
    }
    if (select && ns_is_dropdown_select(select) &&
        !ns_element_effectively_disabled(select)) {
        browser->open_select =
            (browser->open_select == select) ? NULL : select;
        browser->dirty = TRUE;
        return TRUE;
    }
    if (browser->open_select) {
        browser->open_select = NULL;
        browser->dirty = TRUE;
    }
    return FALSE;
}

static const ns_node *
browser_common_ancestor(const ns_node *a, const ns_node *b)
{
    for (const ns_node *x = a; x; x = x->parent)
        for (const ns_node *y = b; y; y = y->parent)
            if (x == y) return x;
    return NULL;
}

char *
ns_browser_release_click(ns_browser *browser, int *out_changed)
{
    if (!browser) {
        if (out_changed) *out_changed = -1;
        return NULL;
    }
    return ns_browser_release_click_at(browser, browser->press_x,
                                       browser->press_y, out_changed);
}

char *
ns_browser_release_click_at(ns_browser *browser, int x, int y,
                            int *out_changed)
{
    return ns_browser_release_full(browser, x, y, 0, 1, out_changed, NULL);
}

static const char *
browser_link_href(ns_browser *browser, const ns_node *node, int x, int y,
                  const char **out_download)
{
    *out_download = NULL;
    for (const ns_node *a = node; a; a = a->parent) {
        if (!browser_node_is_hyperlink(a)) continue;
        const char *h = ns_element_get_attr(a, "href");
        if (h && *h) {
            *out_download = ns_element_get_attr(a, "download");
            return h;
        }
    }
    return browser->layout
        ? ns_box_hit_link(browser->layout, (double)x, (double)y) : NULL;
}

static gboolean
browser_follow_link(ns_browser *browser, const ns_node *node, const char *href,
                    gboolean save, const char *filename, gboolean new_tab)
{
    const ns_node *link = node;
    while (link && !(browser_node_is_hyperlink(link) &&
                     ns_element_get_attr(link, "href")))
        link = link->parent;
    const ns_node *frame = ns_js_enclosing_frame(link);
    g_autofree char *framed_url = frame && browser->js
        ? ns_js_link_url(browser->js, link) : NULL;
    const char *url = framed_url ? framed_url : href;
    if (save) {
        if (!ns_js_link_allows_downloads(browser->js, link)) return FALSE;
        if (!browser->js) {
            g_autofree char *base = browser_document_base(browser);
            g_autofree char *resolved = ns_url_resolve(base, url);
            browser_js_download(url, NULL,
                                ns_url_same_origin(browser->base_url, resolved)
                                    ? filename : NULL, browser);
            return FALSE;
        }
        g_autofree char *link_url = ns_js_link_url(browser->js, link);
        g_autofree char *requester = ns_js_node_requester(browser->js, link);
        const char *file_url = link_url ? link_url : url;
        browser_js_download(file_url, requester,
                            ns_js_link_download_name(browser->js, link,
                                                     file_url), browser);
        return FALSE;
    }
    if (browser->js &&
        ns_js_follow_link_in_frame(browser->js, link, TRUE, new_tab)) {
        if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
        return FALSE;
    }
    ns_js_note_nav_initiator(browser->js, frame, FALSE);
    browser_set_pending_nav(browser, browser_resolve_navigation(browser, url));
    return browser->pending_nav != NULL;
}

static char *
browser_release_aux(ns_browser *browser, int x, int y, int button, int clicks,
                    int *out_changed, int *out_newtab)
{
    browser_damp_reset(browser);
    g_clear_pointer(&browser->pending_nav, g_free);
    browser_prune_cached_nodes(browser);
    int bit = browser_button_bit(button);
    gboolean held = (browser->buttons_down & bit) != 0;
    browser->buttons_down &= ~bit;
    const ns_node *hit = browser->layout ? browser_hit_node(browser, x, y)
                                         : NULL;
    const ns_node *up = browser->js
        ? ns_js_pointer_event_target(browser->js, hit) : hit;
    const ns_node *press = browser->aux_press_button == button
        ? browser->aux_press_node : NULL;
    if (press) browser->aux_press_node = NULL;
    int mods = browser->aux_press_mods;
    gboolean prevented = FALSE;
    if (browser->js && up) {
        if (!browser->buttons_down)
            browser_mouse_dispatch(browser, up, "pointerup", x, y, button, -1,
                                   mods, NULL, NULL);
        browser_mouse_dispatch(browser, up, "mouseup", x, y, button, clicks,
                               mods, NULL, NULL);
    }
    const ns_node *node = held && press && up
        ? browser_common_ancestor(press, up) : NULL;
    if (browser->js && node)
        browser_mouse_dispatch(browser, node, "auxclick", x, y, button, clicks,
                               mods, NULL, &prevented);
    if (browser->js && !browser->buttons_down)
        ns_js_release_pointer_capture(browser->js);
    if (browser->js && ns_js_consume_mutated(browser->js))
        browser->dirty = TRUE;
    if (!prevented && node && button == 1 && !browser->pending_nav) {
        const char *download = NULL;
        const char *href = browser_link_href(browser, node, x, y, &download);
        if (href && *href && !download &&
            browser_follow_link(browser, node, href, FALSE, NULL, TRUE) &&
            out_newtab)
            *out_newtab = 1;
    }
    return browser_finish_pointer_input(browser, out_changed);
}

char *
ns_browser_release_full(ns_browser *browser, int x, int y, int button,
                        int clicks, int *out_changed, int *out_newtab)
{
    if (out_changed) *out_changed = 0;
    if (out_newtab) *out_newtab = 0;
    if (!browser) {
        if (out_changed) *out_changed = -1;
        return NULL;
    }
    if (button != 0)
        return browser_release_aux(browser, x, y, button, clicks, out_changed,
                                   out_newtab);
    browser_damp_reset(browser);
    g_clear_pointer(&browser->pending_nav, g_free);

    browser_prune_cached_nodes(browser);
    const ns_node *press = browser->press_active ? browser->press_node : NULL;
    const ns_node *up = press;
    if (press && browser->layout &&
        (x != browser->press_x || y != browser->press_y)) {
        const ns_node *hit = browser_hit_node(browser, x, y);
        if (hit) up = hit;
    }
    if (browser->js)
        up = ns_js_pointer_event_target(browser->js, up);
    const ns_node *node = up == press ? press
                                      : browser_common_ancestor(press, up);
    int mods = browser->press_mods;
    browser->press_node = NULL;
    browser->press_active = FALSE;
    browser->buttons_down &= ~browser_button_bit(0);
    if (browser->js && ns_js_drag_pointer_up(browser->js, up, x, y)) {
        browser->selection_dragged = FALSE;
        ns_css_set_active_node(NULL);
        if (!browser->buttons_down)
            ns_js_release_pointer_capture(browser->js);
        if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
        if (browser->dirty) {
            browser_relayout(browser);
            browser->dirty = FALSE;
            if (out_changed) *out_changed = 1;
        }
        return NULL;
    }

    gboolean selected = browser->selection_dragged &&
                        ns_selection_has_range(&browser->selection);
    gboolean drag_selected = selected && clicks < 2;
    browser->selection_dragged = FALSE;
    browser_range_drag_end(browser);

    gboolean prevented = FALSE;
    gboolean newtab = FALSE;
    if (browser->js && up) {
        if (!browser->buttons_down)
            browser_mouse_dispatch(browser, up, "pointerup", x, y, 0, -1,
                                   mods, NULL, NULL);
        browser_mouse_dispatch(browser, up, "mouseup", x, y, 0, clicks, mods,
                               NULL, NULL);
    }
    if (browser->js && node) {
        if (!drag_selected) {
            browser_mouse_dispatch(browser, node, "click", x, y, 0, clicks,
                                   mods, NULL, &prevented);
            if (clicks == 2)
                browser_mouse_dispatch(browser, node, "dblclick", x, y, 0,
                                       clicks, mods, NULL, NULL);
        }
        if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
    }
    if (browser->js && !browser->buttons_down)
        ns_js_release_pointer_capture(browser->js);
    if (selected) prevented = TRUE;

    gboolean select_consumed =
        !prevented && node &&
        (browser_date_picker_click(browser, node, x, y) ||
         browser_dropdown_click(browser, node));

    if (!select_consumed) {
    const ns_node *focused_before = ns_js_focused_node(browser->js);
    if (!prevented && browser->js && node &&
        ns_js_click_activate(browser->js, node))
        browser->dirty = TRUE;
    const ns_node *focused_now = ns_js_focused_node(browser->js);
    if (focused_now != focused_before && ns_node_is_editable(focused_now)) {
        browser->caret_byte = strlen(ns_node_editable_value(focused_now));
        browser->sel_anchor_byte = browser->caret_byte;
        browser->dirty = TRUE;
    }

    if (!prevented && node && browser->js &&
        ns_js_activate_summary(browser->js, node)) {
        if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
    } else if (!prevented && !browser->pending_nav && node &&
        ns_form_is_submit_trigger(node)) {
        browser_submit_form(browser, node);
    } else if (!prevented && node && browser->js && browser->doc &&
               ns_form_is_reset_trigger(node)) {
        ns_node *form = (ns_node *)ns_form_owner(node, browser->doc);
        if (form) {
            ns_js_form_reset(browser->js, form);
            if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
        }
    } else if (!prevented && !browser->pending_nav) {
        const char *download = NULL;
        const char *href = browser_link_href(browser, node, x, y, &download);
        gboolean wants_tab = (mods & (2 | 8)) != 0;
        if (href && *href &&
            browser_follow_link(browser, node, href, download != NULL,
                                download, wants_tab))
            newtab = wants_tab;
    }
    }

    const ns_node *prev = ns_css_set_active_node(NULL);
    if (prev && ns_render_page_uses_active())
        browser->dirty = TRUE;

    char *nav = browser_finish_pointer_input(browser, out_changed);
    if (out_newtab && newtab && nav) *out_newtab = 1;
    return nav;
}

int
ns_browser_release(ns_browser *browser)
{
    int changed = 0;
    char *nav = ns_browser_release_click(browser, &changed);
    free(nav);
    return changed;
}

static void
browser_video_click_toggle(ns_browser *browser, int x, int y)
{
    if (!browser || !browser->layout || !browser->videos) return;
    const ns_box *hit = ns_box_hit_test(browser->layout, (double)x, (double)y);
    for (const ns_box *b = hit; b; b = b->parent) {
        if (!b->media || !b->media->video) continue;
        ns_video *iv = b->media->video;
        if (iv->is_live || !iv->player) return;
        if (browser->js && b->dom &&
            ns_js_node_has_click_handler(browser->js, b->dom))
            return;
        ns_video_cache_toggle(browser->videos, iv, g_get_monotonic_time());
        browser->dirty = TRUE;
        return;
    }
}

char *
ns_browser_click(ns_browser *browser, int x, int y, int mods)
{
    char *nav = ns_browser_press(browser, x, y, mods);
    if (nav && *nav) {
        if (browser) {
            browser->press_node = NULL;
            browser->press_active = FALSE;
            ns_css_set_active_node(NULL);
        }
        return nav;
    }
    free(nav);
    char *out = ns_browser_release_click(browser, NULL);
    if (!out || !*out)
        browser_video_click_toggle(browser, x, y);
    return out;
}

static void
browser_adopt_control_selection(ns_browser *b, const ns_node *node)
{
    gsize anchor = 0, caret = 0;
    if (ns_js_focused_node(b->js) != node ||
        !ns_js_get_text_control_selection(b->js, node, &anchor, &caret))
        return;
    b->sel_anchor_byte = anchor;
    b->caret_byte = caret;
}

static void
browser_input_replace(ns_browser *b, ns_node *node, gsize del_start,
                      gsize del_end, const char *insert,
                      const char *input_type)
{
    const char *cur = ns_node_editable_value(node);
    if (!cur) return;
    gsize cur_len = strlen(cur);
    if (del_start > cur_len) del_start = cur_len;
    if (del_end > cur_len) del_end = cur_len;
    if (del_end < del_start) del_end = del_start;
    gsize ins_len = insert ? strlen(insert) : 0;

    GString *s = g_string_sized_new(cur_len - (del_end - del_start) + ins_len);
    g_string_append_len(s, cur, (gssize)del_start);
    if (ins_len) g_string_append_len(s, insert, (gssize)ins_len);
    g_string_append_len(s, cur + del_end, (gssize)(cur_len - del_end));

    const char *data = strcmp(input_type, "insertLineBreak") == 0 ? NULL
                                                                   : insert;
    if (b->js) {
        gboolean prevented = FALSE;
        ns_js_dispatch_input_event(b->js, node, "beforeinput", input_type,
                                   data, &prevented);
        if (strcmp(input_type, "insertCompositionText") == 0)
            ns_js_dispatch_composition_event(b->js, node, "compositionupdate",
                                             insert);
        if (prevented || ns_js_focused_node(b->js) != node) {
            g_string_free(s, TRUE);
            return;
        }
        ns_js_note_user_edit(b->js, node, ns_node_editable_value(node));
    }
    ns_js_set_editable_value(b->js, node, s->str);
    b->caret_byte = del_start + ins_len;
    b->sel_anchor_byte = b->caret_byte;
    g_string_free(s, TRUE);
    ns_js_set_editable_selection(b->js, node, b->sel_anchor_byte,
                                 b->caret_byte, TRUE);
    ns_js_set_text_control_selection(b->js, node, b->sel_anchor_byte,
                                     b->caret_byte);
    if (b->js) {
        ns_js_dispatch_input_event(b->js, node, "input", input_type, data,
                                   NULL);
        (void)ns_js_consume_mutated(b->js);
        browser_adopt_control_selection(b, node);
    }
}

static void
browser_end_composition(ns_browser *b)
{
    if (!b->composition_text) return;
    char *text = g_steal_pointer(&b->composition_text);
    const ns_node *node = b->composition_node;
    b->composition_node = NULL;
    b->composition_start = 0;
    ns_js_set_composing(b->js, FALSE);
    if (b->js && ns_js_focused_node(b->js) == node)
        ns_js_dispatch_composition_event(b->js, node, "compositionend", text);
    b->dirty = TRUE;
    g_free(text);
}

static gboolean
browser_begin_composition(ns_browser *b, ns_node *field, gsize *lo, gsize *hi)
{
    browser_field_selection(b, field, lo, hi);
    char *replaced = g_strndup(ns_node_editable_value(field) + *lo, *hi - *lo);
    ns_js_dispatch_composition_event(b->js, field, "compositionstart",
                                     replaced);
    g_free(replaced);
    if (ns_js_focused_node(b->js) != field || !ns_node_editable_value(field))
        return FALSE;
    browser_field_selection(b, field, lo, hi);
    b->composition_node = field;
    b->composition_start = *lo;
    b->composition_text = g_strdup("");
    ns_js_set_composing(b->js, TRUE);
    return TRUE;
}

static gboolean
browser_compose(ns_browser *b, const char *text, int caret_chars)
{
    if (b->composition_text && !browser_composing(b))
        browser_end_composition(b);
    ns_node *field = browser_focused_field(b);
    if (!browser_field_writable(field) ||
        browser_input_takes_date_picker(field) ||
        !ns_node_editable_value(field) ||
        (!*text && !b->composition_text))
        return FALSE;
    gsize lo, hi;
    if (b->composition_text) {
        lo = b->composition_start;
        hi = lo + strlen(b->composition_text);
    } else if (!browser_begin_composition(b, field, &lo, &hi)) {
        return FALSE;
    }
    g_free(b->composition_text);
    b->composition_text = g_strdup(text);
    browser_input_replace(b, field, lo, hi, text, "insertCompositionText");
    if (browser_composing(b) && caret_chars >= 0 &&
        caret_chars < g_utf8_strlen(text, -1)) {
        b->caret_byte = lo + (gsize)(g_utf8_offset_to_pointer(text,
                                                              caret_chars) -
                                     text);
        b->sel_anchor_byte = b->caret_byte;
    }
    b->dirty = TRUE;
    return TRUE;
}

static void
browser_type_over(ns_browser *b, ns_node *node, gsize lo, gsize hi,
                  const char *insert, const char *input_type)
{
    if (!ns_node_is_contenteditable_host(node) &&
        ns_element_get_attr(node, "readonly"))
        return;
    const char *cur = ns_node_editable_value(node);
    if (!cur) return;
    g_autofree char *clipped = NULL;
    if (insert) {
        gsize len = strlen(insert);
        gsize room = ns_form_insert_room(node, cur, lo, hi, insert, len);
        if (room == 0 && len > 0) return;
        insert = clipped = g_strndup(insert, room);
    }
    browser_input_replace(b, node, lo, hi, insert, input_type);
}

static gboolean
browser_edit_key(ns_browser *b, ns_node *node, const char *key, int mods)
{
    gboolean shift = (mods & 1) != 0, ctrl = (mods & 2) != 0;
    if (mods & (4 | 8)) return FALSE;
    const char *cur = ns_node_editable_value(node);
    if (!cur || !key || !*key) return FALSE;
    gsize cur_len = strlen(cur);
    if (b->caret_byte > cur_len) b->caret_byte = cur_len;
    if (b->sel_anchor_byte > cur_len) b->sel_anchor_byte = cur_len;
    gsize sel_lo = b->sel_anchor_byte < b->caret_byte ? b->sel_anchor_byte
                                                      : b->caret_byte;
    gsize sel_hi = b->sel_anchor_byte < b->caret_byte ? b->caret_byte
                                                      : b->sel_anchor_byte;
    gboolean has_sel = sel_lo != sel_hi;
    gboolean multiline = (ns_node_is_tag(node, NS_TAG_TEXTAREA)) ||
                         ns_node_is_contenteditable_host(node);

    if (ctrl) {
        if ((key[0] == 'a' || key[0] == 'A') && !key[1]) {
            b->sel_anchor_byte = 0;
            b->caret_byte = cur_len;
            return TRUE;
        }
        return FALSE;
    }
    if (strcmp(key, "Backspace") == 0) {
        if (has_sel)
            browser_type_over(b, node, sel_lo, sel_hi, NULL,
                              "deleteContentBackward");
        else if (b->caret_byte > 0) {
            const char *prev = g_utf8_prev_char(cur + b->caret_byte);
            browser_type_over(b, node, (gsize)(prev - cur), b->caret_byte,
                              NULL, "deleteContentBackward");
        }
        return TRUE;
    }
    if (strcmp(key, "Delete") == 0) {
        if (has_sel)
            browser_type_over(b, node, sel_lo, sel_hi, NULL,
                              "deleteContentForward");
        else if (b->caret_byte < cur_len) {
            const char *nxt = g_utf8_next_char(cur + b->caret_byte);
            browser_type_over(b, node, b->caret_byte, (gsize)(nxt - cur),
                              NULL, "deleteContentForward");
        }
        return TRUE;
    }
    if (strcmp(key, "ArrowLeft") == 0) {
        if (has_sel && !shift) b->caret_byte = sel_lo;
        else if (b->caret_byte > 0)
            b->caret_byte = (gsize)(g_utf8_prev_char(cur + b->caret_byte) - cur);
        if (!shift) b->sel_anchor_byte = b->caret_byte;
        return TRUE;
    }
    if (strcmp(key, "ArrowRight") == 0) {
        if (has_sel && !shift) b->caret_byte = sel_hi;
        else if (b->caret_byte < cur_len)
            b->caret_byte = (gsize)(g_utf8_next_char(cur + b->caret_byte) - cur);
        if (!shift) b->sel_anchor_byte = b->caret_byte;
        return TRUE;
    }
    if (strcmp(key, "Home") == 0) {
        b->caret_byte = 0;
        if (!shift) b->sel_anchor_byte = 0;
        return TRUE;
    }
    if (strcmp(key, "End") == 0) {
        b->caret_byte = cur_len;
        if (!shift) b->sel_anchor_byte = cur_len;
        return TRUE;
    }
    if (strcmp(key, "Enter") == 0) {
        if (multiline) {
            browser_type_over(b, node, sel_lo, sel_hi, "\n",
                              "insertLineBreak");
            return TRUE;
        }
        if (b->js) {
            ns_js_commit_change(b->js, node);
            if (ns_js_focused_node(b->js) != node) return TRUE;
        }
        browser_submit_form(b, node);
        return TRUE;
    }
    if (g_utf8_strlen(key, -1) == 1 &&
        !g_unichar_iscntrl(g_utf8_get_char(key))) {
        browser_type_over(b, node, sel_lo, sel_hi, key, "insertText");
        return TRUE;
    }
    return FALSE;
}

static int
browser_key_char_code(const char *key)
{
    if (!key || !*key || !g_utf8_validate(key, -1, NULL))
        return 0;
    const char *next = g_utf8_next_char(key);
    if (!next || *next)
        return 0;
    gunichar ch = g_utf8_get_char(key);
    return g_unichar_iscntrl(ch) ? 0 : (int)ch;
}

static gboolean
browser_accesskey_matches(const ns_node *el, const char *key)
{
    const char *ak = ns_element_get_attr(el, "accesskey");
    if (!ak || !*ak || !key || !*key) return FALSE;
    gsize klen = strlen(key);
    for (const char *p = ak; *p;) {
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
        const char *s = p;
        while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r') p++;
        gsize len = (gsize)(p - s);
        if (len == klen && g_ascii_strncasecmp(s, key, len) == 0)
            return TRUE;
    }
    return FALSE;
}

static const ns_node *
browser_find_accesskey(const ns_node *n, const char *key, int depth)
{
    if (!n || depth > 1024) return NULL;
    if (n->kind == NS_NODE_ELEMENT && n->name &&
        g_ascii_strcasecmp(n->name, "template") == 0)
        return NULL;
    if (n->kind == NS_NODE_ELEMENT && browser_accesskey_matches(n, key) &&
        !ns_element_effectively_inert(n))
        return n;
    for (const ns_node *c = n->first_child; c; c = c->next_sibling) {
        const ns_node *m = browser_find_accesskey(c, key, depth + 1);
        if (m) return m;
    }
    return NULL;
}

static gboolean
browser_select_key(ns_browser *browser, ns_node *select, const char *key,
                   int mods)
{
    if (!key || !*key || !browser->js) return FALSE;
    gboolean dropdown = ns_is_dropdown_select(select);
    if (strcmp(key, "ArrowDown") == 0)
        return ns_js_select_step(browser->js, select, +1);
    if (strcmp(key, "ArrowUp") == 0)
        return ns_js_select_step(browser->js, select, -1);
    if (strcmp(key, "Home") == 0)
        return ns_js_select_edge(browser->js, select, FALSE);
    if (strcmp(key, "End") == 0)
        return ns_js_select_edge(browser->js, select, TRUE);
    if (dropdown && (strcmp(key, "Enter") == 0 || strcmp(key, " ") == 0)) {
        browser->open_select = (browser->open_select == select) ? NULL : select;
        return TRUE;
    }
    if (dropdown && strcmp(key, "Escape") == 0 &&
        browser->open_select == select) {
        browser->open_select = NULL;
        return TRUE;
    }
    if ((mods & (2 | 4 | 8)) == 0 && g_utf8_validate(key, -1, NULL) &&
        g_utf8_strlen(key, -1) == 1 && key[0] != ' ' &&
        g_unichar_isprint(g_utf8_get_char(key)))
        return ns_js_select_typeahead(browser->js, select, key);
    return FALSE;
}

static char *
browser_paste_text_for(const ns_node *field, const char *text, gsize lo,
                       gsize hi)
{
    gboolean multiline = ns_node_is_tag(field, NS_TAG_TEXTAREA) ||
                         ns_node_is_contenteditable_host(field);
    gsize len = strlen(text);
    if (!multiline)
        while (len > 0 && (text[len - 1] == '\n' || text[len - 1] == '\r'))
            len--;
    GString *out = g_string_sized_new(len);
    for (gsize i = 0; i < len; i++) {
        char c = text[i];
        if (c == '\r') {
            if (i + 1 < len && text[i + 1] == '\n') i++;
            c = '\n';
        }
        g_string_append_c(out, c == '\n' && !multiline ? ' ' : c);
    }
    g_string_truncate(out, ns_form_insert_room(field,
                                               ns_node_editable_value(field),
                                               lo, hi, out->str, out->len));
    return g_string_free(out, FALSE);
}

static void
browser_paste(ns_browser *browser, const ns_node *target, const char *text)
{
    gboolean prevented = FALSE;
    ns_js_dispatch_clipboard_event(browser->js, target, "paste", text,
                                   &prevented);
    if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
    ns_node *field = browser_focused_field(browser);
    if (prevented || !browser_field_writable(field)) return;
    gsize lo, hi;
    browser_field_selection(browser, field, &lo, &hi);
    char *insert = browser_paste_text_for(field, text, lo, hi);
    if (*insert) {
        browser_input_replace(browser, field, lo, hi, insert,
                              "insertFromPaste");
        browser->datalist_suppressed = FALSE;
        browser->dirty = TRUE;
    }
    g_free(insert);
}

char *
ns_browser_key_full(ns_browser *browser, int kind, const char *key,
                    const char *code, int keycode, int mods,
                    int *out_prevented)
{
    if (out_prevented) *out_prevented = 0;
    if (!browser || !browser->js) return NULL;
    ns_js_note_pointer_input(browser->js, FALSE);
    browser_damp_reset(browser);
    g_clear_pointer(&browser->pending_nav, g_free);

    const ns_node *target = ns_js_focused_node(browser->js);
    if (!target && browser->doc)
        target = ns_node_find_first_element(browser->doc, "body");
    if (!target) return NULL;
    gboolean field_edited = FALSE;

    if (kind == NS_KEY_COMPOSE || kind == NS_KEY_COMPOSE_CANCEL) {
        browser->key_text_suppressed = FALSE;
        const char *text = kind == NS_KEY_COMPOSE && key ? key : "";
        if (g_utf8_validate(text, -1, NULL))
            field_edited = browser_compose(browser, text, keycode);
        if (!*text) browser_end_composition(browser);
        browser->datalist_suppressed = FALSE;
    } else if (kind == NS_KEY_TEXT) {
        const ns_node *f = ns_js_focused_node(browser->js);
        gboolean suppressed = browser->key_text_suppressed;
        browser->key_text_suppressed = FALSE;
        if (browser_composing(browser) && key &&
            g_utf8_validate(key, -1, NULL)) {
            field_edited = browser_compose(browser, key, -1);
            browser_end_composition(browser);
        } else if (!suppressed && browser_input_takes_date_picker(f) && key &&
            *key) {
            browser_date_entry_type(browser, (ns_node *)f, key);
            field_edited = TRUE;
        } else if (!suppressed && browser_takes_typed_text(f) && key &&
                   *key && g_utf8_validate(key, -1, NULL)) {
            const char *cur = ns_node_editable_value(f);
            gsize cur_len = cur ? strlen(cur) : 0;
            if (browser->caret_byte > cur_len)
                browser->caret_byte = cur_len;
            if (browser->sel_anchor_byte > cur_len)
                browser->sel_anchor_byte = cur_len;
            gsize lo = browser->sel_anchor_byte < browser->caret_byte
                       ? browser->sel_anchor_byte : browser->caret_byte;
            gsize hi = browser->sel_anchor_byte < browser->caret_byte
                       ? browser->caret_byte : browser->sel_anchor_byte;
            browser_type_over(browser, (ns_node *)f, lo, hi, key,
                              "insertText");
            browser->datalist_suppressed = FALSE;
            browser->dirty = TRUE;
            field_edited = TRUE;
        }
    } else if (kind == 4) {
        if (key && *key && g_utf8_validate(key, -1, NULL)) {
            browser_paste(browser, target, key);
            field_edited = TRUE;
        }
    } else if (kind == 3) {
        int char_code = browser_key_char_code(key);
        if (!browser->keydown_prevented && char_code > 0 &&
            (mods & (2 | 4 | 8)) == 0) {
            gboolean press_prevented = FALSE;
            ns_js_dispatch_key_event_full(browser->js, target, "keypress",
                                          key ? key : "", code ? code : "",
                                          char_code, char_code,
                                          (mods & 1) != 0, FALSE, FALSE, FALSE,
                                          &press_prevented);
            if (press_prevented) {
                browser->key_text_suppressed = TRUE;
                if (out_prevented) *out_prevented = 1;
            }
            if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
        }
        browser->keydown_prevented = FALSE;
    } else {
        gboolean prevented = FALSE;
        ns_js_dispatch_key_event_full(browser->js, target,
                                      kind == 1 ? "keyup" : "keydown",
                                      key ? key : "", code ? code : "",
                                      keycode, 0,
                                      (mods & 1) != 0, (mods & 2) != 0,
                                      (mods & 4) != 0, (mods & 8) != 0,
                                      &prevented);
        if (out_prevented && prevented)
            *out_prevented = 1;
        browser->keydown_prevented = kind == 0 && prevented;
        browser->key_text_suppressed = kind == 0 && prevented &&
                                       g_strcmp0(key, "Process") != 0;
        if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
        if (kind == 0 && prevented) browser_adopt_page_selection(browser);

        if (kind == 0 && !prevented && key && strcmp(key, "Enter") == 0 &&
            (mods & (2 | 4 | 8)) == 0) {
            gboolean press_prevented = FALSE;
            ns_js_dispatch_key_event_full(browser->js, target, "keypress",
                                          "Enter", code ? code : "Enter",
                                          13, 13, (mods & 1) != 0,
                                          FALSE, FALSE, FALSE,
                                          &press_prevented);
            if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
            if (press_prevented) {
                prevented = TRUE;
                if (out_prevented) *out_prevented = 1;
            }
        }

        if (kind == 0 && !prevented && (mods & 4) && !(mods & (2 | 8)) &&
            key && g_utf8_validate(key, -1, NULL) &&
            g_utf8_strlen(key, -1) == 1 && browser->doc) {
            const ns_node *ak = browser_find_accesskey(browser->doc, key, 0);
            if (ak) {
                ns_js_set_focus(browser->js, ak);
                ns_js_activate_element(browser->js, ak);
                if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
                if (out_prevented) *out_prevented = 1;
            }
        }

        if (!prevented && kind == 0 && key && strcmp(key, "Tab") == 0) {
            gboolean backward = (mods & 1) != 0;
            const ns_node *next =
                ns_js_sequential_focus_target(browser->js, backward);
            if (next) {
                ns_js_set_focus_from_input(browser->js, (ns_node *)next);
                const char *val = ns_node_editable_value(next);
                browser->caret_byte = val ? strlen(val) : 0;
                browser->sel_anchor_byte = browser->caret_byte;
                browser->dirty = TRUE;
                field_edited = TRUE;
            }
        } else if (!prevented && kind == 0) {
            const ns_node *f = ns_js_focused_node(browser->js);
            if (browser->date_picker_input && key &&
                strcmp(key, "Escape") == 0) {
                browser->date_picker_input = NULL;
                browser->dirty = TRUE;
                if (out_prevented) *out_prevented = 1;
            } else if (f && ns_node_is_tag(f, NS_TAG_INPUT) &&
                !browser->datalist_suppressed && key &&
                strcmp(key, "Escape") == 0 &&
                ns_element_get_attr(f, "list") != NULL) {
                browser->datalist_suppressed = TRUE;
                browser->dirty = TRUE;
                if (out_prevented) *out_prevented = 1;
            } else if (f && ns_node_is_tag(f, NS_TAG_SELECT) &&
                !ns_element_get_attr(f, "disabled") &&
                browser_select_key(browser, (ns_node *)f, key, mods)) {
                browser->dirty = TRUE;
                if (out_prevented) *out_prevented = 1;
            } else if (f && !(mods & (2 | 4 | 8)) &&
                       ns_js_keyboard_activates(f, key)) {
                if (out_prevented) *out_prevented = 1;
            } else if (f && !(mods & (2 | 4 | 8)) &&
                       ns_js_keyboard_activate(browser->js, f, key, FALSE)) {
                browser->dirty = TRUE;
                if (out_prevented) *out_prevented = 1;
            } else if (browser_takes_typed_text(f) &&
                       (mods & NS_KEY_MOD_TEXT_SEPARATE) &&
                       !(mods & (2 | 4 | 8)) &&
                       browser_key_char_code(key) > 0) {
                if (out_prevented) *out_prevented = 1;
            } else if (browser_input_takes_date_picker(f) &&
                       !(mods & (2 | 4 | 8)) &&
                       browser_date_entry_key(browser, (ns_node *)f, key)) {
                browser->dirty = TRUE;
                field_edited = TRUE;
                if (out_prevented) *out_prevented = 1;
            } else if (browser_takes_typed_text(f) &&
                browser_edit_key(browser, (ns_node *)f, key, mods)) {
                browser->dirty = TRUE;
                field_edited = TRUE;
                if (out_prevented) *out_prevented = 1;
            } else if (key && strcmp(key, "Escape") == 0 &&
                       ns_js_process_close_request(browser->js)) {
                browser->dirty = TRUE;
                if (out_prevented) *out_prevented = 1;
            }
        } else if (!prevented && kind == 1) {
            const ns_node *f = ns_js_focused_node(browser->js);
            if (f && !(mods & (2 | 4 | 8)) &&
                ns_js_keyboard_activate(browser->js, f, key, TRUE))
                browser->dirty = TRUE;
        }
    }

    if (ns_js_run_animation_frame(browser->js)) browser->dirty = TRUE;
    if (ns_js_consume_mutated(browser->js)) browser->dirty = TRUE;
    if (browser->dirty) {
        if (field_edited)
            browser_sync_field_selection(browser);
        browser_relayout(browser);
        browser->dirty = FALSE;
    }

    char *nav = browser->pending_nav;
    browser->pending_nav = NULL;
    return nav;
}

char *
ns_browser_key(ns_browser *browser, int kind, const char *key,
               const char *code, int keycode, int mods)
{
    return ns_browser_key_full(browser, kind, key, code, keycode, mods, NULL);
}

int
ns_browser_focused_editable(ns_browser *browser)
{
    if (!browser || !browser->js)
        return 0;
    const ns_node *f = ns_js_focused_node(browser->js);
    return browser_takes_typed_text(f) ? 1 : 0;
}

int
ns_browser_caret_rect(ns_browser *browser, int *out_x, int *out_y, int *out_h,
                      int *out_secret)
{
    if (!ns_browser_focused_editable(browser)) return 0;
    double x = 0, y = 0, h = 0;
    if (!ns_box_caret_rect(browser->layout, &x, &y, &h)) return 0;
    *out_x = (int)CLAMP(x, -1e6, 1e8);
    *out_y = (int)CLAMP(y, -1e6, 1e8);
    *out_h = (int)CLAMP(ceil(h), 1.0, 1e4);
    *out_secret = !browser_field_copyable(ns_js_focused_node(browser->js));
    return 1;
}

int
ns_browser_set_caret_blink_active(ns_browser *browser, int active)
{
    if (!browser) return 0;
    const ns_node *focused = active && ns_browser_focused_editable(browser)
                           ? ns_js_focused_node(browser->js) : NULL;
    gsize caret = focused ? browser->caret_byte : 0;
    gsize anchor = focused ? browser->sel_anchor_byte : 0;
    gint64 now = g_get_monotonic_time();
    if (focused != browser->caret_blink_node ||
        caret != browser->caret_blink_byte ||
        anchor != browser->caret_blink_anchor) {
        browser->caret_blink_epoch_us = now;
        browser->caret_blink_node = focused;
        browser->caret_blink_byte = caret;
        browser->caret_blink_anchor = anchor;
    }
    gint64 since = now - browser->caret_blink_epoch_us;
    gboolean visible = focused &&
        (since >= NS_CARET_BLINK_TIMEOUT_US ||
         (since / NS_CARET_BLINK_US) % 2 == 0);
    gboolean changed = browser->caret_blink_active != (focused != NULL) ||
                       browser->caret_paint_visible != visible;
    browser->caret_blink_active = focused != NULL;
    browser->caret_paint_visible = visible;
    if (!focused) browser->caret_blink_epoch_us = 0;
    return changed ? 1 : 0;
}

int
ns_browser_caret_blinking(ns_browser *browser)
{
    return browser && browser->caret_blink_active &&
           g_get_monotonic_time() - browser->caret_blink_epoch_us <
               NS_CARET_BLINK_TIMEOUT_US ? 1 : 0;
}

char *
ns_browser_focused_editable_value(ns_browser *browser, size_t *out_caret,
                                  size_t *out_anchor)
{
    if (out_caret)
        *out_caret = 0;
    if (out_anchor)
        *out_anchor = 0;
    if (!browser || !browser->js)
        return NULL;
    const ns_node *f = ns_js_focused_node(browser->js);
    const char *cur = f ? ns_node_editable_value(f) : NULL;
    if (!cur)
        return NULL;
    gsize len = strlen(cur);
    gsize caret = browser->caret_byte > len ? len : browser->caret_byte;
    gsize anchor = browser->sel_anchor_byte > len ? len
                                                  : browser->sel_anchor_byte;
    caret = browser_utf8_boundary(cur, caret);
    anchor = browser_utf8_boundary(cur, anchor);
    if (out_caret)
        *out_caret = caret;
    if (out_anchor)
        *out_anchor = anchor;
    return strdup(cur);
}

int
ns_browser_set_focused_editable_selection(ns_browser *browser, size_t caret,
                                          size_t anchor)
{
    if (!browser || !browser->js)
        return 0;
    const ns_node *f = ns_js_focused_node(browser->js);
    const char *cur = f ? ns_node_editable_value(f) : NULL;
    if (!cur)
        return 0;
    browser->caret_byte = browser_utf8_boundary(cur, (gsize)caret);
    browser->sel_anchor_byte = browser_utf8_boundary(cur, (gsize)anchor);
    browser->dirty = TRUE;
    browser_relayout(browser);
    browser->dirty = FALSE;
    return 1;
}

char *
ns_browser_title(ns_browser *browser)
{
    if (!browser || !browser->doc) return NULL;
    ns_node *title = ns_node_find_first_element(browser->doc, "title");
    if (!title) return NULL;
    char *raw = ns_node_collect_text(title);
    if (!raw) return NULL;

    GString *out = g_string_new(NULL);
    gboolean prev_ws = TRUE;
    for (const char *p = raw; *p; p++) {
        gboolean ws = (*p == ' ' || *p == '\t' || *p == '\n' ||
                       *p == '\r' || *p == '\f');
        if (ws) {
            if (!prev_ws) g_string_append_c(out, ' ');
            prev_ws = TRUE;
        } else {
            g_string_append_c(out, *p);
            prev_ws = FALSE;
        }
    }
    if (out->len > 0 && out->str[out->len - 1] == ' ')
        g_string_set_size(out, out->len - 1);
    g_free(raw);

    if (out->len == 0) { g_string_free(out, TRUE); return NULL; }
    char *result = strdup(out->str);
    g_string_free(out, TRUE);
    return result;
}

char *
ns_browser_url(ns_browser *browser)
{
    if (!browser || !browser->base_url) return NULL;
    return strdup(browser->base_url);
}

int
ns_browser_security(ns_browser *browser, const char **out_ip)
{
    if (out_ip)
        *out_ip = browser ? browser->remote_ip : NULL;
    return browser ? browser->security : NS_SEC_NONE;
}

char *
ns_browser_take_nav_initiator(ns_browser *browser)
{
    if (!browser || !browser->pending_nav_initiator) return NULL;
    char *out = strdup(browser->pending_nav_initiator);
    g_clear_pointer(&browser->pending_nav_initiator, g_free);
    return out;
}

char *
ns_browser_take_pending_nav(ns_browser *browser)
{
    if (!browser || !browser->pending_nav) return NULL;
    char *out = strdup(browser->pending_nav);
    g_clear_pointer(&browser->pending_nav, g_free);
    return out;
}

int
ns_browser_take_soft_nav_pushed(ns_browser *browser)
{
    if (!browser || !browser->soft_nav_pushed) return 0;
    browser->soft_nav_pushed = FALSE;
    return 1;
}

int
ns_browser_take_pending_scroll(ns_browser *browser, int *out_scroll_x,
                               int *out_scroll_y)
{
    if (!browser || !browser->pending_scroll) return 0;
    if (out_scroll_x) *out_scroll_x = browser->pending_scroll_x;
    if (out_scroll_y) *out_scroll_y = browser->pending_scroll_y;
    browser->pending_scroll_x = -1;
    browser->pending_scroll = FALSE;
    return 1;
}

char *
ns_browser_take_pending_webgl(ns_browser *browser)
{
    (void)browser;
    return ns_webgl_take_pending_origin();
}

int
ns_browser_has_pending_clipboard(ns_browser *browser)
{
    return browser && browser->pending_clipboard ? 1 : 0;
}

char *
ns_browser_take_pending_clipboard(ns_browser *browser)
{
    if (!browser || !browser->pending_clipboard) return NULL;
    char *out = browser->pending_clipboard;
    browser->pending_clipboard = NULL;
    return out;
}

char *
ns_browser_take_pending_download(ns_browser *browser)
{
    if (!browser || !browser->pending_download) return NULL;
    char *out = browser->pending_download;
    browser->pending_download = NULL;
    return out;
}

char *
ns_browser_take_pending_window_action(ns_browser *browser)
{
    if (!browser || !browser->pending_window_action) return NULL;
    char *out = browser->pending_window_action;
    browser->pending_window_action = NULL;
    return out;
}

void
ns_browser_resolve_webgl(ns_browser *browser, const char *origin, int allow)
{
    (void)browser;
    ns_webgl_set_decision(origin, allow);
}

char *
ns_browser_take_pending_camera(ns_browser *browser)
{
    (void)browser;
    return ns_camera_take_pending_origin();
}

char *
ns_browser_take_pending_capabilities(ns_browser *browser)
{
    (void)browser;
    return ns_js_take_pending_capabilities();
}

static void
browser_eval_quiet(ns_browser *browser, const char *src, const char *name)
{
    if (!browser || !browser->js) return;
    char *r = ns_js_eval_source(browser->js, src, name);
    free(r);
}

static gboolean
browser_page_has_origin(ns_browser *browser, const char *origin)
{
    if (!browser || !browser->js) return FALSE;
    char *page = ns_url_origin_from(ns_js_current_url(browser->js));
    gboolean same = page && g_strcmp0(page, origin) == 0;
    g_free(page);
    return same;
}

static void
browser_revoke_camera(ns_browser *browser, const char *origin)
{
    if (!browser || !browser->js) return;
    if (browser_page_has_origin(browser, origin))
        browser_eval_quiet(browser,
                           "typeof __nd_camera_revoke === 'function' && "
                           "__nd_camera_revoke()",
                           "camera-revoke");
    ns_js_media_revoke(browser->js, origin);
}

void
ns_browser_clear_permissions(void)
{
    ns_webgl_clear_decisions();
    ns_camera_clear_decisions();
    ns_js_clear_capability_states();
}

int
ns_browser_resolve_capability(ns_browser *browser, const char *kind,
                              const char *origin, int allow)
{
    ns_capability cap;
    if (!origin || !*origin || !ns_capability_from_name(kind, &cap))
        return -1;
    switch (cap) {
    case NS_CAP_CAMERA: ns_browser_resolve_camera(browser, origin, allow); break;
    case NS_CAP_WEBGL:  ns_browser_resolve_webgl(browser, origin, allow); break;
    default: return -1;
    }
    return 0;
}

int
ns_browser_set_permission(ns_browser *browser, const char *kind,
                          const char *state, const char *origin)
{
    ns_capability cap;
    if (!state || !origin || !*origin || !ns_capability_from_name(kind, &cap))
        return -1;
    int st = (int)ns_cap_state_from_name(state);
    if (cap == NS_CAP_WEBGL) {
        ns_webgl_set_state(origin, st);
        return 0;
    }
    if (cap != NS_CAP_CAMERA) {
        ns_js_set_capability_state((int)cap, origin, st);
        if (browser && browser->js && st != (int)NS_CAP_ASK)
            ns_js_capability_resume(browser->js, (int)cap, st == (int)NS_CAP_ALLOW);
        return 0;
    }
    gboolean answered = ns_camera_set_state(origin, st);
    if (answered && browser_page_has_origin(browser, origin))
        browser_eval_quiet(browser,
                           st == 1 ? "__nd_camera_resolve_pending(true)"
                                   : "__nd_camera_resolve_pending(false)",
                           "camera-resolve");
    if (st != 1) browser_revoke_camera(browser, origin);
    return 0;
}

void
ns_browser_resolve_camera(ns_browser *browser, const char *origin, int allow)
{
    ns_camera_set_decision(origin, allow);
    if (browser_page_has_origin(browser, origin)) {
        char *r = ns_js_eval_source(browser->js,
            allow ? "__nd_camera_resolve_pending(true)"
                  : "__nd_camera_resolve_pending(false)",
            "camera-resolve");
        free(r);
    }
    if (!allow) browser_revoke_camera(browser, origin);
}

static void
collect_links(const ns_node *node, const char *base, GString *out,
              GHashTable *seen, int depth)
{
    if (!node || depth > 1024) return;
    for (const ns_node *c = node->first_child; c; c = c->next_sibling) {
        if (ns_node_is_tag(c, NS_TAG_A)) {
            const char *href = ns_element_get_attr(c, "href");
            if (href && *href && href[0] != '#' &&
                !g_str_has_prefix(href, "javascript:")) {
                char *abs = ns_url_resolve(base, href);
                if (abs && *abs && !g_hash_table_contains(seen, abs)) {
                    g_hash_table_add(seen, g_strdup(abs));
                    if (out->len) g_string_append_c(out, '\n');
                    g_string_append(out, abs);
                }
                g_free(abs);
            }
        }
        collect_links(c, base, out, seen, depth + 1);
    }
}

char *
ns_browser_links(ns_browser *browser)
{
    if (!browser || !browser->doc) return NULL;
    GString *out = g_string_new(NULL);
    GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal,
                                             g_free, NULL);
    collect_links(browser->doc, browser_document_base(browser), out, seen, 0);
    g_hash_table_destroy(seen);
    if (out->len == 0) { g_string_free(out, TRUE); return NULL; }
    char *result = strdup(out->str);
    g_string_free(out, TRUE);
    return result;
}

static const char *
find_icon_href(const ns_node *node, int depth)
{
    if (!node || depth > 1024) return NULL;
    for (const ns_node *c = node->first_child; c; c = c->next_sibling) {
        if (ns_node_is_tag(c, NS_TAG_LINK)) {
            const char *href = ns_element_get_attr(c, "href");
            if (href && *href &&
                ns_rel_has_token(ns_element_get_attr(c, "rel"), "icon"))
                return href;
        }
        const char *found = find_icon_href(c, depth + 1);
        if (found)
            return found;
    }
    return NULL;
}

char *
ns_browser_favicon_url(ns_browser *browser)
{
    if (!browser || !browser->doc)
        return NULL;
    const char *href = find_icon_href(browser->doc, 0);
    g_autofree char *base = browser_document_base(browser);
    char *abs = (href && *href)
        ? ns_url_resolve(base ? base : browser->base_url, href) : NULL;
    if (abs && *abs) {
        char *out = strdup(abs);
        g_free(abs);
        return out;
    }
    g_free(abs);
    char *origin = ns_url_origin_from(browser->base_url);
    char *out = (origin && *origin) ? g_strconcat(origin, "/favicon.ico", NULL)
                                    : NULL;
    g_free(origin);
    if (!out)
        return NULL;
    char *dup = strdup(out);
    g_free(out);
    return dup;
}

ns_response *
ns_browser_fetch_favicon(ns_browser *browser)
{
    char *url = ns_browser_favicon_url(browser);
    if (!url || !*url ||
        !(ns_url_is_http_or_https(url) || g_str_has_prefix(url, "data:"))) {
        free(url);
        return NULL;
    }
    ns_response *resp = ns_net_request_blocking(
        url, browser->base_url, "GET", NULL, 0, NULL,
        ns_net_accept_headers_for(NS_FETCH_DEST_IMAGE), NULL, NULL);
    free(url);
    return resp;
}

int
ns_browser_bfcache_eligible(ns_browser *browser)
{
    return browser && browser->bfcache_ok;
}

int
ns_browser_bfcache_park(ns_browser *browser)
{
    if (!browser) return 0;
    gboolean keep = TRUE;
    if (browser->js) {
        keep = !ns_js_media_in_use(browser->js);
        ns_js_fire_page_transition(browser->js, "pagehide", keep);
        keep = keep && !ns_js_media_in_use(browser->js);
    }
    if (keep) g_parked_browsers = g_slist_prepend(g_parked_browsers, browser);
    return keep;
}

void
ns_browser_bfcache_restore(ns_browser *browser, int viewport_width,
                           double viewport_height)
{
    if (!browser) return;
    g_parked_browsers = g_slist_remove(g_parked_browsers, browser);
    browser_restore_policies(browser);
    if (viewport_width > 0 && viewport_height > 0.0)
        ns_browser_set_viewport(browser, viewport_width, viewport_height);
    if (browser->js) {
        ns_js_activate(browser->js);
        ns_js_fire_page_transition(browser->js, "pageshow", TRUE);
    }
}

int
ns_browser_busy(const ns_browser *browser)
{
    if (!browser) return 0;
    if (ns_engine_in_blocking_fetch()) return 1;
    return browser->js && ns_js_in_pump(browser->js);
}

void
ns_browser_close(ns_browser *browser)
{
    if (!browser) return;
    g_parked_browsers = g_slist_remove(g_parked_browsers, browser);
    browser_forget_policies(browser, NULL);
    if (browser->media_events_source)
        g_source_remove(browser->media_events_source);
    if (browser->img_sessions) {
        for (guint i = 0; i < browser->img_sessions->len; i++)
            ns_engine_img_session_close(
                g_ptr_array_index(browser->img_sessions, i));
        g_ptr_array_free(browser->img_sessions, TRUE);
    }
    if (browser->img_requested) g_hash_table_destroy(browser->img_requested);
    ns_css_set_active_node(NULL);
    ns_paint_set_anim(NULL);
    if (browser->js) {
        ns_js_set_layout_root(browser->js, NULL);
        ns_js_set_style_table(browser->js, NULL);
        ns_js_set_anim(browser->js, NULL);
    }
    if (browser->anim) ns_anim_free(browser->anim);
    near_gate_clear(&browser->anim_gate);
    near_gate_clear(&browser->video_gate);
    ns_smil_free(browser->smil);
    if (browser->layout) { ns_paint_3d_invalidate(); ns_box_free(browser->layout); }
    if (browser->styles) g_hash_table_destroy(browser->styles);
    g_clear_pointer(&browser->retired_styles, g_hash_table_destroy);
    if (browser->css_cache) g_hash_table_destroy(browser->css_cache);
    if (browser->js) ns_js_free(browser->js);
    if (browser->doc) ns_node_free(browser->doc);
    if (browser->videos) ns_video_cache_free(browser->videos);
    if (browser->images) ns_image_cache_free(browser->images);
    g_free(browser->base_url);
    g_free(browser->doc_charset);
    g_free(browser->doc_language);
    g_free(browser->referrer_policy);
    g_free(browser->connection_allowlist);
    g_free(browser->pending_nav);
    g_free(browser->pending_nav_initiator);
    g_free(browser->pending_download);
    g_free(browser->pending_clipboard);
    g_free(browser->pending_window_action);
    if (browser->pending_audio) g_string_free(browser->pending_audio, TRUE);
    g_free(browser->refresh_url);
    g_free(browser->pending_post_body);
    g_free(browser->pending_post_ct);
    g_free(browser->search_query);
    g_free(browser->range_drag_start);
    g_free(browser->remote_ip);
    if (browser->console_buf) g_string_free(browser->console_buf, TRUE);
    g_free(browser->composition_text);
    g_free(browser);
}
