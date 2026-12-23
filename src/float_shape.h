/* Nordstjernen: the area a shape-outside float keeps lines out of. */

#ifndef NS_FLOAT_SHAPE_H
#define NS_FLOAT_SHAPE_H

#include <glib.h>
#include "css_shape.h"

G_BEGIN_DECLS

typedef struct ns_float_shape ns_float_shape;

ns_float_shape *ns_float_shape_new(const ns_clip_shape *shape, double margin);
ns_float_shape *ns_float_shape_new_alpha(const guint8 *alpha, int stride,
                                         int width, int height,
                                         double threshold, double margin);
ns_float_shape *ns_float_shape_ref(ns_float_shape *s);
void ns_float_shape_unref(ns_float_shape *s);
gboolean ns_float_shape_extent(const ns_float_shape *s, double top,
                               double bottom, double *left, double *right);

G_END_DECLS

#endif
