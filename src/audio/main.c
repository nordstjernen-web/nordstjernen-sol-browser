/* nordstjernen-audio: isolated MP3 / MPEG-1 audio playback helper driven over stdin/stdout. */
#define _GNU_SOURCE 1
#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <stddef.h>
#include <limits.h>
#include <unistd.h>
#include <sys/stat.h>
#include <time.h>
#include <errno.h>
#include <signal.h>
#include <curl/curl.h>
#include <glib.h>
#include <glib/gstdio.h>

#include "pl_mpeg.h"

#ifdef NS_HAVE_MINIMP3
#ifndef MINIMP3_FLOAT_OUTPUT
#define MINIMP3_FLOAT_OUTPUT
#endif
#include "minimp3.h"
#endif

#include "audio_output.h"
#include "stretch.h"

#ifdef NS_HAVE_LIBAV
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include "media_os.h"
#endif

#define NS_AUDIO_MAX_PLAYERS 128
#define NS_AUDIO_MAX_SECONDS (24 * 3600)
/* A streamed (container) player keeps only this much decoded audio behind
 * the play cursor; once twice as much has piled up it is dropped from the
 * front, so long videos do not grow the helper by ~21 MB per minute. */
#define NS_AUDIO_KEEP_BEHIND ((size_t)g_dev_rate * 30u)
#define NS_AUDIO_MAX_BYTES   (256u * 1024u * 1024u)
#define NS_AUDIO_MAX_FLOATS  ((size_t)200u * 1024u * 1024u)
#define NS_AUDIO_SPEED_FRAMES 512
#define NS_AUDIO_MIX_GAP_US   100000
#define NS_AUDIO_MAX_STREAMS 8
#define NS_AUDIO_STREAM_FRAMES ((size_t)g_dev_rate * 2u)
#define NS_AUDIO_STREAM_HIGH   ((size_t)g_dev_rate / 2u)
#define NS_AUDIO_STREAM_KEEP   ((size_t)g_dev_rate / 5u)

typedef struct {
    char    token[64];
    int     used;
    int     playing;
    int     loop;
    float  *pcm;
    /* frames and cursor are absolute frame indices from the start of the
     * decoded audio; pcm[0] holds frame base (base > 0 once a streamed
     * player has dropped audio it already played). */
    size_t  base;
    size_t  frames;
    size_t  pcm_cap;
    size_t  cursor;
    float   volume;
    double  speed;
    int     keep_pitch;
    double  cursor_part;
    ns_stretch *stretch;
    double  timeline_offset;
    double  seek_target;
    unsigned seek_serial;
    int     seek_pending;
    int     reached_end;
    int     incomplete;
    int     drained;
    char   *tmp_path;
    long    reload_size;
    Uint32  reload_ticks;
#ifdef NS_HAVE_LIBAV
    AVFormatContext *in_fmt;
    AVCodecContext  *in_dec;
    ns_os_adec      *in_os;
    SwrContext      *in_swr;
    AVPacket        *in_pkt;
    AVFrame         *in_frame;
    SDL_AudioStream *in_stream;
    int              in_sidx;
    int              in_rate;
    int              in_ch;
    int              in_sfmt;
    int64_t          in_known_size;
    double           in_origin;
    double           in_resume_target;
    int              in_resume_pending;
    size_t           in_discard_frames;
    char             in_path[PATH_MAX];
#endif
} ns_audio_player;

typedef struct {
    char             token[64];
    int              used;
    int              rate;
    int              channels;
    SDL_AudioStream *conv;
    float           *ring;
    size_t           rd;
    size_t           fill;
} ns_audio_stream;

static int               g_output_ok;
static int               g_dev_rate = NS_AUDIO_DEFAULT_RATE;
static gint64            g_mixed_us;
static ns_audio_stream   g_streams[NS_AUDIO_MAX_STREAMS];
static ns_audio_player   g_players[NS_AUDIO_MAX_PLAYERS];

#if defined(__GNUC__)
#define NS_AUDIO_PRINTF(a, b) __attribute__((format(printf, a, b)))
#else
#define NS_AUDIO_PRINTF(a, b)
#endif

static void emit(const char *fmt, ...) NS_AUDIO_PRINTF(1, 2);

static void
emit(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
    fflush(stdout);
}

void
ns_audio_set_metadata(void)
{
    SDL_SetAppMetadata("Nordstjernen Web Browser", NS_VERSION,
                       "org.nordstjernen.WebBrowser");
}

static void
audio_apply_pending_seek(ns_audio_player *p)
{
    if (!p || !p->seek_pending) return;
    size_t target = (size_t)(p->seek_target * g_dev_rate);
    p->cursor = target < p->frames ? target : p->frames;
    if (target <= p->frames) {
        p->seek_pending = 0;
        p->reached_end = 0;
    }
}

static ns_audio_player *
player_find(const char *token)
{
    for (int i = 0; i < NS_AUDIO_MAX_PLAYERS; i++)
        if (g_players[i].used && strcmp(g_players[i].token, token) == 0)
            return &g_players[i];
    return NULL;
}

static ns_audio_player *
player_alloc(const char *token)
{
    ns_audio_player *p = player_find(token);
    if (p) return p;
    for (int i = 0; i < NS_AUDIO_MAX_PLAYERS; i++) {
        if (!g_players[i].used) {
            memset(&g_players[i], 0, sizeof g_players[i]);
            g_players[i].used = 1;
            g_players[i].volume = 1.0f;
            g_players[i].speed = 1.0;
            g_players[i].keep_pitch = 1;
            snprintf(g_players[i].token, sizeof g_players[i].token, "%s", token);
            return &g_players[i];
        }
    }
    return NULL;
}

#ifdef NS_HAVE_LIBAV
static void
ain_close(ns_audio_player *p)
{
    if (p->in_stream) SDL_DestroyAudioStream(p->in_stream);
    if (p->in_swr) swr_free(&p->in_swr);
    if (p->in_frame) av_frame_free(&p->in_frame);
    if (p->in_pkt) av_packet_free(&p->in_pkt);
    if (p->in_dec) avcodec_free_context(&p->in_dec);
    if (p->in_os) ns_os_adec_free(p->in_os);
    p->in_os = NULL;
    if (p->in_fmt) avformat_close_input(&p->in_fmt);
    p->in_stream = NULL;
    p->in_sidx = -1;
    p->in_path[0] = '\0';
}
#endif

static void
player_release(ns_audio_player *p)
{
    if (!p || !p->used) return;
#ifdef NS_HAVE_LIBAV
    ain_close(p);
#endif
    char *tmp = p->tmp_path;
    free(p->pcm);
    ns_stretch_free(p->stretch);
    memset(p, 0, sizeof *p);
    if (tmp) {
        remove(tmp);
        free(tmp);
    }
}

static int
player_at_end(ns_audio_player *p)
{
    if (p->cursor < p->frames) return 0;
    if (p->loop && p->frames > 0 && p->base == 0) {
        p->cursor = 0;
        p->cursor_part = 0.0;
        return 0;
    }
    p->playing = 0;
    p->reached_end = 1;
    return 1;
}

static void
player_mix_plain(ns_audio_player *p, float *out, int nframes)
{
    p->cursor_part = 0.0;
    for (int f = 0; f < nframes; f++) {
        if (player_at_end(p)) return;
        if (p->cursor < p->base) p->cursor = p->base;
        size_t at = p->cursor - p->base;
        out[f * 2 + 0] += p->pcm[at * 2 + 0] * p->volume;
        out[f * 2 + 1] += p->pcm[at * 2 + 1] * p->volume;
        p->cursor++;
    }
}

static double
player_resample(const ns_audio_player *p, double cursor, float *out, int nframes)
{
    for (int f = 0; f < nframes; f++, cursor += p->speed) {
        size_t at = (size_t)cursor;
        float part = (float)(cursor - (double)at);
        if (at >= p->frames) at = p->frames - 1;
        size_t next = at + 1 < p->frames ? at + 1 : at;
        const float *a = p->pcm + (at - p->base) * 2;
        const float *b = p->pcm + (next - p->base) * 2;
        out[f * 2 + 0] = a[0] + (b[0] - a[0]) * part;
        out[f * 2 + 1] = a[1] + (b[1] - a[1]) * part;
    }
    return cursor;
}

