/* Nordstjernen — webcam capture (V4L2 on Linux, SDL elsewhere) and per-site camera permission. */

#include "camera.h"

#include <string.h>

#include "image.h"
#include "js.h"
#include "net.h"
#include "security.h"

static ns_camera *ns_camera_open(const char *device);
static void ns_camera_close(ns_camera *cam);

static GMutex      g_camera_lock;
static GHashTable *g_camera_decisions;
static GQueue g_camera_pending = G_QUEUE_INIT;

void
ns_camera_info_free(ns_camera_info *info)
{
    if (!info) return;
    g_free(info->device);
    g_free(info->label);
    g_free(info);
}

static void
ns_camera_record_decision(const char *origin, gboolean allow)
{
    if (!g_camera_decisions)
        g_camera_decisions = g_hash_table_new_full(g_str_hash, g_str_equal,
                                                   g_free, NULL);
    g_hash_table_insert(g_camera_decisions, g_strdup(origin),
                        GINT_TO_POINTER(allow ? 1 : 2));
}

char *
ns_camera_take_pending_origin(void)
{
    g_mutex_lock(&g_camera_lock);
    char *origin = g_queue_pop_head(&g_camera_pending);
    g_mutex_unlock(&g_camera_lock);
    return origin;
}

void
ns_camera_set_decision(const char *origin, int allow)
{
    ns_camera_set_state(origin, allow ? NS_CAMERA_ALLOW : NS_CAMERA_DENY);
}

int
ns_camera_set_state(const char *origin, int state)
{
    if (!origin || !*origin) return 0;
    g_mutex_lock(&g_camera_lock);
    gpointer prev = NULL;
    gboolean was_pending = FALSE;
    if (g_camera_decisions &&
        g_hash_table_lookup_extended(g_camera_decisions, origin, NULL, &prev))
        was_pending = GPOINTER_TO_INT(prev) == 3;
    if (state == NS_CAMERA_ALLOW && !ns_security_capture_devices_allowed())
        state = NS_CAMERA_ASK;
    if (state == NS_CAMERA_ALLOW || state == NS_CAMERA_DENY)
        ns_camera_record_decision(origin, state == NS_CAMERA_ALLOW);
    else if (g_camera_decisions && !was_pending)
        g_hash_table_remove(g_camera_decisions, origin);
    GList *waiting = state != NS_CAMERA_ASK
        ? g_queue_find_custom(&g_camera_pending, origin, (GCompareFunc)strcmp)
        : NULL;
    if (waiting) {
        g_free(waiting->data);
        g_queue_delete_link(&g_camera_pending, waiting);
    }
    g_mutex_unlock(&g_camera_lock);
    return was_pending && state != NS_CAMERA_ASK;
}

static gboolean
camera_decision_settled(gpointer key, gpointer value, gpointer user_data)
{
    (void)key; (void)user_data;
    return GPOINTER_TO_INT(value) != 3;
}

void
ns_camera_clear_decisions(void)
{
    g_mutex_lock(&g_camera_lock);
    if (g_camera_decisions)
        g_hash_table_foreach_remove(g_camera_decisions,
                                    camera_decision_settled, NULL);
    g_mutex_unlock(&g_camera_lock);
}

int
ns_camera_permission(ns_js *js, const char *realm_url)
{
    const char *url = realm_url && *realm_url ? realm_url : ns_js_current_url(js);
    char *origin = ns_url_origin_from(url);
    gboolean opaque = !origin || !*origin || strcmp(origin, "null") == 0;
    if (opaque) {
        g_free(origin);
        origin = g_strdup(url && *url ? url : "this page");
    }

    g_mutex_lock(&g_camera_lock);
    if (!g_camera_decisions)
        g_camera_decisions = g_hash_table_new_full(g_str_hash, g_str_equal,
                                                   g_free, NULL);
    gpointer prev = NULL;
    if (g_hash_table_lookup_extended(g_camera_decisions, origin, NULL, &prev)) {
        int v = GPOINTER_TO_INT(prev);
        if (opaque && v != 3)
            g_hash_table_remove(g_camera_decisions, origin);
        g_mutex_unlock(&g_camera_lock);
        g_free(origin);
        if (v == 1) return 1;
        if (v == 2) return 0;
        return -1;
    }

    g_hash_table_insert(g_camera_decisions, g_strdup(origin),
                        GINT_TO_POINTER(3));
    g_queue_push_tail(&g_camera_pending, g_strdup(origin));
    g_mutex_unlock(&g_camera_lock);
    g_free(origin);
    return -1;
}

static ns_camera *g_active_camera;
static int g_active_camera_refs;

