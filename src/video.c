/* Nordstjernen — inline video playback and poster cache.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#include <stdio.h>
#include "video.h"

#include <gio/gio.h>
#include <glib/gstdio.h>
#include <unistd.h>
#include <math.h>
#include <stdarg.h>
#include <string.h>

#include "camera.h"
#ifdef NS_HAVE_WEBRTC
#include "webrtc_video.h"
#endif
#include "dom.h"
#include "image.h"
#include "layout.h"
#include "js.h"
#include "net.h"
#include "ns_trace.h"
#include "video_decode.h"

static gboolean ns_video_is_layered(const ns_video_cache *cache,
                                    const ns_video *v);

#define NS_VIDEO_AHEAD_MIN_S      0.12
#define NS_VIDEO_REFRESH_HZ       60.0
#define NS_VIDEO_AHEAD_MAX_S      1.50
#define NS_VIDEO_STALL_DECAY_S    8.0
#define NS_VIDEO_SOUND_WAIT_US    (1500 * 1000)
#define NS_VIDEO_SOUND_MOVED_S    0.010
#define NS_VIDEO_SOUND_EXACT_S    0.004
#define NS_VIDEO_SOUND_STEP_S     0.012
#define NS_VIDEO_SOUND_JUMP_S     0.080
#define NS_VIDEO_SOUND_RESYNC_US  (700 * 1000)
#define NS_VIDEO_AUDIO_HOLD_AFTER_US (250 * 1000)
#define NS_VIDEO_AHEAD_BYTES      (96u * 1024u * 1024u)
#define NS_VIDEO_PREROLL_MAX_US   G_GINT64_CONSTANT(2000000)

#define NS_VIDEO_MAX_BYTES (256u * 1024u * 1024u)
#define NS_VIDEO_FIRST_STALL_S 0.25
#define NS_VIDEO_MAX_SEEK_S 1e9

typedef struct ns_vtt_cue {
    double start;
    double end;
    char  *text;
} ns_vtt_cue;

static void
ns_vtt_cue_free(gpointer p)
{
    ns_vtt_cue *c = p;
    if (!c) return;
    g_free(c->text);
    g_free(c);
}

static gboolean
ns_vtt_read_uint(const char **pp, long *out)
{
    const char *p = *pp;
    if (!g_ascii_isdigit(*p)) return FALSE;
    long v = 0;
    while (g_ascii_isdigit(*p)) {
        if (v < 100000000L) v = v * 10 + (*p - '0');
        p++;
    }
    *out = v;
    *pp = p;
    return TRUE;
}

static double
ns_vtt_parse_ts(const char *s)
{
    while (*s == ' ' || *s == '\t') s++;
    long a, b, c;
    if (!ns_vtt_read_uint(&s, &a)) return -1.0;
    if (*s != ':') return -1.0;
    s++;
    if (!ns_vtt_read_uint(&s, &b)) return -1.0;
    long hours = 0, mins, secs;
    if (*s == ':') {
        s++;
        if (!ns_vtt_read_uint(&s, &c)) return -1.0;
        hours = a; mins = b; secs = c;
    } else {
        mins = a; secs = b;
    }
    long ms = 0;
    if (*s == '.' || *s == ',') {
        s++;
        long f = 0;
        int nd = 0;
        for (; g_ascii_isdigit(*s); s++)
            if (nd < 3) { f = f * 10 + (*s - '0'); nd++; }
        for (; nd < 3; nd++) f *= 10;
        ms = f;
    }
    return (double)hours * 3600.0 + (double)mins * 60.0 + (double)secs
         + (double)ms / 1000.0;
}

static char *
ns_vtt_clean_text(const char *raw)
{
    GString *out = g_string_new(NULL);
    for (const char *p = raw; *p; ) {
        if (*p == '<') {
            const char *e = strchr(p, '>');
            if (!e) break;
            p = e + 1;
            continue;
        }
        if (*p == '&') {
            if (g_str_has_prefix(p, "&amp;"))  { g_string_append_c(out, '&'); p += 5; continue; }
            if (g_str_has_prefix(p, "&lt;"))   { g_string_append_c(out, '<'); p += 4; continue; }
            if (g_str_has_prefix(p, "&gt;"))   { g_string_append_c(out, '>'); p += 4; continue; }
            if (g_str_has_prefix(p, "&nbsp;")) { g_string_append_c(out, ' '); p += 6; continue; }
            if (g_str_has_prefix(p, "&lrm;"))  { p += 5; continue; }
            if (g_str_has_prefix(p, "&rlm;"))  { p += 5; continue; }
        }
        g_string_append_c(out, *p);
        p++;
    }
    return g_string_free(out, FALSE);
}

static GPtrArray *
ns_vtt_parse(const char *text)
{
    GPtrArray *cues = g_ptr_array_new_with_free_func(ns_vtt_cue_free);
    char **lines = g_strsplit(text, "\n", -1);
    guint n = g_strv_length(lines);
    for (guint i = 0; i < n; ) {
        char *line = lines[i];
        gsize ll = strlen(line);
        if (ll && line[ll - 1] == '\r') line[--ll] = '\0';
        const char *arrow = strstr(line, "-->");
        if (!arrow) { i++; continue; }

        double start = ns_vtt_parse_ts(line);
        double end = ns_vtt_parse_ts(arrow + 3);
        i++;
        GString *txt = g_string_new(NULL);
        while (i < n) {
            char *tl = lines[i];
            gsize tll = strlen(tl);
            if (tll && tl[tll - 1] == '\r') tl[--tll] = '\0';
            if (tll == 0) { i++; break; }
            if (txt->len) g_string_append_c(txt, '\n');
            char *clean = ns_vtt_clean_text(tl);
            g_string_append(txt, clean);
            g_free(clean);
            i++;
        }
        if (start >= 0.0 && end > start && txt->len > 0) {
            ns_vtt_cue *cue = g_new0(ns_vtt_cue, 1);
            cue->start = start;
            cue->end = end;
            cue->text = g_string_free(txt, FALSE);
            g_ptr_array_add(cues, cue);
        } else {
            g_string_free(txt, TRUE);
        }
    }
    g_strfreev(lines);
    return cues;
}

const char *
ns_video_active_cue_text(const ns_video *v)
{
    if (!v || !v->cues) return NULL;
    double t = v->cur_time;
    for (guint i = 0; i < v->cues->len; i++) {
        const ns_vtt_cue *c = g_ptr_array_index(v->cues, i);
        if (t >= c->start && t < c->end) return c->text;
    }
    return NULL;
}

struct ns_video_cache {
    GHashTable       *by_url;
    GHashTable       *requested;
    GHashTable       *mse_streams;
    GHashTable       *node_state;
    GPtrArray        *pending;
    char             *base_url;
    ns_js            *js;
    ns_video_js_cb    js_cb;
    gpointer          js_user;
    ns_video_audio_cb audio_cb;
    gpointer          audio_user;
    guint             next_token;
    guint             next_seq;
    guint             layout_note_gen;
    guint             discover_gen;
    guint             layer_gen;
};

typedef struct ns_pending {
    ns_video       *video;
    ns_video_cache *cache;
    gboolean        dead;
} ns_pending;

static void ns_video_materialize_audio(ns_video_cache *cache, ns_video *v,
                                       const guint8 *data, gsize len,
                                       guint gen, double start);

typedef struct ns_node_media_state {
    gboolean has_playing, playing;
    gboolean has_muted, muted;
    gboolean has_volume;
    double   volume;
    gboolean has_seek;
    double   seek_time;
    gboolean has_speed, keep_pitch;
    double   speed;
} ns_node_media_state;

#define NS_MSE_GAP_S 0.5
#define NS_MSE_SAME_TIME_S 0.001
#define NS_MSE_FRAME_SLACK_S 0.050
#define NS_MSE_OPEN_NEXT_S 1.0
#define NS_MSE_NEXT_FRAMES_PER_TICK 2
#define NS_MSE_MAX_INITS 64
#define NS_MSE_MAX_CHUNKS 131072
#define NS_MSE_WINDOW_TRIM_BYTES (96u * 1024u * 1024u)

typedef struct ns_mse_chunk {
    guint  offset;
    guint  length;
    guint  serial;
    guint  init;
    double start;
    double end;
} ns_mse_chunk;

typedef struct ns_mse_stream {
    guint       id;
    GByteArray *video_bytes;
    GByteArray *audio_bytes;
    GByteArray *video_init;
    GByteArray *audio_init;
    GArray     *video_chunks;
    GArray     *audio_chunks;
    double      video_end;
    double      audio_end;
    gboolean    eos;
    gboolean    audio_dirty;
    gboolean    audio_rebased;
    gint64      audio_flush_us;
    gboolean    video_dirty;
    gint64      video_flush_us;
    guint       video_gen;
    guint       audio_gen;
    GPtrArray  *video_inits;
    guint       video_init_at;
    guint       next_serial;
    double      video_gen_start;
    double      audio_gen_start;
    GByteArray *video_pending;
    GByteArray *audio_pending;
} ns_mse_stream;

static gboolean
ns_mse_bytes_are_init_segment(const guint8 *d, gsize n)
{
    if (n >= 8 && d[4] == 'f' && d[5] == 't' && d[6] == 'y' && d[7] == 'p')
        return TRUE;
    if (n >= 4 && d[0] == 0x1A && d[1] == 0x45 && d[2] == 0xDF && d[3] == 0xA3)
        return TRUE;
    return FALSE;
}

static void
ns_mse_stream_free(gpointer p)
{
    ns_mse_stream *s = p;
    if (!s) return;
    if (s->video_init) g_byte_array_free(s->video_init, TRUE);
    if (s->video_inits) g_ptr_array_free(s->video_inits, TRUE);
    if (s->audio_init) g_byte_array_free(s->audio_init, TRUE);
    if (s->video_bytes) g_byte_array_free(s->video_bytes, TRUE);
    if (s->audio_bytes) g_byte_array_free(s->audio_bytes, TRUE);
    if (s->video_chunks) g_array_free(s->video_chunks, TRUE);
    if (s->audio_chunks) g_array_free(s->audio_chunks, TRUE);
    if (s->video_pending) g_byte_array_free(s->video_pending, TRUE);
    if (s->audio_pending) g_byte_array_free(s->audio_pending, TRUE);
    g_free(s);
}

#define NS_MSE_EBML_HEADER  0x1A45DFA3u
#define NS_MSE_EBML_SEGMENT 0x18538067u
#define NS_MSE_EBML_CLUSTER 0x1F43B675u
#define NS_MSE_EBML_CUES    0x1C53BB6Bu

static gboolean
ns_mse_box_header(const guint8 *d, gsize n, gsize off, guint64 *size,
                  gsize *header_len)
{
    if (n - off < 8) return FALSE;
    guint64 sz = ((guint64)d[off] << 24) | ((guint64)d[off + 1] << 16) |
                 ((guint64)d[off + 2] << 8) | d[off + 3];
    gsize hdr = 8;
    if (sz == 1) {
        if (n - off < 16) return FALSE;
        sz = 0;
        for (int i = 0; i < 8; i++) sz = (sz << 8) | d[off + 8 + i];
        hdr = 16;
    }
    *size = sz;
    *header_len = hdr;
    return TRUE;
}

static gboolean
ns_mse_box_type_plausible(const guint8 *t)
{
    for (int i = 0; i < 4; i++)
        if (t[i] < 0x20 || t[i] > 0x7E) return FALSE;
    return TRUE;
}

static gssize
ns_mse_isobmff_unit(const guint8 *d, gsize n)
{
    gsize off = 0;
    while (off < n) {
        guint64 size = 0;
        gsize hdr = 0;
        if (!ns_mse_box_header(d, n, off, &size, &hdr)) return 0;
        const guint8 *type = d + off + 4;
        if (!ns_mse_box_type_plausible(type) || size == 0 || size < hdr)
            return -1;
        if (size > n - off) return 0;
        off += (gsize)size;
        if (memcmp(type, "moov", 4) == 0 || memcmp(type, "mdat", 4) == 0)
            return (gssize)off;
    }
    return 0;
}

static gboolean
ns_mse_ebml_id(const guint8 *d, gsize n, gsize off, guint32 *id, gsize *len)
{
    if (off >= n) return FALSE;
    guint8 b = d[off];
    gsize l = b & 0x80 ? 1 : b & 0x40 ? 2 : b & 0x20 ? 3 : b & 0x10 ? 4 : 0;
    if (!l || n - off < l) return FALSE;
    guint32 v = 0;
    for (gsize i = 0; i < l; i++) v = (v << 8) | d[off + i];
    *id = v;
    *len = l;
    return TRUE;
}

static gboolean
ns_mse_ebml_size(const guint8 *d, gsize n, gsize off, guint64 *size,
                 gboolean *unknown, gsize *len)
{
    if (off >= n || d[off] == 0) return FALSE;
    guint8 b = d[off];
    gsize l = 1;
    while (l <= 8 && !(b & (0x80 >> (l - 1)))) l++;
    if (l > 8 || n - off < l) return FALSE;
    guint64 v = b & (0xFF >> l);
    gboolean all_ones = v == (guint64)(0xFF >> l);
    for (gsize i = 1; i < l; i++) {
        v = (v << 8) | d[off + i];
        if (d[off + i] != 0xFF) all_ones = FALSE;
    }
    *size = v;
    *unknown = all_ones;
    *len = l;
    return TRUE;
}

static gboolean
ns_mse_ebml_element(const guint8 *d, gsize n, gsize off, guint32 *id,
                    gsize *header_len, guint64 *size, gboolean *unknown)
{
    gsize il = 0, sl = 0;
    if (!ns_mse_ebml_id(d, n, off, id, &il)) return FALSE;
    if (!ns_mse_ebml_size(d, n, off + il, size, unknown, &sl)) return FALSE;
    *header_len = il + sl;
    return TRUE;
}

static gboolean
ns_mse_ebml_top_level(guint32 id)
{
    return id == NS_MSE_EBML_CLUSTER || id == NS_MSE_EBML_CUES ||
           id == NS_MSE_EBML_HEADER || id == NS_MSE_EBML_SEGMENT;
}

#define NS_MSE_EBML_TRACKS  0x1654AE6Bu

static gssize
ns_mse_ebml_children_end(const guint8 *d, gsize n, gsize off,
                         gboolean end_after_tracks)
{
    gboolean seen_tracks = FALSE;
    while (off < n) {
        guint32 id = 0;
        gsize hdr = 0;
        guint64 size = 0;
        gboolean unknown = FALSE;
        if (!ns_mse_ebml_element(d, n, off, &id, &hdr, &size, &unknown))
            return 0;
        if (ns_mse_ebml_top_level(id)) return (gssize)off;
        if (unknown) return -1;
        if (size > n - off - hdr) return 0;
        off += hdr + (gsize)size;
        if (id == NS_MSE_EBML_TRACKS) seen_tracks = TRUE;
    }
    return end_after_tracks && seen_tracks ? (gssize)off : 0;
}

static gssize
ns_mse_webm_unit(const guint8 *d, gsize n)
{
    guint32 id = 0;
    gsize hdr = 0;
    guint64 size = 0;
    gboolean unknown = FALSE;
    if (!ns_mse_ebml_element(d, n, 0, &id, &hdr, &size, &unknown)) return 0;
    if (id == NS_MSE_EBML_HEADER) {
        if (unknown) return -1;
        if (size > n - hdr) return 0;
        gsize off = hdr + (gsize)size;
        guint32 seg = 0;
        gsize seg_hdr = 0;
        guint64 seg_size = 0;
        gboolean seg_unknown = FALSE;
        if (!ns_mse_ebml_element(d, n, off, &seg, &seg_hdr, &seg_size,
                                 &seg_unknown))
            return 0;
        if (seg != NS_MSE_EBML_SEGMENT) return (gssize)off;
        return ns_mse_ebml_children_end(d, n, off + seg_hdr, TRUE);
    }
    if (!ns_mse_ebml_top_level(id) && !unknown) {
        if (size > n - hdr) return 0;
        return (gssize)(hdr + (gsize)size);
    }
    if (id == NS_MSE_EBML_CLUSTER && !unknown) {
        if (size > n - hdr) return 0;
        return (gssize)(hdr + (gsize)size);
    }
    if (id == NS_MSE_EBML_CLUSTER) {
        gssize end = ns_mse_ebml_children_end(d, n, hdr, FALSE);
        return end > 0 ? end : 0;
    }
    if (unknown) return -1;
    if (size > n - hdr) return 0;
    return (gssize)(hdr + (gsize)size);
}

static gsize
ns_mse_next_unit(const guint8 *d, gsize n, const GByteArray *init)
{
    if (n == 0) return 0;
    const guint8 *kind = init && init->len >= 4 ? init->data : d;
    gsize kind_len = init && init->len >= 4 ? init->len : n;
    static const char *const mp4_boxes[] = {
        "ftyp", "styp", "moov", "moof", "mdat", "sidx", "emsg", "prft",
        "free", "skip",
    };
    gboolean mp4 = FALSE;
    for (gsize i = 0; kind_len >= 8 && i < G_N_ELEMENTS(mp4_boxes); i++)
        if (memcmp(kind + 4, mp4_boxes[i], 4) == 0) mp4 = TRUE;
    guint32 first_id = kind_len >= 4
        ? ((guint32)kind[0] << 24) | ((guint32)kind[1] << 16) |
          ((guint32)kind[2] << 8) | kind[3]
        : 0;
    gssize unit;
    if (first_id == NS_MSE_EBML_HEADER || first_id == NS_MSE_EBML_CLUSTER)
        unit = ns_mse_webm_unit(d, n);
    else if (mp4)
        unit = ns_mse_isobmff_unit(d, n);
    else
        unit = -1;
    if (unit < 0) return n;
    return (gsize)unit;
}
static gboolean
ns_mse_chunk_ranged(const ns_mse_chunk *c)
{
    return isfinite(c->start) && isfinite(c->end) && c->end > c->start;
}

static gint
ns_mse_chunk_by_start(gconstpointer pa, gconstpointer pb)
{
    const ns_mse_chunk *a = pa, *b = pb;
    if (a->start != b->start) return a->start < b->start ? -1 : 1;
    return a->serial < b->serial ? -1 : (a->serial > b->serial ? 1 : 0);
}

static GArray *
ns_mse_sorted_chunks(const GArray *chunks)
{
    GArray *sorted = g_array_new(FALSE, FALSE, sizeof(ns_mse_chunk));
    for (guint i = 0; chunks && i < chunks->len; i++) {
        const ns_mse_chunk *c = &g_array_index(chunks, ns_mse_chunk, i);
        if (ns_mse_chunk_ranged(c)) g_array_append_val(sorted, *c);
    }
    g_array_sort(sorted, ns_mse_chunk_by_start);
    return sorted;
}

static GArray *
ns_mse_ranges(const GArray *chunks)
{
    GArray *sorted = ns_mse_sorted_chunks(chunks);
    GArray *ranges = g_array_new(FALSE, FALSE, sizeof(double));
    double start = 0.0, end = -1.0;
    for (guint i = 0; i < sorted->len; i++) {
        const ns_mse_chunk *c = &g_array_index(sorted, ns_mse_chunk, i);
        if (end >= 0.0 && c->start <= end + NS_MSE_GAP_S) {
            if (c->end > end) end = c->end;
            continue;
        }
        if (end >= 0.0) {
            g_array_append_val(ranges, start);
            g_array_append_val(ranges, end);
        }
        start = c->start;
        end = c->end;
    }
    if (end >= 0.0) {
        g_array_append_val(ranges, start);
        g_array_append_val(ranges, end);
    }
    g_array_free(sorted, TRUE);
    return ranges;
}

static gboolean
ns_mse_range_near(const GArray *chunks, double t, double *out_start,
                  double *out_end)
{
    GArray *ranges = ns_mse_ranges(chunks);
    gboolean found = FALSE;
    for (guint i = 0; i + 1 < ranges->len; i += 2) {
        double rs = g_array_index(ranges, double, i);
        double re = g_array_index(ranges, double, i + 1);
        if (re > t || i + 2 >= ranges->len) {
            *out_start = rs;
            *out_end = re;
            found = TRUE;
            break;
        }
    }
    g_array_free(ranges, TRUE);
    return found;
}

static ns_video *
ns_video_for_mse_id(ns_video_cache *cache, guint id)
{
    char key[32];
    g_snprintf(key, sizeof key, "ndmse:%u", id);
    return g_hash_table_lookup(cache->by_url, key);
}

static void on_msaudio_fetched(GObject *src, GAsyncResult *result,
                               gpointer user_data);
static void ns_video_build_player(ns_pending *pending, ns_response *resp);
static void ns_video_show_frame_at(ns_video *v, double t);
static void ns_video_emit_js(ns_video_cache *cache, ns_video *v,
                             const char *kind, double value);
static void ns_video_drop_next(ns_video *v);
static void ns_video_mse_seek(ns_video_cache *cache, ns_video *v,
                              double from, double t);
static void ns_video_audio_sync_complete(ns_video_cache *cache, ns_video *v,
                                         gboolean resend);

static void
ns_video_free(gpointer p)
{
    ns_video *v = p;
    if (!v) return;
    g_free(v->url);
    g_free(v->audio_url);
    if (v->audio_file) {
        if (g_str_has_prefix(v->audio_file, "file://"))
            g_unlink(v->audio_file + 7);
        g_free(v->audio_file);
    }
    if (v->pending_audio_file) {
        if (g_str_has_prefix(v->pending_audio_file, "file://"))
            g_unlink(v->pending_audio_file + 7);
        g_free(v->pending_audio_file);
    }
    if (v->mse_window) g_byte_array_free(v->mse_window, TRUE);
    g_free(v->token);
    if (v->cues) g_ptr_array_free(v->cues, TRUE);
    ns_texture_unref(v->poster_texture);
    g_free(v->poster_url);
    g_free(v->cors_allow_origin);
    g_free(v->poster_cors_allow_origin);
    g_free(v->cross_origin_landing);
    ns_texture_unref(v->frame_texture);
    ns_video_drop_next(v);
    ns_video_player_free(v->player);
    g_free(v->live_source);
    g_free(v);
}

static __thread GPtrArray *g_video_caches;

ns_video_cache *
ns_video_cache_new(void)
{
    ns_video_cache *c = g_new0(ns_video_cache, 1);
    if (!g_video_caches) g_video_caches = g_ptr_array_new();
    g_ptr_array_add(g_video_caches, c);
    c->by_url = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, ns_video_free);
    c->requested = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    c->mse_streams = g_hash_table_new_full(g_direct_hash, g_direct_equal,
                                           NULL, ns_mse_stream_free);
    c->node_state = g_hash_table_new_full(g_direct_hash, g_direct_equal,
                                          NULL, g_free);
    c->pending = g_ptr_array_new();
    return c;
}

void
ns_video_cache_set_base(ns_video_cache *cache, const char *base_url)
{
    if (!cache) return;
    g_free(cache->base_url);
    cache->base_url = g_strdup(base_url);
}

void
ns_video_cache_set_js(ns_video_cache *cache, ns_js *js)
{
    if (cache) cache->js = js;
}

void
ns_video_cache_set_js_cb(ns_video_cache *cache, ns_video_js_cb cb, gpointer user_data)
{
    if (!cache) return;
    cache->js_cb = cb;
    cache->js_user = user_data;
}

void
ns_video_cache_set_audio_cb(ns_video_cache *cache, ns_video_audio_cb cb,
                            gpointer user_data)
{
    if (!cache) return;
    cache->audio_cb = cb;
    cache->audio_user = user_data;
}

static double
ns_video_clock(const ns_video *v, gint64 now_us)
{
    return v->clock_time + (double)(now_us - v->clock_us) / 1e6 * v->speed;
}

static void
ns_video_set_clock(ns_video *v, gint64 now_us, double t)
{
    v->clock_us = now_us;
    v->clock_time = t;
}

static gint64
ns_video_deadline(const ns_video *v, double t)
{
    if (v->speed <= 0.0) return v->clock_us;
    double wait_us = (t - v->clock_time) / v->speed * 1e6;
    return v->clock_us + (gint64)CLAMP(wait_us, -9e15, 9e15);
}

static ns_video *
ns_video_new(void)
{
    ns_video *v = g_new0(ns_video, 1);
    v->speed = 1.0;
    v->keep_pitch = TRUE;
    return v;
}

static void
ns_video_emit_audio(ns_video_cache *cache, const char *fmt, ...) G_GNUC_PRINTF(2, 3);

static void
ns_video_emit_audio(ns_video_cache *cache, const char *fmt, ...)
{
    if (!cache || !cache->audio_cb) return;
    va_list ap;
    va_start(ap, fmt);
    char *cmd = g_strdup_vprintf(fmt, ap);
    va_end(ap);
    cache->audio_cb(cmd, cache->audio_user);
    g_free(cmd);
}

static void
ns_video_emit_seek(ns_video_cache *cache, ns_video *v, double seconds)
{
    if (!cache || !cache->audio_cb || !v || !v->token) return;
    ns_video_emit_audio(cache, "seek %s %.3f %u", v->token, seconds,
                        ++v->audio_seek_serial);
}

static void
ns_video_emit_speed(ns_video_cache *cache, ns_video *v)
{
    ns_video_emit_audio(cache, "speed %s %.4f %d", v->token, v->speed,
                        v->keep_pitch ? 1 : 0);
}

static gboolean
ns_video_url_audio_safe(const char *url)
{
    if (!url || !*url) return FALSE;
    for (const unsigned char *p = (const unsigned char *)url; *p; p++)
        if (*p < 0x20 || *p == 0x7f) return FALSE;
    return TRUE;
}

static void
ns_video_fetch_media(ns_video_cache *cache, const ns_node *dom,
                     const char *url, GAsyncReadyCallback done,
                     gpointer user_data)
{
    const char *requester = NULL;
    g_auto(GStrv) client = ns_js_element_request_headers(
        cache->js, dom, cache->base_url, NULL, &requester);
    ns_net_fetch_media_async(url, requester, (const char *const *)client, NULL,
                             done, user_data);
}

static void
ns_video_audio_start(ns_video_cache *cache, ns_video *v)
{
    if (v && g_getenv("NS_DBG_AUDIO"))
        g_printerr("[audio-start] muted=%d has_audio=%d file=%s playing=%d\n",
                   v->muted, v->has_audio,
                   v->audio_file ? v->audio_file : "-", v->playing);
    if (!cache || !cache->audio_cb || !v || v->muted) return;
    if (!v->has_audio && !v->audio_file) return;
    if (!v->audio_file) {
        if (v->audio_fetching || !v->url) return;
        v->audio_fetching = TRUE;
        ns_pending *pa = g_new0(ns_pending, 1);
        pa->video = v;
        pa->cache = cache;
        g_ptr_array_add(cache->pending, pa);
        ns_video_fetch_media(cache, v->dom_node, v->url, on_msaudio_fetched,
                             pa);
        return;
    }
    const char *src = v->audio_file;
    if (!ns_video_url_audio_safe(src)) return;
    if (!v->token)
        v->token = g_strdup_printf("nv%u", ++cache->next_token);
    if (!v->audio_opened) {
        ns_video_emit_audio(cache, "open %s %s", v->token, src);
        v->audio_seek_serial = 0;
        if (v->audio_timeline_start > 0.0)
            ns_video_emit_audio(cache, "offset %s %.3f", v->token,
                                v->audio_timeline_start);
        if (v->loop)
            ns_video_emit_audio(cache, "loop %s 1", v->token);
        if (v->volume >= 0.0 && v->volume < 1.0)
            ns_video_emit_audio(cache, "volume %s %.3f", v->token, v->volume);
        if (v->speed != 1.0) ns_video_emit_speed(cache, v);
        v->audio_opened = TRUE;
        v->audio_complete = TRUE;
        ns_video_audio_sync_complete(cache, v, FALSE);
    }
    ns_video_emit_audio(cache, "play %s", v->token);
}

static void
ns_video_await_sound(ns_video *v)
{
    if (v->playing && v->audio_opened && !v->muted)
        v->sound_wait_us = g_get_monotonic_time();
}

static void
ns_video_audio_pause(ns_video_cache *cache, ns_video *v)
{
    if (!cache || !cache->audio_cb || !v || !v->audio_opened) return;
    ns_video_emit_audio(cache, "pause %s", v->token);
    v->audio_held = FALSE;
    v->sound_wait_us = 0;
}

static void
ns_video_audio_stop(ns_video_cache *cache, ns_video *v)
{
    if (!cache || !cache->audio_cb || !v || !v->audio_opened) return;
    ns_video_emit_audio(cache, "stop %s", v->token);
    v->audio_opened = FALSE;
    v->audio_held = FALSE;
    v->sound_wait_us = 0;
}

static void
ns_video_audio_hold(ns_video_cache *cache, ns_video *v)
{
    if (!cache || !cache->audio_cb || !v->audio_opened || v->audio_held)
        return;
    ns_video_emit_audio(cache, "pause %s", v->token);
    v->audio_held = TRUE;
}

static void
ns_video_audio_release(ns_video_cache *cache, ns_video *v, gint64 now_us)
{
    if (!v->audio_held) return;
    v->audio_held = FALSE;
    if (!cache || !cache->audio_cb || !v->audio_opened) return;
    ns_video_emit_seek(cache, v, v->cur_time);
    if (v->playing && !v->muted)
        ns_video_emit_audio(cache, "resume %s", v->token);
    v->audio_resync_us = now_us;
}

static ns_video *
ns_video_cache_by_token(ns_video_cache *cache, const char *token)
{
    GHashTableIter it;
    gpointer key, val;
    g_hash_table_iter_init(&it, cache->by_url);
    while (g_hash_table_iter_next(&it, &key, &val)) {
        ns_video *v = val;
        if (v->token && strcmp(v->token, token) == 0) return v;
    }
    return NULL;
}

static double
ns_video_sound_offset(const ns_video *v, double heard, gint64 at_us)
{
    double off = heard - ns_video_clock(v, at_us);
    return v->loop && v->duration > 0.0 ? remainder(off, v->duration) : off;
}

static void
ns_video_follow_sound(ns_video_cache *cache, ns_video *v, double heard,
                      gint64 at_us, gint64 now_us)
{
    if (!v->playing || v->muted || !v->audio_opened || v->audio_held ||
        v->stalled || v->clock_us == 0 || !cache->audio_cb)
        return;
    if (v->sound_wait_us) {
        if (heard < v->cur_time + NS_VIDEO_SOUND_MOVED_S) return;
        v->sound_wait_us = 0;
        ns_video_set_clock(v, at_us, heard);
        return;
    }
    double off = ns_video_sound_offset(v, heard, at_us);
    double size = fabs(off) / MAX(v->speed, 1.0);
    if (size < NS_VIDEO_SOUND_EXACT_S) return;
    if (size > NS_VIDEO_SOUND_JUMP_S) {
        if (now_us - v->audio_resync_us < NS_VIDEO_SOUND_RESYNC_US) return;
        double t = ns_video_clock(v, now_us);
        if (v->loop && v->duration > 0.0) t = fmod(t, v->duration);
        ns_video_emit_audio(cache, "sync %s %.4f %u %lld", v->token, t,
                            ++v->audio_seek_serial, (long long)now_us);
        v->audio_resync_us = now_us;
        return;
    }
    off = CLAMP(off / 2.0, -NS_VIDEO_SOUND_STEP_S, NS_VIDEO_SOUND_STEP_S);
    ns_video_set_clock(v, now_us, ns_video_clock(v, now_us) + off);
}

static void
ns_video_follow_audio_clock(ns_video_cache *cache, ns_video *v,
                            double audio_pos, gint64 at_us)
{
    if (!v->playing || !v->audio_opened || v->audio_held) return;
    v->sound_wait_us = 0;
    audio_pos = MAX(audio_pos, 0.0);
    v->cur_time = audio_pos;
    v->prev_tick_time = audio_pos;
    v->last_emit_time = audio_pos;
    ns_video_set_clock(v, at_us, audio_pos);
    ns_video_emit_js(cache, v, "pos", audio_pos);
}

static void
ns_video_audio_sync_complete(ns_video_cache *cache, ns_video *v,
                             gboolean resend)
{
    if (!cache || !cache->audio_cb || !v || !v->token || !v->audio_opened ||
        v->player || !v->mse_id)
        return;
    ns_mse_stream *s = g_hash_table_lookup(cache->mse_streams,
                                           GUINT_TO_POINTER(v->mse_id));
    gboolean complete = s && s->eos && !v->pending_audio_file;
    if (!resend && complete == v->audio_complete) return;
    v->audio_complete = complete;
    ns_video_emit_audio(cache, "complete %s %d", v->token, complete ? 1 : 0);
}

static void
ns_video_audio_ended(ns_video_cache *cache, ns_video *v)
{
    double end = v->cur_time;
    ns_mse_stream *s = v->mse_id
        ? g_hash_table_lookup(cache->mse_streams, GUINT_TO_POINTER(v->mse_id))
        : NULL;
    if (s) {
        if (s->audio_end > end) end = s->audio_end;
    } else if (v->duration > end) {
        end = v->duration;
    }
    v->playing = FALSE;
    v->ended = TRUE;
    v->cur_time = end;
    v->prev_tick_time = end;
    v->last_emit_time = end;
    ns_video_emit_js(cache, v, "ended", end);
}

gboolean
ns_video_cache_audio_feedback(ns_video_cache *cache, const char *line,
                              gint64 now_us)
{
    if (!cache || !line) return FALSE;
    char kind[16], token[16];
    double value = 0.0;
    guint seek_serial = 0;
    long long at_us = 0;
    int fields = sscanf(line, "%15s %15s %lf %u %lld", kind, token, &value,
                        &seek_serial, &at_us);
    if (fields < 2) return FALSE;
    ns_video *v = ns_video_cache_by_token(cache, token);
    if (!v) return FALSE;
    if (fields >= 3 && strcmp(kind, "pos") == 0) {
        if (seek_serial != v->audio_seek_serial) return TRUE;
        if (fields < 5 || at_us > now_us) at_us = now_us;
        if (v->player)
            ns_video_follow_sound(cache, v, value, at_us, now_us);
        else
            ns_video_follow_audio_clock(cache, v, value, at_us);
    } else if (strcmp(kind, "ended") == 0 && !v->player && !v->loop &&
               v->playing && v->audio_opened && !v->audio_held) {
        ns_video_audio_ended(cache, v);
    }
    return TRUE;
}

static void
ns_video_audio_resync(ns_video_cache *cache, ns_video *v)
{
    if (!cache || !cache->audio_cb || !v || !v->audio_opened) return;
    ns_video_emit_seek(cache, v, 0.0);
}

void
ns_video_note_painted(ns_video *v)
{
    if (v) v->last_paint_us = g_get_monotonic_time();
}

void
ns_video_cache_note_layout(ns_video_cache *cache, const ns_box *root)
{
    if (!cache || !root) return;
    cache->layout_note_gen++;
    GPtrArray *videos = g_ptr_array_new();
    ns_layout_collect_videos(root, videos);
    for (guint i = 0; i < videos->len; i++) {
        ns_box *box = g_ptr_array_index(videos, i);
        ns_video *v = box->media ? box->media->video : NULL;
        if (!v) continue;
        v->layout_note_gen = cache->layout_note_gen;
        ns_video_note_painted(v);
    }
    g_ptr_array_free(videos, TRUE);
}

void
ns_video_cache_free(ns_video_cache *cache)
{
    if (!cache) return;
    if (g_video_caches) g_ptr_array_remove_fast(g_video_caches, cache);
    if (cache->audio_cb) {
        GHashTableIter it;
        gpointer key, val;
        g_hash_table_iter_init(&it, cache->by_url);
        while (g_hash_table_iter_next(&it, &key, &val))
            ns_video_audio_stop(cache, val);
    }
    for (guint i = 0; i < cache->pending->len; i++) {
        ns_pending *p = g_ptr_array_index(cache->pending, i);
        p->dead = TRUE;
    }
    g_hash_table_destroy(cache->by_url);
    g_hash_table_destroy(cache->requested);
    g_hash_table_destroy(cache->mse_streams);
    g_hash_table_destroy(cache->node_state);
    g_ptr_array_free(cache->pending, TRUE);
    g_free(cache->base_url);
    g_free(cache);
}

static void
ns_video_emit_js(ns_video_cache *cache, ns_video *v, const char *kind, double value)
{
    if (cache && cache->js_cb && v && v->dom_node)
        cache->js_cb(v->dom_node, kind, value, cache->js_user);
}

static void
ns_video_play(ns_video *v, gint64 now_us)
{
    if (!v || !v->player) return;
    if (v->playing) return;
    if (v->ended) {
        v->cur_time = 0.0;
        v->prev_tick_time = 0.0;
        v->last_emit_time = 0.0;
        v->ended = FALSE;
        ns_video_player_request_seek(v->player);
    }
    ns_video_set_clock(v, now_us, v->cur_time);
    v->playing = TRUE;
}

static void
ns_video_pause(ns_video *v, gint64 now_us)
{
    if (!v || !v->player || !v->playing) return;
    v->cur_time = ns_video_clock(v, now_us);
    if (!v->loop) v->cur_time = MAX(v->cur_time, v->prev_tick_time);
    v->playing = FALSE;
    v->rolling = FALSE;
}

static gboolean
ns_video_toggle(ns_video *v, gint64 now_us)
{
    if (!v || !v->player) return FALSE;
    if (v->playing) ns_video_pause(v, now_us);
    else ns_video_play(v, now_us);
    return TRUE;
}

#define NS_DETACHED_VIDEO_ELEMENT G_MAXUINT

static gboolean
ns_video_node_connected(const ns_node *node)
{
    const ns_node *root = node ? ns_node_root(node) : NULL;
    return root && root->kind == NS_NODE_DOCUMENT &&
           !(root->flags & NS_NODE_FRAGMENT);
}

static guint
ns_video_presence_gen(const ns_video_cache *cache, const ns_node *node)
{
    if (node && !ns_video_node_connected(node))
        return NS_DETACHED_VIDEO_ELEMENT;
    return cache->discover_gen;
}

static ns_node_media_state *
ns_video_node_state(ns_video_cache *cache, const void *dom_node)
{
    ns_node_media_state *st = g_hash_table_lookup(cache->node_state,
                                                  (gpointer)dom_node);
    if (!st) {
        st = g_new0(ns_node_media_state, 1);
        g_hash_table_insert(cache->node_state, (gpointer)dom_node, st);
    }
    return st;
}

static void
ns_video_apply_node_state(ns_video_cache *cache, ns_video *v,
                          const void *dom_node)
{
    ns_node_media_state *st = g_hash_table_lookup(cache->node_state,
                                                  (gpointer)dom_node);
    if (!st) return;
    if (st->has_muted)
        v->muted = st->muted;
    if (st->has_volume)
        v->volume = st->volume;
    if (st->has_speed) {
        v->speed = st->speed;
        v->keep_pitch = st->keep_pitch;
    }
    if (st->has_seek) {
        v->cur_time = st->seek_time;
        v->prev_tick_time = st->seek_time;
        v->last_emit_time = st->seek_time;
        ns_video_player_request_seek(v->player);
        if (v->playing)
            ns_video_set_clock(v, g_get_monotonic_time(), st->seek_time);
    }
    if (st->has_playing) {
        if (v->player && st->playing != v->playing) {
            gint64 now = g_get_monotonic_time();
            if (st->playing) {
                ns_video_play(v, now);
                ns_video_audio_start(cache, v);
            } else {
                ns_video_pause(v, now);
                ns_video_audio_pause(cache, v);
            }
        } else {
            v->playing = st->playing;
        }
    }
    g_hash_table_remove(cache->node_state, (gpointer)dom_node);
}

static ns_video *
ns_video_cache_find_by_node(ns_video_cache *cache, const void *dom_node)
{
    ns_video *best = NULL;
    GHashTableIter it;
    gpointer key, val;
    g_hash_table_iter_init(&it, cache->by_url);
    while (g_hash_table_iter_next(&it, &key, &val)) {
        ns_video *cand = val;
        if (cand->dom_node != dom_node || cand->is_live) continue;
        if (!best || cand->seq > best->seq) best = cand;
    }
    return best;
}

ns_texture *
ns_video_cache_frame_for_node(ns_video_cache *cache, const void *dom_node,
                              const char **out_url, const char **out_cors,
                              gboolean *out_cors_creds,
                              gboolean *out_cors_requested,
                              gboolean *out_anonymous_fetch)
{
    ns_video *v = ns_video_cache_find_by_node(cache, dom_node);
    if (!v) return NULL;
    if (!v->sampled && v->player && !v->frame_texture) {
        gboolean ended = FALSE;
        ns_texture *frame = ns_video_player_frame_at(v->player, v->cur_time,
                                                     v->loop, &ended);
        if (frame) v->frame_texture = ns_texture_ref(frame);
    }
    v->sampled = TRUE;
    if (v->frame_texture) {
        if (out_url)
            *out_url = v->cross_origin_landing ? v->cross_origin_landing
                                               : v->url;
        if (out_cors) *out_cors = v->cors_allow_origin;
        if (out_cors_creds) *out_cors_creds = v->cors_allow_credentials;
        if (out_cors_requested) *out_cors_requested = v->cors_requested;
        if (out_anonymous_fetch) *out_anonymous_fetch = v->anonymous_fetch;
        return v->frame_texture;
    }
    if (out_url) *out_url = v->poster_url;
    if (out_cors) *out_cors = v->poster_cors_allow_origin;
    if (out_cors_creds) *out_cors_creds = v->poster_cors_allow_credentials;
    if (out_cors_requested) *out_cors_requested = v->poster_cors_requested;
    if (out_anonymous_fetch) *out_anonymous_fetch = v->poster_anonymous_fetch;
    return v->poster_texture;
}

static ns_video *
ns_video_cache_find_mse_rollover(ns_video_cache *cache)
{
    ns_video *best = NULL;
    GHashTableIter it;
    gpointer key, val;
    g_hash_table_iter_init(&it, cache->by_url);
    while (g_hash_table_iter_next(&it, &key, &val)) {
        ns_video *cand = val;
        if (!cand->mse_id || !cand->playing || cand->is_live) continue;
        if (!best || cand->seq > best->seq) best = cand;
    }
    return best;
}

static void
ns_video_inherit_node_playback(ns_video *v, const ns_video *previous)
{
    if (!v || !previous) return;
    v->playing = previous->playing;
    v->muted = previous->muted;
    v->volume = previous->volume;
    v->speed = previous->speed;
    v->keep_pitch = previous->keep_pitch;
    v->cur_time = previous->cur_time;
    v->prev_tick_time = previous->cur_time;
    v->last_emit_time = previous->cur_time;
    if (v->playing)
        ns_video_set_clock(v, g_get_monotonic_time(), v->cur_time);
}

static void
ns_video_release_node(ns_video_cache *cache, ns_video *v)
{
    ns_video_audio_stop(cache, v);
    v->playing = FALSE;
    v->dom_node = NULL;
}

void
ns_video_forget_node(const void *dom_node)
{
    if (!g_video_caches || !dom_node) return;
    for (guint i = 0; i < g_video_caches->len; i++) {
        ns_video_cache *cache = g_ptr_array_index(g_video_caches, i);
        g_hash_table_remove(cache->node_state, dom_node);
        GHashTableIter it;
        gpointer key, val;
        g_hash_table_iter_init(&it, cache->by_url);
        while (g_hash_table_iter_next(&it, &key, &val)) {
            ns_video *v = val;
            if (v->dom_node == dom_node) ns_video_release_node(cache, v);
        }
    }
}

static void
ns_video_unlink_file_url(char **url)
{
    if (!*url) return;
    if (g_str_has_prefix(*url, "file://")) g_unlink(*url + 7);
    g_clear_pointer(url, g_free);
}

/* The element moved on to a new MediaSource, so the old one can never be
 * played again: drop its appended bytes, decoder, frame queue and audio
 * file. Layout boxes may still point at v, so the struct itself stays. */
