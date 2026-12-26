/* audio_output_sandbox.c: plays the audio helper's mix through a separate, sandboxed output process. */
#define _GNU_SOURCE 1
#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/wait.h>

#include "audio_output.h"
#include "audio_output_null.h"
#include "audio_sandbox.h"

#define NS_AUDIO_PIPE_FRAMES 256
#define NS_AUDIO_PIPE_BYTES  (NS_AUDIO_PIPE_FRAMES * 2 * sizeof(float))
#define NS_AUDIO_PIPE_CAPACITY 4096
#define NS_AUDIO_QUEUE_FRAMES  1024
#define NS_AUDIO_DEVICE_FRAMES 512
#define NS_AUDIO_DEVICE_CHUNKS 2

static int g_rate = NS_AUDIO_DEFAULT_RATE;
static int g_launcher_fd = -1;
static int g_pcm_fd = -1;
static int g_pcm_next_fd = -1;
static int g_pcm_retiring;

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
    if (g_pcm_retiring && g_pcm_fd >= 0) {
        close(g_pcm_fd);
        g_pcm_fd = -1;
    }
    if (g_pcm_next_fd >= 0) {
        if (g_pcm_fd >= 0) close(g_pcm_fd);
        g_pcm_fd = g_pcm_next_fd;
        g_pcm_next_fd = -1;
        g_pcm_retiring = 0;
    }
    int waiting = g_pcm_retiring;
    if (g_pcm_fd < 0) {
        ns_audio_null_unlock();
        if (waiting) SDL_Delay(2);
        return waiting;
    }
    ns_audio_mix(buf, NS_AUDIO_PIPE_FRAMES);
    ns_audio_null_unlock();
    if (pcm_pipe_write((const Uint8 *)buf, NS_AUDIO_PIPE_BYTES)) return 1;
    ns_audio_null_lock();
    close(g_pcm_fd);
    g_pcm_fd = -1;
    waiting = g_pcm_retiring || g_pcm_next_fd >= 0;
    ns_audio_null_unlock();
    return waiting;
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

static void
stdio_to_devnull(void)
{
    int devnull = open("/dev/null", O_RDWR | O_CLOEXEC);
    if (devnull < 0) return;
    dup2(devnull, 0);
    dup2(devnull, 1);
    close(devnull);
}

static int
output_process_main(int pcm_fd, int status_fd, int rate)
{
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    stdio_to_devnull();
    SDL_AudioStream *dev = NULL;
    SDL_SetMainReady();
    ns_audio_set_metadata();
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "512");
    if (SDL_Init(SDL_INIT_AUDIO)) {
        SDL_AudioSpec spec = { SDL_AUDIO_F32, 2, rate };
        dev = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec,
                                        NULL, NULL);
        if (dev) SDL_ResumeAudioStreamDevice(dev);
    }
    char opened = dev ? 1 : 0;
    ssize_t reported = write(status_fd, &opened, 1);
    (void)reported;
    close(status_fd);
    ns_audio_sandbox_output();

    const int queue_high = NS_AUDIO_QUEUE_FRAMES * 2 * (int)sizeof(float);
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
        Uint64 target = start + total_frames * 1000u / (Uint64)rate;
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
output_spawn(int rate, int ctl_fd, pid_t *child)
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
        close(ctl_fd);
        close(pcm[1]);
        close(status[0]);
        _exit(output_process_main(pcm[0], status[1], rate));
    }
    close(pcm[0]);
    close(status[1]);
    if (pid < 0) {
        close(pcm[1]);
        close(status[0]);
        return -1;
    }
    *child = pid;
    char opened = 0;
    ssize_t got;
    do got = read(status[0], &opened, 1);
    while (got < 0 && errno == EINTR);
    close(status[0]);
    if (got != 1) {
        close(pcm[1]);
        return -1;
    }
    return pcm[1];
}

static void
output_retire(pid_t pid)
{
    for (int i = 0; i < 100; i++) {
        pid_t done = waitpid(pid, NULL, WNOHANG);
        if (done == pid || (done < 0 && errno == ECHILD)) return;
        struct timespec pause = { 0, 5 * 1000 * 1000 };
        nanosleep(&pause, NULL);
    }
    kill(pid, SIGKILL);
    while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {}
}

static void
launcher_reply(int ctl_fd, int pcm_fd)
{
    char ok = pcm_fd >= 0 ? 1 : 0;
    struct iovec iov = { &ok, 1 };
    union {
        struct cmsghdr align;
        char buf[CMSG_SPACE(sizeof(int))];
    } control;
    struct msghdr msg = { 0 };
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    if (pcm_fd >= 0) {
        memset(&control, 0, sizeof control);
        msg.msg_control = control.buf;
        msg.msg_controllen = sizeof control.buf;
        struct cmsghdr *cm = CMSG_FIRSTHDR(&msg);
        cm->cmsg_level = SOL_SOCKET;
        cm->cmsg_type = SCM_RIGHTS;
        cm->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(cm), &pcm_fd, sizeof(int));
    }
    ssize_t sent;
    do sent = sendmsg(ctl_fd, &msg, MSG_NOSIGNAL);
    while (sent < 0 && errno == EINTR);
}

