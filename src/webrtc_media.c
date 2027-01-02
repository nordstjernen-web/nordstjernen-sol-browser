/* Nordstjernen — WebRTC media: Opus audio over RTP, captured and played through SDL. */

#include "webrtc_media.h"

#include <string.h>

#if defined(NS_HAVE_SDL)

#include <math.h>
#include <opus.h>
#include <rtc/rtc.h>

#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>

#include "mic.h"

#define NS_RTC_AUDIO_RATE 48000
#define NS_RTC_AUDIO_FRAME 960
#define NS_RTC_AUDIO_MAX_FRAME 5760
#define NS_RTC_AUDIO_STREAMS 16
#define NS_RTC_AUDIO_IDLE_US (5 * G_USEC_PER_SEC)
#define NS_RTC_AUDIO_QUEUE_MAX_MS 400
#define NS_RTC_AUDIO_PREBUFFER_MS 60
#define NS_RTC_RTP_HEADER 12
#define NS_RTC_PACKET_MAX 1500

typedef struct {
    SDL_AudioStream *(SDLCALL *open_stream)(SDL_AudioDeviceID devid,
                                            const SDL_AudioSpec *spec,
                                            SDL_AudioStreamCallback callback,
                                            void *userdata);
    bool (SDLCALL *resume)(SDL_AudioStream *stream);
    void (SDLCALL *destroy)(SDL_AudioStream *stream);
    bool (SDLCALL *put)(SDL_AudioStream *stream, const void *buf, int len);
    int (SDLCALL *queued)(SDL_AudioStream *stream);
    bool (SDLCALL *clear)(SDL_AudioStream *stream);
} ns_rtc_sdl;

typedef struct ns_rtc_audio_in {
    guint32          ssrc;
    OpusDecoder     *decoder;
    SDL_AudioStream *out;
    gint64           last_us;
    guint16          last_seq;
    gboolean         started;
} ns_rtc_audio_in;

struct ns_rtc_media {
    GMutex      lock;
    GHashTable *audio_in;
    int         recv_pt;
    gboolean    playing;

    GThread    *send_thread;
    gint        send_quit;
    gint        send_on;
    int         send_track;
    guint32     send_ssrc;
    int         send_pt;
    int         send_level_ext;
    char        cname[32];

    gint        recv_ssrc;
    gint        recv_packets;
    gint        recv_bytes;
    gint        recv_level;
    gint        send_packets;
    gint        send_bytes;
    gint        send_level;
};

static ns_rtc_sdl g_rtc_sdl;
static int g_rtc_sdl_state;

static gboolean
ns_rtc_sdl_ready(void)
{
    static GMutex lock;
    g_mutex_lock(&lock);
    if (!g_rtc_sdl_state) {
        const struct { const char *name; gpointer *slot; } syms[] = {
            { "SDL_OpenAudioDeviceStream", (gpointer *)&g_rtc_sdl.open_stream },
            { "SDL_ResumeAudioStreamDevice", (gpointer *)&g_rtc_sdl.resume },
            { "SDL_DestroyAudioStream", (gpointer *)&g_rtc_sdl.destroy },
            { "SDL_PutAudioStreamData", (gpointer *)&g_rtc_sdl.put },
            { "SDL_GetAudioStreamQueued", (gpointer *)&g_rtc_sdl.queued },
            { "SDL_ClearAudioStream", (gpointer *)&g_rtc_sdl.clear },
        };
        g_rtc_sdl_state = ns_mic_audio_ready() ? 1 : -1;
        for (gsize i = 0; g_rtc_sdl_state > 0 && i < G_N_ELEMENTS(syms); i++) {
            *syms[i].slot = ns_mic_sdl_symbol(syms[i].name);
            if (!*syms[i].slot) g_rtc_sdl_state = -1;
        }
    }
    gboolean ready = g_rtc_sdl_state > 0;
    g_mutex_unlock(&lock);
    return ready;
}

