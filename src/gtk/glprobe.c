/* Nordstjernen — tells whether the GPU driver can run GTK's OpenGL renderers. */
#include "glprobe.h"

#include <string.h>

#include <epoxy/egl.h>

static gboolean
probe_context(EGLDisplay d, EGLenum api, EGLint renderable,
              EGLint major, EGLint minor, EGLint profile_mask)
{
    if (!eglBindAPI(api)) return FALSE;
    const EGLint config_attrs[] = {
        EGL_SURFACE_TYPE,    EGL_DONT_CARE,
        EGL_RENDERABLE_TYPE, renderable,
        EGL_NONE,
    };
    EGLConfig config;
    EGLint n = 0;
    if (!eglChooseConfig(d, config_attrs, &config, 1, &n) || n < 1)
        return FALSE;
    EGLint context_attrs[] = {
        EGL_CONTEXT_MAJOR_VERSION, major,
        EGL_CONTEXT_MINOR_VERSION, minor,
        EGL_NONE, EGL_NONE,
        EGL_NONE,
    };
    if (profile_mask) {
        context_attrs[4] = EGL_CONTEXT_OPENGL_PROFILE_MASK;
        context_attrs[5] = profile_mask;
    }
    EGLContext context = eglCreateContext(d, config, EGL_NO_CONTEXT,
                                          context_attrs);
    if (context == EGL_NO_CONTEXT) return FALSE;
    eglDestroyContext(d, context);
    return TRUE;
}

ns_gl_toolkit_support
ns_gl_probe_toolkit_gl(void)
{
    const char *exts = eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS);
    PFNEGLGETPLATFORMDISPLAYEXTPROC get_platform_display =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)
            eglGetProcAddress("eglGetPlatformDisplayEXT");
    if (!exts || !get_platform_display ||
        !strstr(exts, "EGL_MESA_platform_surfaceless"))
        return NS_GL_TOOLKIT_UNKNOWN;
    EGLDisplay d = get_platform_display(EGL_PLATFORM_SURFACELESS_MESA,
                                        EGL_DEFAULT_DISPLAY, NULL);
    EGLint egl_major = 0, egl_minor = 0;
    if (d == EGL_NO_DISPLAY || !eglInitialize(d, &egl_major, &egl_minor))
        return NS_GL_TOOLKIT_UNKNOWN;
    gboolean capable =
        probe_context(d, EGL_OPENGL_ES_API, EGL_OPENGL_ES3_BIT, 3, 0, 0) ||
        probe_context(d, EGL_OPENGL_API, EGL_OPENGL_BIT, 3, 3,
                      EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT) ||
        probe_context(d, EGL_OPENGL_API, EGL_OPENGL_BIT, 3, 3,
                      EGL_CONTEXT_OPENGL_COMPATIBILITY_PROFILE_BIT);
    eglBindAPI(EGL_OPENGL_ES_API);
    eglTerminate(d);
    return capable ? NS_GL_TOOLKIT_CAPABLE : NS_GL_TOOLKIT_INCAPABLE;
}