static void
ns_video_drop_mse_resources(ns_video_cache *cache, ns_video *v)
{
    g_hash_table_remove(cache->mse_streams, GUINT_TO_POINTER(v->mse_id));
    ns_video_drop_next(v);
    ns_video_player_free(v->player);
    v->player = NULL;
    if (v->mse_window) {
        g_byte_array_free(v->mse_window, TRUE);
        v->mse_window = NULL;
    }
    ns_texture_unref(v->frame_texture);
    v->frame_texture = NULL;
    ns_video_unlink_file_url(&v->audio_file);
    ns_video_unlink_file_url(&v->pending_audio_file);
    v->audio_file_len = 0;
    v->pending_audio_file_len = 0;
}

static gboolean
ns_video_take_presented(ns_video *v, double *out_pts)
{
    if (!v->player) return FALSE;
    guint serial = ns_video_player_current_serial(v->player);
    double pts = ns_video_player_current_time(v->player);
    if (serial == 0 || pts < 0.0) return FALSE;
    if (serial == v->presented_serial) return FALSE;
    v->presented_serial = serial;
    *out_pts = pts;
    return TRUE;
}

gboolean
ns_video_cache_seek_node(ns_video_cache *cache, const void *dom_node,
                         double seconds, gint64 now_us)
{
    if (!cache || !dom_node) return FALSE;
    seconds = MIN(seconds, NS_VIDEO_MAX_SEEK_S);
    ns_video *v = ns_video_cache_find_by_node(cache, dom_node);
    if (v && v->is_live) return FALSE;
    if (!v || !v->player) {
        if (v) {
            v->cur_time = seconds < 0.0 ? 0.0 : seconds;
            v->prev_tick_time = v->cur_time;
            v->last_emit_time = v->cur_time;
            v->ended = FALSE;
            if (v->audio_opened) {
                if (v->playing)
                    ns_video_set_clock(v, now_us, v->cur_time);
                ns_video_emit_seek(cache, v, v->cur_time);
                if (v->playing && !v->muted)
                    ns_video_emit_audio(cache, "resume %s", v->token);
                ns_video_emit_js(cache, v, "pos", v->cur_time);
            }
        } else {
            ns_node_media_state *st = ns_video_node_state(cache, dom_node);
            st->has_seek = TRUE;
            st->seek_time = seconds < 0.0 ? 0.0 : seconds;
        }
        return TRUE;
    }

    double t = seconds;
    if (t < 0.0) t = 0.0;
    if (!v->mse_id && v->duration > 0.0 && t > v->duration) t = v->duration;
    double from = v->prev_tick_time;
    v->cur_time = t;
    v->prev_tick_time = t;
    v->last_emit_time = t;
    v->ended = !v->mse_id && v->duration > 0.0 && t >= v->duration &&
               !v->loop;
    v->stall_since_us = 0;
    if (v->playing)
        ns_video_set_clock(v, now_us, t);

    ns_video_player_request_seek(v->player);
    if (v->mse_id)
        ns_video_mse_seek(cache, v, from, t);
    else
        ns_video_show_frame_at(v, t);
    v->rolling = FALSE;
    if (v->audio_opened)
        ns_video_emit_seek(cache, v, t);
    ns_video_await_sound(v);
    ns_video_emit_js(cache, v, "pos", t);
    double pts = 0.0;
    if (ns_video_take_presented(v, &pts))
        ns_video_emit_js(cache, v, "frame", pts);
    return TRUE;
}