static void
player_mix_speed(ns_audio_player *p, float *out, int nframes)
{
    static float part[NS_AUDIO_SPEED_FRAMES * 2];
    int audible = p->speed >= NS_STRETCH_MIN_RATE &&
                  p->speed <= NS_STRETCH_MAX_RATE;
    while (nframes > 0) {
        if (player_at_end(p)) return;
        if (p->cursor < p->base) p->cursor = p->base;
        int n = nframes < NS_AUDIO_SPEED_FRAMES ? nframes
                                                : NS_AUDIO_SPEED_FRAMES;
        double cursor = (double)p->cursor + p->cursor_part;
        if (!audible) {
            cursor += p->speed * n;
        } else if (p->keep_pitch && p->stretch) {
            ns_stretch_source src = { p->pcm, p->base, p->frames };
            cursor = ns_stretch_run(p->stretch, &src, g_dev_rate, cursor,
                                    p->speed, part, n);
        } else {
            cursor = player_resample(p, cursor, part, n);
        }
        for (int i = 0; audible && i < n * 2; i++)
            out[i] += part[i] * p->volume;
        p->cursor = (size_t)cursor;
        p->cursor_part = cursor - (double)p->cursor;
        out += n * 2;
        nframes -= n;
    }
}

static void
player_mix(ns_audio_player *p, float *out, int nframes)
{
    if (p->speed == 1.0 &&
        !ns_stretch_active(p->stretch, (double)p->cursor + p->cursor_part))
        player_mix_plain(p, out, nframes);
    else
        player_mix_speed(p, out, nframes);
}

void
ns_audio_mix(float *out, int nframes)
{
    memset(out, 0, (size_t)nframes * 2 * sizeof(float));

    for (int i = 0; i < NS_AUDIO_MAX_PLAYERS; i++) {
        ns_audio_player *p = &g_players[i];
        if (p->used && p->playing && p->pcm) player_mix(p, out, nframes);
    }

    for (int i = 0; i < NS_AUDIO_MAX_STREAMS; i++) {
        ns_audio_stream *st = &g_streams[i];
        if (!st->used || !st->ring) continue;
        size_t n = st->fill < (size_t)nframes ? st->fill : (size_t)nframes;
        for (size_t f = 0; f < n; f++) {
            size_t at = (st->rd + f) % NS_AUDIO_STREAM_FRAMES;
            out[f * 2 + 0] += st->ring[at * 2 + 0];
            out[f * 2 + 1] += st->ring[at * 2 + 1];
        }
        st->rd = (st->rd + n) % NS_AUDIO_STREAM_FRAMES;
        st->fill -= n;
    }

    int total = nframes * 2;
    for (int i = 0; i < total; i++) {
        if (out[i] > 1.0f) out[i] = 1.0f;
        else if (out[i] < -1.0f) out[i] = -1.0f;
    }
    g_mixed_us = g_get_monotonic_time();
}

typedef struct {
    char     token[64];
    double   heard;
    gint64   at_us;
    unsigned serial;
} ns_audio_position;

static ns_audio_position
player_position(const ns_audio_player *p, double delay)
{
    ns_audio_position pos = { .serial = p->seek_serial };
    memcpy(pos.token, p->token, sizeof pos.token);
    gint64 now = g_get_monotonic_time();
    pos.at_us = now - g_mixed_us < NS_AUDIO_MIX_GAP_US ? g_mixed_us : now;
    double mixed = p->seek_pending ? p->seek_target
                                   : (double)p->cursor / g_dev_rate;
    pos.heard = p->timeline_offset + mixed - delay * p->speed;
    return pos;
}

static void
emit_position(const ns_audio_position *pos)
{
    emit("pos %s %.4f %u %lld", pos->token, pos->heard, pos->serial,
         (long long)pos->at_us);
}

static void
announce_position(const char *token)
{
    double delay = ns_audio_output_delay();
    ns_audio_position pos;
    ns_audio_output_lock();
    ns_audio_player *p = player_find(token);
    int known = p && p->pcm && p->playing;
    if (known) pos = player_position(p, delay);
    ns_audio_output_unlock();
    if (known) emit_position(&pos);
}

int
ns_audio_rate_followable(int rate)
{
    static const int rates[] = { 44100, 48000, 88200, 96000, 176400, 192000 };
    for (size_t i = 0; i < sizeof rates / sizeof rates[0]; i++)
        if (rate == rates[i]) return 1;
    return 0;
}

static int
device_idle_except(const ns_audio_player *p)
{
    for (int i = 0; i < NS_AUDIO_MAX_PLAYERS; i++)
        if (g_players[i].used && &g_players[i] != p) return 0;
    for (int i = 0; i < NS_AUDIO_MAX_STREAMS; i++)
        if (g_streams[i].used) return 0;
    return 1;
}

static void
device_rate_follow(const ns_audio_player *p, int rate)
{
    if (rate == g_dev_rate || !ns_audio_rate_followable(rate)) return;
    if (!device_idle_except(p)) return;
    if (!ns_audio_output_set_rate(rate)) return;
    ns_audio_output_lock();
    g_dev_rate = rate;
    ns_audio_output_unlock();
    emit("rate %d", rate);
}

static SDL_AudioStream *
audio_converter_new(SDL_AudioFormat format, int channels, int rate)
{
    SDL_AudioSpec src = { format, channels, rate };
    SDL_AudioSpec dst = { SDL_AUDIO_F32, 2, g_dev_rate };
    return SDL_CreateAudioStream(&src, &dst);
}

static unsigned char *
read_file(const char *path, size_t *out_len)
{
    FILE *f = g_fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long n = ftell(f);
    if (n <= 0 || (size_t)n > NS_AUDIO_MAX_BYTES) { fclose(f); return NULL; }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    unsigned char *bytes = malloc((size_t)n);
    if (!bytes) { fclose(f); return NULL; }
    if (fread(bytes, 1, (size_t)n, f) != (size_t)n) {
        free(bytes); fclose(f); return NULL;
    }
    fclose(f);
    *out_len = (size_t)n;
    return bytes;
}

static int
bytes_are_mpeg1(const unsigned char *b, size_t n)
{
    return n >= 4 && b[0] == 0x00 && b[1] == 0x00 && b[2] == 0x01 &&
           (b[3] == 0xBA || b[3] == 0xB3);
}

static int
decode_mpeg(const unsigned char *bytes, size_t n,
            float **out_pcm, size_t *out_frames, int *out_rate, int *out_ch)
{
    plm_t *plm = plm_create_with_memory((uint8_t *)bytes, n, 0);
    if (!plm) return 0;
    plm_set_video_enabled(plm, 0);
    plm_set_audio_enabled(plm, 1);
    int rate = plm_get_samplerate(plm);
    if (plm_get_num_audio_streams(plm) < 1 || rate <= 0 || rate > 48000) {
        plm_destroy(plm);
        return 0;
    }

    size_t cap = (size_t)rate * 2u * 8u;
    size_t len = 0;
    float *pcm = malloc(cap * sizeof(float));
    if (!pcm) { plm_destroy(plm); return 0; }
    size_t max_floats = (size_t)rate * 2u * NS_AUDIO_MAX_SECONDS;
    if (max_floats > NS_AUDIO_MAX_FLOATS) max_floats = NS_AUDIO_MAX_FLOATS;
    plm_samples_t *s;
    while ((s = plm_decode_audio(plm)) != NULL) {
        size_t add = (size_t)s->count * 2u;
        if (len + add > cap) {
            while (len + add > cap) {
                if (cap > SIZE_MAX / (2u * sizeof(float))) {
                    free(pcm); plm_destroy(plm); return 0;
                }
                cap *= 2;
            }
            float *grown = realloc(pcm, cap * sizeof(float));
            if (!grown) { free(pcm); plm_destroy(plm); return 0; }
            pcm = grown;
        }
        memcpy(pcm + len, s->interleaved, add * sizeof(float));
        len += add;
        if (len >= max_floats) break;
    }
    plm_destroy(plm);
    if (len == 0) { free(pcm); return 0; }

    *out_pcm = pcm;
    *out_frames = len / 2;
    *out_rate = rate;
    *out_ch = 2;
    return 1;
}

