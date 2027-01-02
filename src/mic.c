/* Nordstjernen — microphone capture (SDL) for getUserMedia audio + Web Audio. */

#include "mic.h"

#include <math.h>
#include <string.h>

#if defined(NS_HAVE_SDL)

#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <gmodule.h>

#define NS_MIC_RING 16384
#define NS_MIC_RATE 48000

typedef struct {
    void (SDLCALL *set_main_ready)(void);
    SDL_InitFlags (SDLCALL *was_init)(SDL_InitFlags flags);
    bool (SDLCALL *init_sub_system)(SDL_InitFlags flags);
    SDL_AudioStream *(SDLCALL *open_audio_device_stream)(SDL_AudioDeviceID devid,
                                                         const SDL_AudioSpec *spec,
                                                         SDL_AudioStreamCallback callback,
                                                         void *userdata);
    bool (SDLCALL *resume_audio_stream_device)(SDL_AudioStream *stream);
    void (SDLCALL *destroy_audio_stream)(SDL_AudioStream *stream);
    bool (SDLCALL *lock_audio_stream)(SDL_AudioStream *stream);
    bool (SDLCALL *unlock_audio_stream)(SDL_AudioStream *stream);
    int (SDLCALL *get_audio_stream_data)(SDL_AudioStream *stream, void *buf,
                                         int len);
} ns_sdl_api;

static ns_sdl_api g_sdl;
static GModule *g_sdl_module;
static int g_sdl_loaded;
static GMutex g_sdl_lock;

static GModule *
ns_mic_open_sdl(void)
{
#if defined(_WIN32)
    static const char *const names[] = { "SDL3.dll" };
#elif defined(__APPLE__)
    static const char *const names[] = {
        "@executable_path/../Frameworks/libSDL3.0.dylib",
        NS_SDL_LIBDIR "/libSDL3.0.dylib",
        "libSDL3.0.dylib",
    };
#else
    static const char *const names[] = {
        NS_SDL_LIBDIR "/libSDL3.so.0",
        "libSDL3.so.0",
    };
#endif
    for (gsize i = 0; i < G_N_ELEMENTS(names); i++) {
        GModule *m = g_module_open(names[i], G_MODULE_BIND_LAZY |
                                             G_MODULE_BIND_LOCAL);
        if (m) return m;
    }
    return NULL;
}

static gboolean
ns_mic_load_sdl(void)
{
    g_mutex_lock(&g_sdl_lock);
    if (g_sdl_loaded) {
        gboolean ok = g_sdl_loaded > 0;
        g_mutex_unlock(&g_sdl_lock);
        return ok;
    }
    g_sdl_loaded = -1;
    GModule *m = ns_mic_open_sdl();
    if (!m) {
        g_mutex_unlock(&g_sdl_lock);
        return FALSE;
    }
    const struct { const char *name; gpointer *slot; } syms[] = {
        { "SDL_SetMainReady", (gpointer *)&g_sdl.set_main_ready },
        { "SDL_WasInit", (gpointer *)&g_sdl.was_init },
        { "SDL_InitSubSystem", (gpointer *)&g_sdl.init_sub_system },
        { "SDL_OpenAudioDeviceStream", (gpointer *)&g_sdl.open_audio_device_stream },
        { "SDL_ResumeAudioStreamDevice", (gpointer *)&g_sdl.resume_audio_stream_device },
        { "SDL_DestroyAudioStream", (gpointer *)&g_sdl.destroy_audio_stream },
        { "SDL_LockAudioStream", (gpointer *)&g_sdl.lock_audio_stream },
        { "SDL_UnlockAudioStream", (gpointer *)&g_sdl.unlock_audio_stream },
        { "SDL_GetAudioStreamData", (gpointer *)&g_sdl.get_audio_stream_data },
    };
    for (gsize i = 0; i < G_N_ELEMENTS(syms); i++) {
        if (!g_module_symbol(m, syms[i].name, syms[i].slot) || !*syms[i].slot) {
            g_module_close(m);
            memset(&g_sdl, 0, sizeof g_sdl);
            g_mutex_unlock(&g_sdl_lock);
            return FALSE;
        }
    }
    g_module_make_resident(m);
    g_sdl_module = m;
    g_sdl.set_main_ready();
    g_sdl_loaded = 1;
    g_mutex_unlock(&g_sdl_lock);
    return TRUE;
}