gboolean
ns_video_cache_set_node_playing(ns_video_cache *cache, const void *dom_node,
                                gboolean play, gint64 now_us)
{
    if (!cache || !dom_node) return FALSE;
    ns_video *v = ns_video_cache_find_by_node(cache, dom_node);
    if (v && v->is_live) return FALSE;
    if (!v) {
        ns_node_media_state *st = ns_video_node_state(cache, dom_node);
        st->has_playing = TRUE;
        st->playing = play;
        return TRUE;
    }
    if (play && !ns_video_node_connected(dom_node))
        v->seen_gen = NS_DETACHED_VIDEO_ELEMENT;
    if (!v->player && !v->audio_opened && !v->audio_file) {
        v->playing = play;
        return TRUE;
    }
    if (play == v->playing) return FALSE;
    gboolean restart = play && v->ended;
    if (play) {
        if (v->player) {
            ns_video_play(v, now_us);
        } else {
            if (restart) {
                v->cur_time = 0.0;
                v->ended = FALSE;
            }
            ns_video_set_clock(v, now_us, v->cur_time);
            v->playing = TRUE;
        }
        ns_video_audio_start(cache, v);
        if (restart && v->audio_opened)
            ns_video_emit_seek(cache, v, 0.0);
        ns_video_await_sound(v);
    } else {
        if (v->player) {
            ns_video_pause(v, now_us);
        } else {
            if (v->clock_us > 0)
                v->cur_time = ns_video_clock(v, now_us);
            v->playing = FALSE;
        }
        ns_video_audio_pause(cache, v);
    }
    return TRUE;
}

gboolean
ns_video_cache_set_node_volume(ns_video_cache *cache, const void *dom_node,
                               double volume)
{
    if (!cache || !dom_node) return FALSE;
    ns_video *v = ns_video_cache_find_by_node(cache, dom_node);
    if (!v) {
        ns_node_media_state *st = ns_video_node_state(cache, dom_node);
        st->has_volume = TRUE;
        st->volume = volume;
        return TRUE;
    }
    v->volume = volume;
    if (v->token && v->audio_opened)
        ns_video_emit_audio(cache, "volume %s %.3f", v->token, volume);
    if (volume > 0 && !v->muted && v->playing && !v->audio_opened) {
        ns_video_audio_start(cache, v);
        if (v->audio_opened && v->cur_time > 0)
            ns_video_emit_seek(cache, v, v->cur_time);
    }
    return TRUE;
}

void
ns_video_cache_set_node_speed(ns_video_cache *cache, const void *dom_node,
                              double speed, gboolean keep_pitch, gint64 now_us)
{
    if (!cache || !dom_node) return;
    ns_video *v = ns_video_cache_find_by_node(cache, dom_node);
    if (!v) {
        ns_node_media_state *st = ns_video_node_state(cache, dom_node);
        st->has_speed = TRUE;
        st->speed = speed;
        st->keep_pitch = keep_pitch;
        return;
    }
    if (v->clock_us > 0)
        ns_video_set_clock(v, now_us, v->playing ? ns_video_clock(v, now_us)
                                                 : v->cur_time);
    v->speed = speed;
    v->keep_pitch = keep_pitch;
    if (v->token && v->audio_opened) ns_video_emit_speed(cache, v);
}

gboolean
ns_video_cache_set_node_muted(ns_video_cache *cache, const void *dom_node,
                              gboolean muted)
{
    if (!cache || !dom_node) return FALSE;
    ns_video *v = ns_video_cache_find_by_node(cache, dom_node);
    if (g_getenv("NS_DBG_AUDIO"))
        g_printerr("[set-muted] muted=%d video=%s was=%d\n",
                   muted, v ? "yes" : "NULL", v ? v->muted : -1);
    if (!v) {
        ns_node_media_state *st = ns_video_node_state(cache, dom_node);
        st->has_muted = TRUE;
        st->muted = muted;
        return TRUE;
    }
    if (v->muted == muted) return TRUE;
    v->muted = muted;
    if (muted) {
        ns_video_audio_pause(cache, v);
    } else if (v->playing) {
        ns_video_audio_start(cache, v);
        if (v->audio_opened && v->cur_time > 0)
            ns_video_emit_seek(cache, v, v->cur_time);
    }
    return TRUE;
}

