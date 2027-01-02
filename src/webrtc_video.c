/* Nordstjernen — WebRTC video: VP8 over RTP, decoded into textures and encoded from the camera. */

#include "webrtc_video.h"
#include "webrtc_media.h"

#include <string.h>

#if defined(NS_HAVE_VPX)

#include <rtc/rtc.h>
#include <vpx/vp8cx.h>
#include <vpx/vp8dx.h>
#include <vpx/vpx_decoder.h>
#include <vpx/vpx_encoder.h>

#include "camera.h"
#include "security.h"

#define NS_RTC_VIDEO_SINKS 16
#define NS_RTC_VIDEO_SSRCS 8
#define NS_RTC_VIDEO_PENDING 16
#define NS_RTC_VIDEO_MAX_FRAME (2 * 1024 * 1024)
#define NS_RTC_VIDEO_MAX_SIDE 4096
#define NS_RTC_VIDEO_PAYLOAD 1100
#define NS_RTC_VIDEO_PACKET (NS_RTC_VIDEO_PAYLOAD + 64)
#define NS_RTC_VIDEO_KBPS 700
#define NS_RTC_VIDEO_KBPS_MIN 150
#define NS_RTC_VIDEO_KBPS_MAX 800
#define NS_RTC_VIDEO_FRAME_MS 33
#define NS_RTC_VIDEO_PLI_US 500000
#define NS_RTC_VIDEO_REPORT_US 1000000
#define NS_RTC_VIDEO_RECEIVE_BPS 2500000
#define NS_RTC_RTP_HEADER 12

typedef struct {
    guint8  *data;
    int      size;
    guint16  seq;
    guint32  timestamp;
    gboolean marker;
} ns_rtc_video_packet;

typedef struct {
    char             token[33];
    char            *mid;
    int              payload_type;
    guint32          ssrcs[NS_RTC_VIDEO_SSRCS];
    int              n_ssrcs;
    int              track;
    vpx_codec_ctx_t  decoder;
    gboolean         decoder_ready;
    gboolean         have_seq;
    guint16          expected;
    GByteArray      *frame;
    gboolean         frame_open;
    guint32          frame_timestamp;
    gboolean         need_key;
    gint64           last_pli_us;
    gint64           last_report_us;
    ns_rtc_video_packet pending[NS_RTC_VIDEO_PENDING];
    int              n_pending;
    guint32          media_ssrc;
    guint16          max_seq;
    guint32          seq_cycles;
    guint32          base_seq;
    guint32          received;
    guint32          report_expected;
    guint32          report_received;
    ns_texture      *texture;
    guint            serial;
} ns_rtc_video_sink;

struct ns_rtc_video {
    GMutex      lock;
    GCond       cond;
    GPtrArray  *sinks;
    int         mid_ext;

    GThread    *thread;
    GSource    *capture;
    gboolean    quit;
    gboolean    send_on;
    int         send_track;
    guint32     send_ssrc;
    int         send_pt;
    guint8     *pending;
    int         pending_width;
    int         pending_height;
    guint       camera_serial;
    gint        force_key;
    gint        target_kbps;
    char        cname[32];

    gint        ssrc_received;
    gint        packets_received;
    gint        bytes_received;
    gint        frames_decoded;
    gint        key_frames_decoded;
    gint        packets_lost;
    gint        pli_sent;
    gint        width_received;
    gint        height_received;
    gint        packets_sent;
    gint        bytes_sent;
    gint        frames_encoded;
    gint        key_frames_encoded;
    gint        pli_received;
    gint        width_sent;
    gint        height_sent;
};

static GMutex g_rtc_video_lock;
static GHashTable *g_rtc_video_sources;

static guint32
ns_rtc_video_get32(const guint8 *p)
{
    return ((guint32)p[0] << 24) | ((guint32)p[1] << 16) |
           ((guint32)p[2] << 8) | p[3];
}

static guint8
ns_rtc_video_clamp(int v)
{
    return (guint8)(v < 0 ? 0 : v > 255 ? 255 : v);
}

static void
ns_rtc_video_sink_free(gpointer data)
{
    ns_rtc_video_sink *sink = data;
    g_mutex_lock(&g_rtc_video_lock);
    if (g_rtc_video_sources) g_hash_table_remove(g_rtc_video_sources, sink->token);
    ns_texture_clear(&sink->texture);
    g_mutex_unlock(&g_rtc_video_lock);
    if (sink->decoder_ready) vpx_codec_destroy(&sink->decoder);
    for (int i = 0; i < sink->n_pending; i++) g_free(sink->pending[i].data);
    g_byte_array_free(sink->frame, TRUE);
    g_free(sink->mid);
    g_free(sink);
}

ns_rtc_video *
ns_rtc_video_new(void)
{
    ns_rtc_video *v = g_new0(ns_rtc_video, 1);
    g_mutex_init(&v->lock);
    g_cond_init(&v->cond);
    v->sinks = g_ptr_array_new_with_free_func(ns_rtc_video_sink_free);
    v->target_kbps = NS_RTC_VIDEO_KBPS;
    g_snprintf(v->cname, sizeof v->cname, "%08x%08x", g_random_int(),
               g_random_int());
    return v;
}

