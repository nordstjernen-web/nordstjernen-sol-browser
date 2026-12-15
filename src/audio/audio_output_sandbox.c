/* audio_output_sandbox.c: plays the audio helper's mix through a separate, sandboxed output process. */
#define _GNU_SOURCE 1
#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/prctl.h>

#include "audio_output.h"
#include "audio_output_null.h"
#include "audio_sandbox.h"

#define NS_AUDIO_PIPE_FRAMES 256
#define NS_AUDIO_PIPE_BYTES  (NS_AUDIO_PIPE_FRAMES * 2 * sizeof(float))

static int g_pcm_fd = -1;

static int
pcm_pipe_write(const Uint8 *buf, size_t len)
{
    while (len > 0) {
        ssize_t n = write(g_pcm_fd, buf, len);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return 0;
        buf += n;
        len -= (size_t)n;
    }
    return 1;
}

static int
pcm_pipe_feed(void)
{
    float buf[NS_AUDIO_PIPE_FRAMES * 2];
    ns_audio_null_lock();
    ns_audio_mix(buf, NS_AUDIO_PIPE_FRAMES);
    ns_audio_null_unlock();
    if (pcm_pipe_write((const Uint8 *)buf, NS_AUDIO_PIPE_BYTES)) return 1;
    close(g_pcm_fd);
    g_pcm_fd = -1;
    return 0;
}

static int
output_read_chunk(int fd, float *buf)
{
    size_t have = 0;
    while (have < NS_AUDIO_PIPE_BYTES) {
        ssize_t n = read(fd, (char *)buf + have, NS_AUDIO_PIPE_BYTES - have);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return 0;
        have += (size_t)n;
    }
    for (int i = 0; i < NS_AUDIO_PIPE_FRAMES * 2; i++)
        if (!(buf[i] >= -1.0f && buf[i] <= 1.0f)) buf[i] = 0.0f;
    return 1;
}

static int
output_process_main(int pcm_fd, int status_fd)
{
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    int devnull = open("/dev/null", O_RDWR | O_CLOEXEC);
    if (devnull >= 0) {
        dup2(devnull, 0);
        dup2(devnull, 1);
        close(devnull);
    }
    SDL_AudioStream *dev = NULL;
    SDL_SetMainReady();
    ns_audio_set_metadata();
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "512");
    if (SDL_Init(SDL_INIT_AUDIO)) {
        SDL_AudioSpec spec = { SDL_AUDIO_F32, 2, NS_AUDIO_DEVICE_RATE };
        dev = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec,
                                        NULL, NULL);
        if (dev) SDL_ResumeAudioStreamDevice(dev);
    }
    char opened = dev ? 1 : 0;
    ssize_t reported = write(status_fd, &opened, 1);
    (void)reported;
    close(status_fd);
    ns_audio_sandbox_output();

    const int queue_high = 1024 * 2 * (int)sizeof(float);
    float buf[NS_AUDIO_PIPE_FRAMES * 2];
    Uint64 start = SDL_GetTicks();
    Uint64 total_frames = 0;
    while (output_read_chunk(pcm_fd, buf)) {
        if (dev) {
            SDL_PutAudioStreamData(dev, buf, (int)sizeof buf);
            while (SDL_GetAudioStreamQueued(dev) > queue_high) SDL_Delay(2);
            continue;
        }
        total_frames += NS_AUDIO_PIPE_FRAMES;
        Uint64 target = start + total_frames * 1000u / NS_AUDIO_DEVICE_RATE;
        Uint64 now = SDL_GetTicks();
        if (target > now) {
            SDL_Delay((Uint32)(target - now));
        } else if (now - target > 1000) {
            start = now;
            total_frames = 0;
        }
    }
    if (dev) SDL_DestroyAudioStream(dev);
    SDL_Quit();
    return 0;
}

static int
output_process_spawn(void)
{
    int pcm[2], status[2];
    if (pipe2(pcm, O_CLOEXEC) != 0) return -1;
    if (pipe2(status, O_CLOEXEC) != 0) {
        close(pcm[0]);
        close(pcm[1]);
        return -1;
    }
    pid_t pid = fork();
    if (pid == 0) {
        close(pcm[1]);
        close(status[0]);
        _exit(output_process_main(pcm[0], status[1]));
    }
    close(pcm[0]);
    close(status[1]);
    if (pid < 0) {
        close(pcm[1]);
        close(status[0]);
        return -1;
    }
    char opened = 0;
    ssize_t got;
    do got = read(status[0], &opened, 1);
    while (got < 0 && errno == EINTR);
    close(status[0]);
    if (got != 1) {
        close(pcm[1]);
        return -1;
    }
    fcntl(pcm[1], F_SETPIPE_SZ, 4096);
    return pcm[1];
}

int
ns_audio_output_init(void)
{
    g_pcm_fd = output_process_spawn();
    if (g_pcm_fd >= 0) {
        signal(SIGPIPE, SIG_IGN);
        setenv("SDL_AUDIO_DRIVER", "dummy", 1);
    }
    SDL_Init(SDL_INIT_AUDIO);
    return ns_audio_null_start(g_pcm_fd >= 0 ? pcm_pipe_feed : NULL);
}

void
ns_audio_decoder_init(const char *tmp_dir)
{
    ns_audio_sandbox_decoder(tmp_dir);
}

void
ns_audio_output_lock(void)
{
    ns_audio_null_lock();
}

void
ns_audio_output_unlock(void)
{
    ns_audio_null_unlock();
}

void
ns_audio_output_stop(void)
{
    ns_audio_null_stop();
    if (g_pcm_fd >= 0) {
        close(g_pcm_fd);
        g_pcm_fd = -1;
    }
}