gboolean
ns_video_cache_toggle(ns_video_cache *cache, ns_video *v, gint64 now_us)
{
    if (!v || !v->player) return FALSE;
    if (v->playing && v->muted) {
        v->muted = FALSE;
        ns_video_audio_start(cache, v);
        if (v->audio_opened && v->cur_time > 0)
            ns_video_emit_seek(cache, v, v->cur_time);
        ns_video_emit_js(cache, v, "unmuted", v->cur_time);
        return TRUE;
    }
    gboolean was_playing = v->playing;
    gboolean restart = !was_playing && v->ended;
    if (v->player) {
        ns_video_toggle(v, now_us);
    } else if (was_playing) {
        if (v->clock_us > 0)
            v->cur_time = ns_video_clock(v, now_us);
        v->playing = FALSE;
    } else {
        if (restart) {
            v->cur_time = 0.0;
            v->ended = FALSE;
        }
        ns_video_set_clock(v, now_us, v->cur_time);
        v->playing = TRUE;
    }
    ns_video_emit_js(cache, v, was_playing ? "pause" : "play", v->cur_time);
    if (was_playing) ns_video_audio_pause(cache, v);
    else ns_video_audio_start(cache, v);
    if (restart && v->audio_opened)
        ns_video_emit_seek(cache, v, 0.0);
    ns_video_await_sound(v);
    return TRUE;
}

static gboolean
ns_video_url_is_growing_stream(const char *url)
{
    if (!url) return FALSE;
    const char *marker = strstr(url, "#ndms=");
    return marker != NULL && strstr(marker, "&eos") == NULL;
}

static gboolean
ns_video_stream_growing(ns_video_cache *cache, const ns_video *v)
{
    if (v->mse_id) {
        ns_mse_stream *s = g_hash_table_lookup(cache->mse_streams,
                                               GUINT_TO_POINTER(v->mse_id));
        return !s || !s->eos;
    }
    return ns_video_url_is_growing_stream(v->url);
}

static double
ns_video_buffered_end(ns_video_cache *cache, const ns_video *v)
{
    if (v->mse_id) {
        double start = 0.0;
        double video_end = ns_video_cache_mse_buffered(cache, v->mse_id, 'v',
                                                       -1, &start);
        double audio_end = ns_video_cache_mse_buffered(cache, v->mse_id, 'a',
                                                       -1, &start);
        if (video_end > 0.0 && audio_end > 0.0)
            return MIN(video_end, audio_end);
        if (video_end > 0.0) return video_end;
        if (audio_end > 0.0) return audio_end;
    }
    return v->player ? ns_video_player_buffered_end(v->player) : 0.0;
}

static double
ns_video_buffered_start(ns_video_cache *cache, const ns_video *v)
{
    if (!v->mse_id) return 0.0;
    double video_start = 0.0, audio_start = 0.0;
    double video_end = ns_video_cache_mse_buffered(cache, v->mse_id, 'v', -1,
                                                   &video_start);
    double audio_end = ns_video_cache_mse_buffered(cache, v->mse_id, 'a', -1,
                                                   &audio_start);
    double start = 0.0;
    if (video_end > 0.0) start = video_start;
    if (audio_end > 0.0 && audio_start > start) start = audio_start;
    return start;
}

guint
ns_video_mse_url_id(const char *url)
{
    if (!url || !g_str_has_prefix(url, "blob:nd-mse/")) return 0;
    return (guint)g_ascii_strtoull(url + strlen("blob:nd-mse/"), NULL, 10);
}

static char *
ns_video_stream_key(const char *abs_url)
{
    guint mse_id = ns_video_mse_url_id(abs_url);
    if (mse_id) return g_strdup_printf("ndmse:%u", mse_id);
    const char *marker = strstr(abs_url, "#ndms=");
    return marker ? g_strndup(abs_url, (gsize)(marker - abs_url))
                  : g_strdup(abs_url);
}

static gboolean
extend_traced(ns_video_player *player, const guint8 *data, gsize len)
{
    NS_TRACE_MEDIA_BEGIN(mse_extend);
    gboolean ok = ns_video_player_extend(player, data, len);
    NS_TRACE_MEDIA_END(mse_extend, "bytes", len, "ok", ok);
    return ok;
}

static void
ns_video_note_landing(ns_video *v, const ns_response *resp)
{
    const char *landed = resp ? resp->final_url : NULL;
    if (!landed || !*landed || !v->url || ns_url_same_origin(v->url, landed))
        return;
    g_free(v->cross_origin_landing);
    v->cross_origin_landing = g_strdup(landed);
}

static void
on_extend_fetched(GObject *src, GAsyncResult *result, gpointer user_data)
{
    (void)src;
    ns_pending *pending = user_data;
    GError *err = NULL;
    ns_response *resp = ns_net_fetch_finish(result, &err);
    if (pending->dead) {
        ns_response_free(resp);
        g_clear_error(&err);
        g_free(pending);
        return;
    }
    ns_video *v = pending->video;
    if (resp && !resp->error && resp->body && resp->body->len > 0 &&
        resp->body->len <= NS_VIDEO_MAX_BYTES) {
        ns_video_note_landing(v, resp);
        if (!v->player) {
            ns_video_build_player(pending, resp);
            v->loaded = TRUE;
        } else if (extend_traced(v->player, resp->body->data,
                                resp->body->len)) {
            v->buf_sent = FALSE;
            if (v->has_audio && !v->audio_url)
                ns_video_materialize_audio(pending->cache, v,
                                           resp->body->data,
                                           resp->body->len, 0, 0.0);
        } else {
            ns_video_player *fresh =
                ns_video_player_new(resp->body->data, resp->body->len);
            if (fresh) {
                ns_video_player_free(v->player);
                v->player = fresh;
                v->duration = ns_video_player_duration(fresh);
                v->has_audio = ns_video_player_has_audio(fresh);
                v->buf_sent = FALSE;
                if (v->playing)
                    ns_video_set_clock(v, g_get_monotonic_time(), v->cur_time);
            }
        }
    }
    g_clear_error(&err);
    ns_response_free(resp);
    g_ptr_array_remove_fast(pending->cache->pending, pending);
    g_free(pending);
}

static void
ns_video_check_audio_attr(ns_video_cache *cache, ns_video *v,
                          const ns_node *dom)
{
    const char *asrc = dom ? ns_element_get_attr(dom, "data-audio-src") : NULL;
    if (!asrc || !*asrc || !g_str_has_prefix(asrc, "blob:")) return;
    if (v->audio_url && strcmp(v->audio_url, asrc) == 0) return;
    g_free(v->audio_url);
    v->audio_url = g_strdup(asrc);
    ns_pending *pa = g_new0(ns_pending, 1);
    pa->video = v;
    pa->cache = cache;
    g_ptr_array_add(cache->pending, pa);
    ns_video_fetch_media(cache, dom, asrc, on_msaudio_fetched, pa);
}

static void
ns_video_refresh_growing_stream(ns_video_cache *cache, ns_video *v,
                                gint64 now_us)
{
    if (v->mse_id) return;
    if (!v->url || !v->player) return;
    if (now_us - v->last_refresh_us < G_GINT64_CONSTANT(500000)) return;
    v->last_refresh_us = now_us;
    char *base = ns_video_stream_key(v->url);
    ns_pending *pe = g_new0(ns_pending, 1);
    pe->video = v;
    pe->cache = cache;
    g_ptr_array_add(cache->pending, pe);
    ns_video_fetch_media(cache, v->dom_node, base, on_extend_fetched, pe);
    g_free(base);
    ns_video_check_audio_attr(cache, v, v->dom_node);
}

static void
ns_video_note_stream_version(ns_video_cache *cache, ns_video *v,
                             const ns_node *dom, const char *abs_url)
{
    if (!v || v->is_live || !abs_url) return;
    if (v->url && strcmp(v->url, abs_url) == 0) return;
    if (g_hash_table_contains(cache->requested, abs_url)) return;
    g_hash_table_add(cache->requested, g_strdup(abs_url));
    g_free(v->url);
    v->url = g_strdup(abs_url);
    ns_pending *pe = g_new0(ns_pending, 1);
    pe->video = v;
    pe->cache = cache;
    g_ptr_array_add(cache->pending, pe);
    ns_video_fetch_media(cache, dom, abs_url, on_extend_fetched, pe);
    ns_video_check_audio_attr(cache, v, dom);
}

static void
ns_video_build_player(ns_pending *pending, ns_response *resp)
{
    ns_video *v = pending->video;
    if (!resp || resp->error || !resp->body || resp->body->len == 0 ||
        resp->body->len > NS_VIDEO_MAX_BYTES)
        return;

    ns_video_player *player = ns_video_player_new(resp->body->data,
                                                  resp->body->len);
    if (!player) return;

    v->player = player;
    v->duration = ns_video_player_duration(player);
    v->has_audio = ns_video_player_has_audio(player);
    if (v->natural_width <= 0)  v->natural_width  = ns_video_player_width(player);
    if (v->natural_height <= 0) v->natural_height = ns_video_player_height(player);

    if (v->cur_time > 0.0) ns_video_player_request_seek(player);
    {
        gboolean ended = FALSE;
        ns_texture *frame = ns_video_player_frame_at(player, v->cur_time,
                                                     v->loop, &ended);
        if (frame) {
            ns_texture_unref(v->frame_texture);
            v->frame_texture = ns_texture_ref(frame);
        }
    }

    if (v->has_audio && !v->audio_file && v->url &&
        g_str_has_prefix(v->url, "blob:"))
        ns_video_materialize_audio(pending->cache, v,
                                   resp->body->data, resp->body->len, 0, 0.0);

    if (v->playing) {
        if (v->clock_us == 0)
            ns_video_set_clock(v, g_get_monotonic_time(), v->cur_time);
        ns_video_audio_start(pending->cache, v);
        if (v->audio_opened && v->cur_time > 0)
            ns_video_emit_seek(pending->cache, v, v->cur_time);
    } else if (v->autoplay) {
        ns_video_play(v, g_get_monotonic_time());
        ns_video_audio_start(pending->cache, v);
        ns_video_emit_js(pending->cache, v, "play", v->cur_time);
    }
}

static gboolean
ns_video_stream_file_append(const char *file_url, const guint8 *data,
                            gsize len, gsize *written)
{
    if (!file_url || !g_str_has_prefix(file_url, "file://") ||
        *written > len)
        return FALSE;
    if (*written == len) return TRUE;
    FILE *f = g_fopen(file_url + 7, "ab");
    if (!f) return FALSE;
    gsize wrote = fwrite(data + *written, 1, len - *written, f);
    fclose(f);
    if (wrote != len - *written) return FALSE;
    *written = len;
    return TRUE;
}

static char *
ns_video_stream_file_create(ns_video_cache *cache, const char *subdir,
                            char prefix, const guint8 *data, gsize len)
{
    char *dir = g_build_filename(g_get_user_cache_dir(),
                                 "nordstjernen", subdir, NULL);
    g_mkdir_with_parents(dir, 0700);
    char *path = g_strdup_printf("%s/%c%08x%08x-%u.dat", dir, prefix,
                                 g_random_int(), g_random_int(),
                                 ++cache->next_token);
    char *file_url = NULL;
    if (g_file_set_contents_full(path, (const char *)data, (gssize)len,
                                 G_FILE_SET_CONTENTS_CONSISTENT |
                                 G_FILE_SET_CONTENTS_ONLY_EXISTING, 0600, NULL))
        file_url = g_strdup_printf("file://%s", path);
    g_free(path);
    g_free(dir);
    return file_url;
}

static void
ns_video_materialize_audio(ns_video_cache *cache, ns_video *v,
                           const guint8 *data, gsize len, guint gen,
                           double start)
{
    if (v->audio_file && gen != v->audio_file_gen) {
        if (v->pending_audio_file && gen == v->pending_audio_file_gen) {
            ns_video_stream_file_append(v->pending_audio_file, data, len,
                                        &v->pending_audio_file_len);
            if (start >= 0.0) v->pending_audio_start = start;
            return;
        }
        if (v->pending_audio_file) {
            if (g_str_has_prefix(v->pending_audio_file, "file://"))
                g_unlink(v->pending_audio_file + 7);
            g_free(v->pending_audio_file);
        }
        v->pending_audio_file = ns_video_stream_file_create(
            cache, "msaudio", 'a', data, len);
        if (!v->pending_audio_file) return;
        v->pending_audio_file_len = len;
        v->pending_audio_file_gen = gen;
        v->pending_audio_start = start;
        return;
    }
    if (v->audio_file)
        ns_video_stream_file_append(v->audio_file, data, len,
                                    &v->audio_file_len);
    if (!v->audio_file) {
        v->audio_file = ns_video_stream_file_create(cache, "msaudio", 'a',
                                                    data, len);
        if (!v->audio_file) return;
        v->audio_file_len = len;
        v->audio_file_gen = gen;
        v->audio_timeline_start = start > 0.0 ? start : 0.0;
    }
    if (v->audio_opened) {
        ns_video_emit_audio(cache, "reload %s %s", v->token, v->audio_file);
        if (v->playing && !v->muted)
            ns_video_emit_audio(cache, "resume %s", v->token);
    } else if (v->playing && !v->muted) {
        ns_video_audio_start(cache, v);
        if (v->audio_opened && v->cur_time > 0)
            ns_video_emit_seek(cache, v, v->cur_time);
    }
}

static void
ns_video_activate_pending(ns_video_cache *cache, ns_video *v)
{
    if (v->pending_audio_file && v->pending_audio_file_len >= 4096 &&
        v->pending_audio_start >= 0.0 &&
        v->cur_time + 0.35 >= v->pending_audio_start) {
        char *old = v->audio_file;
        v->audio_file = v->pending_audio_file;
        v->audio_file_len = v->pending_audio_file_len;
        v->audio_file_gen = v->pending_audio_file_gen;
        v->audio_timeline_start = v->pending_audio_start;
        v->pending_audio_file = NULL;
        v->pending_audio_file_len = 0;
        if (!v->token)
            v->token = g_strdup_printf("nv%u", ++cache->next_token);
        ns_video_emit_audio(cache, "reload %s %s", v->token, v->audio_file);
        if (!v->audio_opened) v->audio_seek_serial = 0;
        v->audio_opened = TRUE;
        v->audio_held = FALSE;
        if (v->volume >= 0.0 && v->volume < 1.0)
            ns_video_emit_audio(cache, "volume %s %.3f", v->token, v->volume);
        if (v->speed != 1.0) ns_video_emit_speed(cache, v);
        ns_video_emit_audio(cache, "offset %s %.3f", v->token,
                            v->audio_timeline_start);
        ns_video_emit_seek(cache, v, v->cur_time);
        ns_video_audio_sync_complete(cache, v, TRUE);
        if (v->playing && !v->muted)
            ns_video_emit_audio(cache, "resume %s", v->token);
        if (old) {
            if (g_str_has_prefix(old, "file://")) g_unlink(old + 7);
            g_free(old);
        }
    }
}

static void
ns_mse_window_append(GByteArray *window, const ns_mse_stream *s,
                     const ns_mse_chunk *c)
{
    const GByteArray *bytes = s->video_bytes;
    if (c->offset > bytes->len || c->length > bytes->len - c->offset) return;
    g_byte_array_append(window, bytes->data + c->offset, c->length);
}

static void
ns_video_show_frame_at(ns_video *v, double t)
{
    gboolean ended = FALSE;
    ns_texture *frame = ns_video_player_frame_at(v->player, t, v->loop,
                                                 &ended);
    if (frame) {
        ns_texture_unref(v->frame_texture);
        v->frame_texture = ns_texture_ref(frame);
    }
}

static void
ns_video_drop_next(ns_video *v)
{
    ns_video_player_free(v->next_player);
    v->next_player = NULL;
    if (v->next_window) g_byte_array_free(v->next_window, TRUE);
    v->next_window = NULL;
}

typedef struct ns_mse_run {
    GByteArray *window;
    guint       init;
    guint       serial;
    gboolean    ranged;
    double      start;
    double      end;
} ns_mse_run;

static const GByteArray *
ns_mse_init_at(const ns_mse_stream *s, guint init)
{
    return s->video_inits && init < s->video_inits->len
        ? g_ptr_array_index(s->video_inits, init) : NULL;
}

static double
ns_mse_run_append(ns_mse_run *run, const ns_mse_stream *s, const GArray *sorted)
{
    double limit = INFINITY;
    for (guint i = 0; i < sorted->len; i++) {
        const ns_mse_chunk *c = &g_array_index(sorted, ns_mse_chunk, i);
        if (c->start > run->end + NS_MSE_GAP_S) break;
        if (c->init != run->init) {
            if (c->start < run->start + NS_MSE_SAME_TIME_S) continue;
            limit = c->start;
            break;
        }
        if (c->end <= run->end + NS_MSE_SAME_TIME_S) continue;
        ns_mse_window_append(run->window, s, c);
        run->end = c->end;
        run->serial = MAX(run->serial, c->serial);
    }
    return limit;
}