ns_camera *
ns_camera_acquire(void)
{
    if (!g_active_camera)
        g_active_camera = ns_camera_open(NULL);
    if (g_active_camera)
        g_active_camera_refs++;
    return g_active_camera;
}

static ns_texture *g_camera_frame;
static guint g_camera_frame_serial;

void
ns_camera_release(void)
{
    if (g_active_camera_refs > 0 && --g_active_camera_refs == 0) {
        ns_camera_close(g_active_camera);
        g_active_camera = NULL;
        ns_texture_clear(&g_camera_frame);
    }
}

static ns_texture *ns_camera_next_frame(ns_camera *cam);

ns_texture *
ns_camera_current_frame(guint *serial)
{
    if (!g_active_camera) return NULL;
    ns_texture *next = ns_camera_next_frame(g_active_camera);
    if (next) {
        ns_texture_unref(g_camera_frame);
        g_camera_frame = next;
        g_camera_frame_serial++;
    }
    if (!g_camera_frame || (serial && *serial == g_camera_frame_serial))
        return NULL;
    if (serial) *serial = g_camera_frame_serial;
    return ns_texture_ref(g_camera_frame);
}

ns_camera *
ns_camera_active(void)
{
    return g_active_camera;
}

#if defined(__linux__)

#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/videodev2.h>

#define NS_CAMERA_BUFFERS 4
#define NS_CAMERA_MAX_SIDE 8192

typedef struct ns_camera_buf {
    void  *start;
    size_t length;
} ns_camera_buf;

struct ns_camera {
    int            fd;
    char          *device;
    int            width;
    int            height;
    guint32        pixfmt;
    guint32        stride;
    ns_camera_buf  bufs[NS_CAMERA_BUFFERS];
    guint          n_bufs;
    gboolean       streaming;
};

static int
xioctl(int fd, unsigned long req, void *arg)
{
    int r;
    do { r = ioctl(fd, req, arg); } while (r < 0 && errno == EINTR);
    return r;
}

static void
yuyv_to_bgra(const guint8 *src, int width, int height, gsize src_stride,
             guint8 *dst, gsize dst_stride)
{
    for (int y = 0; y < height; y++) {
        const guint8 *s = src + (gsize)y * src_stride;
        guint8 *d = dst + (gsize)y * dst_stride;
        for (int x = 0; x + 1 < width; x += 2) {
            int y0 = s[0], u = s[1], y1 = s[2], v = s[3];
            s += 4;
            for (int k = 0; k < 2; k++) {
                int yy = (k == 0 ? y0 : y1) - 16;
                int uu = u - 128, vv = v - 128;
                int r = (298 * yy + 409 * vv + 128) >> 8;
                int g = (298 * yy - 100 * uu - 208 * vv + 128) >> 8;
                int b = (298 * yy + 516 * uu + 128) >> 8;
                d[0] = (guint8)(b < 0 ? 0 : b > 255 ? 255 : b);
                d[1] = (guint8)(g < 0 ? 0 : g > 255 ? 255 : g);
                d[2] = (guint8)(r < 0 ? 0 : r > 255 ? 255 : r);
                d[3] = 255;
                d += 4;
            }
        }
    }
}

static void
ns_camera_unmap(ns_camera *cam)
{
    for (guint i = 0; i < cam->n_bufs; i++) {
        if (cam->bufs[i].start && cam->bufs[i].start != MAP_FAILED)
            munmap(cam->bufs[i].start, cam->bufs[i].length);
        cam->bufs[i].start = NULL;
    }
    cam->n_bufs = 0;
}