#ifdef NS_HAVE_MINIMP3
static int
decode_mp3(const unsigned char *bytes, size_t n,
           float **out_pcm, size_t *out_frames, int *out_rate, int *out_ch)
{
    if (n > (size_t)INT_MAX) return 0;

    mp3dec_t dec;
    mp3dec_init(&dec);
    mp3dec_frame_info_t info;
    mp3d_sample_t frame[MINIMP3_MAX_SAMPLES_PER_FRAME];

    const uint8_t *p = bytes;
    int rem = (int)n;
    int rate = 0, ch = 0;
    size_t cap = 0, len = 0;
    float *pcm = NULL;
    size_t max_floats = 0;

    while (rem > 0) {
        int samples = mp3dec_decode_frame(&dec, p, rem, frame, &info);
        if (info.frame_bytes <= 0) break;
        if (samples > 0) {
            if (rate == 0) {
                rate = info.hz;
                ch = info.channels;
                if (rate <= 0 || ch < 1) { free(pcm); return 0; }
                max_floats = (size_t)rate * (size_t)ch * NS_AUDIO_MAX_SECONDS;
                if (max_floats > NS_AUDIO_MAX_FLOATS)
                    max_floats = NS_AUDIO_MAX_FLOATS;
            }
            if (info.channels == ch && info.hz == rate) {
                size_t add = (size_t)samples * (size_t)ch;
                if (len + add > cap) {
                    size_t want = cap ? cap : (size_t)rate * (size_t)ch;
                    while (len + add > want) {
                        if (want > SIZE_MAX / (2u * sizeof(float))) {
                            free(pcm); return 0;
                        }
                        want *= 2;
                    }
                    float *grown = realloc(pcm, want * sizeof(float));
                    if (!grown) { free(pcm); return 0; }
                    pcm = grown;
                    cap = want;
                }
                memcpy(pcm + len, frame, add * sizeof(float));
                len += add;
                if (len >= max_floats) break;
            }
        }
        p += info.frame_bytes;
        rem -= info.frame_bytes;
    }

    if (rate == 0 || len == 0) { free(pcm); return 0; }

    *out_pcm = pcm;
    *out_frames = len / (size_t)ch;
    *out_rate = rate;
    *out_ch = ch;
    return 1;
}
#endif

#ifdef NS_HAVE_LIBAV
static int
bytes_are_container(const unsigned char *b, size_t n)
{
    if (n >= 4 && b[0] == 0x1A && b[1] == 0x45 && b[2] == 0xDF && b[3] == 0xA3)
        return 1;
    if (n >= 4 && b[0] == 'O' && b[1] == 'g' && b[2] == 'g' && b[3] == 'S')
        return 1;
    if (n >= 8 && b[4] == 'f' && b[5] == 't' && b[6] == 'y' && b[7] == 'p')
        return 1;
    if (n >= 4 && memcmp(b, "fLaC", 4) == 0)
        return 1;
    if (n >= 12 && memcmp(b, "RIFF", 4) == 0 && memcmp(b + 8, "WAVE", 4) == 0)
        return 1;
    return 0;
}

#define AH_FORMAT_ALLOWLIST "matroska,webm,ogg,mov,mp4,m4a,flac,wav,aac,mp3"

static int
ah_refuse_io_open(AVFormatContext *s, AVIOContext **pb, const char *url,
                  int flags, AVDictionary **options)
{
    (void)s; (void)pb; (void)url; (void)flags; (void)options;
    return AVERROR(EPERM);
}

typedef struct { const unsigned char *data; size_t len; size_t pos; } ah_memsrc;

static int
ah_read(void *opaque, uint8_t *buf, int sz)
{
    ah_memsrc *m = opaque;
    size_t avail = m->len - m->pos;
    if (avail == 0) return AVERROR_EOF;
    if ((size_t)sz > avail) sz = (int)avail;
    memcpy(buf, m->data + m->pos, (size_t)sz);
    m->pos += (size_t)sz;
    return sz;
}

static int64_t
ah_seek(void *opaque, int64_t off, int whence)
{
    ah_memsrc *m = opaque;
    whence &= ~AVSEEK_FORCE;
    if (whence == AVSEEK_SIZE) return (int64_t)m->len;
    int64_t base = (whence == SEEK_CUR) ? (int64_t)m->pos
                 : (whence == SEEK_END) ? (int64_t)m->len : 0;
    if (off < -base || off > (int64_t)m->len - base) return -1;
    int64_t np = base + off;
    m->pos = (size_t)np;
    return np;
}

static ns_os_adec *
ah_os_aac_open(const AVCodecParameters *par)
{
    if (par->codec_id != AV_CODEC_ID_AAC || !par->extradata ||
        par->extradata_size <= 0 || getenv("NS_MEDIA_NO_OS_DECODER"))
        return NULL;
    return ns_os_adec_new_aac(par->extradata, (size_t)par->extradata_size,
                              par->sample_rate, par->ch_layout.nb_channels);
}

static int
pcm_buf_append(float **pcm, size_t *len, size_t *cap, const float *src,
               size_t count)
{
    if (*len + count > *cap) {
        size_t want = *cap ? *cap : 65536;
        while (*len + count > want) {
            if (want > SIZE_MAX / (2u * sizeof(float))) return 0;
            want *= 2;
        }
        float *grown = realloc(*pcm, want * sizeof(float));
        if (!grown) return 0;
        *pcm = grown;
        *cap = want;
    }
    memcpy(*pcm + *len, src, count * sizeof(float));
    *len += count;
    return 1;
}

static int
decode_os_aac(AVFormatContext *fmt, int sidx, ns_os_adec *dec,
              float **out_pcm, size_t *out_frames, int *out_rate, int *out_ch)
{
    AVPacket *pkt = av_packet_alloc();
    if (!pkt) return 0;
    float *pcm = NULL;
    size_t len = 0, cap = 0;
    int rate = 0, ch = 0, ok = 1, eof = 0;
    while (ok && !eof) {
        float *chunk = NULL;
        size_t frames = 0;
        int crate = 0, cch = 0;
        if (av_read_frame(fmt, pkt) < 0) {
            eof = 1;
            ns_os_adec_decode(dec, NULL, 0, &chunk, &frames, &crate, &cch);
        } else {
            if (pkt->stream_index == sidx)
                ns_os_adec_decode(dec, pkt->data, (size_t)pkt->size, &chunk,
                                  &frames, &crate, &cch);
            av_packet_unref(pkt);
        }
        if (chunk && frames) {
            if (!rate) { rate = crate; ch = cch; }
            if (crate == rate && cch == ch)
                ok = pcm_buf_append(&pcm, &len, &cap, chunk,
                                    frames * (size_t)ch);
            if ((size_t)rate * NS_AUDIO_MAX_SECONDS * (size_t)ch <= len ||
                len >= NS_AUDIO_MAX_FLOATS)
                eof = 1;
        }
        free(chunk);
    }
    av_packet_free(&pkt);
    if (!len || rate <= 0 || ch < 1 || ch > 8) {
        free(pcm);
        return 0;
    }
    *out_pcm = pcm;
    *out_frames = len / (size_t)ch;
    *out_rate = rate;
    *out_ch = ch;
    return 1;
}

