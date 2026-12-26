/* audio_output_inline.c: plays the audio helper's mix on a sound device opened inside the helper. */
#include <SDL3/SDL.h>

#ifdef __APPLE__
#include <CoreAudio/CoreAudio.h>
#endif

#include "audio_output.h"
#include "audio_output_null.h"

#define NS_AUDIO_CHUNK_FRAMES 1024
#define NS_AUDIO_DEVICE_CHUNKS 2
#define NS_AUDIO_DELAY_MAX     2.0
#define NS_AUDIO_DELAY_AGE_MS  1000

static SDL_AudioStream *g_dev;
static int              g_rate = NS_AUDIO_DEFAULT_RATE;

static void SDLCALL
device_pull(void *userdata, SDL_AudioStream *stream, int additional_amount,
            int total_amount)
{
    (void)userdata;
    (void)total_amount;
    static float chunk[NS_AUDIO_CHUNK_FRAMES * 2];
    int frame_bytes = (int)(2 * sizeof(float));
    int frames = (additional_amount + frame_bytes - 1) / frame_bytes;
    while (frames > 0) {
        int n = frames < NS_AUDIO_CHUNK_FRAMES ? frames : NS_AUDIO_CHUNK_FRAMES;
        ns_audio_mix(chunk, n);
        SDL_PutAudioStreamData(stream, chunk, n * frame_bytes);
        frames -= n;
    }
}

static SDL_AudioStream *
device_open(int rate)
{
    SDL_AudioSpec spec = { SDL_AUDIO_F32, 2, rate };
    SDL_AudioStream *dev = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,
                                                     &spec, device_pull, NULL);
    if (dev) SDL_ResumeAudioStreamDevice(dev);
    return dev;
}

#ifdef __APPLE__
static UInt32
device_frames(AudioObjectID device, AudioObjectPropertySelector what)
{
    AudioObjectPropertyAddress address = {
        what, kAudioObjectPropertyScopeOutput, kAudioObjectPropertyElementMain
    };
    UInt32 frames = 0;
    UInt32 size = sizeof frames;
    if (AudioObjectGetPropertyData(device, &address, 0, NULL, &size, &frames))
        return 0;
    return frames;
}

static UInt32
first_stream_latency(AudioObjectID device)
{
    AudioObjectPropertyAddress address = {
        kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput,
        kAudioObjectPropertyElementMain
    };
    AudioObjectID streams[8];
    UInt32 size = sizeof streams;
    if (AudioObjectGetPropertyData(device, &address, 0, NULL, &size, streams) ||
        size < sizeof streams[0])
        return 0;
    return device_frames(streams[0], kAudioStreamPropertyLatency);
}

static double
hardware_delay(void)
{
    AudioObjectPropertyAddress address = {
        kAudioHardwarePropertyDefaultOutputDevice,
        kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain
    };
    AudioObjectID device = kAudioObjectUnknown;
    UInt32 size = sizeof device;
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, NULL,
                                   &size, &device) ||
        device == kAudioObjectUnknown)
        return 0.0;
    Float64 rate = 0.0;
    size = sizeof rate;
    address.mSelector = kAudioDevicePropertyNominalSampleRate;
    if (AudioObjectGetPropertyData(device, &address, 0, NULL, &size, &rate) ||
        rate <= 0.0)
        return 0.0;
    UInt32 frames = device_frames(device, kAudioDevicePropertyLatency) +
                    device_frames(device, kAudioDevicePropertySafetyOffset) +
                    device_frames(device, kAudioDevicePropertyBufferFrameSize) +
                    first_stream_latency(device);
    return (double)frames / rate;
}
#else
static double
hardware_delay(void)
{
    return 0.0;
}
#endif

double
ns_audio_output_delay(void)
{
    static double hardware;
    static Uint64 asked_ms;
    if (!g_dev) return 0.0;
    Uint64 now_ms = SDL_GetTicks();
    if (!asked_ms || now_ms - asked_ms > NS_AUDIO_DELAY_AGE_MS) {
        asked_ms = now_ms ? now_ms : 1;
        hardware = hardware_delay();
        if (hardware > NS_AUDIO_DELAY_MAX) hardware = NS_AUDIO_DELAY_MAX;
    }
    SDL_AudioSpec spec;
    int chunk = 0;
    if (!SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(g_dev), &spec, &chunk) ||
        spec.freq <= 0)
        return hardware;
    return hardware + (double)(chunk * NS_AUDIO_DEVICE_CHUNKS) / spec.freq;
}

int
ns_audio_output_init(int rate)
{
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "1024");
    SDL_Init(SDL_INIT_AUDIO);
    g_rate = rate;
    g_dev = device_open(rate);
    return g_dev ? 1 : ns_audio_null_start(NULL, rate);
}

int
ns_audio_output_set_rate(int rate)
{
    if (!g_dev) {
        ns_audio_null_set_rate(rate);
        g_rate = rate;
        return 1;
    }
    SDL_DestroyAudioStream(g_dev);
    g_dev = device_open(rate);
    if (g_dev) {
        g_rate = rate;
        return 1;
    }
    g_dev = device_open(g_rate);
    if (!g_dev) ns_audio_null_start(NULL, g_rate);
    return 0;
}

void
ns_audio_decoder_init(const char *tmp_dir)
{
    (void)tmp_dir;
}

void
ns_audio_output_lock(void)
{
    if (g_dev) SDL_LockAudioStream(g_dev);
    else ns_audio_null_lock();
}

void
ns_audio_output_unlock(void)
{
    if (g_dev) SDL_UnlockAudioStream(g_dev);
    else ns_audio_null_unlock();
}

void
ns_audio_output_stop(void)
{
    ns_audio_null_stop();
    if (g_dev) {
        SDL_DestroyAudioStream(g_dev);
        g_dev = NULL;
    }
}