gpointer
ns_mic_sdl_symbol(const char *name)
{
    gpointer symbol = NULL;
    if (!ns_mic_load_sdl()) return NULL;
    g_mutex_lock(&g_sdl_lock);
    if (!g_sdl_module || !g_module_symbol(g_sdl_module, name, &symbol))
        symbol = NULL;
    g_mutex_unlock(&g_sdl_lock);
    return symbol;
}

GPtrArray *
ns_mic_device_labels(gboolean playback)
{
    GPtrArray *out = g_ptr_array_new_with_free_func(g_free);
    SDL_AudioDeviceID *(SDLCALL *list)(int *count) = ns_mic_sdl_symbol(
        playback ? "SDL_GetAudioPlaybackDevices" : "SDL_GetAudioRecordingDevices");
    const char *(SDLCALL *name_of)(SDL_AudioDeviceID id) =
        ns_mic_sdl_symbol("SDL_GetAudioDeviceName");
    void (SDLCALL *release)(void *mem) = ns_mic_sdl_symbol("SDL_free");
    if (!list || !name_of || !release) return out;
    if (!ns_mic_audio_ready()) return out;
    int count = 0;
    SDL_AudioDeviceID *ids = list(&count);
    for (int i = 0; ids && i < count && i < 32; i++) {
        const char *name = name_of(ids[i]);
        g_ptr_array_add(out, g_strdup(name && *name ? name : "Audio device"));
    }
    if (ids) release(ids);
    return out;
}

static SDL_AudioStream *g_mic_dev;
static GMutex g_mic_lock;
static int g_mic_refs;
static float g_mic_ring[NS_MIC_RING];
static volatile guint g_mic_head;

static void SDLCALL
ns_mic_cb(void *user, SDL_AudioStream *stream, int additional_amount,
          int total_amount)
{
    (void)user;
    (void)additional_amount;
    (void)total_amount;
    float buf[1024];
    int got;
    while ((got = g_sdl.get_audio_stream_data(stream, buf, (int)sizeof buf)) > 0) {
        int samples = got / (int)sizeof(float);
        g_mutex_lock(&g_mic_lock);
        guint head = g_mic_head;
        for (int i = 0; i < samples; i++)
            g_mic_ring[(head++) % NS_MIC_RING] = buf[i];
        g_mic_head = head;
        g_mutex_unlock(&g_mic_lock);
    }
}

void
ns_mic_preload(void)
{
    (void)ns_mic_load_sdl();
}

gboolean
ns_mic_acquire(void)
{
    g_mutex_lock(&g_mic_lock);
    if (g_mic_dev) {
        g_mic_refs++;
        g_mutex_unlock(&g_mic_lock);
        return TRUE;
    }
    g_mutex_unlock(&g_mic_lock);
    if (!ns_mic_audio_ready()) return FALSE;
    SDL_AudioSpec spec = { SDL_AUDIO_F32, 1, NS_MIC_RATE };
    SDL_AudioStream *dev = g_sdl.open_audio_device_stream(
        SDL_AUDIO_DEVICE_DEFAULT_RECORDING, &spec, ns_mic_cb, NULL);
    if (!dev)
        return FALSE;
    g_mutex_lock(&g_mic_lock);
    if (g_mic_dev) {
        g_mic_refs++;
        g_mutex_unlock(&g_mic_lock);
        g_sdl.destroy_audio_stream(dev);
        return TRUE;
    }
    g_mic_head = 0;
    memset(g_mic_ring, 0, sizeof g_mic_ring);
    g_mic_dev = dev;
    g_mic_refs++;
    g_mutex_unlock(&g_mic_lock);
    g_sdl.resume_audio_stream_device(dev);
    return TRUE;
}

void
ns_mic_release(void)
{
    SDL_AudioStream *dev = NULL;
    g_mutex_lock(&g_mic_lock);
    if (g_mic_refs > 0 && --g_mic_refs == 0 && g_mic_dev) {
        dev = g_mic_dev;
        g_mic_dev = NULL;
    }
    g_mutex_unlock(&g_mic_lock);
    if (dev)
        g_sdl.destroy_audio_stream(dev);
}

