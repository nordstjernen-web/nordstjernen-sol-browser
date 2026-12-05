/* Nordstjernen — read files out of packed extensions (.zip, .xpi, .crx) in place.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#ifndef NS_EXT_ARCHIVE_H
#define NS_EXT_ARCHIVE_H

#include <glib.h>

G_BEGIN_DECLS

typedef struct ns_ext_archive ns_ext_archive;

gboolean        ns_ext_archive_is_package(const char *path);
ns_ext_archive *ns_ext_archive_open(const char *path);
void            ns_ext_archive_free(ns_ext_archive *archive);
GBytes         *ns_ext_archive_read(ns_ext_archive *archive, const char *name);

G_END_DECLS

#endif