static ns_camera *
ns_camera_open(const char *device)
{
    if (!device || !*device) device = "/dev/video0";
    int fd = open(device, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return NULL;

    struct v4l2_capability cap;
    memset(&cap, 0, sizeof cap);
    if (xioctl(fd, VIDIOC_QUERYCAP, &cap) != 0 ||
        !(cap.capabilities & V4L2_CAP_VIDEO_CAPTURE)) {
        close(fd);
        return NULL;
    }

    struct v4l2_format fmt;
    memset(&fmt, 0, sizeof fmt);
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    fmt.fmt.pix.width = 640;
    fmt.fmt.pix.height = 480;
    fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_MJPEG;
    fmt.fmt.pix.field = V4L2_FIELD_ANY;
    if (xioctl(fd, VIDIOC_S_FMT, &fmt) != 0) {
        memset(&fmt, 0, sizeof fmt);
        fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        fmt.fmt.pix.width = 640;
        fmt.fmt.pix.height = 480;
        fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_YUYV;
        fmt.fmt.pix.field = V4L2_FIELD_ANY;
        if (xioctl(fd, VIDIOC_S_FMT, &fmt) != 0) {
            close(fd);
            return NULL;
        }
    }
    if (fmt.fmt.pix.pixelformat != V4L2_PIX_FMT_MJPEG &&
        fmt.fmt.pix.pixelformat != V4L2_PIX_FMT_YUYV) {
        close(fd);
        return NULL;
    }

    struct v4l2_requestbuffers req;
    memset(&req, 0, sizeof req);
    req.count = NS_CAMERA_BUFFERS;
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    req.memory = V4L2_MEMORY_MMAP;
    gboolean geometry_ok =
        fmt.fmt.pix.width > 0 && fmt.fmt.pix.width <= NS_CAMERA_MAX_SIDE &&
        fmt.fmt.pix.height > 0 && fmt.fmt.pix.height <= NS_CAMERA_MAX_SIDE &&
        (fmt.fmt.pix.pixelformat != V4L2_PIX_FMT_YUYV ||
         fmt.fmt.pix.width % 2 == 0);
    if (!geometry_ok || xioctl(fd, VIDIOC_REQBUFS, &req) != 0 ||
        req.count < 2) {
        close(fd);
        return NULL;
    }

    ns_camera *cam = g_new0(ns_camera, 1);
    cam->fd = fd;
    cam->device = g_strdup(device);
    cam->width = (int)fmt.fmt.pix.width;
    cam->height = (int)fmt.fmt.pix.height;
    cam->pixfmt = fmt.fmt.pix.pixelformat;
    cam->stride = fmt.fmt.pix.bytesperline >= fmt.fmt.pix.width * 2
        ? fmt.fmt.pix.bytesperline : fmt.fmt.pix.width * 2;

    for (guint i = 0; i < req.count && i < NS_CAMERA_BUFFERS; i++) {
        struct v4l2_buffer buf;
        memset(&buf, 0, sizeof buf);
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = i;
        if (xioctl(fd, VIDIOC_QUERYBUF, &buf) != 0 || buf.length == 0) break;
        cam->bufs[i].length = buf.length;
        cam->bufs[i].start = mmap(NULL, buf.length, PROT_READ | PROT_WRITE,
                                  MAP_SHARED, fd, buf.m.offset);
        if (cam->bufs[i].start == MAP_FAILED) {
            cam->bufs[i].start = NULL;
            break;
        }
        cam->n_bufs++;
    }
    if (cam->n_bufs < 2) {
        ns_camera_close(cam);
        return NULL;
    }

    for (guint i = 0; i < cam->n_bufs; i++) {
        struct v4l2_buffer buf;
        memset(&buf, 0, sizeof buf);
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = i;
        if (xioctl(fd, VIDIOC_QBUF, &buf) != 0) {
            ns_camera_close(cam);
            return NULL;
        }
    }
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (xioctl(fd, VIDIOC_STREAMON, &type) != 0) {
        ns_camera_close(cam);
        return NULL;
    }
    cam->streaming = TRUE;
    return cam;
}

static ns_texture *
ns_camera_next_frame(ns_camera *cam)
{
    if (!cam || !cam->streaming) return NULL;

    struct v4l2_buffer buf;
    memset(&buf, 0, sizeof buf);
    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buf.memory = V4L2_MEMORY_MMAP;
    if (xioctl(cam->fd, VIDIOC_DQBUF, &buf) != 0)
        return NULL;
    if (buf.index >= cam->n_bufs || !cam->bufs[buf.index].start) return NULL;

    const guint8 *data = cam->bufs[buf.index].start;
    gsize used = MIN((gsize)buf.bytesused, cam->bufs[buf.index].length);
    ns_texture *tex = NULL;

    if (cam->pixfmt == V4L2_PIX_FMT_MJPEG) {
        int w = 0, h = 0;
        tex = ns_image_decode_bytes(data, used, &w, &h);
        if (tex) {
            cam->width = w;
            cam->height = h;
        }
    } else if (cam->pixfmt == V4L2_PIX_FMT_YUYV &&
               cam->width > 0 && cam->height > 0 &&
               cam->width <= NS_CAMERA_MAX_SIDE &&
               cam->height <= NS_CAMERA_MAX_SIDE &&
               (gsize)cam->stride <= used / (gsize)cam->height) {
        gsize stride = (gsize)cam->width * 4;
        gsize buf_len = stride * (gsize)cam->height;
        guint8 *bgra = g_malloc0(buf_len);
        yuyv_to_bgra(data, cam->width, cam->height,
                     (gsize)cam->stride, bgra, stride);
        GBytes *bytes = g_bytes_new_take(bgra, buf_len);
        tex = ns_texture_new(cam->width, cam->height,
                             NS_TEXTURE_BGRA_PREMULTIPLIED, bytes, stride);
        g_bytes_unref(bytes);
    }

    xioctl(cam->fd, VIDIOC_QBUF, &buf);
    return tex;
}

const char *ns_camera_device(const ns_camera *cam) { return cam ? cam->device : NULL; }

static void
ns_camera_close(ns_camera *cam)
{
    if (!cam) return;
    if (cam->streaming) {
        enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        xioctl(cam->fd, VIDIOC_STREAMOFF, &type);
    }
    ns_camera_unmap(cam);
    if (cam->fd >= 0) close(cam->fd);
    g_free(cam->device);
    g_free(cam);
}

static char *
ns_camera_label_for(const char *device)
{
    int fd = open(device, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return NULL;
    struct v4l2_capability cap;
    memset(&cap, 0, sizeof cap);
    char *label = NULL;
    if (xioctl(fd, VIDIOC_QUERYCAP, &cap) == 0 &&
        (cap.capabilities & V4L2_CAP_VIDEO_CAPTURE) &&
        cap.card[0])
        label = g_strndup((const char *)cap.card, sizeof cap.card);
    close(fd);
    return label;
}

GPtrArray *
ns_camera_enumerate(void)
{
    GPtrArray *out = g_ptr_array_new();
    for (int i = 0; i < 64; i++) {
        char dev[32];
        g_snprintf(dev, sizeof dev, "/dev/video%d", i);
        if (!g_file_test(dev, G_FILE_TEST_EXISTS)) continue;
        char *label = ns_camera_label_for(dev);
        if (!label) continue;
        ns_camera_info *info = g_new0(ns_camera_info, 1);
        info->device = g_strdup(dev);
        info->label = label;
        g_ptr_array_add(out, info);
    }
    return out;
}

#elif defined(NS_HAVE_SDL)

#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>

#include "mic.h"

#define NS_CAMERA_MAX_SIDE 8192

typedef struct {
    SDL_InitFlags (SDLCALL *was_init)(SDL_InitFlags flags);
    bool (SDLCALL *init_sub_system)(SDL_InitFlags flags);
    SDL_CameraID *(SDLCALL *get_cameras)(int *count);
    const char *(SDLCALL *get_camera_name)(SDL_CameraID id);
    SDL_Camera *(SDLCALL *open_camera)(SDL_CameraID id, const SDL_CameraSpec *spec);
    SDL_Surface *(SDLCALL *acquire_frame)(SDL_Camera *camera, Uint64 *timestamp);
    void (SDLCALL *release_frame)(SDL_Camera *camera, SDL_Surface *frame);
    void (SDLCALL *close_camera)(SDL_Camera *camera);
    SDL_Surface *(SDLCALL *convert_surface)(SDL_Surface *surface,
                                            SDL_PixelFormat format);
    void (SDLCALL *destroy_surface)(SDL_Surface *surface);
    void (SDLCALL *release)(void *mem);
} ns_camera_sdl;

struct ns_camera {
    SDL_Camera *handle;
    char       *device;
};

static ns_camera_sdl g_cam_sdl;
static int g_cam_sdl_state;

static gboolean
ns_camera_sdl_ready(void)
{
    if (g_cam_sdl_state) return g_cam_sdl_state > 0;
    g_cam_sdl_state = -1;
    const struct { const char *name; gpointer *slot; } syms[] = {
        { "SDL_WasInit", (gpointer *)&g_cam_sdl.was_init },
        { "SDL_InitSubSystem", (gpointer *)&g_cam_sdl.init_sub_system },
        { "SDL_GetCameras", (gpointer *)&g_cam_sdl.get_cameras },
        { "SDL_GetCameraName", (gpointer *)&g_cam_sdl.get_camera_name },
        { "SDL_OpenCamera", (gpointer *)&g_cam_sdl.open_camera },
        { "SDL_AcquireCameraFrame", (gpointer *)&g_cam_sdl.acquire_frame },
        { "SDL_ReleaseCameraFrame", (gpointer *)&g_cam_sdl.release_frame },
        { "SDL_CloseCamera", (gpointer *)&g_cam_sdl.close_camera },
        { "SDL_ConvertSurface", (gpointer *)&g_cam_sdl.convert_surface },
        { "SDL_DestroySurface", (gpointer *)&g_cam_sdl.destroy_surface },
        { "SDL_free", (gpointer *)&g_cam_sdl.release },
    };
    for (gsize i = 0; i < G_N_ELEMENTS(syms); i++) {
        *syms[i].slot = ns_mic_sdl_symbol(syms[i].name);
        if (!*syms[i].slot) return FALSE;
    }
    if (!(g_cam_sdl.was_init(SDL_INIT_CAMERA) & SDL_INIT_CAMERA) &&
        !g_cam_sdl.init_sub_system(SDL_INIT_CAMERA))
        return FALSE;
    g_cam_sdl_state = 1;
    return TRUE;
}

GPtrArray *
ns_camera_enumerate(void)
{
    GPtrArray *out = g_ptr_array_new();
    if (!ns_camera_sdl_ready()) return out;
    int count = 0;
    SDL_CameraID *ids = g_cam_sdl.get_cameras(&count);
    for (int i = 0; ids && i < count && i < 64; i++) {
        const char *name = g_cam_sdl.get_camera_name(ids[i]);
        ns_camera_info *info = g_new0(ns_camera_info, 1);
        info->device = g_strdup_printf("camera-%d", i);
        info->label = g_strdup(name && *name ? name : "Camera");
        g_ptr_array_add(out, info);
    }
    if (ids) g_cam_sdl.release(ids);
    return out;
}

static ns_camera *
ns_camera_open(const char *device)
{
    (void)device;
    if (!ns_camera_sdl_ready()) return NULL;
    int count = 0;
    SDL_CameraID *ids = g_cam_sdl.get_cameras(&count);
    SDL_Camera *handle = NULL;
    if (ids && count > 0) {
        SDL_CameraSpec spec = { SDL_PIXELFORMAT_BGRA32, SDL_COLORSPACE_SRGB,
                                640, 480, 30, 1 };
        handle = g_cam_sdl.open_camera(ids[0], &spec);
    }
    if (ids) g_cam_sdl.release(ids);
    if (!handle) return NULL;
    ns_camera *cam = g_new0(ns_camera, 1);
    cam->handle = handle;
    cam->device = g_strdup("camera-0");
    return cam;
}

ns_texture *
ns_camera_next_frame(ns_camera *cam)
{
    if (!cam || !cam->handle) return NULL;
    Uint64 timestamp = 0;
    SDL_Surface *frame = g_cam_sdl.acquire_frame(cam->handle, &timestamp);
    if (!frame) return NULL;
    SDL_Surface *bgra = frame->format == SDL_PIXELFORMAT_BGRA32
        ? frame : g_cam_sdl.convert_surface(frame, SDL_PIXELFORMAT_BGRA32);
    ns_texture *tex = NULL;
    if (bgra && bgra->pixels && bgra->w > 0 && bgra->h > 0 &&
        bgra->w <= NS_CAMERA_MAX_SIDE && bgra->h <= NS_CAMERA_MAX_SIDE &&
        bgra->pitch >= bgra->w * 4) {
        gsize stride = (gsize)bgra->w * 4;
        gsize len = stride * (gsize)bgra->h;
        guint8 *pixels = g_malloc(len);
        for (int y = 0; y < bgra->h; y++) {
            guint8 *row = pixels + (gsize)y * stride;
            memcpy(row, (const guint8 *)bgra->pixels + (gsize)y * (gsize)bgra->pitch,
                   stride);
            for (int x = 0; x < bgra->w; x++) row[(gsize)x * 4 + 3] = 255;
        }
        GBytes *bytes = g_bytes_new_take(pixels, len);
        tex = ns_texture_new(bgra->w, bgra->h, NS_TEXTURE_BGRA_PREMULTIPLIED,
                             bytes, stride);
        g_bytes_unref(bytes);
    }
    if (bgra && bgra != frame) g_cam_sdl.destroy_surface(bgra);
    g_cam_sdl.release_frame(cam->handle, frame);
    return tex;
}

const char *ns_camera_device(const ns_camera *cam) { return cam ? cam->device : NULL; }

static void
ns_camera_close(ns_camera *cam)
{
    if (!cam) return;
    if (cam->handle) g_cam_sdl.close_camera(cam->handle);
    g_free(cam->device);
    g_free(cam);
}

#else

struct ns_camera { int unused; };

static ns_camera *ns_camera_open(const char *device) { (void)device; return NULL; }
ns_texture *ns_camera_next_frame(ns_camera *cam) { (void)cam; return NULL; }
const char *ns_camera_device(const ns_camera *cam) { (void)cam; return NULL; }
static void ns_camera_close(ns_camera *cam) { (void)cam; }
GPtrArray  *ns_camera_enumerate(void) { return g_ptr_array_new(); }

#endif
