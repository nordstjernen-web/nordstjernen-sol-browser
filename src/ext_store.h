/* Nordstjernen — key/value state of browser extensions, one file per key.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#ifndef NS_EXT_STORE_H
#define NS_EXT_STORE_H

#include <glib.h>

G_BEGIN_DECLS

#define NS_EXT_SESSION_ENV "NS_EXT_SESSION"

gboolean   ns_ext_store_area_is_internal(const char *area);
char      *ns_ext_store_get(const char *id, const char *area, const char *key);
gboolean   ns_ext_store_set(const char *id, const char *area, const char *key,
                            const char *json);
void       ns_ext_store_remove(const char *id, const char *area,
                               const char *key);
GPtrArray *ns_ext_store_keys(const char *id, const char *area);
void       ns_ext_store_clear(const char *id, const char *area);
char      *ns_ext_store_stamp(const char *id, const char *area);

G_END_DECLS

#endif