static gboolean
ns_mse_run_collect(ns_mse_run *run, const ns_mse_stream *s, double t,
                   gboolean any_start)
{
    memset(run, 0, sizeof *run);
    if (!s->video_bytes || !s->video_chunks || s->video_chunks->len == 0)
        return FALSE;
    GArray *sorted = ns_mse_sorted_chunks(s->video_chunks);
    run->ranged = sorted->len > 0;
    const ns_mse_chunk *head = run->ranged
        ? NULL : &g_array_index(s->video_chunks, ns_mse_chunk, 0);
    for (guint i = 0; i < sorted->len; i++) {
        const ns_mse_chunk *c = &g_array_index(sorted, ns_mse_chunk, i);
        if (c->end <= t + NS_MSE_SAME_TIME_S) continue;
        gboolean covers = c->start <= t + NS_MSE_SAME_TIME_S;
        if (covers || !head) head = c;
        if (!covers) break;
    }
    const GByteArray *init = head ? ns_mse_init_at(s, head->init) : NULL;
    if (!init || (run->ranged && !any_start && head->start > t + NS_MSE_GAP_S)) {
        g_array_free(sorted, TRUE);
        return FALSE;
    }
    run->window = g_byte_array_new();
    g_byte_array_append(run->window, init->data, init->len);
    run->init = head->init;
    run->serial = head->serial;
    if (run->ranged) {
        run->start = head->start;
        run->end = head->end;
        ns_mse_window_append(run->window, s, head);
        run->end = MIN(run->end, ns_mse_run_append(run, s, sorted));
    } else {
        for (guint i = 0; i < s->video_chunks->len; i++) {
            const ns_mse_chunk *c = &g_array_index(s->video_chunks,
                                                   ns_mse_chunk, i);
            if (c->init != run->init) continue;
            ns_mse_window_append(run->window, s, c);
            run->serial = c->serial;
        }
    }
    g_array_free(sorted, TRUE);
    return TRUE;
}

static void
ns_video_mse_adopt(ns_video *v, ns_video_player *player, const ns_mse_run *run)
{
    ns_video_player_free(v->player);
    if (v->mse_window) g_byte_array_free(v->mse_window, TRUE);
    v->player = player;
    v->mse_window = run->window;
    v->mse_window_init = run->init;
    v->mse_window_ranged = run->ranged;
    v->mse_window_start = run->start;
    v->mse_window_end = run->end;
    v->mse_window_serial = run->serial;
    v->mse_window_wanted = FALSE;
    v->mse_window_cut = FALSE;
    v->has_audio = ns_video_player_has_audio(player);
    double d = ns_video_player_duration(player);
    if (d > v->duration) v->duration = d;
    if (v->natural_width <= 0)
        v->natural_width = ns_video_player_width(player);
    if (v->natural_height <= 0)
        v->natural_height = ns_video_player_height(player);
    v->loaded = TRUE;
    v->buf_sent = FALSE;
}

static gboolean
ns_video_mse_window_build(ns_video *v, ns_mse_stream *s, double t,
                          gboolean any_start)
{
    ns_mse_run run;
    if (!ns_mse_run_collect(&run, s, t, any_start)) return FALSE;
    ns_video_player *player = ns_video_player_new(run.window->data,
                                                  run.window->len);
    if (!player) {
        g_byte_array_free(run.window, TRUE);
        return FALSE;
    }
    ns_video_drop_next(v);
    ns_video_mse_adopt(v, player, &run);
    if (run.ranged && t < run.start && any_start) {
        v->cur_time = run.start;
        v->prev_tick_time = run.start;
        if (v->playing)
            ns_video_set_clock(v, g_get_monotonic_time(), run.start);
    }
    ns_video_show_frame_at(v, v->cur_time);
    if (v->playing && v->clock_us == 0)
        ns_video_set_clock(v, g_get_monotonic_time(), v->cur_time);
    return TRUE;
}

static gboolean
ns_video_mse_window_extend(ns_video *v, ns_mse_stream *s)
{
    if (!v->player || !v->mse_window || !s->video_chunks) return TRUE;
    gsize before = v->mse_window->len;
    if (before > 2 * (gsize)NS_VIDEO_MAX_BYTES) {
        v->mse_window_wanted = TRUE;
        return FALSE;
    }
    if (v->mse_window_ranged) {
        ns_mse_run run = {
            v->mse_window, v->mse_window_init, v->mse_window_serial, TRUE,
            v->mse_window_start, v->mse_window_end,
        };
        GArray *sorted = ns_mse_sorted_chunks(s->video_chunks);
        double limit = ns_mse_run_append(&run, s, sorted);
        g_array_free(sorted, TRUE);
        if (v->mse_window_cut && v->mse_window->len != before) return FALSE;
        if (limit < run.end) v->mse_window_cut = TRUE;
        if (MIN(run.end, limit) != v->mse_window_end) ns_video_drop_next(v);
        v->mse_window_end = MIN(run.end, limit);
        v->mse_window_serial = run.serial;
    } else {
        for (guint i = 0; i < s->video_chunks->len; i++) {
            const ns_mse_chunk *c = &g_array_index(s->video_chunks,
                                                   ns_mse_chunk, i);
            if (c->serial <= v->mse_window_serial ||
                c->init != v->mse_window_init)
                continue;
            ns_mse_window_append(v->mse_window, s, c);
            v->mse_window_serial = c->serial;
        }
    }
    if (v->mse_window->len == before) return TRUE;
    v->buf_sent = FALSE;
    return ns_video_player_extend(v->player, v->mse_window->data,
                                  v->mse_window->len);
}

static ns_mse_stream *
ns_video_mse_stream(const ns_video_cache *cache, const ns_video *v)
{
    return v->mse_id ? g_hash_table_lookup(cache->mse_streams,
                                           GUINT_TO_POINTER(v->mse_id))
                     : NULL;
}

static gboolean
ns_video_mse_has_next(const ns_video *v, const ns_mse_stream *s)
{
    if (!v->mse_window || !v->mse_window_ranged || !s) return FALSE;
    for (guint i = 0; s->video_chunks && i < s->video_chunks->len; i++) {
        const ns_mse_chunk *c = &g_array_index(s->video_chunks, ns_mse_chunk, i);
        if (ns_mse_chunk_ranged(c) && c->init != v->mse_window_init &&
            fabs(c->start - v->mse_window_end) <= NS_MSE_GAP_S)
            return TRUE;
    }
    return FALSE;
}

static void
ns_video_mse_prepare_next(ns_video *v, ns_mse_stream *s)
{
    if (v->next_player || !ns_video_mse_has_next(v, s)) return;
    ns_mse_run run;
    if (!ns_mse_run_collect(&run, s, v->mse_window_end, FALSE)) return;
    ns_video_player *player = run.init == v->mse_window_init ? NULL
        : ns_video_player_new(run.window->data, run.window->len);
    if (!player) {
        g_byte_array_free(run.window, TRUE);
        return;
    }
    v->next_player = player;
    v->next_window = run.window;
    v->next_init = run.init;
    v->next_serial = run.serial;
    v->next_start = MAX(run.start, v->mse_window_end);
    v->next_end = run.end;
}

static void
ns_video_mse_prime_next(ns_video *v)
{
    if (!ns_video_player_current_texture(v->next_player))
        ns_video_player_frame_at(v->next_player, v->next_start, FALSE, NULL);
}

static gboolean
ns_video_mse_enter_next(ns_video *v)
{
    if (!v->next_player || v->cur_time < v->next_start - NS_MSE_SAME_TIME_S)
        return FALSE;
    ns_video_mse_prime_next(v);
    const ns_mse_run run = {
        v->next_window, v->next_init, v->next_serial, TRUE,
        v->next_start, v->next_end,
    };
    ns_video_player *player = v->next_player;
    v->next_player = NULL;
    v->next_window = NULL;
    ns_video_mse_adopt(v, player, &run);
    ns_texture *first = ns_video_player_current_texture(player);
    if (first) {
        ns_texture_unref(v->frame_texture);
        v->frame_texture = ns_texture_ref(first);
    }
    return TRUE;
}

static gboolean
ns_video_mse_in_other_window(const ns_video *v, const ns_mse_stream *s)
{
    if (!v->mse_window_ranged) return FALSE;
    for (guint i = 0; s->video_chunks && i < s->video_chunks->len; i++) {
        const ns_mse_chunk *c = &g_array_index(s->video_chunks, ns_mse_chunk, i);
        if (ns_mse_chunk_ranged(c) && c->init != v->mse_window_init &&
            c->start <= v->cur_time + NS_MSE_SAME_TIME_S && v->cur_time < c->end)
            return TRUE;
    }
    return FALSE;
}

static void
ns_video_mse_seek(ns_video_cache *cache, ns_video *v, double from, double t)
{
    ns_mse_stream *s = g_hash_table_lookup(cache->mse_streams,
                                           GUINT_TO_POINTER(v->mse_id));
    gboolean in_window = v->mse_window && v->mse_window_ranged &&
                         t >= from - 1e-3 && t <= from + 2.0 &&
                         t < v->mse_window_end;
    if (in_window) {
        ns_video_show_frame_at(v, t);
        return;
    }
    if (s && ns_video_mse_window_build(v, s, t, FALSE)) return;
    v->mse_window_wanted = TRUE;
    v->buf_sent = FALSE;
}

static gboolean
ns_video_mse_window_wants_trim(const ns_video *v, const ns_mse_stream *s)
{
    if (!v->mse_window || !v->mse_window_ranged ||
        v->mse_window->len < NS_MSE_WINDOW_TRIM_BYTES)
        return FALSE;
    for (guint i = 0; s->video_chunks && i < s->video_chunks->len; i++) {
        const ns_mse_chunk *c = &g_array_index(s->video_chunks,
                                               ns_mse_chunk, i);
        if (!ns_mse_chunk_ranged(c)) continue;
        if (c->start > v->mse_window_start + 1.0 &&
            c->start <= v->cur_time && v->cur_time - c->start < 0.5)
            return TRUE;
    }
    return FALSE;
}

static double
ns_video_mse_window_edge(ns_video_cache *cache, const ns_video *v)
{
    if (!v->mse_window || !v->mse_window_ranged)
        return v->player ? ns_video_player_buffered_end(v->player) : 0.0;
    const ns_mse_stream *s = g_hash_table_lookup(cache->mse_streams,
                                                 GUINT_TO_POINTER(v->mse_id));
    double start = 0.0, end = 0.0;
    if (ns_video_mse_has_next(v, s) &&
        ns_mse_range_near(s->video_chunks, v->cur_time, &start, &end))
        return MAX(end, v->mse_window_end);
    return v->mse_window_end;
}

static void
ns_video_mse_sync(ns_video_cache *cache, ns_mse_stream *s, ns_video *v)
{
    if (!v || !s) return;
    if (v->next_player && !ns_video_mse_has_next(v, s)) ns_video_drop_next(v);
    if (!v->player) {
        ns_video_mse_window_build(v, s, v->cur_time, TRUE);
    } else if (ns_video_mse_enter_next(v)) {
        ns_video_mse_window_extend(v, s);
    } else if (v->mse_window_wanted || ns_video_mse_in_other_window(v, s) ||
               ns_video_mse_window_wants_trim(v, s)) {
        ns_video_mse_window_build(v, s, v->cur_time, FALSE);
    } else if (!ns_video_mse_window_extend(v, s)) {
        ns_video_mse_window_build(v, s, v->cur_time, FALSE);
    }
    if (v->player && s->video_end > 0.0) {
        ns_video_player_note_end(v->player, s->video_end);
        double d = ns_video_player_duration(v->player);
        if (d > v->duration) v->duration = d;
    }
    gint64 now = g_get_monotonic_time();
    gboolean has_side_audio = s->audio_bytes && s->audio_bytes->len > 0;
    if (s->video_bytes && s->video_bytes->len >= 4096 && s->video_dirty &&
        (s->eos || now - s->video_flush_us > G_GINT64_CONSTANT(250000))) {
        s->video_dirty = FALSE;
        s->video_flush_us = now;
        if (!has_side_audio && v->has_audio && v->audio_file)
            ns_video_materialize_audio(cache, v, s->video_bytes->data,
                                       s->video_bytes->len, s->video_gen,
                                       s->video_gen_start);
    }
    if (has_side_audio && s->audio_bytes->len >= 4096 && s->audio_dirty &&
        (s->eos || now - s->audio_flush_us > G_GINT64_CONSTANT(250000))) {
        s->audio_dirty = FALSE;
        s->audio_flush_us = now;
        ns_video_materialize_audio(cache, v, s->audio_bytes->data,
                                   s->audio_bytes->len, s->audio_gen,
                                   s->audio_gen_start);
        if (s->audio_rebased) {
            s->audio_rebased = FALSE;
            if (v->audio_opened)
                ns_video_emit_seek(cache, v, 0.0);
        }
    }
    if (!has_side_audio && v->player && v->has_audio && !v->audio_file &&
        s->video_bytes && s->video_bytes->len > 0)
        ns_video_materialize_audio(cache, v, s->video_bytes->data,
                                   s->video_bytes->len, s->video_gen,
                                   s->video_gen_start);
    ns_video_audio_sync_complete(cache, v, FALSE);
}

static gboolean ns_video_mse_append_unit(ns_video_cache *cache,
                                         ns_mse_stream *s, guint stream_id,
                                         char kind, const guint8 *data,
                                         gsize len);

gboolean
ns_video_cache_mse_append(ns_video_cache *cache, guint stream_id, char kind,
                          const guint8 *data, gsize len)
{
    if (!cache || !stream_id || !data || !len) return FALSE;
    ns_mse_stream *s = g_hash_table_lookup(cache->mse_streams,
                                           GUINT_TO_POINTER(stream_id));
    if (!s) {
        s = g_new0(ns_mse_stream, 1);
        s->id = stream_id;
        s->video_gen_start = -1.0;
        s->audio_gen_start = -1.0;
        g_hash_table_insert(cache->mse_streams,
                            GUINT_TO_POINTER(stream_id), s);
    }
    s->eos = FALSE;
    GByteArray **pending = kind == 'a' ? &s->audio_pending : &s->video_pending;
    const GByteArray *init = kind == 'a' ? s->audio_init : s->video_init;
    if (!*pending) *pending = g_byte_array_new();
    if ((*pending)->len > 0 && ns_mse_bytes_are_init_segment(data, len))
        g_byte_array_set_size(*pending, 0);
    if ((*pending)->len + len > NS_VIDEO_MAX_BYTES) {
        g_byte_array_set_size(*pending, 0);
        return FALSE;
    }
    g_byte_array_append(*pending, data, (guint)len);
    gboolean ok = TRUE;
    guint used = 0;
    while (ok) {
        const guint8 *next = (*pending)->data + used;
        gsize unit = ns_mse_next_unit(next, (*pending)->len - used, init);
        if (unit == 0) break;
        ok = ns_video_mse_append_unit(cache, s, stream_id, kind, next, unit);
        if (ok) used += (guint)unit;
        init = kind == 'a' ? s->audio_init : s->video_init;
    }
    if (used > 0)
        ns_video_mse_sync(cache, s, ns_video_for_mse_id(cache, stream_id));
    if (!ok)
        g_byte_array_set_size(*pending, 0);
    else if (used > 0)
        g_byte_array_remove_range(*pending, 0, used);
    return ok;
}

static guint
ns_mse_use_init(ns_mse_stream *s, const guint8 *data, gsize len)
{
    if (!s->video_inits)
        s->video_inits = g_ptr_array_new_with_free_func(
            (GDestroyNotify)g_byte_array_unref);
    gsize total = 0;
    for (guint i = 0; i < s->video_inits->len; i++) {
        const GByteArray *known = g_ptr_array_index(s->video_inits, i);
        if (known->len == len && memcmp(known->data, data, len) == 0) return i;
        total += known->len;
    }
    if (s->video_inits->len >= NS_MSE_MAX_INITS ||
        len > NS_VIDEO_MAX_BYTES || total > NS_VIDEO_MAX_BYTES - len)
        return G_MAXUINT;
    GByteArray *init = g_byte_array_new();
    g_byte_array_append(init, data, (guint)len);
    g_ptr_array_add(s->video_inits, init);
    return s->video_inits->len - 1;
}

static gboolean
ns_mse_trim_to(ns_mse_chunk *c, const ns_mse_chunk *fresh)
{
    if (!ns_mse_chunk_ranged(c) ||
        c->start >= fresh->end - NS_MSE_FRAME_SLACK_S ||
        c->end <= fresh->start + NS_MSE_FRAME_SLACK_S)
        return TRUE;
    if (c->start >= fresh->start - NS_MSE_FRAME_SLACK_S) return FALSE;
    c->end = fresh->start;
    return TRUE;
}

