/* audio_output_inline.c: plays the audio helper's mix on a sound device opened inside the helper. */
#include <SDL3/SDL.h>

#include "audio_output.h"
#include "audio_output_null.h"

#define NS_AUDIO_CHUNK_FRAMES 1024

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