static int
decode_libav(const unsigned char *bytes, size_t n,
             float **out_pcm, size_t *out_frames, int *out_rate, int *out_ch)
{
    av_log_set_level(AV_LOG_QUIET);
    ah_memsrc src = { bytes, n, 0 };
    int ret = 0;
    AVFormatContext *fmt = NULL;
    AVIOContext *avio = NULL;
    AVCodecContext *dec = NULL;
    ns_os_adec *osdec = NULL;
    SwrContext *swr = NULL;
    AVPacket *pkt = NULL;
    AVFrame *frame = NULL;
    const AVCodec *codec = NULL;
    float *pcm = NULL;
    size_t cap = 0, len = 0;
    int sidx = -1, rate = 0, ch = 0;
    enum AVSampleFormat sfmt = AV_SAMPLE_FMT_NONE;

    unsigned char *iobuf = av_malloc(32768);
    if (!iobuf) return 0;
    avio = avio_alloc_context(iobuf, 32768, 0, &src, ah_read, NULL, ah_seek);
    if (!avio) { av_free(iobuf); return 0; }

    fmt = avformat_alloc_context();
    if (!fmt) { av_freep(&avio->buffer); avio_context_free(&avio); return 0; }
    fmt->pb = avio;
    fmt->io_open = ah_refuse_io_open;
    AVDictionary *opts = NULL;
    av_dict_set(&opts, "format_whitelist", AH_FORMAT_ALLOWLIST, 0);
    int rc = avformat_open_input(&fmt, NULL, NULL, &opts);
    av_dict_free(&opts);
    if (rc < 0) {
        av_freep(&avio->buffer); avio_context_free(&avio); return 0;
    }
    if (avformat_find_stream_info(fmt, NULL) < 0) goto done;

    sidx = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
    if (sidx < 0) goto done;
    osdec = ah_os_aac_open(fmt->streams[sidx]->codecpar);
    if (osdec) {
        ret = decode_os_aac(fmt, sidx, osdec, out_pcm, out_frames, out_rate,
                            out_ch);
        goto done;
    }
    codec = avcodec_find_decoder(fmt->streams[sidx]->codecpar->codec_id);
    if (!codec) goto done;

    dec = avcodec_alloc_context3(codec);
    if (!dec) goto done;
    if (avcodec_parameters_to_context(dec, fmt->streams[sidx]->codecpar) < 0)
        goto done;
    if (avcodec_open2(dec, codec, NULL) < 0) goto done;

    rate = dec->sample_rate;
    ch = dec->ch_layout.nb_channels;
    sfmt = dec->sample_fmt;
    if (rate <= 0 || rate > 192000 || ch < 1 || ch > 8) goto done;

    swr = swr_alloc();
    if (!swr) goto done;
    av_opt_set_chlayout(swr, "in_chlayout", &dec->ch_layout, 0);
    av_opt_set_chlayout(swr, "out_chlayout", &dec->ch_layout, 0);
    av_opt_set_int(swr, "in_sample_rate", rate, 0);
    av_opt_set_int(swr, "out_sample_rate", rate, 0);
    av_opt_set_sample_fmt(swr, "in_sample_fmt", sfmt, 0);
    av_opt_set_sample_fmt(swr, "out_sample_fmt", AV_SAMPLE_FMT_FLT, 0);
    if (swr_init(swr) < 0) goto done;

    pkt = av_packet_alloc();
    frame = av_frame_alloc();
    if (!pkt || !frame) goto done;

    *out_rate = rate;
    *out_ch = ch;
    size_t max_floats = (size_t)rate * (size_t)ch * NS_AUDIO_MAX_SECONDS;
    if (max_floats > NS_AUDIO_MAX_FLOATS) max_floats = NS_AUDIO_MAX_FLOATS;
    int eof = 0, capped = 0;
    while (!eof && !capped) {
        int r = av_read_frame(fmt, pkt);
        if (r < 0) {
            avcodec_send_packet(dec, NULL);
            eof = 1;
        } else if (pkt->stream_index == sidx) {
            avcodec_send_packet(dec, pkt);
            av_packet_unref(pkt);
        } else {
            av_packet_unref(pkt);
            continue;
        }

        for (;;) {
            int rr = avcodec_receive_frame(dec, frame);
            if (rr == AVERROR(EAGAIN) || rr == AVERROR_EOF) break;
            if (rr < 0) goto done;
            if (frame->ch_layout.nb_channels != ch || frame->format != sfmt) {
                av_frame_unref(frame);
                continue;
            }

            int out_samples = swr_get_out_samples(swr, frame->nb_samples);
            if (out_samples < 0) { av_frame_unref(frame); goto done; }
            size_t add = (size_t)out_samples * (size_t)ch;
            if (len + add > cap) {
                size_t want = cap ? cap : (size_t)rate * (size_t)ch;
                while (len + add > want) {
                    if (want > SIZE_MAX / (2u * sizeof(float))) {
                        av_frame_unref(frame); goto done;
                    }
                    want *= 2;
                }
                float *grown = realloc(pcm, want * sizeof(float));
                if (!grown) { av_frame_unref(frame); goto done; }
                pcm = grown;
                cap = want;
            }
            uint8_t *dstp = (uint8_t *)(pcm + len);
            int got = swr_convert(swr, &dstp, out_samples,
                                  (const uint8_t **)frame->extended_data,
                                  frame->nb_samples);
            av_frame_unref(frame);
            if (got < 0) goto done;
            len += (size_t)got * (size_t)ch;
            if (len >= max_floats) { capped = 1; break; }
        }
    }

done:
    if (ret == 0 && pcm && len > 0) {
        *out_pcm = pcm;
        *out_frames = len / (size_t)ch;
        ret = 1;
    } else if (!ret) {
        free(pcm);
    }
    if (frame) av_frame_free(&frame);
    if (pkt) av_packet_free(&pkt);
    if (swr) swr_free(&swr);
    if (dec) avcodec_free_context(&dec);
    if (osdec) ns_os_adec_free(osdec);
    if (fmt) avformat_close_input(&fmt);
    if (avio) { av_freep(&avio->buffer); avio_context_free(&avio); }
    return ret;
}

static int64_t
file_size_of(const char *path)
{
    GStatBuf st;
    return g_stat(path, &st) == 0 ? (int64_t)st.st_size : -1;
}

static int
file_is_container(const char *path)
{
    unsigned char head[12];
    FILE *f = g_fopen(path, "rb");
    if (!f) return 0;
    size_t n = fread(head, 1, sizeof head, f);
    fclose(f);
    return bytes_are_container(head, n);
}

static int
pcm_append(ns_audio_player *p, const float *stereo, size_t nframes)
{
    if (!nframes) return 1;
    ns_audio_output_lock();
#ifdef NS_HAVE_LIBAV
    if (p->in_fmt && !p->loop && p->cursor <= p->frames &&
        p->cursor > p->base + 2 * NS_AUDIO_KEEP_BEHIND) {
        size_t drop = p->cursor - p->base - NS_AUDIO_KEEP_BEHIND;
        memmove(p->pcm, p->pcm + drop * 2,
                (p->frames - p->base - drop) * 2 * sizeof(float));
        p->base += drop;
    }
#endif
    size_t need = (p->frames - p->base + nframes) * 2;
    if (need > NS_AUDIO_MAX_FLOATS) {
        ns_audio_output_unlock();
        return 0;
    }
    if (need > p->pcm_cap) {
        size_t cap = p->pcm_cap ? p->pcm_cap : (size_t)g_dev_rate * 2u * 8u;
        while (cap < need) {
            if (cap > SIZE_MAX / 2) { cap = need; break; }
            cap *= 2;
        }
        float *grown = realloc(p->pcm, cap * sizeof(float));
        if (!grown) {
            ns_audio_output_unlock();
            return 0;
        }
        p->pcm = grown;
        p->pcm_cap = cap;
    }
    memcpy(p->pcm + (p->frames - p->base) * 2, stereo,
           nframes * 2 * sizeof(float));
    p->frames += nframes;
    ns_audio_output_unlock();
    return 1;
}

static void
ain_drain_stream(ns_audio_player *p)
{
    if (!p->in_stream) return;
    float buf[4096];
    for (;;) {
        int avail = SDL_GetAudioStreamAvailable(p->in_stream);
        if (avail < (int)(2 * sizeof(float))) break;
        int want = avail < (int)sizeof buf ? avail : (int)sizeof buf;
        want -= want % (int)(2 * sizeof(float));
        int got = SDL_GetAudioStreamData(p->in_stream, buf, want);
        if (got <= 0) break;
        size_t frames = (size_t)got / (2 * sizeof(float));
        float *ptr = buf;
        if (p->in_discard_frames) {
            size_t drop = p->in_discard_frames < frames
                        ? p->in_discard_frames : frames;
            p->in_discard_frames -= drop;
            ptr += drop * 2;
            frames -= drop;
        }
        if (frames && !pcm_append(p, ptr, frames))
            break;
    }
}

static int
ain_open_finish(ns_audio_player *p, const char *path)
{
    if (p->frames == 0 && p->base == 0)
        device_rate_follow(p, p->in_rate);
    p->in_pkt = av_packet_alloc();
    p->in_frame = av_frame_alloc();
    p->in_stream = audio_converter_new(SDL_AUDIO_F32, p->in_ch, p->in_rate);
    if (!p->in_pkt || !p->in_frame || !p->in_stream) { ain_close(p); return 0; }
    snprintf(p->in_path, sizeof p->in_path, "%s", path);
    p->in_known_size = file_size_of(path);
    return 1;
}

static void
ain_os_put(ns_audio_player *p, double pkt_time)
{
    float *pcm = NULL;
    size_t frames = 0;
    int rate = 0, ch = 0;
    ns_os_adec_decode(p->in_os, p->in_pkt->data, (size_t)p->in_pkt->size,
                      &pcm, &frames, &rate, &ch);
    if (!pcm || !frames || rate <= 0 || ch < 1 || ch > 8) {
        free(pcm);
        return;
    }
    if (p->in_resume_pending) {
        p->in_resume_pending = 0;
        double ahead = p->in_resume_target - pkt_time;
        p->in_discard_frames = ahead > 0
            ? (size_t)(ahead * g_dev_rate) : 0;
    }
    if (rate != p->in_rate || ch != p->in_ch) {
        ain_drain_stream(p);
        SDL_AudioStream *st = audio_converter_new(SDL_AUDIO_F32, ch, rate);
        if (!st) {
            free(pcm);
            return;
        }
        SDL_DestroyAudioStream(p->in_stream);
        p->in_stream = st;
        p->in_rate = rate;
        p->in_ch = ch;
    }
    SDL_PutAudioStreamData(p->in_stream, pcm,
                           (int)(frames * (size_t)ch * sizeof(float)));
    free(pcm);
    ain_drain_stream(p);
}

