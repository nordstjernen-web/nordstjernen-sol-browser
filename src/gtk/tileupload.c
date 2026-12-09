/* Nordstjernen: uploads page tiles straight into GL textures when GTK draws with GL. */

#include "tileupload.h"

#include <epoxy/gl.h>

#ifndef GL_BGRA_EXT
#define GL_BGRA_EXT 0x80E1
#endif

typedef struct {
    GdkGLContext *context;
    gboolean      es;
} TileUploader;

static TileUploader *uploader;
static gsize uploader_once;
static GMutex upload_lock;
static GMutex dead_lock;
static GArray *dead_ids;
static gboolean drain_scheduled;

static gboolean
renderer_draws_with_gl(GtkWidget *widget)
{
    GtkNative *native = gtk_widget_get_native(widget);
    GskRenderer *renderer = native ? gtk_native_get_renderer(native) : NULL;
    return renderer && GSK_IS_GL_RENDERER(renderer);
}

static TileUploader *
uploader_new(GdkDisplay *display)
{
    GError *err = NULL;
    GdkGLContext *context = gdk_display_create_gl_context(display, &err);
    if (!context || !gdk_gl_context_realize(context, &err)) {
        g_clear_error(&err);
        g_clear_object(&context);
        return NULL;
    }
    gdk_gl_context_make_current(context);
    gboolean es = gdk_gl_context_get_use_es(context);
    gboolean usable =
        !es || epoxy_has_gl_extension("GL_EXT_texture_format_BGRA8888");
    gdk_gl_context_clear_current();
    if (!usable) {
        g_object_unref(context);
        return NULL;
    }
    TileUploader *up = g_new0(TileUploader, 1);
    up->context = context;
    up->es = es;
    dead_ids = g_array_new(FALSE, FALSE, sizeof(GLuint));
    return up;
}

void
ns_tile_upload_init(GtkWidget *widget)
{
    if (!widget || !g_once_init_enter(&uploader_once))
        return;
    TileUploader *up = NULL;
    if (renderer_draws_with_gl(widget))
        up = uploader_new(gtk_widget_get_display(widget));
    g_atomic_pointer_set(&uploader, up);
    g_once_init_leave(&uploader_once, 1);
}

static void
delete_released_textures(void)
{
    g_mutex_lock(&dead_lock);
    if (dead_ids->len > 0) {
        glDeleteTextures((GLsizei)dead_ids->len,
                         &g_array_index(dead_ids, GLuint, 0));
        g_array_set_size(dead_ids, 0);
    }
    g_mutex_unlock(&dead_lock);
}

gboolean
ns_tile_upload_begin(void)
{
    TileUploader *up = g_atomic_pointer_get(&uploader);
    if (!up)
        return FALSE;
    g_mutex_lock(&upload_lock);
    gdk_gl_context_make_current(up->context);
    if (gdk_gl_context_get_current() != up->context) {
        g_mutex_unlock(&upload_lock);
        return FALSE;
    }
    delete_released_textures();
    return TRUE;
}

gboolean
ns_tile_upload_available(void)
{
    return g_atomic_pointer_get(&uploader) != NULL;
}

static gboolean
drain_released_textures(gpointer data)
{
    (void)data;
    g_mutex_lock(&dead_lock);
    drain_scheduled = FALSE;
    g_mutex_unlock(&dead_lock);
    GdkGLContext *previous = gdk_gl_context_get_current();
    if (previous)
        g_object_ref(previous);
    if (ns_tile_upload_begin())
        ns_tile_upload_end();
    if (previous) {
        gdk_gl_context_make_current(previous);
        g_object_unref(previous);
    }
    return G_SOURCE_REMOVE;
}

static void
tile_texture_released(gpointer data)
{
    GLuint id = GPOINTER_TO_UINT(data);
    g_mutex_lock(&dead_lock);
    g_array_append_val(dead_ids, id);
    gboolean schedule = !drain_scheduled;
    drain_scheduled = TRUE;
    g_mutex_unlock(&dead_lock);
    if (schedule)
        g_idle_add(drain_released_textures, NULL);
}

GdkTexture *
ns_tile_upload_texture(const unsigned char *pixels, int width, int height)
{
    TileUploader *up = g_atomic_pointer_get(&uploader);
    if (!up || !pixels || width <= 0 || height <= 0)
        return NULL;
    GLuint id = 0;
    glGenTextures(1, &id);
    if (!id)
        return NULL;
    for (int i = 0; i < 8 && glGetError() != GL_NO_ERROR; i++) {
    }
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, up->es ? GL_BGRA_EXT : GL_RGBA8, width,
                 height, 0, up->es ? GL_BGRA_EXT : GL_BGRA, GL_UNSIGNED_BYTE,
                 pixels);
    glBindTexture(GL_TEXTURE_2D, 0);
    if (glGetError() != GL_NO_ERROR) {
        glDeleteTextures(1, &id);
        return NULL;
    }
    GdkGLTextureBuilder *builder = gdk_gl_texture_builder_new();
    gdk_gl_texture_builder_set_context(builder, up->context);
    gdk_gl_texture_builder_set_id(builder, id);
    gdk_gl_texture_builder_set_width(builder, width);
    gdk_gl_texture_builder_set_height(builder, height);
    gdk_gl_texture_builder_set_format(builder,
                                      GDK_MEMORY_R8G8B8A8_PREMULTIPLIED);
    GdkTexture *tex = gdk_gl_texture_builder_build(
        builder, tile_texture_released, GUINT_TO_POINTER(id));
    g_object_unref(builder);
    if (!tex)
        glDeleteTextures(1, &id);
    return tex;
}

void
ns_tile_upload_end(void)
{
    glFinish();
    gdk_gl_context_clear_current();
    g_mutex_unlock(&upload_lock);
}