ns_texture *
ns_rtc_video_frame(const char *token, guint *serial)
{
    ns_texture *out = NULL;
    g_mutex_lock(&g_rtc_video_lock);
    ns_rtc_video_sink *sink = g_rtc_video_sources && token
        ? g_hash_table_lookup(g_rtc_video_sources, token) : NULL;
    if (sink && sink->texture && (!serial || *serial != sink->serial)) {
        out = ns_texture_ref(sink->texture);
        if (serial) *serial = sink->serial;
    }
    g_mutex_unlock(&g_rtc_video_lock);
    return out;
}

static void
ns_rtc_video_publish(ns_rtc_video *v, ns_rtc_video_sink *sink,
                     const vpx_image_t *img)
{
    int w = (int)img->d_w, h = (int)img->d_h;
    if (img->fmt != VPX_IMG_FMT_I420 || w <= 0 || h <= 0 ||
        w > NS_RTC_VIDEO_MAX_SIDE || h > NS_RTC_VIDEO_MAX_SIDE)
        return;
    gsize stride = (gsize)w * 4;
    guint8 *pixels = g_malloc(stride * (gsize)h);
    for (int y = 0; y < h; y++) {
        const guint8 *ly = img->planes[VPX_PLANE_Y] + (gsize)y * (gsize)img->stride[VPX_PLANE_Y];
        const guint8 *lu = img->planes[VPX_PLANE_U] + (gsize)(y / 2) * (gsize)img->stride[VPX_PLANE_U];
        const guint8 *lv = img->planes[VPX_PLANE_V] + (gsize)(y / 2) * (gsize)img->stride[VPX_PLANE_V];
        guint8 *row = pixels + (gsize)y * stride;
        for (int x = 0; x < w; x++) {
            int c = 298 * (ly[x] - 16) + 128;
            int d = lu[x / 2] - 128;
            int e = lv[x / 2] - 128;
            row[0] = ns_rtc_video_clamp((c + 516 * d) >> 8);
            row[1] = ns_rtc_video_clamp((c - 100 * d - 208 * e) >> 8);
            row[2] = ns_rtc_video_clamp((c + 409 * e) >> 8);
            row[3] = 255;
            row += 4;
        }
    }
    GBytes *bytes = g_bytes_new_take(pixels, stride * (gsize)h);
    ns_texture *texture = ns_texture_new(w, h, NS_TEXTURE_BGRA_PREMULTIPLIED,
                                         bytes, stride);
    g_bytes_unref(bytes);
    g_mutex_lock(&g_rtc_video_lock);
    ns_texture_unref(sink->texture);
    sink->texture = texture;
    sink->serial++;
    g_mutex_unlock(&g_rtc_video_lock);
    g_atomic_int_set(&v->width_received, w);
    g_atomic_int_set(&v->height_received, h);
}

static void
ns_rtc_video_request_key(ns_rtc_video *v, ns_rtc_video_sink *sink)
{
    gint64 now = g_get_monotonic_time();
    sink->need_key = TRUE;
    if (sink->track < 0 || !sink->media_ssrc ||
        (sink->last_pli_us && now - sink->last_pli_us < NS_RTC_VIDEO_PLI_US))
        return;
    sink->last_pli_us = now;
    guint8 pli[12] = { 0x81, 206, 0, 2 };
    ns_rtc_put32(pli + 4, 1);
    ns_rtc_put32(pli + 8, sink->media_ssrc);
    rtcSendMessage(sink->track, (const char *)pli, sizeof pli);
    g_atomic_int_inc(&v->pli_sent);
}

static void
ns_rtc_video_report(ns_rtc_video_sink *sink)
{
    gint64 now = g_get_monotonic_time();
    if (sink->track < 0 || !sink->media_ssrc ||
        now - sink->last_report_us < NS_RTC_VIDEO_REPORT_US)
        return;
    sink->last_report_us = now;
    guint32 highest = (sink->seq_cycles << 16) | sink->max_seq;
    guint32 expected = highest - sink->base_seq + 1;
    guint32 lost = expected > sink->received ? expected - sink->received : 0;
    guint32 span = expected - sink->report_expected;
    guint32 got = sink->received - sink->report_received;
    guint32 fraction = span && span > got ? ((span - got) << 8) / span : 0;
    sink->report_expected = expected;
    sink->report_received = sink->received;
    guint8 buf[32 + 24];
    buf[0] = 0x81;
    buf[1] = 201;
    buf[2] = 0;
    buf[3] = 7;
    ns_rtc_put32(buf + 4, 1);
    ns_rtc_put32(buf + 8, sink->media_ssrc);
    ns_rtc_put32(buf + 12, (MIN(fraction, 255u) << 24) | MIN(lost, 0xffffffu));
    ns_rtc_put32(buf + 16, highest);
    ns_rtc_put32(buf + 20, 0);
    ns_rtc_put32(buf + 24, 0);
    ns_rtc_put32(buf + 28, 0);
    guint8 *remb = buf + 32;
    guint32 mantissa = NS_RTC_VIDEO_RECEIVE_BPS;
    guint32 exponent = 0;
    while (mantissa > 0x3ffff) {
        mantissa >>= 1;
        exponent++;
    }
    remb[0] = 0x8f;
    remb[1] = 206;
    remb[2] = 0;
    remb[3] = 5;
    ns_rtc_put32(remb + 4, 1);
    ns_rtc_put32(remb + 8, 0);
    memcpy(remb + 12, "REMB", 4);
    remb[16] = 1;
    remb[17] = (guint8)((exponent << 2) | (mantissa >> 16));
    remb[18] = (guint8)(mantissa >> 8);
    remb[19] = (guint8)mantissa;
    ns_rtc_put32(remb + 20, sink->media_ssrc);
    rtcSendMessage(sink->track, (const char *)buf, sizeof buf);
}