static void
ns_rtc_audio_in_free(gpointer data)
{
    ns_rtc_audio_in *in = data;
    if (in->out) g_rtc_sdl.destroy(in->out);
    if (in->decoder) opus_decoder_destroy(in->decoder);
    g_free(in);
}

ns_rtc_media *
ns_rtc_media_new(void)
{
    ns_rtc_media *m = g_new0(ns_rtc_media, 1);
    g_mutex_init(&m->lock);
    m->audio_in = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL,
                                        ns_rtc_audio_in_free);
    m->recv_pt = -1;
    g_snprintf(m->cname, sizeof m->cname, "%08x%08x", g_random_int(),
               g_random_int());
    return m;
}

void
ns_rtc_media_stop(ns_rtc_media *m)
{
    if (!m || !m->send_thread) return;
    g_atomic_int_set(&m->send_quit, 1);
    g_thread_join(m->send_thread);
    m->send_thread = NULL;
    g_atomic_int_set(&m->send_quit, 0);
    g_atomic_int_set(&m->send_on, 0);
}

void
ns_rtc_media_free(ns_rtc_media *m)
{
    if (!m) return;
    ns_rtc_media_stop(m);
    g_hash_table_destroy(m->audio_in);
    g_mutex_clear(&m->lock);
    g_free(m);
}

void
ns_rtc_media_receive_audio(ns_rtc_media *m, int payload_type)
{
    g_mutex_lock(&m->lock);
    m->recv_pt = payload_type;
    g_mutex_unlock(&m->lock);
}

void
ns_rtc_media_play_audio(ns_rtc_media *m, gboolean playing)
{
    g_mutex_lock(&m->lock);
    m->playing = playing;
    if (!playing) g_hash_table_remove_all(m->audio_in);
    g_mutex_unlock(&m->lock);
}

static gboolean
ns_rtc_audio_in_make_room(ns_rtc_media *m, gint64 now)
{
    if (g_hash_table_size(m->audio_in) < NS_RTC_AUDIO_STREAMS) return TRUE;
    ns_rtc_audio_in *oldest = NULL;
    GHashTableIter iter;
    gpointer value;
    g_hash_table_iter_init(&iter, m->audio_in);
    while (g_hash_table_iter_next(&iter, NULL, &value)) {
        ns_rtc_audio_in *in = value;
        if (!oldest || in->last_us < oldest->last_us) oldest = in;
    }
    if (now - oldest->last_us < NS_RTC_AUDIO_IDLE_US) return FALSE;
    g_hash_table_remove(m->audio_in, GUINT_TO_POINTER(oldest->ssrc));
    return TRUE;
}

