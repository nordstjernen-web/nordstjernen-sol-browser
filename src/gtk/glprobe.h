/* Nordstjernen — tells whether the GPU driver can run GTK's OpenGL renderers. */
#ifndef NS_GLPROBE_H
#define NS_GLPROBE_H

#include <glib.h>

typedef enum {
    NS_GL_TOOLKIT_UNKNOWN,
    NS_GL_TOOLKIT_CAPABLE,
    NS_GL_TOOLKIT_INCAPABLE,
} ns_gl_toolkit_support;

ns_gl_toolkit_support ns_gl_probe_toolkit_gl(void);

#endif