static gboolean
ns_rtc_video_key_size_ok(const guint8 *data, guint len)
{
    vpx_codec_stream_info_t info = { .sz = sizeof info };
    return vpx_codec_peek_stream_info(vpx_codec_vp8_dx(), data, len, &info) ==
               VPX_CODEC_OK &&
           info.w > 0 && info.h > 0 &&
           info.w <= NS_RTC_VIDEO_MAX_SIDE && info.h <= NS_RTC_VIDEO_MAX_SIDE;
}

static void
ns_rtc_video_decode(ns_rtc_video *v, ns_rtc_video_sink *sink)
{
    if (sink->frame->len < 3) return;
    gboolean key = (sink->frame->data[0] & 1) == 0;
    if (key ? !ns_rtc_video_key_size_ok(sink->frame->data, sink->frame->len)
            : sink->need_key) {
        ns_rtc_video_request_key(v, sink);
        return;
    }
    if (!sink->decoder_ready) {
        vpx_codec_dec_cfg_t cfg = { 1, 0, 0 };
        if (vpx_codec_dec_init(&sink->decoder, vpx_codec_vp8_dx(), &cfg, 0) !=
            VPX_CODEC_OK)
            return;
        sink->decoder_ready = TRUE;
    }
    if (vpx_codec_decode(&sink->decoder, sink->frame->data, sink->frame->len,
                         NULL, 0) != VPX_CODEC_OK) {
        ns_rtc_video_request_key(v, sink);
        return;
    }
    sink->need_key = FALSE;
    g_atomic_int_inc(&v->frames_decoded);
    if (key) g_atomic_int_inc(&v->key_frames_decoded);
    vpx_codec_iter_t iter = NULL;
    const vpx_image_t *img;
    while ((img = vpx_codec_get_frame(&sink->decoder, &iter)))
        ns_rtc_video_publish(v, sink, img);
}

static void
ns_rtc_video_consume(ns_rtc_video *v, ns_rtc_video_sink *sink, guint32 timestamp,
                     gboolean marker, const guint8 *payload, int len)
{
    if (len < 1) return;
    int off = 1;
    guint8 first = payload[0];
    if (first & 0x80) {
        if (off >= len) return;
        guint8 ext = payload[off++];
        if (ext & 0x80) {
            if (off >= len) return;
            off += (payload[off] & 0x80) ? 2 : 1;
        }
        if (ext & 0x40) off++;
        if (ext & 0x30) off++;
    }
    if (off >= len) return;
    gboolean start = (first & 0x10) && (first & 0x07) == 0;
    if (start) {
        g_byte_array_set_size(sink->frame, 0);
        sink->frame_open = TRUE;
        sink->frame_timestamp = timestamp;
    } else if (!sink->frame_open) {
        return;
    } else if (timestamp != sink->frame_timestamp) {
        sink->frame_open = FALSE;
        ns_rtc_video_request_key(v, sink);
        return;
    }
    if (sink->frame->len + (guint)(len - off) > NS_RTC_VIDEO_MAX_FRAME) {
        sink->frame_open = FALSE;
        ns_rtc_video_request_key(v, sink);
        return;
    }
    g_byte_array_append(sink->frame, payload + off, (guint)(len - off));
    if (marker) {
        sink->frame_open = FALSE;
        ns_rtc_video_decode(v, sink);
    }
}

static void
ns_rtc_video_drain(ns_rtc_video *v, ns_rtc_video_sink *sink)
{
    gboolean found = TRUE;
    while (found) {
        found = FALSE;
        for (int i = 0; i < sink->n_pending; i++) {
            ns_rtc_video_packet *p = &sink->pending[i];
            if (p->seq != sink->expected) continue;
            ns_rtc_video_consume(v, sink, p->timestamp, p->marker, p->data, p->size);
            g_free(p->data);
            sink->pending[i] = sink->pending[--sink->n_pending];
            sink->expected++;
            found = TRUE;
            break;
        }
    }
}

static gboolean
ns_rtc_video_is_pending(const ns_rtc_video_sink *sink, guint16 seq)
{
    for (int i = 0; i < sink->n_pending; i++)
        if (sink->pending[i].seq == seq) return TRUE;
    return FALSE;
}

