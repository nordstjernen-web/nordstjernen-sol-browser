/* Nordstjernen — key/value state of browser extensions, one file per key.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#include "ext_store.h"

#include <stdio.h>
#include <string.h>

#include <glib/gstdio.h>

#include "config.h"

#define STORE_STAMP_FILE "stamp"
#define STORE_KEY_LINE_MAX 8192

static GMutex      g_store_lock;
static GHashTable *g_store_memory;
static guint64     g_store_memory_generation;

static gboolean
ns_ext_store_area_is_internal(const char *area)
{
    return area && area[0] == '_';
}

static gboolean
store_area_ok(const char *area)
{
    if (!area || !*area || strlen(area) > 40) return FALSE;
    for (const char *p = area; *p; p++)
        if (!g_ascii_isalnum(*p) && *p != '_') return FALSE;
    return TRUE;
}

static gboolean
store_area_is_session(const char *area)
{
    return strcmp(area, "session") == 0 || g_str_has_prefix(area, "_session");
}

static const char *
store_session_id(void)
{
    const char *sid = g_getenv(NS_EXT_SESSION_ENV);
    if (!sid || !*sid || strlen(sid) > 64) return NULL;
    for (const char *p = sid; *p; p++)
        if (!g_ascii_isalnum(*p)) return NULL;
    return sid;
}

static char *
store_area_dir(const char *id, const char *area)
{
    const ns_config *c = ns_config_get();
    if (c && c->private_mode) return NULL;
    if (!id || !store_area_ok(area)) return NULL;
    g_autofree char *hash =
        g_compute_checksum_for_string(G_CHECKSUM_SHA256, id, -1);
    char *dir;
    if (store_area_is_session(area)) {
        const char *sid = store_session_id();
        if (!sid) return NULL;
        dir = g_build_filename(g_get_user_cache_dir(), NS_APP_DIR_NAME,
                               "ext-session", sid, hash, area, NULL);
    } else {
        dir = g_build_filename(g_get_user_data_dir(), NS_APP_DIR_NAME,
                               "ext-storage", hash, area, NULL);
    }
    if (g_mkdir_with_parents(dir, 0700) != 0) {
        g_free(dir);
        return NULL;
    }
    return dir;
}

static char *
store_key_path(const char *dir, const char *key)
{
    g_autofree char *hash =
        g_compute_checksum_for_string(G_CHECKSUM_SHA256, key, -1);
    g_autofree char *file = g_strconcat(hash, ".json", NULL);
    return g_build_filename(dir, file, NULL);
}

static char *
store_memory_name(const char *id, const char *area, const char *key)
{
    return g_strdup_printf("%s\x1f%s\x1f%s", id ? id : "", area ? area : "",
                           key ? key : "");
}

static GHashTable *
store_memory(void)
{
    if (!g_store_memory)
        g_store_memory = g_hash_table_new_full(g_str_hash, g_str_equal,
                                               g_free, g_free);
    return g_store_memory;
}

static void
store_touch(const char *dir, const char *area)
{
    if (!ns_ext_store_area_is_internal(area)) return;
    if (!dir) {
        g_mutex_lock(&g_store_lock);
        g_store_memory_generation++;
        g_mutex_unlock(&g_store_lock);
        return;
    }
    g_autofree char *path = g_build_filename(dir, STORE_STAMP_FILE, NULL);
    g_autofree char *token = g_strdup_printf(
        "%" G_GINT64_FORMAT "-%08x", g_get_real_time(), g_random_int());
    g_file_set_contents(path, token, -1, NULL);
}

char *
ns_ext_store_stamp(const char *id, const char *area)
{
    g_autofree char *dir = store_area_dir(id, area);
    if (!dir) {
        g_mutex_lock(&g_store_lock);
        guint64 generation = g_store_memory_generation;
        g_mutex_unlock(&g_store_lock);
        return g_strdup_printf("m%" G_GUINT64_FORMAT, generation);
    }
    g_autofree char *path = g_build_filename(dir, STORE_STAMP_FILE, NULL);
    char *token = NULL;
    if (!g_file_get_contents(path, &token, NULL, NULL)) return g_strdup("");
    return token;
}

char *
ns_ext_store_get(const char *id, const char *area, const char *key)
{
    if (!id || !key || !store_area_ok(area)) return NULL;
    g_autofree char *dir = store_area_dir(id, area);
    if (!dir) {
        g_autofree char *name = store_memory_name(id, area, key);
        g_mutex_lock(&g_store_lock);
        char *json = g_strdup(g_hash_table_lookup(store_memory(), name));
        g_mutex_unlock(&g_store_lock);
        return json;
    }
    g_autofree char *path = store_key_path(dir, key);
    g_autofree char *data = NULL;
    if (!g_file_get_contents(path, &data, NULL, NULL)) return NULL;
    const char *nl = strchr(data, '\n');
    return nl ? g_strdup(nl + 1) : NULL;
}

gboolean
ns_ext_store_set(const char *id, const char *area, const char *key,
                 const char *json)
{
    if (!id || !key || !json || !store_area_ok(area)) return FALSE;
    g_autofree char *dir = store_area_dir(id, area);
    if (!dir) {
        g_mutex_lock(&g_store_lock);
        g_hash_table_replace(store_memory(), store_memory_name(id, area, key),
                             g_strdup(json));
        g_mutex_unlock(&g_store_lock);
        store_touch(NULL, area);
        return TRUE;
    }
    g_autofree char *path = store_key_path(dir, key);
    g_autofree char *encoded =
        g_base64_encode((const guchar *)key, strlen(key));
    g_autofree char *data = g_strconcat(encoded, "\n", json, NULL);
    gboolean ok = g_file_set_contents_full(
        path, data, -1,
        G_FILE_SET_CONTENTS_CONSISTENT | G_FILE_SET_CONTENTS_ONLY_EXISTING,
        0600, NULL);
    if (ok) store_touch(dir, area);
    return ok;
}

void
ns_ext_store_remove(const char *id, const char *area, const char *key)
{
    if (!id || !key || !store_area_ok(area)) return;
    g_autofree char *dir = store_area_dir(id, area);
    if (!dir) {
        g_autofree char *name = store_memory_name(id, area, key);
        g_mutex_lock(&g_store_lock);
        g_hash_table_remove(store_memory(), name);
        g_mutex_unlock(&g_store_lock);
        store_touch(NULL, area);
        return;
    }
    g_autofree char *path = store_key_path(dir, key);
    if (g_unlink(path) == 0) store_touch(dir, area);
}

static char *
store_file_key(const char *path)
{
    FILE *f = g_fopen(path, "rb");
    if (!f) return NULL;
    g_autofree char *line = g_malloc(STORE_KEY_LINE_MAX);
    char *got = fgets(line, STORE_KEY_LINE_MAX, f);
    fclose(f);
    if (!got) return NULL;
    char *nl = strchr(line, '\n');
    if (!nl) return NULL;
    *nl = '\0';
    gsize len = 0;
    g_autofree guchar *raw = g_base64_decode(line, &len);
    if (!raw) return NULL;
    return g_strndup((const char *)raw, len);
}

GPtrArray *
ns_ext_store_keys(const char *id, const char *area)
{
    GPtrArray *keys = g_ptr_array_new_with_free_func(g_free);
    if (!id || !store_area_ok(area)) return keys;
    g_autofree char *dir = store_area_dir(id, area);
    if (!dir) {
        g_autofree char *prefix = store_memory_name(id, area, "");
        g_mutex_lock(&g_store_lock);
        GHashTableIter it;
        gpointer name;
        g_hash_table_iter_init(&it, store_memory());
        while (g_hash_table_iter_next(&it, &name, NULL))
            if (g_str_has_prefix(name, prefix))
                g_ptr_array_add(keys,
                                g_strdup((const char *)name + strlen(prefix)));
        g_mutex_unlock(&g_store_lock);
        return keys;
    }
    GDir *d = g_dir_open(dir, 0, NULL);
    const char *file;
    while (d && (file = g_dir_read_name(d))) {
        if (!g_str_has_suffix(file, ".json")) continue;
        g_autofree char *path = g_build_filename(dir, file, NULL);
        char *key = store_file_key(path);
        if (key) g_ptr_array_add(keys, key);
    }
    if (d) g_dir_close(d);
    return keys;
}

void
ns_ext_store_clear(const char *id, const char *area)
{
    if (!id || !store_area_ok(area)) return;
    g_autofree char *dir = store_area_dir(id, area);
    if (!dir) {
        g_autofree char *prefix = store_memory_name(id, area, "");
        g_mutex_lock(&g_store_lock);
        GHashTableIter it;
        gpointer name;
        g_hash_table_iter_init(&it, store_memory());
        while (g_hash_table_iter_next(&it, &name, NULL))
            if (g_str_has_prefix(name, prefix)) g_hash_table_iter_remove(&it);
        g_mutex_unlock(&g_store_lock);
        store_touch(NULL, area);
        return;
    }
    GDir *d = g_dir_open(dir, 0, NULL);
    const char *file;
    while (d && (file = g_dir_read_name(d))) {
        if (!g_str_has_suffix(file, ".json")) continue;
        g_autofree char *path = g_build_filename(dir, file, NULL);
        g_unlink(path);
    }
    if (d) g_dir_close(d);
    store_touch(dir, area);
}
