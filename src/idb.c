/* Nordstjernen — SQLite-backed IndexedDB storage.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#include "idb.h"

#include <glib.h>
#include <glib/gstdio.h>
#include <gio/gio.h>
#include <sqlite3.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "db.h"
#include "idb_key.h"
#include "js.h"

typedef struct ns_idb_db {
    sqlite3 *db;
    char    *path;
    guint64  last_used;
    gint     refs;
} ns_idb_db;

static JSValue ns_idb_throw(JSContext *ctx, const char *name, const char *message);

#define NS_IDB_MAX_OPEN 16
#define NS_IDB_SIBLING_TTL_US (G_USEC_PER_SEC * 5)

static GHashTable *g_idb_handles;
static guint64     g_idb_clock;
static guint64     g_idb_clears;
static GMutex      g_idb_lock;

static void
ns_idb_db_unref(ns_idb_db *h)
{
    if (!h || !g_atomic_int_dec_and_test(&h->refs)) return;
    if (h->db) sqlite3_close(h->db);
    g_free(h->path);
    g_free(h);
}

static void
ns_idb_db_close(ns_idb_db *h)
{
    ns_idb_db_unref(h);
}

static void
ns_idb_cache_evict(const char *key)
{
    g_mutex_lock(&g_idb_lock);
    if (g_idb_handles && key)
        g_hash_table_remove(g_idb_handles, key);
    g_mutex_unlock(&g_idb_lock);
}

static void
ns_idb_cache_trim(void)
{
    if (!g_idb_handles ||
        g_hash_table_size(g_idb_handles) <= NS_IDB_MAX_OPEN)
        return;
    GHashTableIter it;
    gpointer k, v;
    const char *lru_disk = NULL, *lru_mem = NULL;
    guint64 lru_disk_stamp = G_MAXUINT64, lru_mem_stamp = G_MAXUINT64;
    g_hash_table_iter_init(&it, g_idb_handles);
    while (g_hash_table_iter_next(&it, &k, &v)) {
        ns_idb_db *h = v;
        if (h->path && strcmp(h->path, ":memory:") == 0) {
            if (h->last_used < lru_mem_stamp) {
                lru_mem_stamp = h->last_used;
                lru_mem = k;
            }
        } else if (h->last_used < lru_disk_stamp) {
            lru_disk_stamp = h->last_used;
            lru_disk = k;
        }
    }
    const char *victim = lru_disk ? lru_disk : lru_mem;
    if (victim)
        g_hash_table_remove(g_idb_handles, victim);
}

static JSValue
ns_idb_throw(JSContext *ctx, const char *name, const char *message)
{
    return JS_ThrowDOMException(ctx, name ? name : "UnknownError",
                                "%s", message ? message : "");
}

static JSValue
ns_idb_throw_sql(JSContext *ctx, sqlite3 *db)
{
    return ns_idb_throw(ctx, "UnknownError", db ? sqlite3_errmsg(db) : "SQLite error");
}

static gboolean
ns_idb_end_transaction(sqlite3 *db, gboolean ok)
{
    if (ok && sqlite3_exec(db, "COMMIT", NULL, NULL, NULL) == SQLITE_OK)
        return TRUE;
    sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
    return FALSE;
}

static void
ns_idb_free_cstrings(JSContext *ctx, int n, ...)
{
    va_list ap;
    va_start(ap, n);
    for (int i = 0; i < n; i++) {
        const char *s = va_arg(ap, const char *);
        if (s) JS_FreeCString(ctx, s);
    }
    va_end(ap);
}

static char *
ns_idb_hash_string(const char *input)
{
    return g_compute_checksum_for_string(G_CHECKSUM_SHA256, input, -1);
}

static const char *
ns_idb_partition(JSContext *ctx)
{
    ns_js *js = JS_GetContextOpaque(ctx);
    const char *partition = ns_js_realm_storage_partition(js, ctx);
    if (!partition || !*partition || strcmp(partition, "null") == 0 ||
        g_str_has_prefix(partition, "opaque://"))
        return NULL;
    return partition;
}

static char *
ns_idb_partition_dir(JSContext *ctx)
{
    const ns_config *cfg = ns_config_get();
    if (cfg && cfg->private_mode) return NULL;
    const char *partition = ns_idb_partition(ctx);
    if (!partition) return NULL;
    g_autofree char *hash = ns_idb_hash_string(partition);
    char *dir = g_build_filename(g_get_user_data_dir(), NS_APP_DIR_NAME,
                                 "indexeddb", hash, NULL);
    g_mkdir_with_parents(dir, 0700);
    g_chmod(dir, 0700);
#ifndef G_OS_WIN32
    char *resolved = realpath(dir, NULL);
    if (resolved) {
        g_free(dir);
        dir = g_strdup(resolved);
        free(resolved);
    }
#endif
    return dir;
}

static char *
ns_idb_path_for_name(JSContext *ctx, const char *name)
{
    if (!name || !*name || !ns_idb_partition(ctx)) return NULL;
    const ns_config *cfg = ns_config_get();
    if (cfg && cfg->private_mode) return g_strdup(":memory:");
    g_autofree char *dir = ns_idb_partition_dir(ctx);
    if (!dir) return NULL;
    g_autofree char *hash = ns_idb_hash_string(name);
    g_autofree char *file = g_strdup_printf("%s.sqlite", hash);
    return g_build_filename(dir, file, NULL);
}

static gboolean
ns_idb_exec(sqlite3 *db, const char *sql)
{
    return ns_db_exec(db, sql, "idb");
}

#define NS_IDB_MAX_ORIGIN_PAGES (256 * 1024)
#define NS_IDB_PAGE_BYTES 4096
#define NS_IDB_SQLITE_MAX_PAGES 4294967294LL

static gint64
ns_idb_disk_quota_pages(void)
{
    const ns_config *cfg = ns_config_get();
    if (cfg && cfg->private_mode) return NS_IDB_MAX_ORIGIN_PAGES;
    g_autoptr(GFile) dir = g_vfs_get_file_for_path(g_vfs_get_local(),
                                                   g_get_user_data_dir());
    g_autoptr(GFileInfo) info = g_file_query_filesystem_info(
        dir, G_FILE_ATTRIBUTE_FILESYSTEM_SIZE, NULL, NULL);
    if (!info) return NS_IDB_MAX_ORIGIN_PAGES;
    guint64 size = g_file_info_get_attribute_uint64(
        info, G_FILE_ATTRIBUTE_FILESYSTEM_SIZE);
    guint64 pages = size / 10 * 6 / NS_IDB_PAGE_BYTES;
    if (pages < NS_IDB_MAX_ORIGIN_PAGES) return NS_IDB_MAX_ORIGIN_PAGES;
    return (gint64)MIN(pages, (guint64)NS_IDB_SQLITE_MAX_PAGES);
}

static gint64
ns_idb_max_origin_pages(void)
{
    static gsize cached = 0;
    if (g_once_init_enter(&cached)) {
        gint64 pages = 0;
        const char *env = g_getenv("NS_IDB_MAX_ORIGIN_PAGES");
        if (env && *env) pages = g_ascii_strtoll(env, NULL, 10);
        if (pages > NS_IDB_SQLITE_MAX_PAGES) pages = NS_IDB_SQLITE_MAX_PAGES;
        if (pages <= 0) pages = ns_idb_disk_quota_pages();
        g_once_init_leave(&cached, (gsize)pages);
    }
    return (gint64)cached;
}

static gboolean
ns_idb_limit_pages(sqlite3 *db)
{
    g_autofree char *sql = g_strdup_printf("PRAGMA max_page_count=%" G_GINT64_FORMAT,
                                           ns_idb_max_origin_pages());
    return ns_idb_exec(db, sql);
}

static void
ns_idb_create_indexes(sqlite3 *db)
{
    ns_idb_exec(db, "DROP INDEX IF EXISTS idx_records_store");
    ns_idb_exec(db, "DROP INDEX IF EXISTS idx_index_records_lookup");
    ns_idb_exec(db, "CREATE INDEX IF NOT EXISTS idx_records_order "
                    "ON records(store,key COLLATE ns_idb_key)");
    ns_idb_exec(db, "CREATE INDEX IF NOT EXISTS idx_index_records_order "
                    "ON index_records(store,name,index_key COLLATE ns_idb_key,"
                    "primary_key COLLATE ns_idb_key)");
    ns_idb_exec(db, "CREATE INDEX IF NOT EXISTS idx_index_records_primary "
                    "ON index_records(store,primary_key)");
}

static gboolean
ns_idb_schema(sqlite3 *db)
{
    return ns_idb_key_register_collation(db) &&
           ns_idb_exec(db, "PRAGMA foreign_keys=ON") &&
           ns_idb_exec(db, "PRAGMA journal_mode=WAL") &&
           ns_idb_exec(db, "PRAGMA synchronous=NORMAL") &&
           ns_idb_exec(db, "PRAGMA cache_size=-512") &&
           ns_idb_limit_pages(db) &&
           ns_idb_exec(db, "CREATE TABLE IF NOT EXISTS meta("
                           "key TEXT PRIMARY KEY,value TEXT NOT NULL)") &&
           ns_idb_exec(db, "CREATE TABLE IF NOT EXISTS stores("
                           "name TEXT PRIMARY KEY,"
                           "key_path TEXT NOT NULL,"
                           "auto_increment INTEGER NOT NULL,"
                           "key_gen INTEGER NOT NULL DEFAULT 1)") &&
           ns_idb_exec(db, "CREATE TABLE IF NOT EXISTS records("
                           "store TEXT NOT NULL,"
                           "key TEXT NOT NULL,"
                           "value BLOB NOT NULL,"
                           "PRIMARY KEY(store,key),"
                           "FOREIGN KEY(store) REFERENCES stores(name) "
                           "ON DELETE CASCADE ON UPDATE CASCADE)") &&
           ns_idb_exec(db, "CREATE TABLE IF NOT EXISTS indexes("
                           "store TEXT NOT NULL,"
                           "name TEXT NOT NULL,"
                           "key_path TEXT NOT NULL,"
                           "unique_index INTEGER NOT NULL,"
                           "multi_entry INTEGER NOT NULL,"
                           "PRIMARY KEY(store,name),"
                           "FOREIGN KEY(store) REFERENCES stores(name) "
                           "ON DELETE CASCADE ON UPDATE CASCADE)") &&
           ns_idb_exec(db, "CREATE TABLE IF NOT EXISTS index_records("
                           "store TEXT NOT NULL,"
                           "name TEXT NOT NULL,"
                           "index_key TEXT NOT NULL,"
                           "primary_key TEXT NOT NULL,"
                           "PRIMARY KEY(store,name,index_key,primary_key),"
                           "FOREIGN KEY(store,name) REFERENCES indexes(store,name) "
                           "ON DELETE CASCADE ON UPDATE CASCADE,"
                           "FOREIGN KEY(store,primary_key) REFERENCES records(store,key) "
                           "ON DELETE CASCADE ON UPDATE CASCADE)");
}

#ifdef SQLITE_OPEN_NOFOLLOW
#define NS_IDB_OPEN_FLAGS \
    (SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX | \
     SQLITE_OPEN_NOFOLLOW)
#else
#define NS_IDB_OPEN_FLAGS \
    (SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX)
#endif

static char *
ns_idb_cache_key(JSContext *ctx, const char *name)
{
    const char *partition = ns_idb_partition(ctx);
    if (!partition || !name || !*name) return NULL;
    return g_strdup_printf("%s\x1f%s", partition, name);
}

static gboolean
ns_idb_cleared_since(guint64 clears)
{
    g_mutex_lock(&g_idb_lock);
    gboolean cleared = g_idb_clears != clears;
    g_mutex_unlock(&g_idb_lock);
    return cleared;
}

static ns_idb_db *
ns_idb_open_db_once(JSContext *ctx, const char *name, gboolean *cleared)
{
    *cleared = FALSE;
    g_autofree char *key = ns_idb_cache_key(ctx, name);
    if (!key) return NULL;
    g_mutex_lock(&g_idb_lock);
    if (g_idb_handles) {
        ns_idb_db *cached = g_hash_table_lookup(g_idb_handles, key);
        if (cached) {
            cached->last_used = ++g_idb_clock;
            g_atomic_int_inc(&cached->refs);
            g_mutex_unlock(&g_idb_lock);
            return cached;
        }
    }
    guint64 clears = g_idb_clears;
    g_mutex_unlock(&g_idb_lock);
    g_autofree char *path = ns_idb_path_for_name(ctx, name);
    if (!path) return NULL;
    sqlite3 *db = ns_db_open(path, NS_IDB_OPEN_FLAGS, "idb");
    if (!db || !ns_idb_schema(db)) {
        if (db) sqlite3_close(db);
        *cleared = ns_idb_cleared_since(clears);
        return NULL;
    }
    ns_idb_create_indexes(db);
    ns_idb_db *h = g_new0(ns_idb_db, 1);
    h->db = db;
    h->path = g_strdup(path);
    h->refs = 2;
    g_mutex_lock(&g_idb_lock);
    if (g_idb_clears != clears) {
        g_mutex_unlock(&g_idb_lock);
        h->refs = 1;
        ns_idb_db_unref(h);
        *cleared = TRUE;
        return NULL;
    }
    h->last_used = ++g_idb_clock;
    if (!g_idb_handles)
        g_idb_handles = g_hash_table_new_full(g_str_hash, g_str_equal,
                                              g_free, (GDestroyNotify)ns_idb_db_unref);
    g_hash_table_insert(g_idb_handles, g_steal_pointer(&key), h);
    ns_idb_cache_trim();
    g_mutex_unlock(&g_idb_lock);
    return h;
}

static ns_idb_db *
ns_idb_open_db(JSContext *ctx, const char *name)
{
    gboolean cleared = FALSE;
    ns_idb_db *h;
    do {
        h = ns_idb_open_db_once(ctx, name, &cleared);
    } while (cleared);
    return h;
}

static void
ns_idb_empty_file(const char *path)
{
    sqlite3 *db = ns_db_open(path, NS_IDB_OPEN_FLAGS, "idb");
    if (!db) return;
    if (ns_idb_key_register_collation(db)) {
        ns_idb_exec(db, "PRAGMA foreign_keys=ON");
        ns_idb_exec(db, "DELETE FROM stores");
        ns_idb_exec(db, "DELETE FROM meta");
    }
    sqlite3_close(db);
}

static void
ns_idb_clear_dir(const char *dir)
{
    GDir *gd = g_dir_open(dir, 0, NULL);
    if (!gd) return;
    const char *entry = NULL;
    while ((entry = g_dir_read_name(gd)) != NULL) {
        if (!g_str_has_suffix(entry, ".sqlite")) continue;
        g_autofree char *path = g_build_filename(dir, entry, NULL);
        if (g_unlink(path) != 0) {
            ns_idb_empty_file(path);
            continue;
        }
        g_autofree char *wal = g_strconcat(path, "-wal", NULL);
        g_autofree char *shm = g_strconcat(path, "-shm", NULL);
        g_unlink(wal);
        g_unlink(shm);
    }
    g_dir_close(gd);
    g_rmdir(dir);
}

void
ns_idb_clear_origin(const char *origin)
{
    if (!origin || !*origin) return;
    g_autofree char *prefix = g_strconcat(origin, "\x1f", NULL);
    g_autofree char *hash = ns_idb_hash_string(origin);
    g_autofree char *dir = g_build_filename(g_get_user_data_dir(),
                                            NS_APP_DIR_NAME, "indexeddb",
                                            hash, NULL);
    const ns_config *cfg = ns_config_get();
    g_mutex_lock(&g_idb_lock);
    g_idb_clears++;
    if (g_idb_handles) {
        GHashTableIter it;
        gpointer key;
        g_hash_table_iter_init(&it, g_idb_handles);
        while (g_hash_table_iter_next(&it, &key, NULL))
            if (g_str_has_prefix(key, prefix)) g_hash_table_iter_remove(&it);
    }
    if (!cfg || !cfg->private_mode) ns_idb_clear_dir(dir);
    g_mutex_unlock(&g_idb_lock);
}

static gboolean
ns_idb_set_meta(sqlite3 *db, const char *key, const char *value)
{
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(db,
        "INSERT INTO meta(key,value) VALUES(?,?) "
        "ON CONFLICT(key) DO UPDATE SET value=excluded.value",
        -1, &st, NULL) != SQLITE_OK)
        return FALSE;
    sqlite3_bind_text(st, 1, key, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, value ? value : "", -1, SQLITE_TRANSIENT);
    gboolean ok = sqlite3_step(st) == SQLITE_DONE;
    sqlite3_finalize(st);
    return ok;
}

static char *
ns_idb_get_meta(sqlite3 *db, const char *key)
{
    sqlite3_stmt *st = NULL;
    char *out = NULL;
    if (sqlite3_prepare_v2(db, "SELECT value FROM meta WHERE key=?",
                           -1, &st, NULL) != SQLITE_OK)
        return NULL;
    sqlite3_bind_text(st, 1, key, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW) {
        const unsigned char *s = sqlite3_column_text(st, 0);
        if (s) out = g_strdup((const char *)s);
    }
    sqlite3_finalize(st);
    return out;
}

static int64_t
ns_idb_get_version(sqlite3 *db)
{
    g_autofree char *v = ns_idb_get_meta(db, "version");
    if (!v || !*v) return 0;
    return g_ascii_strtoll(v, NULL, 10);
}

static JSValue
ns_idb_read_value(JSContext *ctx, const void *blob, int len)
{
    if (!blob || len <= 0) return JS_UNDEFINED;
    return JS_ReadObject(ctx, blob, (size_t)len, JS_READ_OBJ_REFERENCE);
}

static JSValue
ns_idb_row(JSContext *ctx, const char *key, const char *primary_key, JSValue value)
{
    if (JS_IsException(value)) return value;
    JSValue rec = JS_NewObject(ctx);
    if (JS_IsException(rec) ||
        JS_SetPropertyStr(ctx, rec, "key", JS_NewString(ctx, key ? key : "")) < 0 ||
        (primary_key &&
         JS_SetPropertyStr(ctx, rec, "primaryKey", JS_NewString(ctx, primary_key)) < 0) ||
        JS_SetPropertyStr(ctx, rec, "value", JS_DupValue(ctx, value)) < 0) {
        JS_FreeValue(ctx, rec);
        rec = JS_EXCEPTION;
    }
    JS_FreeValue(ctx, value);
    return rec;
}

static int
ns_idb_append_row(JSContext *ctx, JSValue *arr, uint32_t index, JSValue rec)
{
    if (JS_IsException(rec) || JS_SetPropertyUint32(ctx, *arr, index, rec) < 0) {
        JS_FreeValue(ctx, *arr);
        *arr = JS_EXCEPTION;
        return -1;
    }
    return 0;
}

static gboolean
ns_idb_bind_value(JSContext *ctx, sqlite3_stmt *st, int index, JSValueConst value)
{
    size_t len = 0;
    uint8_t *buf = JS_WriteObject(ctx, &len, value, JS_WRITE_OBJ_REFERENCE);
    if (!buf) return FALSE;
    if (len > (size_t)G_MAXINT) { js_free(ctx, buf); return FALSE; }
    int rc = sqlite3_bind_blob(st, index, buf, (int)len, SQLITE_TRANSIENT);
    js_free(ctx, buf);
    return rc == SQLITE_OK;
}

static JSValue
ns_idb_store_array(sqlite3 *db, JSContext *ctx)
{
    JSValue arr = JS_NewArray(ctx);
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(db,
        "SELECT name,key_path,auto_increment,key_gen FROM stores ORDER BY name",
        -1, &st, NULL) != SQLITE_OK)
        return arr;
    uint32_t i = 0;
    while (sqlite3_step(st) == SQLITE_ROW) {
        const char *name = (const char *)sqlite3_column_text(st, 0);
        const char *kp = (const char *)sqlite3_column_text(st, 1);
        JSValue store = JS_NewObject(ctx);
        JS_SetPropertyStr(ctx, store, "name", JS_NewString(ctx, name ? name : ""));
        JS_SetPropertyStr(ctx, store, "keyPath", JS_NewString(ctx, kp ? kp : "null"));
        JS_SetPropertyStr(ctx, store, "autoIncrement",
                          JS_NewBool(ctx, sqlite3_column_int(st, 2) != 0));
        JS_SetPropertyStr(ctx, store, "keyGenerator",
                          JS_NewInt64(ctx, sqlite3_column_int64(st, 3)));
        JSValue idxs = JS_NewArray(ctx);
        sqlite3_stmt *ist = NULL;
        if (sqlite3_prepare_v2(db,
            "SELECT name,key_path,unique_index,multi_entry FROM indexes "
            "WHERE store=? ORDER BY name",
            -1, &ist, NULL) == SQLITE_OK) {
            sqlite3_bind_text(ist, 1, name ? name : "", -1, SQLITE_TRANSIENT);
            uint32_t j = 0;
            while (sqlite3_step(ist) == SQLITE_ROW) {
                const char *in = (const char *)sqlite3_column_text(ist, 0);
                const char *ikp = (const char *)sqlite3_column_text(ist, 1);
                JSValue idx = JS_NewObject(ctx);
                JS_SetPropertyStr(ctx, idx, "name", JS_NewString(ctx, in ? in : ""));
                JS_SetPropertyStr(ctx, idx, "keyPath", JS_NewString(ctx, ikp ? ikp : "null"));
                JS_SetPropertyStr(ctx, idx, "unique",
                                  JS_NewBool(ctx, sqlite3_column_int(ist, 2) != 0));
                JS_SetPropertyStr(ctx, idx, "multiEntry",
                                  JS_NewBool(ctx, sqlite3_column_int(ist, 3) != 0));
                JS_SetPropertyUint32(ctx, idxs, j++, idx);
            }
            sqlite3_finalize(ist);
        }
        JS_SetPropertyStr(ctx, store, "indexes", idxs);
        JS_SetPropertyUint32(ctx, arr, i++, store);
    }
    sqlite3_finalize(st);
    return arr;
}

static JSValue
ns_idb_info_for(JSContext *ctx, ns_idb_db *h, const char *name)
{
    g_autofree char *stored_name = ns_idb_get_meta(h->db, "name");
    if (!stored_name) ns_idb_set_meta(h->db, "name", name);
    JSValue obj = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, obj, "name", JS_NewString(ctx, name));
    JS_SetPropertyStr(ctx, obj, "version", JS_NewInt64(ctx, ns_idb_get_version(h->db)));
    JS_SetPropertyStr(ctx, obj, "stores", ns_idb_store_array(h->db, ctx));
    return obj;
}

static const char *
ns_idb_arg_string(JSContext *ctx, JSValueConst v)
{
    return JS_ToCString(ctx, v);
}

static JSValue
ns_idb_backend_connecting(JSContext *ctx, JSValueConst this_val,
                          int argc, JSValueConst *argv)
{
    (void)this_val; (void)argc; (void)argv;
    ns_js_note_indexeddb_use(JS_GetContextOpaque(ctx), ctx);
    return JS_UNDEFINED;
}

static JSValue
ns_idb_backend_open(JSContext *ctx, JSValueConst this_val,
                    int argc, JSValueConst *argv)
{
    (void)this_val;
    if (argc < 1) return ns_idb_throw(ctx, "TypeError", "Database name is required");
    const char *name = ns_idb_arg_string(ctx, argv[0]);
    if (!name) return JS_EXCEPTION;
    if (!ns_idb_partition(ctx)) {
        JS_FreeCString(ctx, name);
        return ns_idb_throw(ctx, "SecurityError", "Storage is unavailable");
    }
    ns_idb_db *h = ns_idb_open_db(ctx, name);
    if (!h) {
        JS_FreeCString(ctx, name);
        return ns_idb_throw(ctx, "UnknownError", "Could not open IndexedDB database");
    }
    JSValue out = ns_idb_info_for(ctx, h, name);
    JS_FreeCString(ctx, name);
    ns_idb_db_close(h);
    return out;
}

static JSValue
ns_idb_backend_set_version(JSContext *ctx, JSValueConst this_val,
                           int argc, JSValueConst *argv)
{
    (void)this_val;
    if (argc < 2) return JS_FALSE;
    const char *name = JS_ToCString(ctx, argv[0]);
    int64_t version = 0;
    if (!name || JS_ToInt64(ctx, &version, argv[1]) < 0) {
        if (name) JS_FreeCString(ctx, name);
        return JS_EXCEPTION;
    }
    ns_idb_db *h = ns_idb_open_db(ctx, name);
    JS_FreeCString(ctx, name);
    if (!h) return ns_idb_throw(ctx, "UnknownError", "Could not open IndexedDB database");
    char buf[64];
    g_snprintf(buf, sizeof(buf), "%" G_GINT64_FORMAT, (gint64)version);
    gboolean ok = ns_idb_set_meta(h->db, "version", buf);
    ns_idb_db_close(h);
    return JS_NewBool(ctx, ok);
}

static JSValue
ns_idb_backend_create_store(JSContext *ctx, JSValueConst this_val,
                            int argc, JSValueConst *argv)
{
    (void)this_val;
    if (argc < 4) return JS_FALSE;
    const char *dbn = JS_ToCString(ctx, argv[0]);
    const char *store = JS_ToCString(ctx, argv[1]);
    const char *key_path = JS_ToCString(ctx, argv[2]);
    gboolean auto_inc = JS_ToBool(ctx, argv[3]) > 0;
    if (!dbn || !store || !key_path) {
        ns_idb_free_cstrings(ctx, 3, dbn, store, key_path);
        return JS_EXCEPTION;
    }
    ns_idb_db *h = ns_idb_open_db(ctx, dbn);
    JS_FreeCString(ctx, dbn);
    if (!h) {
        ns_idb_free_cstrings(ctx, 2, store, key_path);
        return ns_idb_throw(ctx, "UnknownError", "Could not open IndexedDB database");
    }
    sqlite3_stmt *st = NULL;
    gboolean ok = sqlite3_prepare_v2(h->db,
        "INSERT INTO stores(name,key_path,auto_increment,key_gen) VALUES(?,?,?,1)",
        -1, &st, NULL) == SQLITE_OK;
    if (ok) {
        sqlite3_bind_text(st, 1, store, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 2, key_path, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(st, 3, auto_inc ? 1 : 0);
        ok = sqlite3_step(st) == SQLITE_DONE;
        if (!ok && sqlite3_errcode(h->db) == SQLITE_CONSTRAINT) {
            sqlite3_finalize(st);
            ns_idb_db_close(h);
            ns_idb_free_cstrings(ctx, 2, store, key_path);
            return ns_idb_throw(ctx, "ConstraintError", "Object store already exists");
        }
    }
    if (st) sqlite3_finalize(st);
    JSValue out = ok ? JS_TRUE : ns_idb_throw_sql(ctx, h->db);
    ns_idb_db_close(h);
    ns_idb_free_cstrings(ctx, 2, store, key_path);
    return out;
}

static JSValue
ns_idb_backend_delete_store(JSContext *ctx, JSValueConst this_val,
                            int argc, JSValueConst *argv)
{
    (void)this_val;
    if (argc < 2) return JS_FALSE;
    const char *dbn = JS_ToCString(ctx, argv[0]);
    const char *store = JS_ToCString(ctx, argv[1]);
    if (!dbn || !store) {
        ns_idb_free_cstrings(ctx, 2, dbn, store);
        return JS_EXCEPTION;
    }
    ns_idb_db *h = ns_idb_open_db(ctx, dbn);
    JS_FreeCString(ctx, dbn);
    if (!h) {
        JS_FreeCString(ctx, store);
        return ns_idb_throw(ctx, "UnknownError", "Could not open IndexedDB database");
    }
    sqlite3_stmt *st = NULL;
    gboolean ok = sqlite3_prepare_v2(h->db, "DELETE FROM stores WHERE name=?",
                                     -1, &st, NULL) == SQLITE_OK;
    if (ok) {
        sqlite3_bind_text(st, 1, store, -1, SQLITE_TRANSIENT);
        ok = sqlite3_step(st) == SQLITE_DONE;
    }
    if (st) sqlite3_finalize(st);
    JSValue out = ok ? JS_TRUE : ns_idb_throw_sql(ctx, h->db);
    ns_idb_db_close(h);
    JS_FreeCString(ctx, store);
    return out;
}

static JSValue
ns_idb_backend_create_index(JSContext *ctx, JSValueConst this_val,
                            int argc, JSValueConst *argv)
{
    (void)this_val;
    if (argc < 6) return JS_FALSE;
    const char *dbn = JS_ToCString(ctx, argv[0]);
    const char *store = JS_ToCString(ctx, argv[1]);
    const char *name = JS_ToCString(ctx, argv[2]);
    const char *key_path = JS_ToCString(ctx, argv[3]);
    gboolean unique = JS_ToBool(ctx, argv[4]) > 0;
    gboolean multi = JS_ToBool(ctx, argv[5]) > 0;
    if (!dbn || !store || !name || !key_path) {
        ns_idb_free_cstrings(ctx, 4, dbn, store, name, key_path);
        return JS_EXCEPTION;
    }
    ns_idb_db *h = ns_idb_open_db(ctx, dbn);
    JS_FreeCString(ctx, dbn);
    if (!h) {
        ns_idb_free_cstrings(ctx, 3, store, name, key_path);
        return ns_idb_throw(ctx, "UnknownError", "Could not open IndexedDB database");
    }
    sqlite3_stmt *st = NULL;
    gboolean ok = sqlite3_prepare_v2(h->db,
        "INSERT INTO indexes(store,name,key_path,unique_index,multi_entry) "
        "VALUES(?,?,?,?,?)",
        -1, &st, NULL) == SQLITE_OK;
    if (ok) {
        sqlite3_bind_text(st, 1, store, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 2, name, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 3, key_path, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(st, 4, unique ? 1 : 0);
        sqlite3_bind_int(st, 5, multi ? 1 : 0);
        ok = sqlite3_step(st) == SQLITE_DONE;
        if (!ok && sqlite3_errcode(h->db) == SQLITE_CONSTRAINT) {
            sqlite3_finalize(st);
            ns_idb_db_close(h);
            ns_idb_free_cstrings(ctx, 3, store, name, key_path);
            return ns_idb_throw(ctx, "ConstraintError", "Index already exists");
        }
    }
    if (st) sqlite3_finalize(st);
    JSValue out = ok ? JS_TRUE : ns_idb_throw_sql(ctx, h->db);
    ns_idb_db_close(h);
    ns_idb_free_cstrings(ctx, 3, store, name, key_path);
    return out;
}

static JSValue
ns_idb_backend_delete_index(JSContext *ctx, JSValueConst this_val,
                            int argc, JSValueConst *argv)
{
    (void)this_val;
    if (argc < 3) return JS_FALSE;
    const char *dbn = JS_ToCString(ctx, argv[0]);
    const char *store = JS_ToCString(ctx, argv[1]);
    const char *name = JS_ToCString(ctx, argv[2]);
    if (!dbn || !store || !name) {
        ns_idb_free_cstrings(ctx, 3, dbn, store, name);
        return JS_EXCEPTION;
    }
    ns_idb_db *h = ns_idb_open_db(ctx, dbn);
    JS_FreeCString(ctx, dbn);
    if (!h) {
        ns_idb_free_cstrings(ctx, 2, store, name);
        return ns_idb_throw(ctx, "UnknownError", "Could not open IndexedDB database");
    }
    sqlite3_stmt *st = NULL;
    gboolean ok = sqlite3_prepare_v2(h->db,
        "DELETE FROM indexes WHERE store=? AND name=?",
        -1, &st, NULL) == SQLITE_OK;
    if (ok) {
        sqlite3_bind_text(st, 1, store, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 2, name, -1, SQLITE_TRANSIENT);
        ok = sqlite3_step(st) == SQLITE_DONE;
    }
    if (st) sqlite3_finalize(st);
    JSValue out = ok ? JS_TRUE : ns_idb_throw_sql(ctx, h->db);
    ns_idb_db_close(h);
    ns_idb_free_cstrings(ctx, 2, store, name);
    return out;
}

static JSValue
ns_idb_backend_next_key(JSContext *ctx, JSValueConst this_val,
                        int argc, JSValueConst *argv)
{
    (void)this_val;
    if (argc < 2) return JS_UNDEFINED;
    const char *dbn = JS_ToCString(ctx, argv[0]);
    const char *store = JS_ToCString(ctx, argv[1]);
    if (!dbn || !store) {
        ns_idb_free_cstrings(ctx, 2, dbn, store);
        return JS_EXCEPTION;
    }
    ns_idb_db *h = ns_idb_open_db(ctx, dbn);
    JS_FreeCString(ctx, dbn);
    if (!h) {
        JS_FreeCString(ctx, store);
        return ns_idb_throw(ctx, "UnknownError", "Could not open IndexedDB database");
    }
    if (sqlite3_exec(h->db, "BEGIN IMMEDIATE", NULL, NULL, NULL) != SQLITE_OK) {
        JSValue e = ns_idb_throw_sql(ctx, h->db);
        ns_idb_db_close(h);
        JS_FreeCString(ctx, store);
        return e;
    }
    sqlite3_stmt *st = NULL;
    int64_t key = 1;
    gboolean ok = sqlite3_prepare_v2(h->db,
        "SELECT key_gen FROM stores WHERE name=?",
        -1, &st, NULL) == SQLITE_OK;
    if (ok) {
        sqlite3_bind_text(st, 1, store, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW)
            key = sqlite3_column_int64(st, 0);
        else
            ok = FALSE;
    }
    if (st) { sqlite3_finalize(st); st = NULL; }
    if (ok && key >= 9007199254740992LL) {
        sqlite3_exec(h->db, "ROLLBACK", NULL, NULL, NULL);
        ns_idb_db_close(h);
        JS_FreeCString(ctx, store);
        return ns_idb_throw(ctx, "ConstraintError",
                            "The key generator has reached its maximum value");
    }
    if (ok && sqlite3_prepare_v2(h->db,
        "UPDATE stores SET key_gen=? WHERE name=?",
        -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(st, 1, key + 1);
        sqlite3_bind_text(st, 2, store, -1, SQLITE_TRANSIENT);
        ok = sqlite3_step(st) == SQLITE_DONE;
    } else {
        ok = FALSE;
    }
    if (st) sqlite3_finalize(st);
    ok = ns_idb_end_transaction(h->db, ok);
    JSValue out = ok ? JS_NewInt64(ctx, key) : ns_idb_throw_sql(ctx, h->db);
    ns_idb_db_close(h);
    JS_FreeCString(ctx, store);
    return out;
}

static gboolean
ns_idb_insert_index_entries(JSContext *ctx, sqlite3 *db,
                            const char *store, const char *primary_key,
                            JSValueConst entries)
{
    if (!JS_IsArray(entries)) return TRUE;
    uint32_t len = 0;
    JSValue lv = JS_GetPropertyStr(ctx, entries, "length");
    JS_ToUint32(ctx, &len, lv);
    JS_FreeValue(ctx, lv);
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(db,
        "INSERT OR IGNORE INTO index_records(store,name,index_key,primary_key) "
        "VALUES(?,?,?,?)",
        -1, &st, NULL) != SQLITE_OK)
        return FALSE;
    gboolean ok = TRUE;
    for (uint32_t i = 0; ok && i < len; i++) {
        JSValue e = JS_GetPropertyUint32(ctx, entries, i);
        JSValue nv = JS_GetPropertyStr(ctx, e, "name");
        JSValue kv = JS_GetPropertyStr(ctx, e, "key");
        const char *name = JS_ToCString(ctx, nv);
        const char *key = JS_ToCString(ctx, kv);
        if (name && key) {
            sqlite3_reset(st);
            sqlite3_clear_bindings(st);
            sqlite3_bind_text(st, 1, store, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(st, 2, name, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(st, 3, key, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(st, 4, primary_key, -1, SQLITE_TRANSIENT);
            ok = sqlite3_step(st) == SQLITE_DONE;
        } else {
            ok = FALSE;
        }
        if (name) JS_FreeCString(ctx, name);
        if (key) JS_FreeCString(ctx, key);
        JS_FreeValue(ctx, kv);
        JS_FreeValue(ctx, nv);
        JS_FreeValue(ctx, e);
    }
    sqlite3_finalize(st);
    return ok;
}

static gint64
ns_idb_db_pages(sqlite3 *db)
{
    sqlite3_stmt *st = NULL;
    gint64 pages = 0;
    if (sqlite3_prepare_v2(db, "PRAGMA page_count", -1, &st, NULL) == SQLITE_OK &&
        sqlite3_step(st) == SQLITE_ROW)
        pages = sqlite3_column_int64(st, 0);
    if (st) sqlite3_finalize(st);
    return pages;
}

typedef struct ns_idb_sibling_pages {
    gint64 pages;
    gint64 stamp_us;
} ns_idb_sibling_pages;

static GMutex      g_idb_sibling_lock;
static GHashTable *g_idb_sibling_pages;

static gint64
ns_idb_scan_sibling_pages(const char *dir, const char *current_path)
{
    GDir *gd = g_dir_open(dir, 0, NULL);
    if (!gd) return 0;
    gint64 total = 0;
    const char *entry = NULL;
    while ((entry = g_dir_read_name(gd)) != NULL) {
        if (!g_str_has_suffix(entry, ".sqlite")) continue;
        g_autofree char *path = g_build_filename(dir, entry, NULL);
        if (current_path && !g_strcmp0(path, current_path)) continue;
        sqlite3 *db = NULL;
        int flags = SQLITE_OPEN_READONLY;
#ifdef SQLITE_OPEN_NOFOLLOW
        flags |= SQLITE_OPEN_NOFOLLOW;
#endif
        if (sqlite3_open_v2(path, &db, flags, NULL) != SQLITE_OK) {
            if (db) sqlite3_close(db);
            continue;
        }
        ns_db_harden(db);
        total += ns_idb_db_pages(db);
        sqlite3_close(db);
    }
    g_dir_close(gd);
    return total;
}

static gint64
ns_idb_origin_pages(JSContext *ctx, sqlite3 *current, const char *current_path)
{
    gint64 total = current ? ns_idb_db_pages(current) : 0;
    g_autofree char *dir = ns_idb_partition_dir(ctx);
    if (!dir) return total;
    g_autofree char *cache_key = g_strdup_printf(
        "%s\n%s", dir, current_path ? current_path : "");
    gint64 now = g_get_monotonic_time();
    g_mutex_lock(&g_idb_sibling_lock);
    if (!g_idb_sibling_pages)
        g_idb_sibling_pages = g_hash_table_new_full(g_str_hash, g_str_equal,
                                                    g_free, g_free);
    ns_idb_sibling_pages *cached =
        g_hash_table_lookup(g_idb_sibling_pages, cache_key);
    if (!cached || now - cached->stamp_us > NS_IDB_SIBLING_TTL_US) {
        gint64 siblings = ns_idb_scan_sibling_pages(dir, current_path);
        if (!cached) {
            cached = g_new0(ns_idb_sibling_pages, 1);
            g_hash_table_insert(g_idb_sibling_pages, g_strdup(cache_key), cached);
        }
        cached->pages = siblings;
        cached->stamp_us = now;
    }
    total += cached->pages;
    g_mutex_unlock(&g_idb_sibling_lock);
    return total;
}

gint64
ns_idb_origin_usage_bytes(JSContext *ctx)
{
    return ns_idb_origin_pages(ctx, NULL, NULL) * NS_IDB_PAGE_BYTES;
}

gint64
ns_idb_origin_quota_bytes(void)
{
    return ns_idb_max_origin_pages() * NS_IDB_PAGE_BYTES;
}

static JSValue
ns_idb_backend_put(JSContext *ctx, JSValueConst this_val,
                   int argc, JSValueConst *argv)
{
    (void)this_val;
    if (argc < 7) return JS_FALSE;
    const char *dbn = JS_ToCString(ctx, argv[0]);
    const char *store = JS_ToCString(ctx, argv[1]);
    const char *key = JS_ToCString(ctx, argv[2]);
    gboolean add_only = JS_ToBool(ctx, argv[4]) > 0;
    double numeric_key = 0.0;
    gboolean has_numeric = FALSE;
    if (!JS_IsUndefined(argv[6])) {
        if (JS_ToFloat64(ctx, &numeric_key, argv[6]) == 0)
            has_numeric = TRUE;
        else
            JS_FreeValue(ctx, JS_GetException(ctx));
    }
    if (!dbn || !store || !key) {
        ns_idb_free_cstrings(ctx, 3, dbn, store, key);
        return JS_EXCEPTION;
    }
    ns_idb_db *h = ns_idb_open_db(ctx, dbn);
    JS_FreeCString(ctx, dbn);
    if (!h) {
        ns_idb_free_cstrings(ctx, 2, store, key);
        return ns_idb_throw(ctx, "UnknownError", "Could not open IndexedDB database");
    }
    gboolean ok = TRUE;
    if (sqlite3_exec(h->db, "BEGIN IMMEDIATE", NULL, NULL, NULL) != SQLITE_OK) {
        JSValue e = ns_idb_throw_sql(ctx, h->db);
        ns_idb_db_close(h);
        ns_idb_free_cstrings(ctx, 2, store, key);
        return e;
    }
    if (add_only) {
        sqlite3_stmt *exists = NULL;
        ok = sqlite3_prepare_v2(h->db,
            "SELECT 1 FROM records WHERE store=? AND key=?",
            -1, &exists, NULL) == SQLITE_OK;
        if (ok) {
            sqlite3_bind_text(exists, 1, store, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(exists, 2, key, -1, SQLITE_TRANSIENT);
            if (sqlite3_step(exists) == SQLITE_ROW) {
                sqlite3_finalize(exists);
                sqlite3_exec(h->db, "ROLLBACK", NULL, NULL, NULL);
                ns_idb_db_close(h);
                ns_idb_free_cstrings(ctx, 2, store, key);
                return ns_idb_throw(ctx, "ConstraintError", "Key already exists");
            }
        }
        if (exists) sqlite3_finalize(exists);
    }
    sqlite3_stmt *st = NULL;
    if (ok) {
        ok = sqlite3_prepare_v2(h->db,
            "INSERT INTO records(store,key,value) VALUES(?,?,?) "
            "ON CONFLICT(store,key) DO UPDATE SET value=excluded.value",
            -1, &st, NULL) == SQLITE_OK;
    }
    if (ok) {
        sqlite3_bind_text(st, 1, store, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 2, key, -1, SQLITE_TRANSIENT);
        ok = ns_idb_bind_value(ctx, st, 3, argv[3]);
        if (ok) ok = sqlite3_step(st) == SQLITE_DONE;
    }
    if (st) { sqlite3_finalize(st); st = NULL; }
    if (ok && sqlite3_prepare_v2(h->db,
        "DELETE FROM index_records WHERE store=? AND primary_key=?",
        -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, store, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 2, key, -1, SQLITE_TRANSIENT);
        ok = sqlite3_step(st) == SQLITE_DONE;
    } else {
        ok = FALSE;
    }
    if (st) {
        sqlite3_finalize(st);
        st = NULL;
    }
    if (ok) ok = ns_idb_insert_index_entries(ctx, h->db, store, key, argv[5]);
    if (ok && has_numeric && numeric_key >= 1.0 &&
        sqlite3_prepare_v2(h->db,
            "UPDATE stores SET key_gen=max(key_gen, ?) WHERE name=?",
            -1, &st, NULL) == SQLITE_OK) {
        double next_gen = numeric_key + 1.0;
        sqlite3_int64 bound = next_gen >= 9007199254740992.0
                                  ? 9007199254740992LL
                                  : (sqlite3_int64)next_gen;
        sqlite3_bind_int64(st, 1, bound);
        sqlite3_bind_text(st, 2, store, -1, SQLITE_TRANSIENT);
        ok = sqlite3_step(st) == SQLITE_DONE;
    }
    if (st) sqlite3_finalize(st);
    if (ok && ns_idb_origin_pages(ctx, h->db, h->path) > ns_idb_max_origin_pages()) {
        ns_idb_throw(ctx, "QuotaExceededError",
                     "IndexedDB origin storage limit reached");
        ok = FALSE;
    }
    ok = ns_idb_end_transaction(h->db, ok);
    JSValue out = ok ? JS_TRUE
                     : (JS_HasException(ctx) ? JS_EXCEPTION
                                             : ns_idb_throw_sql(ctx, h->db));
    ns_idb_db_close(h);
    ns_idb_free_cstrings(ctx, 2, store, key);
    return out;
}

static JSValue
ns_idb_backend_get(JSContext *ctx, JSValueConst this_val,
                   int argc, JSValueConst *argv)
{
    (void)this_val;
    if (argc < 3) return JS_UNDEFINED;
    const char *dbn = JS_ToCString(ctx, argv[0]);
    const char *store = JS_ToCString(ctx, argv[1]);
    const char *key = JS_ToCString(ctx, argv[2]);
    if (!dbn || !store || !key) {
        ns_idb_free_cstrings(ctx, 3, dbn, store, key);
        return JS_EXCEPTION;
    }
    ns_idb_db *h = ns_idb_open_db(ctx, dbn);
    JS_FreeCString(ctx, dbn);
    if (!h) {
        ns_idb_free_cstrings(ctx, 2, store, key);
        return ns_idb_throw(ctx, "UnknownError", "Could not open IndexedDB database");
    }
    sqlite3_stmt *st = NULL;
    JSValue out = JS_UNDEFINED;
    if (sqlite3_prepare_v2(h->db,
        "SELECT value FROM records WHERE store=? AND key=?",
        -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_text(st, 1, store, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 2, key, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(st) == SQLITE_ROW)
            out = ns_idb_read_value(ctx, sqlite3_column_blob(st, 0),
                                    sqlite3_column_bytes(st, 0));
    }
    if (st) sqlite3_finalize(st);
    ns_idb_db_close(h);
    ns_idb_free_cstrings(ctx, 2, store, key);
    return out;
}

typedef struct {
    char *lower;
    char *upper;
    gboolean lower_open;
    gboolean upper_open;
} ns_idb_range;

typedef struct {
    ns_idb_db *db;
    char *store;
    char *index;
    ns_idb_range range;
} ns_idb_query;

static void
ns_idb_query_clear(ns_idb_query *q)
{
    if (q->db) ns_idb_db_close(q->db);
    g_free(q->store);
    g_free(q->index);
    g_free(q->range.lower);
    g_free(q->range.upper);
}

G_DEFINE_AUTO_CLEANUP_CLEAR_FUNC(ns_idb_query, ns_idb_query_clear)

static gboolean
ns_idb_optional_string(JSContext *ctx, JSValueConst value, char **out)
{
    if (JS_IsNull(value) || JS_IsUndefined(value)) return TRUE;
    const char *s = JS_ToCString(ctx, value);
    if (!s) return FALSE;
    *out = g_strdup(s);
    JS_FreeCString(ctx, s);
    return TRUE;
}

static gboolean
ns_idb_range_read(JSContext *ctx, JSValueConst value, ns_idb_range *range)
{
    if (!JS_IsObject(value)) return TRUE;
    JSValue lower = JS_GetPropertyStr(ctx, value, "lowerEncoded");
    JSValue upper = JS_GetPropertyStr(ctx, value, "upperEncoded");
    JSValue lower_open = JS_GetPropertyStr(ctx, value, "lowerOpen");
    JSValue upper_open = JS_GetPropertyStr(ctx, value, "upperOpen");
    gboolean ok = ns_idb_optional_string(ctx, lower, &range->lower) &&
                  ns_idb_optional_string(ctx, upper, &range->upper);
    range->lower_open = JS_ToBool(ctx, lower_open) > 0;
    range->upper_open = JS_ToBool(ctx, upper_open) > 0;
    JS_FreeValue(ctx, lower);
    JS_FreeValue(ctx, upper);
    JS_FreeValue(ctx, lower_open);
    JS_FreeValue(ctx, upper_open);
    return ok;
}

static gboolean
ns_idb_query_read(JSContext *ctx, JSValueConst *argv, ns_idb_query *q)
{
    g_autofree char *name = NULL;
    if (!ns_idb_optional_string(ctx, argv[0], &name) ||
        !ns_idb_optional_string(ctx, argv[1], &q->store) ||
        !ns_idb_optional_string(ctx, argv[2], &q->index) ||
        !ns_idb_range_read(ctx, argv[3], &q->range))
        return FALSE;
    q->db = name && q->store ? ns_idb_open_db(ctx, name) : NULL;
    if (!q->db)
        ns_idb_throw(ctx, "UnknownError", "Could not open IndexedDB database");
    return q->db != NULL;
}

static sqlite3_stmt *
ns_idb_query_prepare(const ns_idb_query *q, const char *select, const char *order)
{
    const char *key = q->index ? "index_key" : "key";
    g_autoptr(GString) sql = g_string_new(select);
    g_string_append(sql, " WHERE store=?1");
    if (q->index) g_string_append(sql, " AND name=?2");
    if (q->range.lower)
        g_string_append_printf(sql, " AND %s COLLATE ns_idb_key %s ?3", key,
                               q->range.lower_open ? ">" : ">=");
    if (q->range.upper)
        g_string_append_printf(sql, " AND %s COLLATE ns_idb_key %s ?4", key,
                               q->range.upper_open ? "<" : "<=");
    g_string_append(sql, order);
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(q->db->db, sql->str, -1, &st, NULL) != SQLITE_OK)
        return NULL;
    sqlite3_bind_text(st, 1, q->store, -1, SQLITE_TRANSIENT);
    if (q->index)
        sqlite3_bind_text(st, 2, q->index, -1, SQLITE_TRANSIENT);
    if (q->range.lower)
        sqlite3_bind_text(st, 3, q->range.lower, -1, SQLITE_TRANSIENT);
    if (q->range.upper)
        sqlite3_bind_text(st, 4, q->range.upper, -1, SQLITE_TRANSIENT);
    return st;
}

static const char *
ns_idb_query_order(const ns_idb_query *q, gboolean descending, gboolean unique)
{
    if (!q->index)
        return descending ? " ORDER BY key COLLATE ns_idb_key DESC"
                          : " ORDER BY key COLLATE ns_idb_key";
    if (!descending)
        return " ORDER BY index_key COLLATE ns_idb_key,"
               "primary_key COLLATE ns_idb_key";
    return unique ? " ORDER BY index_key COLLATE ns_idb_key DESC,"
                    "primary_key COLLATE ns_idb_key"
                  : " ORDER BY index_key COLLATE ns_idb_key DESC,"
                    "primary_key COLLATE ns_idb_key DESC";
}

static JSValue
ns_idb_backend_records(JSContext *ctx, JSValueConst this_val,
                       int argc, JSValueConst *argv)
{
    (void)this_val;
    if (argc < 7) return JS_NewArray(ctx);
    g_auto(ns_idb_query) q = { 0 };
    g_autofree char *direction = NULL;
    uint32_t limit = 0;
    if (!ns_idb_query_read(ctx, argv, &q) ||
        !ns_idb_optional_string(ctx, argv[4], &direction) ||
        JS_ToUint32(ctx, &limit, argv[6]) < 0)
        return JS_EXCEPTION;
    gboolean keys_only = JS_ToBool(ctx, argv[5]) > 0;
    gboolean descending = direction && g_str_has_prefix(direction, "prev");
    gboolean unique = q.index && direction && g_str_has_suffix(direction, "unique");
    const char *select = q.index
        ? (keys_only ? "SELECT index_key,primary_key FROM index_records"
                     : "SELECT index_key,primary_key,"
                       "(SELECT value FROM records r WHERE r.store=index_records.store "
                       "AND r.key=index_records.primary_key) FROM index_records")
        : (keys_only ? "SELECT key,NULL FROM records"
                     : "SELECT key,NULL,value FROM records");
    sqlite3_stmt *st = ns_idb_query_prepare(
        &q, select, ns_idb_query_order(&q, descending, unique));
    if (!st) return ns_idb_throw_sql(ctx, q.db->db);
    JSValue arr = JS_NewArray(ctx);
    g_autofree char *last_key = NULL;
    uint32_t count = 0;
    int rc = SQLITE_DONE;
    while (!JS_IsException(arr) && (limit == 0 || count < limit) &&
           (rc = sqlite3_step(st)) == SQLITE_ROW) {
        const char *key = (const char *)sqlite3_column_text(st, 0);
        const char *primary = (const char *)sqlite3_column_text(st, 1);
        if (unique) {
            if (g_strcmp0(last_key, key) == 0) continue;
            g_free(last_key);
            last_key = g_strdup(key);
        }
        JSValue value = keys_only ? JS_UNDEFINED
            : ns_idb_read_value(ctx, sqlite3_column_blob(st, 2),
                                sqlite3_column_bytes(st, 2));
        JSValue rec = ns_idb_row(ctx, key, primary, value);
        if (ns_idb_append_row(ctx, &arr, count++, rec) < 0) break;
    }
    sqlite3_finalize(st);
    if (!JS_IsException(arr) && rc != SQLITE_DONE && rc != SQLITE_ROW) {
        JS_FreeValue(ctx, arr);
        return ns_idb_throw_sql(ctx, q.db->db);
    }
    return arr;
}

static JSValue
ns_idb_backend_count(JSContext *ctx, JSValueConst this_val,
                     int argc, JSValueConst *argv)
{
    (void)this_val;
    if (argc < 4) return JS_NewInt32(ctx, 0);
    g_auto(ns_idb_query) q = { 0 };
    if (!ns_idb_query_read(ctx, argv, &q)) return JS_EXCEPTION;
    sqlite3_stmt *st = ns_idb_query_prepare(
        &q, q.index ? "SELECT count(*) FROM index_records"
                    : "SELECT count(*) FROM records", "");
    JSValue out = st && sqlite3_step(st) == SQLITE_ROW
        ? JS_NewInt64(ctx, sqlite3_column_int64(st, 0))
        : ns_idb_throw_sql(ctx, q.db->db);
    sqlite3_finalize(st);
    return out;
}

static JSValue
ns_idb_backend_delete_records(JSContext *ctx, JSValueConst this_val,
                              int argc, JSValueConst *argv)
{
    (void)this_val;
    if (argc < 4) return JS_FALSE;
    g_auto(ns_idb_query) q = { 0 };
    if (!ns_idb_query_read(ctx, argv, &q)) return JS_EXCEPTION;
    sqlite3_stmt *st = q.index ? NULL
        : ns_idb_query_prepare(&q, "DELETE FROM records", "");
    JSValue out = st && sqlite3_step(st) == SQLITE_DONE
        ? JS_TRUE : ns_idb_throw_sql(ctx, q.db->db);
    sqlite3_finalize(st);
    return out;
}

static JSValue
ns_idb_backend_index_key_taken(JSContext *ctx, JSValueConst this_val,
                               int argc, JSValueConst *argv)
{
    (void)this_val;
    if (argc < 5) return JS_FALSE;
    g_auto(ns_idb_query) q = { 0 };
    g_autofree char *key = NULL;
    g_autofree char *primary = NULL;
    JSValueConst target[4] = { argv[0], argv[1], argv[2], JS_UNDEFINED };
    if (!ns_idb_query_read(ctx, target, &q) ||
        !ns_idb_optional_string(ctx, argv[3], &key) ||
        !ns_idb_optional_string(ctx, argv[4], &primary))
        return JS_EXCEPTION;
    sqlite3_stmt *st = NULL;
    int rc = sqlite3_prepare_v2(q.db->db,
        "SELECT 1 FROM index_records WHERE store=? AND name=? AND index_key=? "
        "AND primary_key<>? LIMIT 1", -1, &st, NULL);
    if (rc == SQLITE_OK) {
        sqlite3_bind_text(st, 1, q.store, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 2, q.index, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 3, key, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(st, 4, primary, -1, SQLITE_TRANSIENT);
        rc = sqlite3_step(st);
    }
    sqlite3_finalize(st);
    if (rc != SQLITE_ROW && rc != SQLITE_DONE)
        return ns_idb_throw_sql(ctx, q.db->db);
    return JS_NewBool(ctx, rc == SQLITE_ROW);
}

static JSValue
ns_idb_backend_clear(JSContext *ctx, JSValueConst this_val,
                     int argc, JSValueConst *argv)
{
    (void)this_val;
    if (argc < 2) return JS_FALSE;
    const char *dbn = JS_ToCString(ctx, argv[0]);
    const char *store = JS_ToCString(ctx, argv[1]);
    if (!dbn || !store) {
        ns_idb_free_cstrings(ctx, 2, dbn, store);
        return JS_EXCEPTION;
    }
    ns_idb_db *h = ns_idb_open_db(ctx, dbn);
    JS_FreeCString(ctx, dbn);
    if (!h) {
        JS_FreeCString(ctx, store);
        return ns_idb_throw(ctx, "UnknownError", "Could not open IndexedDB database");
    }
    sqlite3_stmt *st = NULL;
    gboolean ok = sqlite3_prepare_v2(h->db,
        "DELETE FROM records WHERE store=?",
        -1, &st, NULL) == SQLITE_OK;
    if (ok) {
        sqlite3_bind_text(st, 1, store, -1, SQLITE_TRANSIENT);
        ok = sqlite3_step(st) == SQLITE_DONE;
    }
    if (st) sqlite3_finalize(st);
    JSValue out = ok ? JS_TRUE : ns_idb_throw_sql(ctx, h->db);
    ns_idb_db_close(h);
    JS_FreeCString(ctx, store);
    return out;
}

static JSValue
ns_idb_backend_info(JSContext *ctx, JSValueConst this_val,
                    int argc, JSValueConst *argv)
{
    (void)this_val;
    if (argc < 1) return JS_NULL;
    const char *name = JS_ToCString(ctx, argv[0]);
    if (!name) return JS_EXCEPTION;
    ns_idb_db *h = ns_idb_open_db(ctx, name);
    if (!h) {
        JS_FreeCString(ctx, name);
        return ns_idb_throw(ctx, "UnknownError", "Could not open IndexedDB database");
    }
    JSValue out = ns_idb_info_for(ctx, h, name);
    ns_idb_db_close(h);
    JS_FreeCString(ctx, name);
    return out;
}

static JSValue
ns_idb_backend_delete_database(JSContext *ctx, JSValueConst this_val,
                               int argc, JSValueConst *argv)
{
    (void)this_val;
    if (argc < 1) return JS_FALSE;
    const char *name = JS_ToCString(ctx, argv[0]);
    if (!name) return JS_EXCEPTION;
    g_autofree char *path = ns_idb_path_for_name(ctx, name);
    g_autofree char *key = ns_idb_cache_key(ctx, name);
    JS_FreeCString(ctx, name);
    if (!path) return ns_idb_throw(ctx, "SecurityError", "Storage is unavailable");
    ns_idb_cache_evict(key);
    if (strcmp(path, ":memory:") == 0) return JS_TRUE;
    g_unlink(path);
    g_autofree char *wal = g_strconcat(path, "-wal", NULL);
    g_autofree char *shm = g_strconcat(path, "-shm", NULL);
    g_unlink(wal);
    g_unlink(shm);
    return JS_TRUE;
}

static JSValue
ns_idb_backend_databases(JSContext *ctx, JSValueConst this_val,
                         int argc, JSValueConst *argv)
{
    (void)this_val;
    (void)argc;
    (void)argv;
    JSValue arr = JS_NewArray(ctx);
    g_autofree char *dir = ns_idb_partition_dir(ctx);
    if (!dir) return arr;
    GDir *gd = g_dir_open(dir, 0, NULL);
    if (!gd) return arr;
    uint32_t i = 0;
    const char *entry = NULL;
    while ((entry = g_dir_read_name(gd)) != NULL) {
        if (!g_str_has_suffix(entry, ".sqlite")) continue;
        g_autofree char *path = g_build_filename(dir, entry, NULL);
        sqlite3 *db = NULL;
        int flags = SQLITE_OPEN_READONLY;
#ifdef SQLITE_OPEN_NOFOLLOW
        flags |= SQLITE_OPEN_NOFOLLOW;
#endif
        if (sqlite3_open_v2(path, &db, flags, NULL) != SQLITE_OK) {
            if (db) sqlite3_close(db);
            continue;
        }
        ns_db_harden(db);
        g_autofree char *name = ns_idb_get_meta(db, "name");
        int64_t version = ns_idb_get_version(db);
        sqlite3_close(db);
        if (!name) continue;
        JSValue info = JS_NewObject(ctx);
        JS_SetPropertyStr(ctx, info, "name", JS_NewString(ctx, name));
        JS_SetPropertyStr(ctx, info, "version", JS_NewInt64(ctx, version));
        JS_SetPropertyUint32(ctx, arr, i++, info);
    }
    g_dir_close(gd);
    return arr;
}

static void
ns_idb_bind(JSContext *ctx, JSValueConst obj, const char *name,
            JSCFunction *fn, int argc)
{
    JS_SetPropertyStr(ctx, obj, name, JS_NewCFunction(ctx, fn, name, argc));
}

void
ns_idb_install(JSContext *ctx, JSValueConst global)
{
    JSValue backend = JS_NewObject(ctx);
    ns_idb_bind(ctx, backend, "connecting", ns_idb_backend_connecting, 0);
    ns_idb_bind(ctx, backend, "open", ns_idb_backend_open, 1);
    ns_idb_bind(ctx, backend, "info", ns_idb_backend_info, 1);
    ns_idb_bind(ctx, backend, "setVersion", ns_idb_backend_set_version, 2);
    ns_idb_bind(ctx, backend, "createStore", ns_idb_backend_create_store, 4);
    ns_idb_bind(ctx, backend, "deleteStore", ns_idb_backend_delete_store, 2);
    ns_idb_bind(ctx, backend, "createIndex", ns_idb_backend_create_index, 6);
    ns_idb_bind(ctx, backend, "deleteIndex", ns_idb_backend_delete_index, 3);
    ns_idb_bind(ctx, backend, "nextKey", ns_idb_backend_next_key, 2);
    ns_idb_bind(ctx, backend, "put", ns_idb_backend_put, 7);
    ns_idb_bind(ctx, backend, "get", ns_idb_backend_get, 3);
    ns_idb_bind(ctx, backend, "records", ns_idb_backend_records, 7);
    ns_idb_bind(ctx, backend, "count", ns_idb_backend_count, 4);
    ns_idb_bind(ctx, backend, "deleteRecords", ns_idb_backend_delete_records, 4);
    ns_idb_bind(ctx, backend, "indexKeyTaken", ns_idb_backend_index_key_taken, 5);
    ns_idb_bind(ctx, backend, "clear", ns_idb_backend_clear, 2);
    ns_idb_bind(ctx, backend, "deleteDatabase", ns_idb_backend_delete_database, 1);
    ns_idb_bind(ctx, backend, "databases", ns_idb_backend_databases, 0);
    JS_DefinePropertyValueStr(ctx, global, "__nd_idb", backend,
                              JS_PROP_CONFIGURABLE);
}