static int
ain_open(ns_audio_player *p, const char *path)
{
    ain_close(p);
    AVDictionary *opts = NULL;
    av_dict_set(&opts, "protocol_whitelist", "file", 0);
    av_dict_set(&opts, "format_whitelist", AH_FORMAT_ALLOWLIST, 0);
    int rc = avformat_open_input(&p->in_fmt, path, NULL, &opts);
    av_dict_free(&opts);
    if (rc < 0) return 0;
    if (avformat_find_stream_info(p->in_fmt, NULL) < 0) { ain_close(p); return 0; }
    p->in_sidx = av_find_best_stream(p->in_fmt, AVMEDIA_TYPE_AUDIO, -1, -1,
                                     NULL, 0);
    if (p->in_sidx < 0) { ain_close(p); return 0; }
    /* Media Source appends keep their absolute timestamps, so a file whose
     * first packet sits at 3562 s decodes into PCM frame 0. in_origin maps
     * PCM frames back to stream timestamps for seeking. */
    const AVStream *ast = p->in_fmt->streams[p->in_sidx];
    p->in_origin = 0.0;
    if (ast->start_time != AV_NOPTS_VALUE)
        p->in_origin = (double)ast->start_time * av_q2d(ast->time_base);
    else if (p->in_fmt->start_time != AV_NOPTS_VALUE)
        p->in_origin = (double)p->in_fmt->start_time / AV_TIME_BASE;
    if (!(p->in_origin > 0.0)) p->in_origin = 0.0;
    const AVCodecParameters *par = p->in_fmt->streams[p->in_sidx]->codecpar;
    p->in_os = ah_os_aac_open(par);
    if (p->in_os) {
        p->in_rate = par->sample_rate;
        p->in_ch = par->ch_layout.nb_channels;
        if (p->in_rate <= 0 || p->in_rate > 192000 ||
            p->in_ch < 1 || p->in_ch > 8) {
            ain_close(p);
            return 0;
        }
        return ain_open_finish(p, path);
    }
    const AVCodec *codec = avcodec_find_decoder(par->codec_id);
    if (!codec) { ain_close(p); return 0; }
    p->in_dec = avcodec_alloc_context3(codec);
    if (!p->in_dec ||
        avcodec_parameters_to_context(
            p->in_dec, p->in_fmt->streams[p->in_sidx]->codecpar) < 0 ||
        avcodec_open2(p->in_dec, codec, NULL) < 0) {
        ain_close(p);
        return 0;
    }
    p->in_rate = p->in_dec->sample_rate;
    p->in_ch = p->in_dec->ch_layout.nb_channels;
    p->in_sfmt = p->in_dec->sample_fmt;
    if (p->in_rate <= 0 || p->in_rate > 192000 ||
        p->in_ch < 1 || p->in_ch > 8) {
        ain_close(p);
        return 0;
    }
    p->in_swr = swr_alloc();
    if (!p->in_swr) { ain_close(p); return 0; }
    av_opt_set_chlayout(p->in_swr, "in_chlayout", &p->in_dec->ch_layout, 0);
    av_opt_set_chlayout(p->in_swr, "out_chlayout", &p->in_dec->ch_layout, 0);
    av_opt_set_int(p->in_swr, "in_sample_rate", p->in_rate, 0);
    av_opt_set_int(p->in_swr, "out_sample_rate", p->in_rate, 0);
    av_opt_set_sample_fmt(p->in_swr, "in_sample_fmt", p->in_sfmt, 0);
    av_opt_set_sample_fmt(p->in_swr, "out_sample_fmt", AV_SAMPLE_FMT_FLT, 0);
    if (swr_init(p->in_swr) < 0) { ain_close(p); return 0; }
    return ain_open_finish(p, path);
}

static int
ain_reopen_resume(ns_audio_player *p)
{
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s", p->in_path);
    ain_drain_stream(p);
    double origin = p->in_origin;
    double decoded_end = (double)p->frames / g_dev_rate;
    if (!ain_open(p, path)) return 0;
    p->in_origin = origin;
    if (decoded_end > 0.05) {
        decoded_end += origin;
        AVRational tb = p->in_fmt->streams[p->in_sidx]->time_base;
        int64_t ts = (int64_t)(decoded_end / av_q2d(tb));
        if (av_seek_frame(p->in_fmt, p->in_sidx, ts,
                          AVSEEK_FLAG_BACKWARD) >= 0) {
            if (p->in_os) ns_os_adec_flush(p->in_os);
            else avcodec_flush_buffers(p->in_dec);
            p->in_resume_target = decoded_end;
            p->in_resume_pending = 1;
        }
    }
    return 1;
}

static void
ain_pump(ns_audio_player *p)
{
    if (!p->in_fmt) return;
    int reopened = 0;
    for (;;) {
        int rr = av_read_frame(p->in_fmt, p->in_pkt);
        if (rr < 0) {
            if (!reopened && file_size_of(p->in_path) > p->in_known_size) {
                reopened = 1;
                if (ain_reopen_resume(p)) continue;
            }
            break;
        }
        if (p->in_pkt->stream_index != p->in_sidx) {
            av_packet_unref(p->in_pkt);
            continue;
        }
        if (p->in_os) {
            AVRational tb = p->in_fmt->streams[p->in_sidx]->time_base;
            double t = p->in_pkt->pts != AV_NOPTS_VALUE
                ? (double)p->in_pkt->pts * av_q2d(tb) : p->in_resume_target;
            ain_os_put(p, t);
            av_packet_unref(p->in_pkt);
            continue;
        }
        avcodec_send_packet(p->in_dec, p->in_pkt);
        av_packet_unref(p->in_pkt);
        while (avcodec_receive_frame(p->in_dec, p->in_frame) == 0) {
            if (p->in_resume_pending) {
                p->in_resume_pending = 0;
                AVRational tb = p->in_fmt->streams[p->in_sidx]->time_base;
                double t0 = p->in_frame->pts != AV_NOPTS_VALUE
                    ? (double)p->in_frame->pts * av_q2d(tb)
                    : p->in_resume_target;
                double ahead = p->in_resume_target - t0;
                p->in_discard_frames = ahead > 0
                    ? (size_t)(ahead * g_dev_rate) : 0;
            }
            if (p->in_frame->ch_layout.nb_channels != p->in_ch ||
                p->in_frame->format != p->in_sfmt) {
                av_frame_unref(p->in_frame);
                continue;
            }
            int out_samples = swr_get_out_samples(p->in_swr,
                                                  p->in_frame->nb_samples);
            if (out_samples > 0) {
                float *conv = malloc((size_t)out_samples * (size_t)p->in_ch *
                                     sizeof(float));
                if (conv) {
                    uint8_t *dstp = (uint8_t *)conv;
                    int got = swr_convert(
                        p->in_swr, &dstp, out_samples,
                        (const uint8_t **)p->in_frame->extended_data,
                        p->in_frame->nb_samples);
                    if (got > 0)
                        SDL_PutAudioStreamData(p->in_stream, conv,
                                               got * p->in_ch * (int)sizeof(float));
                    free(conv);
                }
            }
            av_frame_unref(p->in_frame);
            ain_drain_stream(p);
        }
    }
    ain_drain_stream(p);
}
#endif

static int
resample_to_device(const float *src, size_t src_frames, int src_rate, int src_ch,
                   float **out_pcm, size_t *out_frames)
{
    if (src_ch < 1 || src_rate <= 0 || src_frames == 0) return 0;
    size_t src_bytes = src_frames * (size_t)src_ch * sizeof(float);
    if (src_bytes > (size_t)INT_MAX) return 0;

    SDL_AudioStream *st = audio_converter_new(SDL_AUDIO_F32, src_ch, src_rate);
    if (!st) return 0;
    if (!SDL_PutAudioStreamData(st, src, (int)src_bytes)) {
        SDL_DestroyAudioStream(st); return 0;
    }
    SDL_FlushAudioStream(st);
    int avail = SDL_GetAudioStreamAvailable(st);
    if (avail <= 0) { SDL_DestroyAudioStream(st); return 0; }
    float *buf = malloc((size_t)avail);
    if (!buf) { SDL_DestroyAudioStream(st); return 0; }
    int got = SDL_GetAudioStreamData(st, buf, avail);
    SDL_DestroyAudioStream(st);
    if (got <= 0) { free(buf); return 0; }

    *out_pcm = buf;
    *out_frames = (size_t)got / (2 * sizeof(float));
    return 1;
}