static void
ns_mse_replace_range(ns_mse_stream *s, const ns_mse_chunk *fresh)
{
    GArray *kept = g_array_new(FALSE, FALSE, sizeof(ns_mse_chunk));
    for (guint i = 0; i < s->video_chunks->len; i++) {
        ns_mse_chunk c = g_array_index(s->video_chunks, ns_mse_chunk, i);
        if (ns_mse_trim_to(&c, fresh)) g_array_append_val(kept, c);
    }
    if (kept->len < s->video_chunks->len) {
        GByteArray *bytes = g_byte_array_sized_new(s->video_bytes->len);
        for (guint i = 0; i < kept->len; i++) {
            ns_mse_chunk *c = &g_array_index(kept, ns_mse_chunk, i);
            guint offset = bytes->len;
            g_byte_array_append(bytes, s->video_bytes->data + c->offset,
                                c->length);
            c->offset = offset;
        }
        g_byte_array_free(s->video_bytes, TRUE);
        s->video_bytes = bytes;
    }
    g_array_free(s->video_chunks, TRUE);
    s->video_chunks = kept;
}

static gboolean
ns_video_mse_append_unit(ns_video_cache *cache, ns_mse_stream *s,
                         guint stream_id, char kind, const guint8 *data,
                         gsize len)
{
    GByteArray **dst = kind == 'a' ? &s->audio_bytes : &s->video_bytes;
    GByteArray **init = kind == 'a' ? &s->audio_init : &s->video_init;
    GArray **chunks = kind == 'a' ? &s->audio_chunks : &s->video_chunks;
    double *appended_end = kind == 'a' ? &s->audio_end : &s->video_end;
    if (!*dst) *dst = g_byte_array_new();
    if (!*chunks) *chunks = g_array_new(FALSE, FALSE, sizeof(ns_mse_chunk));
    ns_video *sv = ns_video_for_mse_id(cache, stream_id);

    gboolean is_init = ns_mse_bytes_are_init_segment(data, len);
    if (is_init && *init && (*dst)->len > 0 && (*init)->len == len &&
        memcmp((*init)->data, data, len) == 0)
        return TRUE;
    gboolean new_generation = (*dst)->len > 0 && is_init;
    double *gen_start = kind == 'a' ? &s->audio_gen_start
                                    : &s->video_gen_start;
    guint *generation = kind == 'a' ? &s->audio_gen : &s->video_gen;
    gboolean separate = kind != 'a' && s->audio_init;
    if (new_generation && !separate) {
        ns_video_mse_sync(cache, s, sv);
        g_byte_array_set_size(*dst, 0);
        g_array_set_size(*chunks, 0);
        (*generation)++;
        *gen_start = -1.0;
        *appended_end = 0.0;
    }
    if (len > NS_VIDEO_MAX_BYTES) return FALSE;
    if (is_init) {
        if (kind != 'a') {
            guint idx = ns_mse_use_init(s, data, len);
            if (idx == G_MAXUINT) return FALSE;
            s->video_init_at = idx;
        }
        if (!*init) *init = g_byte_array_new();
        g_byte_array_set_size(*init, 0);
        g_byte_array_append(*init, data, (guint)len);
        if (new_generation && separate) return TRUE;
    }
    if ((*dst)->len + len > NS_VIDEO_MAX_BYTES ||
        (*chunks)->len >= NS_MSE_MAX_CHUNKS)
        return FALSE;
    guint chunk_offset = (*dst)->len;
    g_byte_array_append(*dst, data, len);
    if (kind == 'a') s->audio_dirty = TRUE;
    else s->video_dirty = TRUE;

    if (!is_init) {
        double chunk_start = 0.0;
        double chunk_end = 0.0;
        gboolean ranged = ns_video_probe_chunk_range(
                *init ? (*init)->data : NULL, *init ? (*init)->len : 0,
                data, len, &chunk_start, &chunk_end);
        if (ranged) {
            if (*gen_start < 0.0) *gen_start = chunk_start;
            if (chunk_end > *appended_end) *appended_end = chunk_end;
        }
        ns_mse_chunk chunk = {
            .offset = chunk_offset,
            .length = (guint)len,
            .serial = ++s->next_serial,
            .init = kind == 'a' ? 0 : s->video_init_at,
            .start = ranged ? chunk_start : NAN,
            .end = ranged ? chunk_end : NAN,
        };
        if (separate && ranged) {
            g_byte_array_set_size(*dst, chunk_offset);
            ns_mse_replace_range(s, &chunk);
            chunk.offset = (*dst)->len;
            g_byte_array_append(*dst, data, len);
        }
        g_array_append_val(*chunks, chunk);
        if (sv) sv->buf_sent = FALSE;
    }

    if (g_getenv("NS_DBG_AUDIO"))
        g_printerr("[mse-append] id=%u kind=%c len=%zu total=%u vend=%.1f "
                   "aend=%.1f%s\n",
                   stream_id, kind, len, (*dst)->len, s->video_end,
                   s->audio_end, new_generation ? " NEW-GEN" : "");
    return TRUE;
}

double
ns_video_cache_mse_buffered(ns_video_cache *cache, guint stream_id, char kind,
                            int index, double *start)
{
    if (start) *start = 0.0;
    if (!cache || !stream_id) return 0.0;
    ns_mse_stream *s = g_hash_table_lookup(cache->mse_streams,
                                           GUINT_TO_POINTER(stream_id));
    if (!s) return 0.0;
    GArray *chunks = kind == 'a' ? s->audio_chunks : s->video_chunks;
    double end = kind == 'a' ? s->audio_end : s->video_end;
    if (index < 0) {
        ns_video *v = ns_video_for_mse_id(cache, stream_id);
        double t = v ? v->cur_time : 0.0;
        double rs = 0.0, re = 0.0;
        if (ns_mse_range_near(chunks, t, &rs, &re)) {
            if (start) *start = rs;
            return re;
        }
        double first = kind == 'a' ? s->audio_gen_start : s->video_gen_start;
        if (start && end > 0.0 && first >= 0.0 && first < end) *start = first;
        return end;
    }
    GArray *ranges = ns_mse_ranges(chunks);
    double out = -1.0;
    guint at = (guint)index * 2;
    if (at + 1 < ranges->len) {
        if (start) *start = g_array_index(ranges, double, at);
        out = g_array_index(ranges, double, at + 1);
    } else if (index == 0 && ranges->len == 0 && end > 0.0) {
        double first = kind == 'a' ? s->audio_gen_start : s->video_gen_start;
        if (start) *start = first >= 0.0 && first < end ? first : 0.0;
        out = end;
    }
    g_array_free(ranges, TRUE);
    return out;
}

gsize
ns_video_cache_mse_bytes(ns_video_cache *cache, guint stream_id, char kind)
{
    if (!cache || !stream_id) return 0;
    ns_mse_stream *s = g_hash_table_lookup(cache->mse_streams,
                                           GUINT_TO_POINTER(stream_id));
    if (!s) return 0;
    GByteArray *bytes = kind == 'a' ? s->audio_bytes : s->video_bytes;
    return bytes ? bytes->len : 0;
}

gboolean
ns_video_cache_mse_remove(ns_video_cache *cache, guint stream_id, char kind,
                          double start, double end)
{
    if (!cache || !stream_id || start < 0.0 || end <= start) return FALSE;
    ns_mse_stream *s = g_hash_table_lookup(cache->mse_streams,
                                           GUINT_TO_POINTER(stream_id));
    if (!s) return FALSE;
    GByteArray **bytes_slot = kind == 'a' ? &s->audio_bytes : &s->video_bytes;
    GByteArray *bytes = *bytes_slot;
    GByteArray *init = kind == 'a' ? s->audio_init : s->video_init;
    GArray **chunks_slot = kind == 'a' ? &s->audio_chunks : &s->video_chunks;
    GArray *chunks = *chunks_slot;
    double *buffered_end = kind == 'a' ? &s->audio_end : &s->video_end;
    gboolean clears_all = start <= 0.001 && end + 0.05 >= *buffered_end;
    if (!bytes || bytes->len == 0) return TRUE;

    GByteArray *kept_bytes = g_byte_array_new();
    GArray *kept_chunks = g_array_new(FALSE, FALSE, sizeof(ns_mse_chunk));
    if (init && init->len > 0)
        g_byte_array_append(kept_bytes, init->data, init->len);
    gboolean removed = FALSE;
    gboolean retained_unknown = FALSE;
    double retained_start = -1.0;
    double retained_end = 0.0;
    if (chunks) {
        for (guint i = 0; i < chunks->len; i++) {
            ns_mse_chunk chunk = g_array_index(chunks, ns_mse_chunk, i);
            gboolean known = isfinite(chunk.start) && isfinite(chunk.end);
            gboolean drop = clears_all ||
                (known && chunk.start < end && chunk.end > start &&
                 chunk.end <= end + 0.001);
            if (drop) {
                removed = TRUE;
                continue;
            }
            if (chunk.offset > bytes->len ||
                chunk.length > bytes->len - chunk.offset) {
                removed = TRUE;
                continue;
            }
            chunk.offset = kept_bytes->len;
            g_byte_array_append(kept_bytes, bytes->data +
                                g_array_index(chunks, ns_mse_chunk, i).offset,
                                chunk.length);
            g_array_append_val(kept_chunks, chunk);
            if (known) {
                if (retained_start < 0.0 || chunk.start < retained_start)
                    retained_start = chunk.start;
                if (chunk.end > retained_end) retained_end = chunk.end;
            } else {
                retained_unknown = TRUE;
            }
        }
    } else if (clears_all) {
        removed = bytes->len > (init ? init->len : 0);
    }
    if (!removed && !clears_all) {
        g_byte_array_free(kept_bytes, TRUE);
        g_array_free(kept_chunks, TRUE);
        return TRUE;
    }
    g_byte_array_free(bytes, TRUE);
    if (chunks) g_array_free(chunks, TRUE);
    *bytes_slot = kept_bytes;
    *chunks_slot = kept_chunks;
    if (clears_all || (!retained_unknown && kept_chunks->len == 0))
        *buffered_end = 0.0;
    else if (!retained_unknown)
        *buffered_end = retained_end;
    ns_video *v = ns_video_for_mse_id(cache, stream_id);
    if (kind == 'a') {
        gboolean covers_playhead = clears_all ||
            (v && start <= v->cur_time + 0.001 && v->cur_time < end);
        s->audio_gen++;
        s->audio_gen_start = retained_start;
        s->audio_dirty = kept_bytes->len > 0;
        s->audio_flush_us = 0;
        if (covers_playhead) {
            s->audio_rebased = TRUE;
            if (v) ns_video_audio_stop(cache, v);
        }
    } else {
        gint64 now = g_get_monotonic_time();
        if (v && v->playing && v->clock_us > 0)
            v->cur_time = ns_video_clock(v, now);
        s->video_gen++;
        s->video_gen_start = retained_start;
        s->video_dirty = kept_bytes->len > 0;
        s->video_flush_us = 0;
        if (v) {
            v->prev_tick_time = v->cur_time;
            v->last_emit_time = v->cur_time;
            if (v->playing) ns_video_set_clock(v, now, v->cur_time);
            else v->clock_us = 0;
            v->ended = FALSE;
            v->buf_sent = FALSE;
        }
    }
    return TRUE;
}

void
ns_video_cache_mse_eos(ns_video_cache *cache, guint stream_id)
{
    if (!cache || !stream_id) return;
    ns_mse_stream *s = g_hash_table_lookup(cache->mse_streams,
                                           GUINT_TO_POINTER(stream_id));
    if (!s) return;
    s->eos = TRUE;
    ns_video_mse_sync(cache, s, ns_video_for_mse_id(cache, stream_id));
}

static void
on_msaudio_fetched(GObject *src, GAsyncResult *result, gpointer user_data)
{
    (void)src;
    ns_pending *pending = user_data;
    GError *err = NULL;
    ns_response *resp = ns_net_fetch_finish(result, &err);
    ns_video_cache *cache = pending->cache;
    ns_video *v = pending->video;
    if (!pending->dead && resp && !resp->error && resp->body &&
        resp->body->len > 0 && resp->body->len <= NS_VIDEO_MAX_BYTES)
        ns_video_materialize_audio(cache, v, resp->body->data,
                                   resp->body->len, 0, 0.0);
    g_clear_error(&err);
    if (resp) ns_response_free(resp);
    if (!pending->dead)
        g_ptr_array_remove_fast(cache->pending, pending);
    g_free(pending);
}

static void
on_video_fetched(GObject *src, GAsyncResult *result, gpointer user_data)
{
    (void)src;
    ns_pending *pending = user_data;
    GError *err = NULL;
    ns_response *resp = ns_net_fetch_finish(result, &err);
    if (pending->dead) {
        ns_response_free(resp);
        g_clear_error(&err);
        g_free(pending);
        return;
    }
    ns_video *video = pending->video;
    ns_video_note_landing(video, resp);
    ns_video_build_player(pending, resp);
    if (resp && !resp->error) {
        g_free(video->cors_allow_origin);
        video->cors_allow_origin = g_strdup(resp->cors_allow_origin);
        g_autofree char *acac = ns_net_raw_header_values(
            resp->raw_headers, "Access-Control-Allow-Credentials");
        video->cors_allow_credentials =
            acac && strcmp(g_strstrip(acac), "true") == 0;
    }
    g_clear_error(&err);
    ns_response_free(resp);
    pending->video->loaded = TRUE;
    g_ptr_array_remove_fast(pending->cache->pending, pending);
    g_free(pending);
}

static void
on_poster_fetched(GObject *src, GAsyncResult *result, gpointer user_data)
{
    (void)src;
    ns_pending *pending = user_data;
    GError *err = NULL;
    ns_response *resp = ns_net_fetch_finish(result, &err);
    if (pending->dead) {
        ns_response_free(resp);
        g_clear_error(&err);
        g_free(pending);
        return;
    }
    if (resp && !resp->error && resp->body && resp->body->len > 0) {
        int w = 0, h = 0;
        ns_texture *tex = ns_image_decode_bytes(resp->body->data,
                                                resp->body->len, &w, &h);
        if (tex) {
            pending->video->poster_texture = tex;
            g_free(pending->video->poster_url);
            pending->video->poster_url = g_strdup(resp->final_url);
            g_free(pending->video->poster_cors_allow_origin);
            pending->video->poster_cors_allow_origin = g_strdup(resp->cors_allow_origin);
            g_autofree char *acac = ns_net_raw_header_values(
                resp->raw_headers, "Access-Control-Allow-Credentials");
            pending->video->poster_cors_allow_credentials =
                acac && strcmp(g_strstrip(acac), "true") == 0;
            if (pending->video->natural_width  <= 0) pending->video->natural_width  = w;
            if (pending->video->natural_height <= 0) pending->video->natural_height = h;
        }
    }
    g_clear_error(&err);
    ns_response_free(resp);
    g_ptr_array_remove_fast(pending->cache->pending, pending);
    g_free(pending);
}

static void
on_track_fetched(GObject *src, GAsyncResult *result, gpointer user_data)
{
    (void)src;
    ns_pending *pending = user_data;
    GError *err = NULL;
    ns_response *resp = ns_net_fetch_finish(result, &err);
    if (pending->dead) {
        ns_response_free(resp);
        g_clear_error(&err);
        g_free(pending);
        return;
    }
    ns_video *v = pending->video;
    if (resp && !resp->error && resp->body && resp->body->len > 0 &&
        resp->body->len <= NS_VIDEO_MAX_BYTES) {
        char *text = g_strndup((const char *)resp->body->data, resp->body->len);
        GPtrArray *cues = ns_vtt_parse(text);
        g_free(text);
        if (v->cues) g_ptr_array_free(v->cues, TRUE);
        v->cues = cues;
    }
    g_clear_error(&err);
    ns_response_free(resp);
    g_ptr_array_remove_fast(pending->cache->pending, pending);
    g_free(pending);
}

static const ns_node *
ns_video_pick_track(const ns_node *dom)
{
    for (const ns_node *c = dom->first_child; c; c = c->next_sibling) {
        if (c->kind != NS_NODE_ELEMENT || !c->name) continue;
        if (!ns_node_is_tag(c, NS_TAG_TRACK)) continue;
        if (!ns_element_get_attr(c, "default")) continue;
        const char *kind = ns_element_get_attr(c, "kind");
        if (kind && *kind &&
            g_ascii_strcasecmp(kind, "subtitles") != 0 &&
            g_ascii_strcasecmp(kind, "captions") != 0)
            continue;
        const char *tsrc = ns_element_get_attr(c, "src");
        if (tsrc && *tsrc) return c;
    }
    return NULL;
}

static void
ns_video_discover_track(ns_video_cache *cache, ns_video *v, const ns_node *dom)
{
    if (!v || !dom || v->track_requested) return;
    const ns_node *track = ns_video_pick_track(dom);
    if (!track) return;
    const char *tsrc = ns_element_get_attr(track, "src");
    char *abs = ns_url_resolve(cache->base_url, tsrc);
    if (!abs) return;
    v->track_requested = TRUE;
    ns_pending *pt = g_new0(ns_pending, 1);
    pt->video = v;
    pt->cache = cache;
    g_ptr_array_add(cache->pending, pt);
    ns_video_fetch_media(cache, dom, abs, on_track_fetched, pt);
    g_free(abs);
}

static gboolean
attr_present(const ns_node *n, const char *name)
{
    const char *v = n ? ns_element_get_attr(n, name) : NULL;
    return v != NULL;
}

static gboolean url_is_inline_video(const char *url);

gboolean
ns_video_url_is_inline(const char *url)
{
    return url_is_inline_video(url);
}