static void
ns_rtc_video_packet_in(ns_rtc_video *v, ns_rtc_video_sink *sink, guint16 seq,
                       guint32 timestamp, gboolean marker, const guint8 *payload,
                       int len)
{
    if (!sink->have_seq) {
        sink->have_seq = TRUE;
        sink->expected = seq;
        sink->max_seq = seq;
        sink->base_seq = seq;
        sink->need_key = TRUE;
    } else if ((guint16)(seq - sink->max_seq) < 0x8000) {
        if (seq < sink->max_seq) sink->seq_cycles++;
        sink->max_seq = seq;
    }
    sink->received++;
    guint16 ahead = (guint16)(seq - sink->expected);
    if (ahead == 0) {
        ns_rtc_video_consume(v, sink, timestamp, marker, payload, len);
        sink->expected++;
        ns_rtc_video_drain(v, sink);
    } else if (ahead < 0x8000 && !ns_rtc_video_is_pending(sink, seq)) {
        if (sink->n_pending == NS_RTC_VIDEO_PENDING) {
            g_atomic_int_add(&v->packets_lost, ahead);
            for (int i = 0; i < sink->n_pending; i++) g_free(sink->pending[i].data);
            sink->n_pending = 0;
            sink->frame_open = FALSE;
            sink->expected = (guint16)(seq + 1);
            ns_rtc_video_request_key(v, sink);
            ns_rtc_video_consume(v, sink, timestamp, marker, payload, len);
        } else {
            ns_rtc_video_packet *p = &sink->pending[sink->n_pending++];
            p->data = g_memdup2(payload, (gsize)len);
            p->size = len;
            p->seq = seq;
            p->timestamp = timestamp;
            p->marker = marker;
        }
    }
    ns_rtc_video_report(sink);
}

static ns_rtc_video_sink *
ns_rtc_video_sink_for(ns_rtc_video *v, guint32 ssrc, int payload_type,
                      const char *mid, int mid_len)
{
    for (guint i = 0; i < v->sinks->len; i++) {
        ns_rtc_video_sink *sink = g_ptr_array_index(v->sinks, i);
        for (int k = 0; k < sink->n_ssrcs; k++)
            if (sink->ssrcs[k] == ssrc) return sink;
    }
    ns_rtc_video_sink *learned = NULL;
    for (guint i = 0; i < v->sinks->len && !learned; i++) {
        ns_rtc_video_sink *sink = g_ptr_array_index(v->sinks, i);
        if (mid && (int)strlen(sink->mid) == mid_len &&
            memcmp(sink->mid, mid, (gsize)mid_len) == 0)
            learned = sink;
    }
    for (guint i = 0; i < v->sinks->len && !learned && !mid; i++) {
        ns_rtc_video_sink *sink = g_ptr_array_index(v->sinks, i);
        if (sink->n_ssrcs == 0 && sink->payload_type == payload_type)
            learned = sink;
    }
    if (learned && learned->n_ssrcs < NS_RTC_VIDEO_SSRCS)
        learned->ssrcs[learned->n_ssrcs++] = ssrc;
    return learned;
}

gboolean
ns_rtc_video_rtp(ns_rtc_video *v, const guint8 *data, int size)
{
    if (!v || size < NS_RTC_RTP_HEADER || (data[0] >> 6) != 2) return FALSE;
    if (data[1] >= 192 && data[1] <= 223) return FALSE;
    int pt = data[1] & 0x7f;
    gboolean marker = (data[1] & 0x80) != 0;
    int offset = NS_RTC_RTP_HEADER + (data[0] & 0x0f) * 4;
    if (offset > size) return FALSE;
    const char *mid = NULL;
    int mid_len = 0;
    g_mutex_lock(&v->lock);
    if (data[0] & 0x10) {
        if (offset + 4 > size) {
            g_mutex_unlock(&v->lock);
            return FALSE;
        }
        int ext_len = ((data[offset + 2] << 8) | data[offset + 3]) * 4;
        gboolean one_byte = data[offset] == 0xbe && data[offset + 1] == 0xde;
        int at = offset + 4;
        offset += 4 + ext_len;
        if (offset > size) {
            g_mutex_unlock(&v->lock);
            return FALSE;
        }
        while (one_byte && v->mid_ext > 0 && at < offset) {
            int id = data[at] >> 4, len = (data[at] & 0x0f) + 1;
            if (data[at] == 0) {
                at++;
                continue;
            }
            if (id == 15 || at + 1 + len > offset) break;
            if (id == v->mid_ext) {
                mid = (const char *)data + at + 1;
                mid_len = len;
                break;
            }
            at += 1 + len;
        }
    }
    int end = size;
    if (data[0] & 0x20) {
        int pad = data[size - 1];
        end = pad > 0 && pad <= end - offset ? end - pad : offset;
    }
    guint16 seq = (guint16)((data[2] << 8) | data[3]);
    guint32 timestamp = ns_rtc_video_get32(data + 4);
    guint32 ssrc = ns_rtc_video_get32(data + 8);
    ns_rtc_video_sink *sink = ns_rtc_video_sink_for(v, ssrc, pt, mid, mid_len);
    if (sink && sink->payload_type == pt && end > offset) {
        sink->media_ssrc = ssrc;
        g_atomic_int_set(&v->ssrc_received, (gint)ssrc);
        g_atomic_int_inc(&v->packets_received);
        g_atomic_int_add(&v->bytes_received, end - offset);
        ns_rtc_video_packet_in(v, sink, seq, timestamp, marker, data + offset,
                               end - offset);
    }
    g_mutex_unlock(&v->lock);
    return sink != NULL;
}

