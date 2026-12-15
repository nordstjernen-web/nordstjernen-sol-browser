/* audio_output_inline.c: plays the audio helper's mix on a sound device opened inside the helper. */
#include <SDL3/SDL.h>

#include "audio_output.h"
#include "audio_output_null.h"

#define NS_AUDIO_CHUNK_FRAMES 1024

static SDL_AudioStream *g_dev;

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

int
ns_audio_output_init(void)
{
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "1024");
    SDL_Init(SDL_INIT_AUDIO);
    SDL_AudioSpec spec = { SDL_AUDIO_F32, 2, NS_AUDIO_DEVICE_RATE };
    g_dev = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec,
                                      device_pull, NULL);
    if (g_dev) {
        SDL_ResumeAudioStreamDevice(g_dev);
        return 1;
    }
    return ns_audio_null_start(NULL);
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