static int
load_audio(ns_audio_player *p, const char *path)
{
    size_t n = 0;
    unsigned char *bytes = read_file(path, &n);
    if (!bytes) return 0;

    float *src = NULL;
    size_t src_frames = 0;
    int src_rate = 0, src_ch = 0;
    int ok = 0;
    if (bytes_are_mpeg1(bytes, n))
        ok = decode_mpeg(bytes, n, &src, &src_frames, &src_rate, &src_ch);
#ifdef NS_HAVE_LIBAV
    else if (bytes_are_container(bytes, n))
        ok = decode_libav(bytes, n, &src, &src_frames, &src_rate, &src_ch);
#endif
#ifdef NS_HAVE_MINIMP3
    if (!ok)
        ok = decode_mp3(bytes, n, &src, &src_frames, &src_rate, &src_ch);
#endif
#ifdef NS_HAVE_LIBAV
    if (!ok)
        ok = decode_libav(bytes, n, &src, &src_frames, &src_rate, &src_ch);
#endif
    free(bytes);
    if (!ok) return 0;

    device_rate_follow(p, src_rate);
    float *dev = NULL;
    size_t dev_frames = 0;
    ok = resample_to_device(src, src_frames, src_rate, src_ch, &dev, &dev_frames);
    free(src);
    if (!ok) return 0;

    ns_audio_output_lock();
    p->pcm = dev;
    p->base = 0;
    p->frames = dev_frames;
    p->pcm_cap = dev_frames * 2;
    p->cursor = 0;
    p->reached_end = 0;
    p->playing = 0;
    ns_audio_output_unlock();
    return 1;
}

typedef struct {
    FILE   *file;
    size_t  len;
} ns_audio_download;

static size_t
curl_write_cb(char *ptr, size_t size, size_t nmemb, void *userdata)
{
    ns_audio_download *d = userdata;
    if (!d || !d->file) return 0;
    if (size != 0 && nmemb > SIZE_MAX / size) return 0;
    size_t bytes = size * nmemb;
    if (d->len > NS_AUDIO_MAX_BYTES) return 0;
    if (bytes > NS_AUDIO_MAX_BYTES - d->len) return 0;
    size_t wrote = fwrite(ptr, 1, bytes, d->file);
    if (wrote != bytes) return wrote;
    d->len += wrote;
    return wrote;
}

static const char *
audio_tmp_dir(void)
{
    static char *dir;
    if (!dir) {
        dir = g_build_filename(g_get_user_cache_dir(), "nordstjernen",
                               "audio-tmp", NULL);
        g_mkdir_with_parents(dir, 0700);
        g_chmod(dir, 0700);
    }
    return dir;
}

static char *
write_temp_from_url(const char *url)
{
    char tmpl[PATH_MAX];
    snprintf(tmpl, sizeof tmpl, "%s" G_DIR_SEPARATOR_S "nsaudio-XXXXXX",
             audio_tmp_dir());
    int fd = g_mkstemp(tmpl);
    if (fd < 0) return NULL;
    FILE *f = fdopen(fd, "wb");
    if (!f) { close(fd); g_remove(tmpl); return NULL; }

    int ok = 0;
    CURL *c = curl_easy_init();
    if (c) {
        ns_audio_download dl = { f, 0 };
        curl_easy_setopt(c, CURLOPT_URL, url);
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, curl_write_cb);
        curl_easy_setopt(c, CURLOPT_WRITEDATA, &dl);
        curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(c, CURLOPT_MAXREDIRS, 8L);
        curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "http,https");
        curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR,
                         strncmp(url, "https://", 8) == 0 ? "https"
                                                          : "http,https");
        curl_easy_setopt(c, CURLOPT_MAXFILESIZE_LARGE,
                         (curl_off_t)NS_AUDIO_MAX_BYTES);
        curl_easy_setopt(c, CURLOPT_TIMEOUT, 30L);
        curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
        curl_easy_setopt(c, CURLOPT_USERAGENT, "Nordstjernen-Audio");
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
#ifdef _WIN32
        curl_easy_setopt(c, CURLOPT_SSL_OPTIONS, (long)CURLSSLOPT_NATIVE_CA);
#endif
        const char *ca = getenv("CURL_CA_BUNDLE");
        if (!ca || !*ca) ca = getenv("SSL_CERT_FILE");
        if (ca && *ca)
            curl_easy_setopt(c, CURLOPT_CAINFO, ca);
        ok = curl_easy_perform(c) == CURLE_OK;
        curl_easy_cleanup(c);
    }
    fclose(f);
    if (!ok) { g_remove(tmpl); return NULL; }
    return strdup(tmpl);
}

static const char *
local_path_for(const char *url, char **tmp_out)
{
    *tmp_out = NULL;
    if (strncmp(url, "file://", 7) == 0) {
        const char *p = url + 7;
        if (strncmp(p, "localhost", 9) == 0) p += 9;
        return p;
    }
    if (strncmp(url, "http://", 7) == 0 || strncmp(url, "https://", 8) == 0 ||
        strncmp(url, "data:", 5) == 0) {
        char *t = write_temp_from_url(url);
        if (!t) return NULL;
        *tmp_out = t;
        return t;
    }
    return NULL;
}

#ifdef NS_HAVE_LIBAV
static void
resume_if_grown(ns_audio_player *p)
{
    ns_audio_output_lock();
    audio_apply_pending_seek(p);
    if (p->reached_end && p->cursor < p->frames) {
        p->reached_end = 0;
        p->playing = 1;
    }
    ns_audio_output_unlock();
}
#endif

static void
cmd_open(const char *token, const char *url)
{
    ns_audio_player *p = player_alloc(token);
    if (!p) { emit("error %s too-many-players", token); return; }
    ns_audio_output_lock();
    player_release(p);
    ns_audio_output_unlock();
    p = player_alloc(token);

    if (!g_output_ok) {
        emit("error %s no-audio-device", token);
        return;
    }

    char *tmp = NULL;
    const char *path = local_path_for(url, &tmp);
    if (!path) { emit("error %s fetch-failed", token); return; }
    p->tmp_path = tmp;

#ifdef NS_HAVE_LIBAV
    if (file_is_container(path) && ain_open(p, path)) {
        ain_pump(p);
        emit("meta %s %.3f", token,
             (double)p->frames / g_dev_rate);
        return;
    }
#endif

    if (!load_audio(p, path)) {
        emit("error %s decode-failed", token);
        ns_audio_output_lock();
        player_release(p);
        ns_audio_output_unlock();
        return;
    }

    double len = (double)p->frames / g_dev_rate;
    emit("meta %s %.3f", token, len);
}

static void
cmd_reload(const char *token, const char *url)
{
    ns_audio_player *p = player_find(token);
    if (!p) { cmd_open(token, url); return; }

    char *tmp = NULL;
    const char *path = local_path_for(url, &tmp);
    if (!path) { emit("error %s fetch-failed", token); free(tmp); return; }

#ifdef NS_HAVE_LIBAV
    if (p->in_fmt && strcmp(path, p->in_path) == 0) {
        if (tmp) { g_unlink(tmp); free(tmp); }
        size_t before = p->frames;
        ain_pump(p);
        if (p->frames != before) {
            resume_if_grown(p);
            emit("meta %s %.3f", token,
                 (double)p->frames / g_dev_rate);
        }
        return;
    }
    if (file_is_container(path)) {
        ns_audio_player fresh;
        memset(&fresh, 0, sizeof fresh);
        if (!ain_open(&fresh, path)) {
            emit("error %s decode-failed", token);
            if (tmp) { g_unlink(tmp); free(tmp); }
            return;
        }
        ain_pump(&fresh);
        ns_audio_output_lock();
        float *old_pcm = p->pcm;
        char *old_tmp = p->tmp_path;
        ain_close(p);
        p->in_fmt = fresh.in_fmt;
        p->in_dec = fresh.in_dec;
        p->in_os = fresh.in_os;
        p->in_swr = fresh.in_swr;
        p->in_pkt = fresh.in_pkt;
        p->in_frame = fresh.in_frame;
        p->in_stream = fresh.in_stream;
        p->in_sidx = fresh.in_sidx;
        p->in_rate = fresh.in_rate;
        p->in_ch = fresh.in_ch;
        p->in_sfmt = fresh.in_sfmt;
        p->in_known_size = fresh.in_known_size;
        memcpy(p->in_path, fresh.in_path, sizeof p->in_path);
        p->in_origin = fresh.in_origin;
        p->pcm = fresh.pcm;
        p->base = 0;
        p->frames = fresh.frames;
        p->pcm_cap = fresh.pcm_cap;
        if (p->seek_pending) audio_apply_pending_seek(p);
        else if (p->cursor > p->frames) p->cursor = p->frames;
        if (p->reached_end && p->cursor < p->frames) {
            p->reached_end = 0;
            p->playing = 1;
        }
        p->tmp_path = tmp;
        ns_audio_output_unlock();
        free(old_pcm);
        if (old_tmp) { g_unlink(old_tmp); free(old_tmp); }
        emit("meta %s %.3f", token,
             (double)p->frames / g_dev_rate);
        return;
    }
#endif

    GStatBuf st;
    long size_now = g_stat(path, &st) == 0 ? (long)st.st_size : -1;
    Uint32 now = (Uint32)SDL_GetTicks();
    int behind = p->reached_end || p->cursor + g_dev_rate >= p->frames;
    Uint32 min_gap = behind ? 1500 : 6000;
    if (size_now >= 0 && size_now == p->reload_size &&
        p->reload_ticks && now - p->reload_ticks < 30000) {
        if (tmp) { g_unlink(tmp); free(tmp); }
        return;
    }
    if (p->reload_ticks && now - p->reload_ticks < min_gap) {
        if (tmp) { g_unlink(tmp); free(tmp); }
        return;
    }

    ns_audio_player fresh;
    memset(&fresh, 0, sizeof fresh);
    if (!load_audio(&fresh, path)) {
        emit("error %s decode-failed", token);
        if (tmp) { g_unlink(tmp); free(tmp); }
        return;
    }

    ns_audio_output_lock();
    float *old_pcm = p->pcm;
    char *old_tmp = p->tmp_path;
    p->pcm = fresh.pcm;
    p->base = 0;
    p->frames = fresh.frames;
    p->pcm_cap = fresh.frames * 2;
    if (p->seek_pending) audio_apply_pending_seek(p);
    else if (p->cursor > p->frames) p->cursor = p->frames;
    if (p->reached_end && p->cursor < p->frames) {
        p->reached_end = 0;
        p->playing = 1;
    }
    p->tmp_path = tmp;
    p->reload_size = size_now;
    p->reload_ticks = now;
    ns_audio_output_unlock();
    free(old_pcm);
    if (old_tmp) { g_unlink(old_tmp); free(old_tmp); }

    double len = (double)p->frames / g_dev_rate;
    emit("meta %s %.3f", token, len);
}