void
ns_rtc_video_rtcp(ns_rtc_video *v, const guint8 *data, int size)
{
    if (!v) return;
    int at = 0;
    while (at + 4 <= size) {
        int len = (((data[at + 2] << 8) | data[at + 3]) + 1) * 4;
        if ((data[at] >> 6) != 2 || at + len > size) break;
        int type = data[at + 1], format = data[at] & 0x1f;
        if (type == 192 || (type == 206 && (format == 1 || format == 4))) {
            g_atomic_int_set(&v->force_key, 1);
            g_atomic_int_inc(&v->pli_received);
        } else if (type == 206 && format == 15 && len >= 20 &&
                   memcmp(data + at + 12, "REMB", 4) == 0) {
            guint32 exponent = data[at + 17] >> 2;
            guint64 mantissa = ((guint32)(data[at + 17] & 3) << 16) |
                               ((guint32)data[at + 18] << 8) | data[at + 19];
            guint64 kbps = exponent < 40 ? ((mantissa << exponent) * 9 / 10) / 1000
                                         : NS_RTC_VIDEO_KBPS_MAX;
            g_atomic_int_set(&v->target_kbps,
                             (int)CLAMP(kbps, NS_RTC_VIDEO_KBPS_MIN,
                                        NS_RTC_VIDEO_KBPS_MAX));
        }
        at += len;
    }
}

const char *
ns_rtc_video_receive(ns_rtc_video *v, const char *mid, int payload_type,
                     const guint32 *ssrcs, int n_ssrcs, int track, int mid_ext)
{
    if (!v || !mid || strlen(mid) > 16) return NULL;
    g_mutex_lock(&v->lock);
    ns_rtc_video_sink *sink = NULL;
    for (guint i = 0; i < v->sinks->len && !sink; i++) {
        ns_rtc_video_sink *have = g_ptr_array_index(v->sinks, i);
        if (strcmp(have->mid, mid) == 0) sink = have;
    }
    if (!sink && v->sinks->len < NS_RTC_VIDEO_SINKS) {
        guint8 random[16];
        if (ns_security_csprng_fill(random, sizeof random)) {
            sink = g_new0(ns_rtc_video_sink, 1);
            for (gsize i = 0; i < sizeof random; i++)
                g_snprintf(sink->token + i * 2, 3, "%02x", random[i]);
            sink->mid = g_strdup(mid);
            sink->frame = g_byte_array_new();
            sink->track = -1;
            g_ptr_array_add(v->sinks, sink);
            g_mutex_lock(&g_rtc_video_lock);
            if (!g_rtc_video_sources)
                g_rtc_video_sources = g_hash_table_new(g_str_hash, g_str_equal);
            g_hash_table_insert(g_rtc_video_sources, sink->token, sink);
            g_mutex_unlock(&g_rtc_video_lock);
        }
    }
    if (sink) {
        int count = MIN(n_ssrcs, NS_RTC_VIDEO_SSRCS);
        gboolean moved = count > 0 &&
            (count != sink->n_ssrcs ||
             memcmp(sink->ssrcs, ssrcs, (gsize)count * sizeof *ssrcs) != 0);
        sink->payload_type = payload_type;
        sink->track = track;
        if (moved) {
            sink->n_ssrcs = count;
            memcpy(sink->ssrcs, ssrcs, (gsize)count * sizeof *ssrcs);
            for (int i = 0; i < sink->n_pending; i++) g_free(sink->pending[i].data);
            sink->n_pending = 0;
            sink->have_seq = FALSE;
            sink->frame_open = FALSE;
            sink->need_key = TRUE;
            sink->media_ssrc = 0;
            sink->received = 0;
            sink->report_expected = 0;
            sink->report_received = 0;
            sink->seq_cycles = 0;
        }
    }
    v->mid_ext = mid_ext;
    g_mutex_unlock(&v->lock);
    return sink ? sink->token : NULL;
}