static gboolean
url_is_inline_video(const char *url)
{
    if (!url) return FALSE;
    if (g_str_has_prefix(url, "blob:")) return TRUE;
    gsize n = strcspn(url, "?#");
    static const char *const exts[] = {
#ifdef NS_HAVE_LIBAV
        ".mp4", ".m4v", ".webm", ".ogv",
#elif defined(NS_HAVE_OS_MP4)
        ".mp4", ".m4v",
#endif
        NULL,
    };
    for (int i = 0; exts[i]; i++) {
        gsize el = strlen(exts[i]);
        if (n >= el && g_ascii_strncasecmp(url + n - el, exts[i], el) == 0)
            return TRUE;
    }
    return FALSE;
}

static void
ns_video_cache_start(ns_video_cache *cache, const ns_node *dom, ns_box *box,
                     const char *abs_url, const char *poster_abs)
{
    guint mse_id = ns_video_mse_url_id(abs_url);
    ns_video *previous = dom ? ns_video_cache_find_by_node(cache, dom) : NULL;
    if (mse_id && !previous)
        previous = ns_video_cache_find_mse_rollover(cache);
    char *key = mse_id ? g_strdup_printf("ndmse:%u", mse_id)
                       : ns_video_stream_key(abs_url);
    ns_video *v = g_hash_table_lookup(cache->by_url, key);
    if (v) {
        if (box) box->media->video = v;
        if (!mse_id)
            ns_video_note_stream_version(cache, v, dom, abs_url);
        g_free(key);
        return;
    }

    v = ns_video_new();
    v->url = g_strdup(abs_url);
    v->dom_node = dom;
    v->autoplay = attr_present(dom, "autoplay");
    v->loop = attr_present(dom, "loop");
    v->muted = attr_present(dom, "muted");
    v->volume = 1.0;
    v->cur_time = 0.0;
    v->seq = ++cache->next_seq;
    v->seen_gen = ns_video_presence_gen(cache, dom);
    v->mse_id = mse_id;
    if (mse_id && previous && previous->mse_id != mse_id)
        ns_video_inherit_node_playback(v, previous);
    if (dom && previous && previous->dom_node == dom) {
        ns_video_release_node(cache, previous);
        if (mse_id && previous->mse_id && previous->mse_id != mse_id)
            ns_video_drop_mse_resources(cache, previous);
    }
    g_hash_table_insert(cache->by_url, key, v);
    if (box) box->media->video = v;
    if (dom) ns_video_apply_node_state(cache, v, dom);
    if (dom) ns_video_discover_track(cache, v, dom);

    if (mse_id) {
        ns_mse_stream *s = g_hash_table_lookup(cache->mse_streams,
                                               GUINT_TO_POINTER(mse_id));
        if (s) ns_video_mse_sync(cache, s, v);
        return;
    }

    const char *crossorigin = dom ? ns_element_get_attr(dom, "crossorigin") : NULL;
    gboolean cors_req = crossorigin != NULL;
    gboolean anonymous = ns_net_crossorigin_is_anonymous(crossorigin);
    v->cors_requested = cors_req;
    v->anonymous_fetch = anonymous;

    ns_pending *pv = g_new0(ns_pending, 1);
    pv->video = v;
    pv->cache = cache;
    g_ptr_array_add(cache->pending, pv);
    const char *requester = NULL;
    static const char *const media_headers[] = {
        "X-ND-Resource-Type: media", NULL
    };
    g_auto(GStrv) headers = ns_js_element_request_headers(
        cache->js, dom, cache->base_url, media_headers, &requester);
    gboolean opaque = g_strv_contains((const char *const *)headers,
                                      "X-ND-Opaque-Origin: 1");
    if (anonymous) {
        guint n = g_strv_length(headers);
        headers = g_renew(char *, headers, n + 2);
        headers[n] = g_strdup(
            !opaque && ns_url_same_origin(abs_url, requester)
                ? "X-ND-Credentials: same-origin" : "X-ND-Credentials: omit");
        headers[n + 1] = NULL;
    }
    ns_net_request_async(abs_url, requester, "GET", NULL, 0, NULL,
                         (const char *const *)headers, NULL, on_video_fetched,
                         pv);

    const char *asrc = ns_element_get_attr(dom, "data-audio-src");
    if (asrc && *asrc &&
        (g_str_has_prefix(asrc, "blob:") ||
         g_str_has_prefix(asrc, "https://") ||
         g_str_has_prefix(asrc, "http://") ||
         g_str_has_prefix(asrc, "file://"))) {
        v->audio_url = g_strdup(asrc);
        ns_pending *pa = g_new0(ns_pending, 1);
        pa->video = v;
        pa->cache = cache;
        g_ptr_array_add(cache->pending, pa);
        ns_video_fetch_media(cache, dom, asrc, on_msaudio_fetched, pa);
    }

    if (poster_abs && *poster_abs) {
        v->poster_cors_requested = cors_req;
        v->poster_anonymous_fetch = anonymous;
        ns_pending *pp = g_new0(ns_pending, 1);
        pp->video = v;
        pp->cache = cache;
        g_ptr_array_add(cache->pending, pp);
        g_auto(GStrv) poster_client = ns_js_element_request_headers(
            cache->js, dom, cache->base_url, NULL, &requester);
        g_auto(GStrv) pheaders = ns_net_image_request_headers(
            poster_abs, requester, (const char *const *)poster_client, NULL,
            anonymous);
        ns_net_request_async(poster_abs, requester, "GET", NULL, 0, NULL,
                             (const char *const *)pheaders,
                             NULL, on_poster_fetched, pp);
    }
}

static gboolean
ns_video_source_plays_inline(const ns_node *node, const char *abs)
{
    if (!abs) return FALSE;
    if (ns_node_is_tag(node, NS_TAG_AUDIO))
        return g_str_has_prefix(abs, "blob:");
    return url_is_inline_video(abs) &&
           (g_str_has_prefix(abs, "http://") ||
            g_str_has_prefix(abs, "https://") ||
            g_str_has_prefix(abs, "file://") ||
            g_str_has_prefix(abs, "blob:"));
}

static void
ns_video_track_source(ns_video_cache *cache, const ns_node *node,
                      const char *abs)
{
    if (!ns_video_source_plays_inline(node, abs)) return;
    char *skey = ns_video_stream_key(abs);
    ns_video *existing = g_hash_table_lookup(cache->by_url, skey);
    g_free(skey);
    if (existing) {
        existing->seen_gen = ns_video_presence_gen(cache, node);
        existing->dom_node = node;
        ns_video_apply_node_state(cache, existing, node);
        ns_video_discover_track(cache, existing, node);
        ns_video_note_stream_version(cache, existing, node, abs);
    } else if (!g_hash_table_contains(cache->requested, abs)) {
        g_hash_table_add(cache->requested, g_strdup(abs));
        const char *poster_raw = ns_element_get_attr(node, "poster");
        char *poster = (poster_raw && *poster_raw)
            ? ns_url_resolve(cache->base_url, poster_raw) : NULL;
        ns_video_cache_start(cache, node, NULL, abs, poster);
        g_free(poster);
    }
}

static ns_video *
ns_video_live_track(ns_video_cache *cache, const ns_node *node)
{
    const char *stream = ns_element_get_attr(node, NS_MEDIA_STREAM_ATTR);
    gboolean live = stream && (g_strcmp0(stream, "camera") == 0 ||
                               g_str_has_prefix(stream, "rtc:"));
    char *key = g_strdup_printf("camera:%p", (const void *)node);
    ns_video *v = g_hash_table_lookup(cache->by_url, key);
    if (!v && live) {
        v = ns_video_new();
        v->is_live = TRUE;
        v->dom_node = node;
        v->playing = TRUE;
        g_hash_table_insert(cache->by_url, g_strdup(key), v);
    }
    g_free(key);
    if (!v) return NULL;
    if (g_strcmp0(v->live_source, live ? stream : NULL) != 0) {
        g_free(v->live_source);
        v->live_source = live ? g_strdup(stream) : NULL;
        v->live_serial = 0;
        v->meta_sent = FALSE;
    }
    return live ? v : NULL;
}

static void
ns_video_discover_element(ns_video_cache *cache, const ns_node *node)
{
    if (node->kind != NS_NODE_ELEMENT ||
        !(ns_node_is_tag(node, NS_TAG_VIDEO) ||
          ns_node_is_tag(node, NS_TAG_AUDIO)))
        return;
    if (ns_video_live_track(cache, node)) return;
    const char *src = ns_element_get_attr(node, NS_MEDIA_SRC_ATTR);
    if (!src || !*src) src = ns_media_select_source(node);
    if (!src || !*src) return;
    char *abs = g_str_has_prefix(src, "blob:")
        ? g_strdup(src)
        : ns_url_resolve(cache->base_url, src);
    ns_video_track_source(cache, node, abs);
    g_free(abs);
}

static void
ns_video_load_again(ns_video_cache *cache, ns_video *v)
{
    v->seq = ++cache->next_seq;
    v->meta_sent = FALSE;
    v->buf_sent = FALSE;
    v->sent_buffered_start = 0.0;
    v->sent_buffered_end = 0.0;
    v->ended = FALSE;
    v->stalled = FALSE;
    v->presented_serial = 0;
}

void
ns_video_cache_set_node_source(ns_video_cache *cache, const void *dom_node,
                               const char *url)
{
    if (!cache || !dom_node || !url || !*url) return;
    ns_video_track_source(cache, dom_node, url);
    char *key = ns_video_stream_key(url);
    ns_video *v = g_hash_table_lookup(cache->by_url, key);
    g_free(key);
    if (v && v->dom_node == dom_node) ns_video_load_again(cache, v);
}

void
ns_video_cache_forget_node(ns_video_cache *cache, const void *dom_node)
{
    if (!cache || !dom_node) return;
    GHashTableIter it;
    gpointer key, val;
    g_hash_table_iter_init(&it, cache->by_url);
    while (g_hash_table_iter_next(&it, &key, &val)) {
        ns_video *v = val;
        if (v->dom_node == dom_node) ns_video_release_node(cache, v);
    }
    g_hash_table_remove(cache->node_state, dom_node);
}

static void
ns_video_release_removed(ns_video_cache *cache)
{
    GHashTableIter it;
    gpointer key, val;
    g_hash_table_iter_init(&it, cache->by_url);
    while (g_hash_table_iter_next(&it, &key, &val)) {
        ns_video *v = val;
        if (v->is_live || v->seen_gen == cache->discover_gen ||
            v->seen_gen == NS_DETACHED_VIDEO_ELEMENT)
            continue;
        if (!v->playing && !v->audio_opened) continue;
        ns_video_release_node(cache, v);
    }
}

static void
ns_video_discover_dom(ns_video_cache *cache, const ns_node *root)
{
    for (const ns_node *node = root; node;
         node = ns_node_next_in_subtree(node, root, TRUE))
        ns_video_discover_element(cache, node);
}

void
ns_video_cache_discover(ns_video_cache *cache, const ns_box *root,
                        const ns_node *doc, gint64 now_us)
{
    (void)now_us;
    if (!cache || !root) return;
    if (doc) cache->discover_gen++;

    GPtrArray *vids = g_ptr_array_new();
    ns_layout_collect_videos(root, vids);
    for (guint i = 0; i < vids->len; i++) {
        ns_box *box = g_ptr_array_index(vids, i);
        if (!box->media || !box->dom) continue;
        ns_video *cv = ns_video_live_track(cache, box->dom);
        if (cv) {
            box->media->video = cv;
            continue;
        }
        const char *src = ns_element_get_attr(box->dom, "src");
        if (!src || !*src)
            src = ns_element_get_attr(box->dom, NS_MEDIA_SRC_ATTR);
        if (!src || !*src)
            src = box->media->video_src;
        if (!src || !*src) continue;
        char *abs = g_str_has_prefix(src, "blob:") ? g_strdup(src)
                                                   : ns_url_resolve(cache->base_url, src);
        if (!abs) continue;
        if ((!g_str_has_prefix(abs, "http://") && !g_str_has_prefix(abs, "https://") &&
             !g_str_has_prefix(abs, "file://") && !g_str_has_prefix(abs, "blob:")) ||
            !url_is_inline_video(abs)) {
            g_free(abs);
            continue;
        }
        char *poster = NULL;
        if (box->media->video_poster)
            poster = ns_url_resolve(cache->base_url, box->media->video_poster);

        char *skey = ns_video_stream_key(abs);
        ns_video *existing = g_hash_table_lookup(cache->by_url, skey);
        g_free(skey);
        if (existing) {
            existing->seen_gen = cache->discover_gen;
            box->media->video = existing;
            if (box->dom) {
                existing->dom_node = box->dom;
                ns_video_apply_node_state(cache, existing, box->dom);
                ns_video_discover_track(cache, existing, box->dom);
            }
            ns_video_note_stream_version(cache, existing, box->dom, abs);
        } else if (!g_hash_table_contains(cache->requested, abs)) {
            g_hash_table_add(cache->requested, g_strdup(abs));
            ns_video_cache_start(cache, box->dom, box, abs, poster);
        }
        g_free(poster);
        g_free(abs);
    }
    if (doc) {
        ns_video_discover_dom(cache, doc);
        ns_video_release_removed(cache);
    }

    g_ptr_array_free(vids, TRUE);
}

typedef struct {
    ns_video   *v;
    const char *kind;
    double      value;
} ns_video_emit_rec;

static void
ns_video_queue_emit(GArray *q, ns_video *v, const char *kind, double value)
{
    ns_video_emit_rec rec = { v, kind, value };
    g_array_append_val(q, rec);
}

static guint
ns_video_missed_frames(const ns_video *v, double pts, guint passed_over)
{
    if (v->speed <= 1.0) return passed_over;
    double refreshes = (pts - v->presented_pts) * NS_VIDEO_REFRESH_HZ / v->speed;
    double missed = floor(refreshes + 0.5) - 1.0;
    return missed > 0.0 ? (guint)MIN(missed, (double)passed_over) : 0;
}

static void
ns_video_queue_presented(GArray *q, ns_video *v)
{
    guint previous = v->presented_serial;
    double pts = 0.0;
    gboolean presented = ns_video_take_presented(v, &pts);
    guint dropped = ns_video_player_take_dropped(v->player);
    if (dropped && presented) {
        guint missed = ns_video_missed_frames(v, pts, dropped);
        if (missed < dropped)
            ns_video_queue_emit(q, v, "composited", (double)(dropped - missed));
        dropped = missed;
    }
    if (presented) v->presented_pts = pts;
    if (dropped && presented && v->layer_sent_serial > previous) {
        guint composited = MIN(dropped, v->layer_sent_serial - previous);
        ns_video_queue_emit(q, v, "composited", (double)composited);
        dropped -= composited;
    }
    if (presented)
        ns_video_queue_emit(q, v, "frame", pts);
    if (dropped) {
        v->dropped_frames += dropped;
        ns_video_queue_emit(q, v, "dropped", (double)v->dropped_frames);
    }
}

static ns_texture *
ns_video_live_frame(ns_video *v)
{
    if (!v->live_source) return NULL;
    if (strcmp(v->live_source, "camera") == 0)
        return ns_camera_current_frame(&v->live_serial);
#ifdef NS_HAVE_WEBRTC
    if (g_str_has_prefix(v->live_source, "rtc:"))
        return ns_rtc_video_frame(v->live_source + 4, &v->live_serial);
#endif
    return NULL;
}

static gboolean
ns_video_live_active(const ns_video *v)
{
    if (!v->live_source) return FALSE;
    if (strcmp(v->live_source, "camera") == 0) return ns_camera_active() != NULL;
    return TRUE;
}

static void
ns_video_track_frame_size(ns_video *v, GArray *emits)
{
    if (!v->frame_texture) return;
    int w = ns_texture_get_width(v->frame_texture);
    int h = ns_texture_get_height(v->frame_texture);
    if (w <= 0 || h <= 0 ||
        (w == v->natural_width && h == v->natural_height))
        return;
    v->natural_width = w;
    v->natural_height = h;
    if (!v->meta_sent) return;
    ns_video_queue_emit(emits, v, "vwidth", (double)w);
    ns_video_queue_emit(emits, v, "vheight", (double)h);
}

static void
ns_video_note_tick_gap(ns_video *v, gint64 now_us)
{
    if (v->last_tick_us > 0 && now_us > v->last_tick_us) {
        double gap = (double)(now_us - v->last_tick_us) / 1e6;
        v->stall_peak_s *= exp(-gap / NS_VIDEO_STALL_DECAY_S);
        if (gap > v->stall_peak_s) v->stall_peak_s = MIN(gap, 10.0);
    } else if (v->stall_peak_s <= 0.0) {
        v->stall_peak_s = NS_VIDEO_FIRST_STALL_S;
    }
    v->last_tick_us = now_us;
}

static double
ns_video_ahead_seconds(const ns_video *v)
{
    return CLAMP(v->stall_peak_s * 1.5, NS_VIDEO_AHEAD_MIN_S,
                 NS_VIDEO_AHEAD_MAX_S) * v->speed;
}

static guint
ns_video_ahead_frames(const ns_video *v)
{
    gsize bytes = ns_texture_packed_size(v->frame_texture);
    gsize fit = bytes ? NS_VIDEO_AHEAD_BYTES / bytes : NS_VIDEO_LAYER_FRAMES;
    return (guint)CLAMP(fit, 2, NS_VIDEO_LAYER_FRAMES - 1);
}

