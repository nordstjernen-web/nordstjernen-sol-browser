/* Nordstjernen — toolkit-independent offscreen GLES context for WebGL.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#ifndef NS_GLCTX_H
#define NS_GLCTX_H

#include <glib.h>

G_BEGIN_DECLS

typedef struct ns_gl_context ns_gl_context;

typedef enum {
    NS_GL_TOOLKIT_UNKNOWN,
    NS_GL_TOOLKIT_CAPABLE,
    NS_GL_TOOLKIT_INCAPABLE,
} ns_gl_toolkit_support;

ns_gl_toolkit_support ns_gl_probe_toolkit_gl(void);

ns_gl_context *ns_gl_context_create(void);
gboolean       ns_gl_context_make_current(ns_gl_context *c);
void           ns_gl_context_release(ns_gl_context *c);
void           ns_gl_context_destroy(ns_gl_context *c);
void           ns_gl_prepare_for_sandbox(void);

G_END_DECLS

#endif