static guint8 *
ns_rtc_video_to_i420(ns_texture *texture, int *out_w, int *out_h)
{
    gsize stride = 0;
    GBytes *bytes = ns_texture_ref_bytes(texture, &stride);
    int w = ns_texture_get_width(texture) & ~1;
    int h = ns_texture_get_height(texture) & ~1;
    gsize have = 0;
    const guint8 *src = bytes ? g_bytes_get_data(bytes, &have) : NULL;
    if (!src || w < 16 || h < 16 || w > NS_RTC_VIDEO_MAX_SIDE ||
        h > NS_RTC_VIDEO_MAX_SIDE || stride < (gsize)w * 4 ||
        have < stride * (gsize)(h - 1) + (gsize)w * 4) {
        if (bytes) g_bytes_unref(bytes);
        return NULL;
    }
    guint8 *out = g_malloc((gsize)w * (gsize)h * 3 / 2);
    guint8 *py = out;
    guint8 *pu = out + (gsize)w * (gsize)h;
    guint8 *pv = pu + (gsize)(w / 2) * (gsize)(h / 2);
    for (int y = 0; y < h; y++) {
        const guint8 *row = src + (gsize)y * stride;
        for (int x = 0; x < w; x++) {
            int b = row[x * 4], g = row[x * 4 + 1], r = row[x * 4 + 2];
            py[x] = (guint8)(((66 * r + 129 * g + 25 * b + 128) >> 8) + 16);
            if ((y & 1) == 0 && (x & 1) == 0) {
                pu[x / 2] = (guint8)(((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128);
                pv[x / 2] = (guint8)(((112 * r - 94 * g - 18 * b + 128) >> 8) + 128);
            }
        }
        py += w;
        if ((y & 1) == 0) {
            pu += w / 2;
            pv += w / 2;
        }
    }
    g_bytes_unref(bytes);
    *out_w = w;
    *out_h = h;
    return out;
}

static gboolean
ns_rtc_video_capture(gpointer data)
{
    ns_rtc_video *v = data;
    ns_texture *texture = ns_camera_current_frame(&v->camera_serial);
    if (!texture) return G_SOURCE_CONTINUE;
    int w = 0, h = 0;
    guint8 *frame = ns_rtc_video_to_i420(texture, &w, &h);
    ns_texture_unref(texture);
    if (!frame) return G_SOURCE_CONTINUE;
    g_mutex_lock(&v->lock);
    g_free(v->pending);
    v->pending = frame;
    v->pending_width = w;
    v->pending_height = h;
    g_cond_signal(&v->cond);
    g_mutex_unlock(&v->lock);
    return G_SOURCE_CONTINUE;
}

static void
ns_rtc_video_send_report(ns_rtc_video *v, int track, guint32 ssrc,
                         guint32 rtp_time, guint32 packets, guint32 octets)
{
    guint8 buf[28 + 8 + sizeof v->cname + 4];
    gint64 now = g_get_real_time();
    buf[0] = 0x80;
    buf[1] = 200;
    buf[2] = 0;
    buf[3] = 6;
    ns_rtc_put32(buf + 4, ssrc);
    ns_rtc_put32(buf + 8, (guint32)(now / G_USEC_PER_SEC +
                                          G_GINT64_CONSTANT(2208988800)));
    ns_rtc_put32(buf + 12, (guint32)(((guint64)(now % G_USEC_PER_SEC) << 32) /
                                           G_USEC_PER_SEC));
    ns_rtc_put32(buf + 16, rtp_time);
    ns_rtc_put32(buf + 20, packets);
    ns_rtc_put32(buf + 24, octets);
    int name_len = (int)strlen(v->cname);
    int padded = (4 + 2 + name_len + 1 + 3) & ~3;
    guint8 *sdes = buf + 28;
    memset(sdes, 0, (gsize)(4 + padded));
    sdes[0] = 0x81;
    sdes[1] = 202;
    sdes[2] = 0;
    sdes[3] = (guint8)(padded / 4);
    ns_rtc_put32(sdes + 4, ssrc);
    sdes[8] = 1;
    sdes[9] = (guint8)name_len;
    memcpy(sdes + 10, v->cname, (gsize)name_len);
    rtcSendMessage(track, (const char *)buf, 28 + 4 + padded);
}

static gpointer
ns_rtc_video_send_thread(gpointer data)
{
    ns_rtc_video *v = data;
    vpx_codec_ctx_t encoder;
    vpx_codec_enc_cfg_t cfg;
    memset(&encoder, 0, sizeof encoder);
    memset(&cfg, 0, sizeof cfg);
    gboolean ready = FALSE;
    int width = 0, height = 0;
    guint16 seq = (guint16)g_random_int();
    guint16 picture = (guint16)(g_random_int() & 0x7fff);
    guint32 rtp_base = g_random_int();
    gint64 start_us = g_get_monotonic_time();
    gint64 last_frame_us = 0, last_report_us = 0;
    guint32 packets = 0, octets = 0;
    g_mutex_lock(&v->lock);
    while (!v->quit) {
        if (!v->send_on || !v->pending) {
            g_cond_wait_until(&v->cond, &v->lock,
                              g_get_monotonic_time() + 200 * G_TIME_SPAN_MILLISECOND);
            continue;
        }
        guint8 *frame = v->pending;
        int w = v->pending_width, h = v->pending_height;
        int track = v->send_track, pt = v->send_pt;
        guint32 ssrc = v->send_ssrc;
        v->pending = NULL;
        g_mutex_unlock(&v->lock);

        int kbps = g_atomic_int_get(&v->target_kbps);
        if (ready && (w != width || h != height)) {
            vpx_codec_destroy(&encoder);
            ready = FALSE;
        }
        if (!ready &&
            vpx_codec_enc_config_default(vpx_codec_vp8_cx(), &cfg, 0) == VPX_CODEC_OK) {
            cfg.g_w = (unsigned)w;
            cfg.g_h = (unsigned)h;
            cfg.g_timebase.num = 1;
            cfg.g_timebase.den = 90000;
            cfg.g_threads = 2;
            cfg.g_lag_in_frames = 0;
            cfg.g_error_resilient = VPX_ERROR_RESILIENT_DEFAULT;
            cfg.rc_end_usage = VPX_CBR;
            cfg.rc_target_bitrate = (unsigned)kbps;
            cfg.rc_min_quantizer = 4;
            cfg.rc_max_quantizer = 63;
            cfg.rc_undershoot_pct = 100;
            cfg.rc_overshoot_pct = 15;
            cfg.rc_dropframe_thresh = 30;
            cfg.rc_buf_sz = 1000;
            cfg.rc_buf_initial_sz = 500;
            cfg.rc_buf_optimal_sz = 600;
            cfg.kf_mode = VPX_KF_AUTO;
            cfg.kf_max_dist = 3000;
            if (vpx_codec_enc_init(&encoder, vpx_codec_vp8_cx(), &cfg, 0) ==
                VPX_CODEC_OK) {
                vpx_codec_control(&encoder, VP8E_SET_CPUUSED, 8);
                vpx_codec_control(&encoder, VP8E_SET_STATIC_THRESHOLD, 1);
                vpx_codec_control(&encoder, VP8E_SET_MAX_INTRA_BITRATE_PCT, 400);
                ready = TRUE;
                width = w;
                height = h;
                g_atomic_int_set(&v->force_key, 1);
            }
        }
        if (ready && (unsigned)kbps != cfg.rc_target_bitrate) {
            cfg.rc_target_bitrate = (unsigned)kbps;
            vpx_codec_enc_config_set(&encoder, &cfg);
        }
        gint64 now_us = g_get_monotonic_time();
        gint64 elapsed = (now_us - start_us) * 9 / 100;
        guint32 rtp_time = rtp_base + (guint32)elapsed;
        vpx_image_t image;
        if (ready && vpx_img_wrap(&image, VPX_IMG_FMT_I420, (unsigned)w,
                                  (unsigned)h, 1, frame)) {
            vpx_enc_frame_flags_t flags =
                g_atomic_int_compare_and_exchange(&v->force_key, 1, 0)
                    ? VPX_EFLAG_FORCE_KF : 0;
            unsigned long duration = last_frame_us
                ? (unsigned long)((now_us - last_frame_us) * 9 / 100) : 3000;
            last_frame_us = now_us;
            if (vpx_codec_encode(&encoder, &image, elapsed, MAX(duration, 1ul),
                                 flags, VPX_DL_REALTIME) == VPX_CODEC_OK) {
                vpx_codec_iter_t iter = NULL;
                const vpx_codec_cx_pkt_t *pkt;
                while ((pkt = vpx_codec_get_cx_data(&encoder, &iter))) {
                    if (pkt->kind != VPX_CODEC_CX_FRAME_PKT) continue;
                    const guint8 *body = pkt->data.frame.buf;
                    gsize left = pkt->data.frame.sz;
                    gboolean first = TRUE;
                    picture = (guint16)((picture + 1) & 0x7fff);
                    while (left > 0) {
                        gsize chunk = MIN(left, (gsize)NS_RTC_VIDEO_PAYLOAD);
                        guint8 packet[NS_RTC_VIDEO_PACKET];
                        packet[0] = 0x80;
                        packet[1] = (guint8)(pt | (chunk == left ? 0x80 : 0));
                        packet[2] = (guint8)(seq >> 8);
                        packet[3] = (guint8)seq;
                        ns_rtc_put32(packet + 4, rtp_time);
                        ns_rtc_put32(packet + 8, ssrc);
                        packet[12] = (guint8)(0x80 | (first ? 0x10 : 0));
                        packet[13] = 0x80;
                        packet[14] = (guint8)(0x80 | (picture >> 8));
                        packet[15] = (guint8)picture;
                        memcpy(packet + 16, body, chunk);
                        rtcSendMessage(track, (const char *)packet, (int)(16 + chunk));
                        seq++;
                        packets++;
                        octets += (guint32)chunk;
                        body += chunk;
                        left -= chunk;
                        first = FALSE;
                        g_atomic_int_inc(&v->packets_sent);
                        g_atomic_int_add(&v->bytes_sent, (gint)chunk);
                    }
                    g_atomic_int_inc(&v->frames_encoded);
                    if (pkt->data.frame.flags & VPX_FRAME_IS_KEY)
                        g_atomic_int_inc(&v->key_frames_encoded);
                }
                g_atomic_int_set(&v->width_sent, w);
                g_atomic_int_set(&v->height_sent, h);
            }
        }
        if (now_us - last_report_us > NS_RTC_VIDEO_REPORT_US) {
            last_report_us = now_us;
            ns_rtc_video_send_report(v, track, ssrc, rtp_time, packets, octets);
        }
        g_free(frame);
        g_mutex_lock(&v->lock);
    }
    g_mutex_unlock(&v->lock);
    if (ready) vpx_codec_destroy(&encoder);
    return NULL;
}

void
ns_rtc_video_send(ns_rtc_video *v, gboolean on, int track, guint32 ssrc,
                  int payload_type)
{
    if (!v) return;
    g_mutex_lock(&v->lock);
    if (on && (!v->send_on || v->send_track != track || v->send_ssrc != ssrc ||
               v->send_pt != payload_type)) {
        v->send_track = track;
        v->send_ssrc = ssrc;
        v->send_pt = payload_type;
        v->send_on = TRUE;
        g_atomic_int_set(&v->force_key, 1);
        if (!v->thread)
            v->thread = g_thread_new("rtc-video", ns_rtc_video_send_thread, v);
        if (!v->capture) {
            v->capture = g_timeout_source_new(NS_RTC_VIDEO_FRAME_MS);
            g_source_set_callback(v->capture, ns_rtc_video_capture, v, NULL);
            g_source_attach(v->capture, g_main_context_get_thread_default());
        }
    } else if (!on && v->send_on) {
        v->send_on = FALSE;
        if (v->capture) {
            g_source_destroy(v->capture);
            g_source_unref(v->capture);
            v->capture = NULL;
        }
        g_clear_pointer(&v->pending, g_free);
    }
    g_mutex_unlock(&v->lock);
}

void
ns_rtc_video_stop(ns_rtc_video *v)
{
    if (!v) return;
    ns_rtc_video_send(v, FALSE, 0, 0, 0);
    g_mutex_lock(&v->lock);
    v->quit = TRUE;
    g_cond_signal(&v->cond);
    GThread *thread = v->thread;
    v->thread = NULL;
    for (guint i = 0; i < v->sinks->len; i++)
        ((ns_rtc_video_sink *)g_ptr_array_index(v->sinks, i))->track = -1;
    g_mutex_unlock(&v->lock);
    if (thread) g_thread_join(thread);
}

void
ns_rtc_video_free(ns_rtc_video *v)
{
    if (!v) return;
    ns_rtc_video_stop(v);
    g_ptr_array_free(v->sinks, TRUE);
    g_free(v->pending);
    g_cond_clear(&v->cond);
    g_mutex_clear(&v->lock);
    g_free(v);
}

void
ns_rtc_video_stats_get(ns_rtc_video *v, ns_rtc_video_stats *out)
{
    memset(out, 0, sizeof *out);
    if (!v) return;
    out->ssrc_received = (guint)g_atomic_int_get(&v->ssrc_received);
    out->packets_received = (guint)g_atomic_int_get(&v->packets_received);
    out->bytes_received = (guint)g_atomic_int_get(&v->bytes_received);
    out->frames_decoded = (guint)g_atomic_int_get(&v->frames_decoded);
    out->key_frames_decoded = (guint)g_atomic_int_get(&v->key_frames_decoded);
    out->packets_lost = (guint)g_atomic_int_get(&v->packets_lost);
    out->pli_sent = (guint)g_atomic_int_get(&v->pli_sent);
    out->width_received = g_atomic_int_get(&v->width_received);
    out->height_received = g_atomic_int_get(&v->height_received);
    out->packets_sent = (guint)g_atomic_int_get(&v->packets_sent);
    out->bytes_sent = (guint)g_atomic_int_get(&v->bytes_sent);
    out->frames_encoded = (guint)g_atomic_int_get(&v->frames_encoded);
    out->key_frames_encoded = (guint)g_atomic_int_get(&v->key_frames_encoded);
    out->pli_received = (guint)g_atomic_int_get(&v->pli_received);
    out->width_sent = g_atomic_int_get(&v->width_sent);
    out->height_sent = g_atomic_int_get(&v->height_sent);
}

#else

ns_rtc_video *ns_rtc_video_new(void) { return NULL; }
void ns_rtc_video_stop(ns_rtc_video *v) { (void)v; }
void ns_rtc_video_free(ns_rtc_video *v) { (void)v; }

gboolean
ns_rtc_video_rtp(ns_rtc_video *v, const guint8 *data, int size)
{
    (void)v; (void)data; (void)size;
    return FALSE;
}

void
ns_rtc_video_rtcp(ns_rtc_video *v, const guint8 *data, int size)
{
    (void)v; (void)data; (void)size;
}

const char *
ns_rtc_video_receive(ns_rtc_video *v, const char *mid, int payload_type,
                     const guint32 *ssrcs, int n_ssrcs, int track, int mid_ext)
{
    (void)v; (void)mid; (void)payload_type; (void)ssrcs; (void)n_ssrcs;
    (void)track; (void)mid_ext;
    return NULL;
}

void
ns_rtc_video_send(ns_rtc_video *v, gboolean on, int track, guint32 ssrc,
                  int payload_type)
{
    (void)v; (void)on; (void)track; (void)ssrc; (void)payload_type;
}

void
ns_rtc_video_stats_get(ns_rtc_video *v, ns_rtc_video_stats *out)
{
    (void)v;
    memset(out, 0, sizeof *out);
}

ns_texture *
ns_rtc_video_frame(const char *token, guint *serial)
{
    (void)token; (void)serial;
    return NULL;
}

#endif