static ns_rtc_audio_in *
ns_rtc_audio_in_for(ns_rtc_media *m, guint32 ssrc)
{
    gint64 now = g_get_monotonic_time();
    ns_rtc_audio_in *in = g_hash_table_lookup(m->audio_in,
                                              GUINT_TO_POINTER(ssrc));
    if (in) {
        in->last_us = now;
        return in;
    }
    if (!ns_rtc_sdl_ready() || !ns_rtc_audio_in_make_room(m, now)) return NULL;
    int err = 0;
    OpusDecoder *decoder = opus_decoder_create(NS_RTC_AUDIO_RATE, 2, &err);
    if (!decoder) return NULL;
    SDL_AudioSpec spec = { SDL_AUDIO_F32, 2, NS_RTC_AUDIO_RATE };
    SDL_AudioStream *out = g_rtc_sdl.open_stream(
        SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (!out) {
        opus_decoder_destroy(decoder);
        return NULL;
    }
    g_rtc_sdl.resume(out);
    in = g_new0(ns_rtc_audio_in, 1);
    in->ssrc = ssrc;
    in->decoder = decoder;
    in->out = out;
    in->last_us = now;
    g_hash_table_insert(m->audio_in, GUINT_TO_POINTER(ssrc), in);
    return in;
}

static void
ns_rtc_audio_in_emit(ns_rtc_audio_in *in, const float *pcm, int frames)
{
    const int frame_bytes = (int)sizeof(float) * 2;
    int queued = g_rtc_sdl.queued(in->out);
    if (queued > NS_RTC_AUDIO_RATE / 1000 * NS_RTC_AUDIO_QUEUE_MAX_MS * frame_bytes) {
        g_rtc_sdl.clear(in->out);
        queued = 0;
    }
    if (queued <= 0) {
        static const float silence[NS_RTC_AUDIO_RATE / 1000 *
                                   NS_RTC_AUDIO_PREBUFFER_MS * 2];
        g_rtc_sdl.put(in->out, silence, (int)sizeof silence);
    }
    g_rtc_sdl.put(in->out, pcm, frames * frame_bytes);
}

static int
ns_rtc_audio_level(const float *pcm, int n)
{
    double sum = 0.0;
    for (int i = 0; i < n; i++) sum += (double)pcm[i] * (double)pcm[i];
    double rms = sqrt(sum / (double)n);
    if (rms < 1e-7) return 127;
    int level = (int)lround(-20.0 * log10(rms));
    return CLAMP(level, 0, 127);
}

static int
ns_rtc_audio_in_packet(ns_rtc_audio_in *in, guint16 seq, const guint8 *payload,
                       int len)
{
    float pcm[NS_RTC_AUDIO_MAX_FRAME * 2];
    if (in->started) {
        gint16 delta = (gint16)(seq - in->last_seq);
        if (delta <= 0) return -1;
        for (int lost = 1; lost < delta && lost <= 3; lost++) {
            int n = opus_decode_float(in->decoder, NULL, 0, pcm,
                                      NS_RTC_AUDIO_FRAME, 0);
            if (n > 0) ns_rtc_audio_in_emit(in, pcm, n);
        }
    }
    in->started = TRUE;
    in->last_seq = seq;
    int n = opus_decode_float(in->decoder, payload, len, pcm,
                              NS_RTC_AUDIO_MAX_FRAME, 0);
    if (n <= 0) return -1;
    ns_rtc_audio_in_emit(in, pcm, n);
    return ns_rtc_audio_level(pcm, n * 2);
}

gboolean
ns_rtc_media_incoming(ns_rtc_media *m, const guint8 *data, int size)
{
    if (size < NS_RTC_RTP_HEADER || (data[0] >> 6) != 2) return FALSE;
    if (data[1] >= 192 && data[1] <= 223) return TRUE;
    int pt = data[1] & 0x7f;
    int offset = NS_RTC_RTP_HEADER + (data[0] & 0x0f) * 4;
    if (offset > size) return TRUE;
    if (data[0] & 0x10) {
        if (offset + 4 > size) return TRUE;
        offset += 4 + ((data[offset + 2] << 8) | data[offset + 3]) * 4;
        if (offset > size) return TRUE;
    }
    int end = size;
    if (data[0] & 0x20) {
        int pad = data[size - 1];
        if (pad <= 0 || pad > end - offset) return TRUE;
        end -= pad;
    }
    if (end <= offset) return TRUE;
    guint16 seq = (guint16)((data[2] << 8) | data[3]);
    guint32 ssrc = ((guint32)data[8] << 24) | ((guint32)data[9] << 16) |
                   ((guint32)data[10] << 8) | data[11];
    g_mutex_lock(&m->lock);
    if (m->playing && pt == m->recv_pt) {
        ns_rtc_audio_in *in = ns_rtc_audio_in_for(m, ssrc);
        int level = in ? ns_rtc_audio_in_packet(in, seq, data + offset, end - offset)
                       : -1;
        if (level >= 0) {
            g_atomic_int_set(&m->recv_ssrc, (gint)ssrc);
            g_atomic_int_inc(&m->recv_packets);
            g_atomic_int_add(&m->recv_bytes, end - offset);
            g_atomic_int_set(&m->recv_level, level);
        }
    }
    g_mutex_unlock(&m->lock);
    return TRUE;
}

void
ns_rtc_put32(guint8 *p, guint32 v)
{
    p[0] = (guint8)(v >> 24);
    p[1] = (guint8)(v >> 16);
    p[2] = (guint8)(v >> 8);
    p[3] = (guint8)v;
}

static void
ns_rtc_send_report(ns_rtc_media *m, guint32 rtp_time, guint32 packets,
                   guint32 octets)
{
    guint8 buf[28 + 8 + sizeof m->cname + 4];
    gint64 now = g_get_real_time();
    guint32 ntp_sec = (guint32)(now / G_USEC_PER_SEC + G_GINT64_CONSTANT(2208988800));
    guint32 ntp_frac = (guint32)(((guint64)(now % G_USEC_PER_SEC) << 32) /
                                 G_USEC_PER_SEC);
    buf[0] = 0x80;
    buf[1] = 200;
    buf[2] = 0;
    buf[3] = 6;
    ns_rtc_put32(buf + 4, m->send_ssrc);
    ns_rtc_put32(buf + 8, ntp_sec);
    ns_rtc_put32(buf + 12, ntp_frac);
    ns_rtc_put32(buf + 16, rtp_time);
    ns_rtc_put32(buf + 20, packets);
    ns_rtc_put32(buf + 24, octets);
    int name_len = (int)strlen(m->cname);
    int chunk = 4 + 2 + name_len + 1;
    int padded = (chunk + 3) & ~3;
    guint8 *sdes = buf + 28;
    memset(sdes, 0, (gsize)(4 + padded));
    sdes[0] = 0x81;
    sdes[1] = 202;
    sdes[2] = 0;
    sdes[3] = (guint8)(padded / 4);
    ns_rtc_put32(sdes + 4, m->send_ssrc);
    sdes[8] = 1;
    sdes[9] = (guint8)name_len;
    memcpy(sdes + 10, m->cname, (gsize)name_len);
    rtcSendMessage(m->send_track, (const char *)buf, 28 + 4 + padded);
}

static gpointer
ns_rtc_send_audio_thread(gpointer data)
{
    ns_rtc_media *m = data;
    int err = 0;
    OpusEncoder *encoder = opus_encoder_create(NS_RTC_AUDIO_RATE, 1,
                                               OPUS_APPLICATION_VOIP, &err);
    if (!encoder) return NULL;
    opus_encoder_ctl(encoder, OPUS_SET_BITRATE(32000));
    opus_encoder_ctl(encoder, OPUS_SET_INBAND_FEC(1));
    opus_encoder_ctl(encoder, OPUS_SET_PACKET_LOSS_PERC(10));
    guint16 seq = (guint16)g_random_int();
    guint32 rtp_time = g_random_int();
    guint32 packets = 0, octets = 0;
    gint64 last_report = 0;
    guint cursor = ns_mic_cursor();
    gboolean first = TRUE;
    float pcm[NS_RTC_AUDIO_FRAME];
    while (!g_atomic_int_get(&m->send_quit)) {
        if (!g_atomic_int_get(&m->send_on)) {
            cursor = ns_mic_cursor();
            first = TRUE;
            g_usleep(10000);
            continue;
        }
        if (!ns_mic_read(&cursor, pcm, NS_RTC_AUDIO_FRAME)) {
            g_usleep(4000);
            continue;
        }
        guint8 packet[NS_RTC_PACKET_MAX];
        int header = NS_RTC_RTP_HEADER;
        int level = ns_rtc_audio_level(pcm, NS_RTC_AUDIO_FRAME);
        packet[0] = 0x80;
        packet[1] = (guint8)(m->send_pt | (first ? 0x80 : 0));
        packet[2] = (guint8)(seq >> 8);
        packet[3] = (guint8)seq;
        ns_rtc_put32(packet + 4, rtp_time);
        ns_rtc_put32(packet + 8, m->send_ssrc);
        if (m->send_level_ext > 0 && m->send_level_ext < 15) {
            packet[0] |= 0x10;
            packet[12] = 0xbe;
            packet[13] = 0xde;
            packet[14] = 0;
            packet[15] = 1;
            packet[16] = (guint8)(m->send_level_ext << 4);
            packet[17] = (guint8)((level < 60 ? 0x80 : 0) | level);
            packet[18] = 0;
            packet[19] = 0;
            header += 8;
        }
        int n = opus_encode_float(encoder, pcm, NS_RTC_AUDIO_FRAME,
                                  packet + header, NS_RTC_PACKET_MAX - header - 64);
        if (n > 0) {
            rtcSendMessage(m->send_track, (const char *)packet, header + n);
            packets++;
            octets += (guint32)n;
            first = FALSE;
            g_atomic_int_inc(&m->send_packets);
            g_atomic_int_add(&m->send_bytes, n);
            g_atomic_int_set(&m->send_level, level);
        }
        seq++;
        rtp_time += NS_RTC_AUDIO_FRAME;
        gint64 now = g_get_monotonic_time();
        if (now - last_report > 2 * G_USEC_PER_SEC) {
            ns_rtc_send_report(m, rtp_time, packets, octets);
            last_report = now;
        }
    }
    opus_encoder_destroy(encoder);
    return NULL;
}

void
ns_rtc_media_audio_stats(ns_rtc_media *m, ns_rtc_audio_stats *out)
{
    out->ssrc_received = (guint)g_atomic_int_get(&m->recv_ssrc);
    out->packets_received = (guint)g_atomic_int_get(&m->recv_packets);
    out->bytes_received = (guint)g_atomic_int_get(&m->recv_bytes);
    out->level_received = g_atomic_int_get(&m->recv_level);
    out->packets_sent = (guint)g_atomic_int_get(&m->send_packets);
    out->bytes_sent = (guint)g_atomic_int_get(&m->send_bytes);
    out->level_sent = g_atomic_int_get(&m->send_level);
}

void
ns_rtc_media_send_audio(ns_rtc_media *m, gboolean on, int track, guint32 ssrc,
                        int payload_type, int level_ext)
{
    if (!on) {
        g_atomic_int_set(&m->send_on, 0);
        return;
    }
    if (m->send_thread &&
        (m->send_track != track || m->send_ssrc != ssrc ||
         m->send_pt != payload_type || m->send_level_ext != level_ext))
        ns_rtc_media_stop(m);
    m->send_track = track;
    m->send_ssrc = ssrc;
    m->send_pt = payload_type & 0x7f;
    m->send_level_ext = level_ext;
    g_atomic_int_set(&m->send_on, 1);
    if (!m->send_thread)
        m->send_thread = g_thread_new("rtc-audio-send",
                                      ns_rtc_send_audio_thread, m);
}

#else

ns_rtc_media *ns_rtc_media_new(void) { return NULL; }
void ns_rtc_media_stop(ns_rtc_media *m) { (void)m; }
void ns_rtc_media_free(ns_rtc_media *m) { (void)m; }
gboolean ns_rtc_media_incoming(ns_rtc_media *m, const guint8 *data, int size) {
    (void)m; (void)data; (void)size;
    return FALSE;
}
void ns_rtc_media_receive_audio(ns_rtc_media *m, int payload_type) {
    (void)m; (void)payload_type;
}
void ns_rtc_media_audio_stats(ns_rtc_media *m, ns_rtc_audio_stats *out) {
    (void)m;
    memset(out, 0, sizeof *out);
}
void ns_rtc_media_play_audio(ns_rtc_media *m, gboolean playing) {
    (void)m; (void)playing;
}
void ns_rtc_media_send_audio(ns_rtc_media *m, gboolean on, int track, guint32 ssrc,
                             int payload_type, int level_ext) {
    (void)m; (void)on; (void)track; (void)ssrc; (void)payload_type; (void)level_ext;
}

#endif