gboolean
ns_mic_audio_ready(void)
{
    if (!ns_mic_load_sdl()) return FALSE;
    g_mutex_lock(&g_sdl_lock);
    gboolean ok = (g_sdl.was_init(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) ||
                  g_sdl.init_sub_system(SDL_INIT_AUDIO);
    g_mutex_unlock(&g_sdl_lock);
    return ok;
}

guint
ns_mic_cursor(void)
{
    g_mutex_lock(&g_mic_lock);
    guint head = g_mic_head;
    g_mutex_unlock(&g_mic_lock);
    return head;
}

gboolean
ns_mic_read(guint *cursor, float *out, int n)
{
    if (!cursor || !out || n <= 0 || n > NS_MIC_RING / 2) return FALSE;
    g_mutex_lock(&g_mic_lock);
    if (!g_mic_dev) {
        g_mutex_unlock(&g_mic_lock);
        return FALSE;
    }
    guint head = g_mic_head;
    guint available = head - *cursor;
    if (available > NS_MIC_RING / 2) {
        *cursor = head - (guint)n;
        available = (guint)n;
    }
    if (available < (guint)n) {
        g_mutex_unlock(&g_mic_lock);
        return FALSE;
    }
    for (int i = 0; i < n; i++)
        out[i] = g_mic_ring[(*cursor + (guint)i) % NS_MIC_RING];
    *cursor += (guint)n;
    g_mutex_unlock(&g_mic_lock);
    return TRUE;
}

void
ns_mic_fill_time_domain(guint8 *out, int n)
{
    if (!out || n <= 0) return;
    g_mutex_lock(&g_mic_lock);
    if (!g_mic_dev) {
        g_mutex_unlock(&g_mic_lock);
        memset(out, 128, (gsize)n);
        return;
    }
    guint head = g_mic_head;
    guint have = head < (guint)n ? head : (guint)n;
    for (int i = 0; i < n; i++) {
        guint back = (guint)(n - i);
        float s = back <= have ? g_mic_ring[(head - back) % NS_MIC_RING] : 0.0f;
        if (!isfinite(s)) s = 0.0f;
        else if (s < -1.0f) s = -1.0f;
        else if (s > 1.0f) s = 1.0f;
        int v = 128 + (int)(s * 128.0f);
        out[i] = (guint8)(v < 0 ? 0 : v > 255 ? 255 : v);
    }
    g_mutex_unlock(&g_mic_lock);
}

void
ns_mic_fill_frequency(guint8 *out, int n)
{
    if (!out || n <= 0) return;
    if (n > NS_MIC_RING / 2) {
        memset(out + NS_MIC_RING / 2, 0, (gsize)(n - NS_MIC_RING / 2));
        n = NS_MIC_RING / 2;
    }
    int win = n * 2;
    float snap[NS_MIC_RING];
    g_mutex_lock(&g_mic_lock);
    if (!g_mic_dev) {
        g_mutex_unlock(&g_mic_lock);
        memset(out, 0, (gsize)n);
        return;
    }
    guint head = g_mic_head;
    guint have = head < (guint)win ? head : (guint)win;
    for (int t = 0; t < win; t++) {
        guint back = (guint)(win - t);
        float s = back <= have ? g_mic_ring[(head - back) % NS_MIC_RING] : 0.0f;
        snap[t] = isfinite(s) ? s : 0.0f;
    }
    g_mutex_unlock(&g_mic_lock);
    for (int k = 0; k < n; k++) {
        double freq = (double)(k + 1) * M_PI / (double)n;
        double re = 0.0, im = 0.0;
        for (int t = 0; t < win; t++) {
            re += snap[t] * cos(freq * t);
            im -= snap[t] * sin(freq * t);
        }
        double mag = sqrt(re * re + im * im) / (double)win;
        double scaled = isfinite(mag) ? mag * 4.0 * 255.0 : 0.0;
        out[k] = (guint8)(!(scaled > 0.0) ? 0 : scaled >= 255.0 ? 255 : (int)scaled);
    }
}

#else

void     ns_mic_preload(void) {}
gpointer ns_mic_sdl_symbol(const char *name) { (void)name; return NULL; }
GPtrArray *ns_mic_device_labels(gboolean playback) {
    (void)playback;
    return g_ptr_array_new_with_free_func(g_free);
}
gboolean ns_mic_acquire(void) { return FALSE; }
gboolean ns_mic_audio_ready(void) { return FALSE; }
guint    ns_mic_cursor(void) { return 0; }
gboolean ns_mic_read(guint *cursor, float *out, int n) {
    (void)cursor; (void)out; (void)n;
    return FALSE;
}
void     ns_mic_release(void) {}
void ns_mic_fill_time_domain(guint8 *out, int n) {
    if (out && n > 0) memset(out, 128, (gsize)n);
}
void ns_mic_fill_frequency(guint8 *out, int n) {
    if (out && n > 0) memset(out, 0, (gsize)n);
}

#endif