static guint
ns_video_queued_frames(const ns_video_player *player)
{
    guint n = 0;
    ns_texture *tex = NULL;
    double pts = 0.0;
    while (ns_video_player_upcoming(player, n, &tex, &pts)) n++;
    return n;
}

static void
ns_video_prefetch(ns_video_cache *cache, ns_video *v, double t)
{
    double until = t + ns_video_ahead_seconds(v);
    guint frames = ns_video_ahead_frames(v);
    ns_mse_stream *s = ns_video_mse_stream(cache, v);
    if (!ns_video_mse_has_next(v, s)) {
        ns_video_player_prefetch(v->player, until, frames);
        return;
    }
    ns_video_player_prefetch(v->player, MIN(until, v->mse_window_end), frames);
    if (MAX(until, t + NS_MSE_OPEN_NEXT_S * v->speed) < v->mse_window_end)
        return;
    ns_video_mse_prepare_next(v, s);
    guint queued = ns_video_queued_frames(v->player);
    if (!v->next_player || until < v->mse_window_end || queued >= frames)
        return;
    ns_video_mse_prime_next(v);
    guint paced = ns_video_queued_frames(v->next_player) +
                  NS_MSE_NEXT_FRAMES_PER_TICK;
    ns_video_player_prefetch(v->next_player, until,
                             MIN(paced, frames - queued));
}

static gboolean
ns_video_waits_for_sound(ns_video *v, gint64 now_us)
{
    if (!v->sound_wait_us) return FALSE;
    if (now_us - v->sound_wait_us < NS_VIDEO_SOUND_WAIT_US) return TRUE;
    v->sound_wait_us = 0;
    return FALSE;
}

static gboolean
ns_video_preroll(ns_video_cache *cache, ns_video *v, gint64 now_us,
                 gboolean *changed)
{
    if (v->prerolled || v->loop) return TRUE;
    if (!v->preroll_since_us) v->preroll_since_us = now_us;
    ns_texture *frame = ns_video_player_frame_at(v->player, v->cur_time,
                                                 FALSE, NULL);
    if (frame) {
        ns_texture_unref(v->frame_texture);
        v->frame_texture = ns_texture_ref(frame);
        *changed = TRUE;
    }
    ns_video_prefetch(cache, v, v->cur_time);
    double ahead = -1.0;
    ns_texture *tex = NULL;
    double pts = 0.0;
    guint queued = 0;
    while (ns_video_player_upcoming(v->player, queued, &tex, &pts)) {
        ahead = pts;
        queued++;
    }
    gboolean ready = queued >= ns_video_ahead_frames(v) ||
                     ahead >= v->cur_time + ns_video_ahead_seconds(v) * 0.9 ||
                     now_us - v->preroll_since_us > NS_VIDEO_PREROLL_MAX_US;
    if (!ready) {
        ns_video_set_clock(v, now_us, v->cur_time);
        v->prev_tick_time = v->cur_time;
        return FALSE;
    }
    v->prerolled = TRUE;
    ns_video_set_clock(v, now_us, v->cur_time);
    return TRUE;
}

gboolean
ns_video_cache_tick(ns_video_cache *cache, gint64 now_us, GHashTable *advanced)
{
    if (!cache) return FALSE;
    gboolean changed = FALSE;
    GArray *emits = g_array_new(FALSE, FALSE, sizeof(ns_video_emit_rec));
    GHashTableIter it;
    gpointer key, val;
    guint opened_count = 0;
    ns_video *newest_audible = NULL;
    g_hash_table_iter_init(&it, cache->by_url);
    while (g_hash_table_iter_next(&it, &key, &val)) {
        ns_video *c = val;
        if (advanced && ns_video_is_layered(cache, c))
            g_hash_table_remove(advanced, c);
        if (c->player || c->audio_opened) opened_count++;
        if (c->mse_id && c->playing && !c->muted && c->audio_opened &&
            (!newest_audible || c->seq > newest_audible->seq))
            newest_audible = c;
    }
    g_hash_table_iter_init(&it, cache->by_url);
    while (g_hash_table_iter_next(&it, &key, &val)) {
        ns_video *v = val;
        gboolean superseded = opened_count >= 2 && newest_audible &&
            v != newest_audible && v->mse_id &&
            v->seq < newest_audible->seq;
        gboolean in_layout = cache->layout_note_gen != 0 &&
            v->layout_note_gen == cache->layout_note_gen;
        gboolean stale = !in_layout && v->last_paint_us > 0 &&
            now_us - v->last_paint_us > (gint64)3000000;
        if (opened_count >= 2 && (v->player || v->audio_opened) &&
            v->playing && (superseded || stale)) {
            ns_video_audio_stop(cache, v);
            v->playing = FALSE;
            opened_count--;
            continue;
        }
        if (v->is_live) {
            ns_texture *frame = ns_video_live_frame(v);
            if (frame) {
                ns_texture_unref(v->frame_texture);
                v->frame_texture = frame;
                int w = ns_texture_get_width(frame);
                int h = ns_texture_get_height(frame);
                if (w != v->natural_width || h != v->natural_height) {
                    v->natural_width = w;
                    v->natural_height = h;
                    ns_video_queue_emit(emits, v, "vwidth", (double)w);
                    ns_video_queue_emit(emits, v, "vheight", (double)h);
                }
                if (!v->meta_sent) {
                    v->meta_sent = TRUE;
                    ns_video_queue_emit(emits, v, "meta", (double)INFINITY);
                }
                changed = TRUE;
                if (advanced) g_hash_table_add(advanced, v);
            }
            continue;
        }
        if (v->mse_id) {
            ns_mse_stream *s = g_hash_table_lookup(
                cache->mse_streams, GUINT_TO_POINTER(v->mse_id));
            if (s) ns_video_mse_sync(cache, s, v);
        }
        ns_video_activate_pending(cache, v);
        if (!v->player) continue;

        if (!v->meta_sent && v->duration > 0.0) {
            v->meta_sent = TRUE;
            if (v->natural_width > 0)
                ns_video_queue_emit(emits, v, "vwidth", (double)v->natural_width);
            if (v->natural_height > 0)
                ns_video_queue_emit(emits, v, "vheight", (double)v->natural_height);
            ns_video_queue_emit(emits, v, "meta", v->duration);
        }
        ns_video_track_frame_size(v, emits);
        if (!v->buf_sent) {
            v->buf_sent = TRUE;
            double buffered_end = ns_video_buffered_end(cache, v);
            if (buffered_end <= 0.0) buffered_end = v->duration;
            double buffered_start = ns_video_buffered_start(cache, v);
            if (buffered_end > 0.0 &&
                (buffered_end != v->sent_buffered_end ||
                 buffered_start != v->sent_buffered_start)) {
                v->sent_buffered_end = buffered_end;
                v->sent_buffered_start = buffered_start;
                ns_video_queue_emit(emits, v, "bufstart", buffered_start);
                ns_video_queue_emit(emits, v, "buf", buffered_end);
            }
        }
        if (!v->playing) {
            v->last_tick_us = 0;
            continue;
        }
        ns_video_note_tick_gap(v, now_us);
        gboolean preroll_frame = FALSE;
        gboolean prerolled = ns_video_preroll(cache, v, now_us, &preroll_frame);
        if (preroll_frame) {
            changed = TRUE;
            if (advanced) g_hash_table_add(advanced, v);
        }
        if (!prerolled) continue;

        if (!v->audio_opened && !v->muted &&
            (v->has_audio || v->audio_file)) {
            ns_video_audio_start(cache, v);
            if (v->audio_opened && v->cur_time > 0)
                ns_video_emit_seek(cache, v, v->cur_time);
            if (!v->rolling) ns_video_await_sound(v);
        }

        if (v->clock_us == 0 || ns_video_waits_for_sound(v, now_us))
            ns_video_set_clock(v, now_us, v->cur_time);
        double elapsed = ns_video_clock(v, now_us);
        if (!v->loop) elapsed = MAX(elapsed, v->prev_tick_time);
        if (g_getenv("NS_DBG_CLOCK") && v->mse_id)
            g_printerr("[clock] elapsed=%.2f prev=%.2f cur=%.2f edge=%.2f\n",
                       elapsed, v->prev_tick_time, v->cur_time,
                       ns_video_buffered_end(cache, v));
        double longest_step = MAX(v->speed, 1.0);
        if (elapsed - v->prev_tick_time > longest_step && !v->audio_opened) {
            elapsed = v->prev_tick_time + longest_step;
            ns_video_set_clock(v, now_us, elapsed);
            if (v->audio_opened)
                ns_video_emit_seek(cache, v, elapsed);
        }
        double t = elapsed;
        if (v->loop && v->duration > 0.0)
            t = fmod(elapsed, v->duration);

        if (v->mse_window_wanted) {
            ns_video_audio_hold(cache, v);
            ns_video_set_clock(v, now_us, v->cur_time);
            v->prev_tick_time = v->cur_time;
            if (!v->stalled) {
                v->stalled = TRUE;
                ns_video_queue_emit(emits, v, "waiting", v->cur_time);
            }
            continue;
        }
        gboolean held_at_edge = FALSE;
        v->play_edge = 0.0;
        if (ns_video_stream_growing(cache, v)) {
            double edge = (v->mse_id ? ns_video_mse_window_edge(cache, v)
                                     : ns_video_buffered_end(cache, v)) - 0.35;
            if (edge < v->prev_tick_time) edge = v->prev_tick_time;
            if (edge < 0) edge = 0;
            v->play_edge = edge;
            if (t > edge) {
                ns_video_refresh_growing_stream(cache, v, now_us);
                ns_video_set_clock(v, now_us, edge);
                t = edge;
                if (!v->stall_since_us)
                    v->stall_since_us = now_us;
                held_at_edge = TRUE;
                if (now_us - v->stall_since_us > NS_VIDEO_AUDIO_HOLD_AFTER_US)
                    ns_video_audio_hold(cache, v);
                if (!v->stalled &&
                    now_us - v->stall_since_us > G_GINT64_CONSTANT(1500000)) {
                    v->stalled = TRUE;
                    ns_video_queue_emit(emits, v, "waiting", edge);
                }
            } else {
                v->stall_since_us = 0;
            }
        }
        if (!held_at_edge) {
            v->cur_time = t;
            ns_video_audio_release(cache, v, now_us);
        }

        if (v->loop && t + 1e-3 < v->prev_tick_time)
            ns_video_audio_resync(cache, v);
        if (t > v->prev_tick_time) v->rolling = TRUE;
        v->prev_tick_time = t;

        ns_video_mse_enter_next(v);
        gboolean ended = FALSE;
        ns_texture *frame = ns_video_player_frame_at(v->player, t, v->loop,
                                                     &ended);
        if (ns_video_mse_has_next(v, ns_video_mse_stream(cache, v)))
            ended = FALSE;
        if (frame) {
            ns_texture_unref(v->frame_texture);
            v->frame_texture = ns_texture_ref(frame);
            if (!ns_video_is_layered(cache, v)) {
                changed = TRUE;
                if (advanced) g_hash_table_add(advanced, v);
            }
            if (v->stalled) {
                v->stalled = FALSE;
                ns_video_queue_emit(emits, v, "resumed", t);
            }
        }
        v->cur_time = t;
        if (!v->loop && ns_video_is_layered(cache, v))
            ns_video_prefetch(cache, v, t);
        if (t - v->last_emit_time >= 0.20 || ended) {
            v->last_emit_time = t;
            ns_video_queue_emit(emits, v, "pos", v->cur_time);
        } else {
            ns_video_queue_emit(emits, v, "clock", v->cur_time);
        }
        if (ended) {
            if (ns_video_stream_growing(cache, v)) {
                v->prev_tick_time = v->cur_time;
                ns_video_set_clock(v, now_us, v->cur_time);
                if (!v->stalled) {
                    v->stalled = TRUE;
                    ns_video_queue_emit(emits, v, "waiting", v->cur_time);
                }
                ns_video_refresh_growing_stream(cache, v, now_us);
                continue;
            }
            v->playing = FALSE;
            v->ended = TRUE;
            v->cur_time = v->duration;
            ns_video_audio_stop(cache, v);
            ns_video_queue_emit(emits, v, "ended", v->duration);
        }
    }
    g_hash_table_iter_init(&it, cache->by_url);
    while (g_hash_table_iter_next(&it, &key, &val))
        ns_video_queue_presented(emits, val);
    for (guint ei = 0; ei < emits->len; ei++) {
        ns_video_emit_rec *rec =
            &g_array_index(emits, ns_video_emit_rec, ei);
        ns_video_emit_js(cache, rec->v, rec->kind, rec->value);
    }
    g_array_free(emits, TRUE);
    return changed;
}

gboolean
ns_video_cache_has_pending(const ns_video_cache *cache)
{
    return cache && cache->pending->len > 0;
}

gboolean
ns_video_cache_waiting_growth(const ns_video_cache *cache)
{
    if (!cache) return FALSE;
    GHashTableIter it;
    gpointer key, val;
    g_hash_table_iter_init(&it, ((ns_video_cache *)cache)->by_url);
    while (g_hash_table_iter_next(&it, &key, &val)) {
        ns_video *v = val;
        if (v->playing && v->stalled) return TRUE;
    }
    return FALSE;
}

void
ns_video_cache_set_layer_gen(ns_video_cache *cache, guint gen)
{
    if (cache) cache->layer_gen = gen;
}

guint
ns_video_cache_layer_gen(const ns_video_cache *cache)
{
    return cache ? cache->layer_gen : 0;
}

static gboolean
ns_video_is_layered(const ns_video_cache *cache, const ns_video *v)
{
    return cache && v && cache->layer_gen != 0 &&
           v->layer_gen == cache->layer_gen && v->frame_texture;
}

static guint
ns_video_layer_upcoming(const ns_video *v, const ns_video_player *player,
                        double end, ns_video_frame_ref *out, guint n, guint max)
{
    for (guint i = 0; n < max; i++) {
        ns_texture *tex = NULL;
        double pts = 0.0;
        guint serial = ns_video_player_upcoming(player, i, &tex, &pts);
        if (!serial || !tex || pts >= end) break;
        out[n].tex = tex;
        out[n].serial = serial;
        out[n].deadline_us = ns_video_deadline(v, pts);
        n++;
    }
    return n;
}

guint
ns_video_layer_frames(const ns_video *v, ns_video_frame_ref *out, guint max)
{
    if (!v || !v->frame_texture || max == 0) return 0;
    out[0].tex = v->frame_texture;
    out[0].serial = ns_video_player_current_serial(v->player);
    out[0].deadline_us = ns_video_deadline(v, v->cur_time);
    guint n = 1;
    if (!v->playing || v->loop || v->clock_us == 0 || v->speed <= 0.0)
        return n;
    if (v->sound_wait_us) return n;
    double edge = v->play_edge > 0.0 ? v->play_edge : INFINITY;
    double end = v->next_player ? MIN(edge, v->next_start) : edge;
    n = ns_video_layer_upcoming(v, v->player, end - NS_MSE_SAME_TIME_S, out, n,
                                max);
    ns_texture *first = ns_video_player_current_texture(v->next_player);
    if (!first || n >= max || v->next_start >= edge) return n;
    out[n].tex = first;
    out[n].serial = ns_video_player_current_serial(v->next_player);
    out[n].deadline_us = ns_video_deadline(v, v->next_start);
    return ns_video_layer_upcoming(v, v->next_player, edge, out, n + 1, max);
}

gboolean
ns_video_cache_layer_frames_pending(ns_video_cache *cache)
{
    if (!cache) return FALSE;
    GHashTableIter it;
    gpointer key, val;
    g_hash_table_iter_init(&it, cache->by_url);
    while (g_hash_table_iter_next(&it, &key, &val)) {
        ns_video *v = val;
        if (!ns_video_is_layered(cache, v)) continue;
        ns_video_frame_ref frames[NS_VIDEO_LAYER_FRAMES];
        guint n = ns_video_layer_frames(v, frames, NS_VIDEO_LAYER_FRAMES);
        for (guint i = 0; i < n; i++)
            if (frames[i].serial > v->layer_sent_serial) return TRUE;
    }
    return FALSE;
}

void
ns_video_cache_foreach_layered(ns_video_cache *cache,
                               void (*fn)(ns_video *v, gpointer data),
                               gpointer data)
{
    if (!cache || !fn) return;
    GHashTableIter it;
    gpointer key, val;
    g_hash_table_iter_init(&it, cache->by_url);
    while (g_hash_table_iter_next(&it, &key, &val))
        if (ns_video_is_layered(cache, val)) fn(val, data);
}

gboolean
ns_video_cache_animating(const ns_video_cache *cache)
{
    if (!cache) return FALSE;
    if (cache->pending->len > 0) return TRUE;
    GHashTableIter it;
    gpointer key, val;
    g_hash_table_iter_init(&it, cache->by_url);
    while (g_hash_table_iter_next(&it, &key, &val)) {
        ns_video *v = val;
        if (v->is_live && ns_video_live_active(v)) return TRUE;
        if (v->player && v->playing) return TRUE;
    }
    return FALSE;
}