static void
cmd_play(const char *token)
{
    ns_audio_player *p = player_find(token);
    if (!p || !p->pcm) return;
    ns_audio_output_lock();
    if (p->cursor >= p->frames) p->cursor = 0;
    p->reached_end = 0;
    p->drained = 0;
    p->playing = 1;
    ns_audio_output_unlock();
    emit("playing %s", token);
    announce_position(token);
}

static void
cmd_resume(const char *token)
{
    ns_audio_player *p = player_find(token);
    if (!p || !p->pcm) return;
    ns_audio_output_lock();
    int can_resume = p->cursor < p->frames;
    if (can_resume) {
        p->reached_end = 0;
        p->drained = 0;
        p->playing = 1;
    }
    ns_audio_output_unlock();
    if (!can_resume) return;
    emit("playing %s", token);
    announce_position(token);
}

static void
cmd_pause(const char *token)
{
    ns_audio_player *p = player_find(token);
    if (!p || !p->pcm) return;
    ns_audio_output_lock();
    p->playing = 0;
    p->drained = 0;
    ns_audio_output_unlock();
    emit("paused %s", token);
}

#ifdef NS_HAVE_LIBAV
/* A seek back past audio a streamed player already dropped: decode the file
 * again from that point. The PCM window restarts at the target frame. */
static void
ain_restart_at(ns_audio_player *p, double seconds, size_t frame)
{
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s", p->in_path);
    double origin = p->in_origin;
    ns_audio_output_lock();
    int was_playing = p->playing;
    p->playing = 0;
    ns_audio_output_unlock();
    if (!ain_open(p, path)) {
        emit("error %s decode-failed", p->token);
        return;
    }
    p->in_origin = origin;
    double target = origin + seconds;
    AVRational tb = p->in_fmt->streams[p->in_sidx]->time_base;
    if (av_seek_frame(p->in_fmt, p->in_sidx, (int64_t)(target / av_q2d(tb)),
                      AVSEEK_FLAG_BACKWARD) >= 0) {
        if (p->in_os) ns_os_adec_flush(p->in_os);
        else avcodec_flush_buffers(p->in_dec);
    }
    p->in_resume_target = target;
    p->in_resume_pending = 1;
    p->in_discard_frames = 0;
    ns_audio_output_lock();
    p->base = frame;
    p->frames = frame;
    p->cursor = frame;
    p->seek_pending = 0;
    p->reached_end = 0;
    ns_audio_output_unlock();
    ain_pump(p);
    ns_audio_output_lock();
    p->playing = was_playing;
    ns_audio_output_unlock();
}
#endif

static void
cmd_seek(const char *token, double seconds, unsigned serial)
{
    ns_audio_player *p = player_find(token);
    if (!p) return;
    ns_audio_output_lock();
    p->seek_serial = serial;
    p->drained = 0;
    ns_audio_output_unlock();
    if (!p->pcm) return;
    seconds -= p->timeline_offset;
    if (!(seconds > 0)) seconds = 0;
    if (seconds > NS_AUDIO_MAX_SECONDS) seconds = NS_AUDIO_MAX_SECONDS;
    size_t frame = (size_t)(seconds * g_dev_rate);
#ifdef NS_HAVE_LIBAV
    if (frame < p->base && p->in_fmt) {
        ain_restart_at(p, seconds, frame);
        announce_position(token);
        return;
    }
#endif
    ns_audio_output_lock();
    p->seek_target = seconds;
    p->seek_pending = frame > p->frames;
    if (frame > p->frames) frame = p->frames;
    p->cursor = frame;
    p->reached_end = 0;
    ns_audio_output_unlock();
    announce_position(token);
}

static void
cmd_sync(const char *token, double heard, unsigned serial, gint64 at_us)
{
    double delay = ns_audio_output_delay();
    double speed = 1.0;
    ns_audio_output_lock();
    ns_audio_player *p = player_find(token);
    if (p) speed = p->speed;
    ns_audio_output_unlock();
    double passed = (double)(g_get_monotonic_time() - at_us) / 1e6;
    cmd_seek(token, heard + (passed + delay) * speed, serial);
}

static void
cmd_complete(const char *token, int complete)
{
    ns_audio_player *p = player_find(token);
    if (!p) return;
    ns_audio_output_lock();
    p->incomplete = !complete;
    if (complete) {
        if (p->drained && !p->playing && p->cursor >= p->frames)
            p->reached_end = 1;
        p->drained = 0;
    }
    ns_audio_output_unlock();
}

static void
cmd_offset(const char *token, double seconds)
{
    ns_audio_player *p = player_find(token);
    if (!p) return;
    ns_audio_output_lock();
    p->timeline_offset = seconds > 0.0 ? seconds : 0.0;
    ns_audio_output_unlock();
}

static void
cmd_volume(const char *token, double vol)
{
    ns_audio_player *p = player_find(token);
    if (!p || !p->pcm) return;
    if (!(vol > 0)) vol = 0;
    if (vol > 1) vol = 1;
    ns_audio_output_lock();
    p->volume = (float)vol;
    ns_audio_output_unlock();
}

static void
cmd_speed(const char *token, double speed, int keep_pitch)
{
    ns_audio_player *p = player_find(token);
    if (!p) return;
    if (!(speed >= 0.0)) speed = 0.0;
    if (speed > 16.0) speed = 16.0;
    ns_stretch *stretch = p->stretch ? NULL : ns_stretch_new();
    ns_audio_output_lock();
    if (stretch) p->stretch = stretch;
    p->speed = speed;
    p->keep_pitch = keep_pitch;
    ns_audio_output_unlock();
}

static void
cmd_loop(const char *token, int on)
{
    ns_audio_player *p = player_find(token);
    if (!p) return;
    ns_audio_output_lock();
    p->loop = on ? 1 : 0;
    ns_audio_output_unlock();
}

static char *next_token(char **cursor);

static ns_audio_stream *
stream_find(const char *token)
{
    for (int i = 0; i < NS_AUDIO_MAX_STREAMS; i++)
        if (g_streams[i].used && strcmp(g_streams[i].token, token) == 0)
            return &g_streams[i];
    return NULL;
}

static void
stream_release(ns_audio_stream *st)
{
    ns_audio_output_lock();
    st->used = 0;
    st->fill = 0;
    ns_audio_output_unlock();
    if (st->conv) SDL_DestroyAudioStream(st->conv);
    free(st->ring);
    memset(st, 0, sizeof *st);
}

