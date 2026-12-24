/* Nordstjernen — SQLite collation ordering encoded IndexedDB keys.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#ifndef NS_IDB_KEY_H
#define NS_IDB_KEY_H

#include <glib.h>
#include <sqlite3.h>

gboolean ns_idb_key_register_collation(sqlite3 *db);

#endif