static void
launcher_main(int ctl_fd)
{
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    stdio_to_devnull();
    pid_t current = -1;
    for (;;) {
        int rate = 0;
        ssize_t got = recv(ctl_fd, &rate, sizeof rate, 0);
        if (got < 0 && errno == EINTR) continue;
        if (got != (ssize_t)sizeof rate) break;
        if (current > 0) output_retire(current);
        current = -1;
        while (waitpid(-1, NULL, WNOHANG) > 0) {}
        int pcm_fd = ns_audio_rate_followable(rate)
                         ? output_spawn(rate, ctl_fd, &current)
                         : -1;
        launcher_reply(ctl_fd, pcm_fd);
        if (pcm_fd >= 0) close(pcm_fd);
    }
    _exit(0);
}

static int
output_request(int rate)
{
    ssize_t sent;
    do sent = send(g_launcher_fd, &rate, sizeof rate, MSG_NOSIGNAL);
    while (sent < 0 && errno == EINTR);
    if (sent != (ssize_t)sizeof rate) return -1;
    char ok = 0;
    struct iovec iov = { &ok, 1 };
    union {
        struct cmsghdr align;
        char buf[CMSG_SPACE(sizeof(int))];
    } control;
    struct msghdr msg = { 0 };
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = control.buf;
    msg.msg_controllen = sizeof control.buf;
    ssize_t got;
    do got = recvmsg(g_launcher_fd, &msg, MSG_CMSG_CLOEXEC);
    while (got < 0 && errno == EINTR);
    if (got != 1 || !ok) return -1;
    struct cmsghdr *cm = CMSG_FIRSTHDR(&msg);
    if (!cm || cm->cmsg_level != SOL_SOCKET || cm->cmsg_type != SCM_RIGHTS ||
        cm->cmsg_len != CMSG_LEN(sizeof(int)))
        return -1;
    int fd = -1;
    memcpy(&fd, CMSG_DATA(cm), sizeof(int));
    if (fd >= 0) fcntl(fd, F_SETPIPE_SZ, NS_AUDIO_PIPE_CAPACITY);
    return fd;
}

int
ns_audio_output_init(int rate)
{
    int ctl[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, ctl) == 0) {
        pid_t pid = fork();
        if (pid == 0) {
            close(ctl[0]);
            launcher_main(ctl[1]);
        }
        close(ctl[1]);
        if (pid < 0) close(ctl[0]);
        else g_launcher_fd = ctl[0];
    }
    if (g_launcher_fd >= 0) {
        signal(SIGPIPE, SIG_IGN);
        g_pcm_fd = output_request(rate);
        if (g_pcm_fd < 0) {
            close(g_launcher_fd);
            g_launcher_fd = -1;
        } else {
            setenv("SDL_AUDIO_DRIVER", "dummy", 1);
        }
    }
    g_rate = rate;
    SDL_Init(SDL_INIT_AUDIO);
    return 1;
}

void
ns_audio_decoder_init(const char *tmp_dir)
{
    ns_audio_sandbox_decoder(tmp_dir);
    (void)ns_audio_null_start(g_pcm_fd >= 0 ? pcm_pipe_feed : NULL, g_rate);
}

double
ns_audio_output_delay(void)
{
    if (g_launcher_fd < 0) return 0.0;
    int piped = NS_AUDIO_PIPE_CAPACITY / (2 * (int)sizeof(float));
    int frames = piped + NS_AUDIO_PIPE_FRAMES + NS_AUDIO_QUEUE_FRAMES +
                 NS_AUDIO_DEVICE_FRAMES * NS_AUDIO_DEVICE_CHUNKS;
    return (double)frames / g_rate;
}

int
ns_audio_output_set_rate(int rate)
{
    if (g_launcher_fd < 0) {
        g_rate = rate;
        ns_audio_null_set_rate(rate);
        return 1;
    }
    ns_audio_null_lock();
    g_pcm_retiring = 1;
    ns_audio_null_unlock();
    int fd = output_request(rate);
    int switched = fd >= 0;
    if (!switched) fd = output_request(g_rate);
    ns_audio_null_lock();
    if (fd >= 0) {
        if (g_pcm_next_fd >= 0) close(g_pcm_next_fd);
        g_pcm_next_fd = fd;
    } else {
        g_pcm_retiring = 0;
    }
    ns_audio_null_unlock();
    if (switched) {
        g_rate = rate;
        ns_audio_null_set_rate(rate);
    }
    return switched;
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
    if (g_pcm_next_fd >= 0) {
        close(g_pcm_next_fd);
        g_pcm_next_fd = -1;
    }
    if (g_launcher_fd >= 0) {
        close(g_launcher_fd);
        g_launcher_fd = -1;
    }
}