static ns_audio_stream *
stream_open(const char *token, int rate, int channels)
{
    ns_audio_stream *st = stream_find(token);
    if (st && (st->rate != rate || st->channels != channels)) {
        SDL_DestroyAudioStream(st->conv);
        st->conv = audio_converter_new(SDL_AUDIO_S16LE, channels, rate);
        st->rate = rate;
        st->channels = channels;
        return st->conv ? st : NULL;
    }
    if (st) return st;
    for (int i = 0; i < NS_AUDIO_MAX_STREAMS && !st; i++)
        if (!g_streams[i].used) st = &g_streams[i];
    if (!st) return NULL;
    float *ring = calloc((size_t)NS_AUDIO_STREAM_FRAMES * 2, sizeof(float));
    SDL_AudioStream *conv = audio_converter_new(SDL_AUDIO_S16LE, channels, rate);
    if (!ring || !conv) {
        free(ring);
        if (conv) SDL_DestroyAudioStream(conv);
        return NULL;
    }
    snprintf(st->token, sizeof st->token, "%s", token);
    st->rate = rate;
    st->channels = channels;
    st->conv = conv;
    st->ring = ring;
    st->rd = 0;
    st->fill = 0;
    ns_audio_output_lock();
    st->used = 1;
    ns_audio_output_unlock();
    return st;
}

static int
b64_value(int c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static size_t
b64_decode(const char *in, unsigned char *out, size_t cap)
{
    size_t n = 0;
    unsigned int acc = 0;
    int bits = 0;
    for (; *in && *in != '='; in++) {
        int v = b64_value((unsigned char)*in);
        if (v < 0) continue;
        acc = (acc << 6) | (unsigned int)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (n < cap) out[n++] = (unsigned char)(acc >> bits);
            acc &= (1u << bits) - 1u;
        }
    }
    return n;
}

static void
cmd_pcm(const char *token, char *rest)
{
    char *rate_s = next_token(&rest);
    char *ch_s = next_token(&rest);
    char *data = next_token(&rest);
    if (!rate_s || !ch_s || !data) return;
    int rate = atoi(rate_s), channels = atoi(ch_s);
    if (rate < 3000 || rate > 192000 || channels < 1 || channels > 2) return;
    ns_audio_stream *st = stream_open(token, rate, channels);
    if (!st) return;
    unsigned char bytes[3072];
    size_t n = b64_decode(data, bytes, sizeof bytes);
    n -= n % (size_t)(2 * channels);
    if (!n || !SDL_PutAudioStreamData(st->conv, bytes, (int)n)) return;
    float conv[4096 * 2];
    int got;
    while ((got = SDL_GetAudioStreamData(st->conv, conv, (int)sizeof conv)) > 0) {
        size_t frames = (size_t)got / (2 * sizeof(float));
        ns_audio_output_lock();
        for (size_t f = 0; f < frames; f++) {
            if (st->fill == NS_AUDIO_STREAM_FRAMES) {
                st->rd = (st->rd + 1) % NS_AUDIO_STREAM_FRAMES;
                st->fill--;
            }
            size_t at = (st->rd + st->fill) % NS_AUDIO_STREAM_FRAMES;
            st->ring[at * 2 + 0] = conv[f * 2 + 0];
            st->ring[at * 2 + 1] = conv[f * 2 + 1];
            st->fill++;
        }
        if (st->fill > NS_AUDIO_STREAM_HIGH) {
            size_t drop = st->fill - NS_AUDIO_STREAM_KEEP;
            st->rd = (st->rd + drop) % NS_AUDIO_STREAM_FRAMES;
            st->fill -= drop;
        }
        ns_audio_output_unlock();
    }
}

static void
cmd_stop(const char *token)
{
    ns_audio_stream *st = stream_find(token);
    if (st) stream_release(st);
    ns_audio_player *p = player_find(token);
    if (!p) return;
    ns_audio_output_lock();
    player_release(p);
    ns_audio_output_unlock();
}

static void
poll_players(void)
{
    struct { ns_audio_position pos; int ended; int active; }
        snap[NS_AUDIO_MAX_PLAYERS];
    int m = 0;
    double delay = ns_audio_output_delay();
    ns_audio_output_lock();
    for (int i = 0; i < NS_AUDIO_MAX_PLAYERS; i++) {
        ns_audio_player *p = &g_players[i];
        if (!p->used || !p->pcm) continue;
        if (p->playing || p->reached_end) {
            snap[m].pos = player_position(p, delay);
            snap[m].ended = p->reached_end && !p->incomplete;
            snap[m].active = p->playing;
            if (p->reached_end && p->incomplete) p->drained = 1;
            p->reached_end = 0;
            m++;
        }
    }
    ns_audio_output_unlock();

    for (int i = 0; i < m; i++) {
        if (snap[i].active) emit_position(&snap[i].pos);
        if (snap[i].ended) emit("ended %s", snap[i].pos.token);
    }
}

static char *
next_token(char **cursor)
{
    char *s = *cursor;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '\0') { *cursor = s; return NULL; }
    char *start = s;
    while (*s && *s != ' ' && *s != '\t') s++;
    if (*s) { *s = '\0'; s++; }
    *cursor = s;
    return start;
}

int
main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
#ifdef NS_HAVE_LIBAV
    av_log_set_level(AV_LOG_QUIET);
#endif
    SDL_SetMainReady();
    ns_audio_set_metadata();
    g_output_ok = ns_audio_output_init(g_dev_rate);
    curl_global_init(CURL_GLOBAL_DEFAULT);
    emit("ready %s", g_output_ok ? "1" : "0");

    ns_audio_decoder_init(audio_tmp_dir());

    char line[4096];
    while (fgets(line, sizeof line, stdin)) {
        if (!strchr(line, '\n') && !feof(stdin)) {
            int c;
            while ((c = getchar()) != EOF && c != '\n') {}
            continue;
        }
        size_t n = strlen(line);
        while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r'))
            line[--n] = '\0';
        char *cur = line;
        char *op = next_token(&cur);
        if (!op) { poll_players(); continue; }

        if (strcmp(op, "quit") == 0) break;
        if (strcmp(op, "poll") == 0) { poll_players(); continue; }

        char *token = next_token(&cur);
        if (!token) continue;

        if (strcmp(op, "pcm") == 0) {
            cmd_pcm(token, cur);
        } else if (strcmp(op, "open") == 0) {
            while (*cur == ' ') cur++;
            cmd_open(token, cur);
        } else if (strcmp(op, "play") == 0) {
            cmd_play(token);
        } else if (strcmp(op, "resume") == 0) {
            cmd_resume(token);
        } else if (strcmp(op, "pause") == 0) {
            cmd_pause(token);
        } else if (strcmp(op, "seek") == 0) {
            char *v = next_token(&cur);
            char *serial = next_token(&cur);
            cmd_seek(token, v ? atof(v) : 0.0,
                     serial ? (unsigned)strtoul(serial, NULL, 10) : 0u);
        } else if (strcmp(op, "sync") == 0) {
            char *v = next_token(&cur);
            char *serial = next_token(&cur);
            char *at = next_token(&cur);
            if (v && serial && at)
                cmd_sync(token, atof(v), (unsigned)strtoul(serial, NULL, 10),
                         strtoll(at, NULL, 10));
        } else if (strcmp(op, "complete") == 0) {
            char *v = next_token(&cur);
            cmd_complete(token, v ? atoi(v) : 1);
        } else if (strcmp(op, "offset") == 0) {
            char *v = next_token(&cur);
            cmd_offset(token, v ? atof(v) : 0.0);
        } else if (strcmp(op, "volume") == 0) {
            char *v = next_token(&cur);
            cmd_volume(token, v ? atof(v) : 1.0);
        } else if (strcmp(op, "speed") == 0) {
            char *v = next_token(&cur);
            char *keep = next_token(&cur);
            cmd_speed(token, v ? atof(v) : 1.0, keep ? atoi(keep) : 1);
        } else if (strcmp(op, "loop") == 0) {
            char *v = next_token(&cur);
            cmd_loop(token, v ? atoi(v) : 0);
        } else if (strcmp(op, "stop") == 0) {
            cmd_stop(token);
        } else if (strcmp(op, "reload") == 0) {
            while (*cur == ' ') cur++;
            cmd_reload(token, cur);
        }
    }

    ns_audio_output_stop();
    for (int i = 0; i < NS_AUDIO_MAX_PLAYERS; i++)
        if (g_players[i].used) player_release(&g_players[i]);
    for (int i = 0; i < NS_AUDIO_MAX_STREAMS; i++)
        if (g_streams[i].used) stream_release(&g_streams[i]);
    SDL_Quit();
    curl_global_cleanup();
    return 0;
}
