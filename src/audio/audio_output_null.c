/* audio_output_null.c: runs the audio helper's mixer on a thread, fed to an output or paced by a timer. */
#include <SDL3/SDL.h>

#include "audio_output.h"
#include "audio_output_null.h"

#define NS_AUDIO_NULL_FRAMES 1024

static SDL_Mutex        *g_lock;
static SDL_Thread       *g_thread;
static SDL_AtomicInt     g_quit;
static ns_audio_feed_fn  g_feed;
static int               g_rate = NS_AUDIO_DEFAULT_RATE;

static int SDLCALL
null_thread(void *arg)
{
    (void)arg;
    float buf[NS_AUDIO_NULL_FRAMES * 2];
    if (g_feed)
        while (!SDL_GetAtomicInt(&g_quit))
            if (!g_feed()) break;
    Uint64 start = SDL_GetTicks();
    Uint64 total_frames = 0;
    while (!SDL_GetAtomicInt(&g_quit)) {
        SDL_LockMutex(g_lock);
        ns_audio_mix(buf, NS_AUDIO_NULL_FRAMES);
        int rate = g_rate;
        SDL_UnlockMutex(g_lock);
        total_frames += NS_AUDIO_NULL_FRAMES;
        Uint64 target = start + total_frames * 1000u / (Uint64)rate;
        Uint64 now = SDL_GetTicks();
        if (target > now) {
            SDL_Delay((Uint32)(target - now));
        } else if (now - target > 1000) {
            start = now;
            total_frames = 0;
        }
    }
    return 0;
}

int
ns_audio_null_start(ns_audio_feed_fn feed, int rate)
{
    g_lock = SDL_CreateMutex();
    if (!g_lock) return 0;
    g_feed = feed;
    g_rate = rate;
    SDL_SetAtomicInt(&g_quit, 0);
    g_thread = SDL_CreateThread(null_thread, "ns-null-audio", NULL);
    if (!g_thread) {
        SDL_DestroyMutex(g_lock);
        g_lock = NULL;
        return 0;
    }
    return 1;
}

void
ns_audio_null_set_rate(int rate)
{
    ns_audio_null_lock();
    g_rate = rate;
    ns_audio_null_unlock();
}

void
ns_audio_null_stop(void)
{
    if (!g_thread) return;
    SDL_SetAtomicInt(&g_quit, 1);
    SDL_WaitThread(g_thread, NULL);
    g_thread = NULL;
    if (g_lock) {
        SDL_DestroyMutex(g_lock);
        g_lock = NULL;
    }
}

void
ns_audio_null_lock(void)
{
    if (g_lock) SDL_LockMutex(g_lock);
}

void
ns_audio_null_unlock(void)
{
    if (g_lock) SDL_UnlockMutex(g_lock);
}
