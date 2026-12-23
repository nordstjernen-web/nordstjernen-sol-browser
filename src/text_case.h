/* Nordstjernen: text-transform case mapping by language. */

#ifndef NS_TEXT_CASE_H
#define NS_TEXT_CASE_H

#include <glib.h>

G_BEGIN_DECLS

char *ns_text_transform(const char *src, const char *transform,
                        const char *language, gunichar before);

G_END_DECLS

#endif
