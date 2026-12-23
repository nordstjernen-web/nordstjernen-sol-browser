/* Nordstjernen: the transform a CSS offset-path gives a box. */

#ifndef NS_MOTION_PATH_H
#define NS_MOTION_PATH_H

#include <glib.h>
#include "layout.h"

G_BEGIN_DECLS

gboolean ns_box_has_transform_values(const ns_box *b);
void ns_box_effective_transform(const ns_box *b,
                                const ns_css_transform *transform_override,
                                ns_css_transform *out);

G_END_DECLS

#endif
