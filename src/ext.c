/* Nordstjernen — WebExtensions loader and content-script host.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#include "ext.h"
#include "ext_archive.h"
#include "ext_store.h"
#include "js_cage.h"
#include "net.h"

#include <stdlib.h>
#include <string.h>

#include <glib/gstdio.h>
#ifdef G_OS_WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif
#include <libpsl.h>

#include "config.h"
#include "ext_api_js.h"

#define NS_EXT_HOST_SUFFIX ".nordstjernen-extension.invalid"
#define NS_EXT_RETIRE_GRACE_US (60 * G_USEC_PER_SEC)

typedef struct {
    GPtrArray *matches;
    char      *all_js;
    char      *all_css;
    gboolean   at_start;
    gboolean   all_frames;
} ns_ext_cs;

typedef struct {
    char    *id;
    char    *path;
    gboolean enabled;
} ns_ext_static_ruleset;

typedef struct {
    GPtrArray *matches;
    GPtrArray *exclude_matches;
    GPtrArray *js;
    GPtrArray *css;
    gboolean   at_start;
    gboolean   main_world;
    gboolean   all_frames;
} ns_ext_registered;

typedef struct {
    ns_dnr_ruleset *rules;
    gint64          retired_us;
} ns_ext_retired;

typedef struct {
    GPtrArray *domains;
    GPtrArray *excluded_domains;
    char      *selector;
    gboolean   exception;
} ns_cosmetic_rule;

enum {
    NS_COSMETIC_OFF_GENERIC  = 1 << 0,
    NS_COSMETIC_OFF_SPECIFIC = 1 << 1,
    NS_COSMETIC_OFF_ALL      = 1 << 2,
};

typedef struct {
    char *domain;
    guint flags;
} ns_cosmetic_control;

typedef struct {
    char           *id;
    char           *name;
    char           *version;
    char           *base_dir;
    ns_ext_archive *archive;
    char           *manifest_json;
    GPtrArray      *content_scripts;
    ns_dnr_ruleset *rules;
    GPtrArray      *cosmetic_rules;
    GPtrArray      *cosmetic_controls;
    GHashTable     *resources;
    char           *host;
    char           *origin;
    GPtrArray      *web_accessible;
    GPtrArray      *background_scripts;
    gboolean        background_module;
    GPtrArray      *static_rulesets;
    GPtrArray      *filter_lists;
    char           *rules_stamp;
    char           *rules_digest;
    GPtrArray      *registered;
    char           *registered_stamp;
    char           *popup_page;
    char           *options_page;
} ns_ext;

static GMutex     g_ext_resource_lock;
static GRWLock    g_ext_rules_lock;
static GMutex     g_ext_rebuild_lock;
static GMutex     g_ext_retired_lock;
static GMutex     g_ext_grant_lock;

#define NS_EXT_GRANT_AREA "_session_grant"
static GPtrArray *g_ext_retired;

static GPtrArray *g_exts;

static gboolean
ns_ext_wildcard(const char *pat, const char *str)
{
    const char *star_pat = NULL, *star_str = NULL;
    for (;;) {
        if (*pat == '*') {
            while (*pat == '*') pat++;
            if (!*pat) return TRUE;
            star_pat = pat;
            star_str = str;
            continue;
        }
        if (!*pat && !*str) return TRUE;
        if (*pat && *pat == *str) {
            pat++;
            str++;
            continue;
        }
        if (!star_pat || !*star_str) return FALSE;
        pat = star_pat;
        str = ++star_str;
    }
}

static void
ns_ext_url_split(const char *url, char **scheme, char **host, char **path)
{
    *scheme = NULL;
    *host = NULL;
    *path = NULL;
    if (!url) return;
    const char *sep = strstr(url, "://");
    if (!sep) return;
    *scheme = g_ascii_strdown(url, sep - url);
    const char *h = sep + 3;
    const char *he = h;
    while (*he && *he != '/' && *he != '?' && *he != '#') he++;
    *host = g_ascii_strdown(h, he - h);
    if (*he == '/') {
        const char *pe = he;
        while (*pe && *pe != '?' && *pe != '#') pe++;
        *path = g_strndup(he, pe - he);
    } else {
        *path = g_strdup("/");
    }
}

static gboolean
ns_ext_scheme_generic(const char *scheme)
{
    return scheme && (strcmp(scheme, "http") == 0 ||
                      strcmp(scheme, "https") == 0 ||
                      strcmp(scheme, "ws") == 0 ||
                      strcmp(scheme, "wss") == 0);
}

static gboolean
ns_ext_host_match(const char *pat, const char *host)
{
    if (!pat || !host) return FALSE;
    if (strcmp(pat, "*") == 0) return TRUE;
    if (pat[0] == '*' && pat[1] == '.') {
        const char *suffix = pat + 2;
        if (strcmp(host, suffix) == 0) return TRUE;
        gsize hl = strlen(host), sl = strlen(suffix);
        return hl > sl && host[hl - sl - 1] == '.' &&
               strcmp(host + hl - sl, suffix) == 0;
    }
    return strcmp(pat, host) == 0;
}

static gboolean
ns_ext_pattern_match(const char *pattern, const char *url)
{
    if (!pattern || !url) return FALSE;
    g_autofree char *uscheme = NULL;
    g_autofree char *uhost = NULL;
    g_autofree char *upath = NULL;
    ns_ext_url_split(url, &uscheme, &uhost, &upath);
    if (!uscheme || !uhost || !upath) return FALSE;

    if (strcmp(pattern, "<all_urls>") == 0)
        return ns_ext_scheme_generic(uscheme) ||
               strcmp(uscheme, "ftp") == 0 ||
               strcmp(uscheme, "file") == 0 ||
               strcmp(uscheme, "data") == 0;

    g_autofree char *pscheme = NULL;
    g_autofree char *phost = NULL;
    g_autofree char *ppath = NULL;
    ns_ext_url_split(pattern, &pscheme, &phost, &ppath);
    if (!pscheme || !phost || !ppath) return FALSE;

    if (strcmp(pscheme, "*") == 0) {
        if (!ns_ext_scheme_generic(uscheme)) return FALSE;
    } else if (strcmp(pscheme, uscheme) != 0) {
        return FALSE;
    }
    if (!ns_ext_host_match(phost, uhost)) return FALSE;
    return ns_ext_wildcard(ppath, upath);
}

static ns_ext *
ns_ext_lookup(const char *id)
{
    if (!g_exts || !id) return NULL;
    for (guint i = 0; i < g_exts->len; i++) {
        ns_ext *e = g_ptr_array_index(g_exts, i);
        if (e->id && strcmp(e->id, id) == 0) return e;
    }
    return NULL;
}

static JSValue
ns_ext_js_manifest(JSContext *ctx, JSValueConst this_val,
                   int argc, JSValueConst *argv, int magic,
                   JSValueConst *func_data)
{
    (void)this_val; (void)argc; (void)argv; (void)magic;
    const char *id = JS_ToCString(ctx, func_data[0]);
    ns_ext *e = ns_ext_lookup(id);
    JSValue r = JS_NewString(ctx, e && e->manifest_json ? e->manifest_json : "{}");
    JS_FreeCString(ctx, id);
    return r;
}

static JSValue
ns_ext_js_platform(JSContext *ctx, JSValueConst this_val,
                   int argc, JSValueConst *argv)
{
    (void)this_val; (void)argc; (void)argv;
#if defined(G_OS_WIN32)
    return JS_NewString(ctx, "win");
#elif defined(__APPLE__)
    return JS_NewString(ctx, "mac");
#else
    return JS_NewString(ctx, "linux");
#endif
}

static JSValue
ns_ext_js_uilang(JSContext *ctx, JSValueConst this_val,
                 int argc, JSValueConst *argv)
{
    (void)this_val; (void)argc; (void)argv;
    const char * const *names = g_get_language_names();
    const char *src = names && names[0] ? names[0] : "en";
    GString *out = g_string_new(NULL);
    for (const char *p = src; *p && *p != '.' && *p != '@'; p++)
        g_string_append_c(out, *p == '_' ? '-' : *p);
    if (out->len == 0) g_string_append(out, "en");
    JSValue r = JS_NewString(ctx, out->str);
    g_string_free(out, TRUE);
    return r;
}

static char *
ns_ext_js_string(JSContext *ctx, JSValueConst obj, const char *key)
{
    JSValue v = JS_GetPropertyStr(ctx, obj, key);
    char *out = NULL;
    if (JS_IsString(v)) {
        const char *s = JS_ToCString(ctx, v);
        if (s) out = g_strdup(s);
        JS_FreeCString(ctx, s);
    }
    JS_FreeValue(ctx, v);
    return out;
}

static void
ns_ext_collect_strings(JSContext *ctx, JSValueConst arr, GPtrArray *out)
{
    if (!JS_IsObject(arr)) return;
    JSValue lenv = JS_GetPropertyStr(ctx, arr, "length");
    uint32_t n = 0;
    JS_ToUint32(ctx, &n, lenv);
    JS_FreeValue(ctx, lenv);
    for (uint32_t i = 0; i < n; i++) {
        JSValue v = JS_GetPropertyUint32(ctx, arr, i);
        const char *s = JS_ToCString(ctx, v);
        if (s) g_ptr_array_add(out, g_strdup(s));
        JS_FreeCString(ctx, s);
        JS_FreeValue(ctx, v);
    }
}

static gboolean
ns_ext_path_within(const char *path, const char *base)
{
    gsize blen = strlen(base);
    return strncmp(path, base, blen) == 0 &&
           (path[blen] == '\0' || path[blen] == G_DIR_SEPARATOR);
}

static char *
ns_ext_resolved_path(const char *path)
{
#ifdef G_OS_WIN32
    wchar_t *wpath = g_utf8_to_utf16(path, -1, NULL, NULL, NULL);
    if (!wpath) return NULL;
    HANDLE h = CreateFileW(wpath, 0,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    g_free(wpath);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    wchar_t buf[32768];
    DWORD n = GetFinalPathNameByHandleW(h, buf, G_N_ELEMENTS(buf),
                                        FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    CloseHandle(h);
    if (n == 0 || n >= G_N_ELEMENTS(buf)) return NULL;
    const wchar_t *start = buf;
    if (wcsncmp(start, L"\\\\?\\", 4) == 0) start += 4;
    char *utf8 = g_utf16_to_utf8((const gunichar2 *)start, -1, NULL, NULL, NULL);
    char *out = utf8 ? g_canonicalize_filename(utf8, NULL) : NULL;
    g_free(utf8);
    return out;
#else
    char *r = realpath(path, NULL);
    char *out = r ? g_strdup(r) : NULL;
    free(r);
    return out;
#endif
}

char *
ns_ext_default_root(void)
{
    g_autofree char *leaf = g_strconcat(NS_APP_DIR_NAME, "-extensions", NULL);
    return g_build_filename(g_get_user_data_dir(), leaf, NULL);
}

static char *
ns_ext_safe_path(const char *base_dir, const char *rel)
{
    if (!base_dir || !rel || !*rel) return NULL;
    g_autofree char *canon_base = g_canonicalize_filename(base_dir, NULL);
    g_autofree char *joined = g_build_filename(base_dir, rel, NULL);
    char *canon = g_canonicalize_filename(joined, NULL);
    g_autofree char *real_base = ns_ext_resolved_path(canon_base);
    g_autofree char *real = ns_ext_resolved_path(canon);
    if (!ns_ext_path_within(canon, canon_base) || !real || !real_base ||
        !ns_ext_path_within(real, real_base)) {
        g_free(canon);
        return NULL;
    }
    g_free(canon);
    return g_steal_pointer(&real);
}

static GBytes *
ns_ext_read(const ns_ext *e, const char *rel)
{
    if (!e || !rel) return NULL;
    while (*rel == '/') rel++;
    if (!*rel) return NULL;
    if (e->archive) return ns_ext_archive_read(e->archive, rel);
    g_autofree char *path = ns_ext_safe_path(e->base_dir, rel);
    char *data = NULL;
    gsize len = 0;
    if (!path || !g_file_get_contents(path, &data, &len, NULL)) return NULL;
    return g_bytes_new_take(data, len);
}

static GBytes *
ns_ext_resource(const ns_ext *e, const char *rel)
{
    g_mutex_lock(&g_ext_resource_lock);
    GBytes *b = g_hash_table_lookup(e->resources, rel);
    if (b) g_bytes_ref(b);
    g_mutex_unlock(&g_ext_resource_lock);
    if (b) return b;
    b = ns_ext_read(e, rel);
    if (!b) return NULL;
    g_mutex_lock(&g_ext_resource_lock);
    g_hash_table_replace(e->resources, g_strdup(rel), g_bytes_ref(b));
    g_mutex_unlock(&g_ext_resource_lock);
    return b;
}

static char *
ns_ext_read_text(const ns_ext *e, const char *rel, gsize *len_out)
{
    GBytes *b = ns_ext_read(e, rel);
    if (!b) return NULL;
    gsize len = 0;
    const char *data = g_bytes_get_data(b, &len);
    char *out = g_malloc(len + 1);
    if (len) memcpy(out, data, len);
    out[len] = '\0';
    g_bytes_unref(b);
    if (len_out) *len_out = len;
    return out;
}

static char *
ns_ext_read_files(const ns_ext *e, JSContext *ctx, JSValueConst entry,
                  const char *key)
{
    JSValue jsv = JS_GetPropertyStr(ctx, entry, key);
    GPtrArray *files = g_ptr_array_new_with_free_func(g_free);
    ns_ext_collect_strings(ctx, jsv, files);
    JS_FreeValue(ctx, jsv);
    GString *src = g_string_new(NULL);
    for (guint i = 0; i < files->len; i++) {
        g_autofree char *data =
            ns_ext_read_text(e, g_ptr_array_index(files, i), NULL);
        if (data) {
            g_string_append(src, data);
            g_string_append_c(src, '\n');
        }
    }
    g_ptr_array_free(files, TRUE);
    if (src->len == 0) { g_string_free(src, TRUE); return NULL; }
    return g_string_free(src, FALSE);
}

static void
ns_ext_cs_free(gpointer p)
{
    ns_ext_cs *cs = p;
    if (cs->matches) g_ptr_array_free(cs->matches, TRUE);
    g_free(cs->all_js);
    g_free(cs->all_css);
    g_free(cs);
}

static void
ns_ext_parse_content_scripts(ns_ext *e, JSContext *ctx, JSValueConst manifest)
{
    JSValue arr = JS_GetPropertyStr(ctx, manifest, "content_scripts");
    if (JS_IsObject(arr)) {
        JSValue lenv = JS_GetPropertyStr(ctx, arr, "length");
        uint32_t n = 0;
        JS_ToUint32(ctx, &n, lenv);
        JS_FreeValue(ctx, lenv);
        for (uint32_t i = 0; i < n; i++) {
            JSValue entry = JS_GetPropertyUint32(ctx, arr, i);
            if (JS_IsObject(entry)) {
                ns_ext_cs *cs = g_new0(ns_ext_cs, 1);
                cs->matches = g_ptr_array_new_with_free_func(g_free);
                JSValue m = JS_GetPropertyStr(ctx, entry, "matches");
                ns_ext_collect_strings(ctx, m, cs->matches);
                JS_FreeValue(ctx, m);
                g_autofree char *run_at =
                    ns_ext_js_string(ctx, entry, "run_at");
                cs->at_start = run_at && strcmp(run_at, "document_start") == 0;
                JSValue frames = JS_GetPropertyStr(ctx, entry, "all_frames");
                cs->all_frames = JS_ToBool(ctx, frames) > 0;
                JS_FreeValue(ctx, frames);
                cs->all_js = ns_ext_read_files(e, ctx, entry, "js");
                cs->all_css = ns_ext_read_files(e, ctx, entry, "css");
                if (cs->matches->len > 0 && (cs->all_js || cs->all_css))
                    g_ptr_array_add(e->content_scripts, cs);
                else
                    ns_ext_cs_free(cs);
            }
            JS_FreeValue(ctx, entry);
        }
    }
    JS_FreeValue(ctx, arr);
}

static void
ns_ext_add_rules_json(ns_dnr_ruleset *rules, JSContext *ctx, const char *json,
                      gsize len, const char *name)
{
    if (!json) return;
    JSValue arr = JS_ParseJSON(ctx, json, len, name);
    if (JS_IsException(arr)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return;
    }
    ns_dnr_ruleset_add_json(rules, ctx, arr);
    JS_FreeValue(ctx, arr);
}

static void
ns_ext_static_ruleset_free(gpointer p)
{
    ns_ext_static_ruleset *rs = p;
    g_free(rs->id);
    g_free(rs->path);
    g_free(rs);
}

static gboolean
ns_ext_static_ruleset_on(JSContext *ctx, JSValueConst overrides,
                         const ns_ext_static_ruleset *rs)
{
    gboolean enabled = rs->enabled;
    if (JS_IsObject(overrides)) {
        JSValue v = JS_GetPropertyStr(ctx, overrides, rs->id);
        if (JS_IsBool(v)) enabled = JS_ToBool(ctx, v) > 0;
        JS_FreeValue(ctx, v);
    }
    return enabled;
}

static JSValue
ns_ext_parse_state(JSContext *ctx, const char *json)
{
    if (!json) return JS_UNDEFINED;
    JSValue v = JS_ParseJSON(ctx, json, strlen(json), "<extension-state>");
    if (JS_IsException(v)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return JS_UNDEFINED;
    }
    return v;
}

static char *
ns_ext_rules_stamp_now(const ns_ext *e)
{
    g_autofree char *persistent = ns_ext_store_stamp(e->id, "_dnr");
    g_autofree char *session = ns_ext_store_stamp(e->id, "_session_dnr");
    return g_strconcat(persistent, "|", session, NULL);
}

static void
ns_ext_retire_rules(ns_dnr_ruleset *old)
{
    if (!old) return;
    gint64 now = g_get_monotonic_time();
    g_mutex_lock(&g_ext_retired_lock);
    if (!g_ext_retired) g_ext_retired = g_ptr_array_new();
    for (guint i = g_ext_retired->len; i > 0; i--) {
        ns_ext_retired *r = g_ptr_array_index(g_ext_retired, i - 1);
        if (now - r->retired_us < NS_EXT_RETIRE_GRACE_US) continue;
        ns_dnr_ruleset_free(r->rules);
        g_free(r);
        g_ptr_array_remove_index_fast(g_ext_retired, i - 1);
    }
    ns_ext_retired *r = g_new0(ns_ext_retired, 1);
    r->rules = old;
    r->retired_us = now;
    g_ptr_array_add(g_ext_retired, r);
    g_mutex_unlock(&g_ext_retired_lock);
}

static void
ns_ext_rules_rebuild(ns_ext *e, JSContext *ctx)
{
    g_mutex_lock(&g_ext_rebuild_lock);
    char *stamp = ns_ext_rules_stamp_now(e);
    g_autofree char *enabled = ns_ext_store_get(e->id, "_dnr", "enabled");
    g_autofree char *dynamic = ns_ext_store_get(e->id, "_dnr", "rules");
    g_autofree char *session = ns_ext_store_get(e->id, "_session_dnr", "rules");
    GChecksum *sum = g_checksum_new(G_CHECKSUM_SHA256);
    const char *parts[] = { enabled, dynamic, session };
    for (guint i = 0; i < G_N_ELEMENTS(parts); i++) {
        if (parts[i])
            g_checksum_update(sum, (const guchar *)parts[i], -1);
        g_checksum_update(sum, (const guchar *)"\x1f", 1);
    }
    char *digest = g_strdup(g_checksum_get_string(sum));
    g_checksum_free(sum);
    g_free(e->rules_stamp);
    e->rules_stamp = stamp;
    if (e->rules && g_strcmp0(digest, e->rules_digest) == 0) {
        g_free(digest);
        g_mutex_unlock(&g_ext_rebuild_lock);
        return;
    }
    g_free(e->rules_digest);
    e->rules_digest = digest;

    ns_dnr_ruleset *rules = ns_dnr_ruleset_new();
    JSValue overrides = ns_ext_parse_state(ctx, enabled);
    for (guint i = 0; i < e->static_rulesets->len; i++) {
        const ns_ext_static_ruleset *rs =
            g_ptr_array_index(e->static_rulesets, i);
        if (!ns_ext_static_ruleset_on(ctx, overrides, rs)) continue;
        gsize len = 0;
        g_autofree char *raw = ns_ext_read_text(e, rs->path, &len);
        ns_ext_add_rules_json(rules, ctx, raw, len, rs->path);
    }
    JS_FreeValue(ctx, overrides);
    if (dynamic)
        ns_ext_add_rules_json(rules, ctx, dynamic, strlen(dynamic), "dynamic");
    if (session)
        ns_ext_add_rules_json(rules, ctx, session, strlen(session), "session");
    for (guint i = 0; i < e->filter_lists->len; i++) {
        g_autofree char *text =
            ns_ext_read_text(e, g_ptr_array_index(e->filter_lists, i), NULL);
        if (text) ns_dnr_ruleset_add_filter_list(rules, text);
    }
    ns_dnr_ruleset_finish(rules);

    g_rw_lock_writer_lock(&g_ext_rules_lock);
    ns_dnr_ruleset *old = e->rules;
    e->rules = rules;
    g_rw_lock_writer_unlock(&g_ext_rules_lock);
    ns_ext_retire_rules(old);
    g_mutex_unlock(&g_ext_rebuild_lock);
}

static gboolean
ns_ext_rules_stale(ns_ext *e)
{
    g_autofree char *stamp = ns_ext_rules_stamp_now(e);
    g_mutex_lock(&g_ext_rebuild_lock);
    gboolean stale = g_strcmp0(stamp, e->rules_stamp) != 0;
    g_mutex_unlock(&g_ext_rebuild_lock);
    return stale;
}

static void
ns_ext_rules_refresh(void)
{
    JSRuntime *rt = NULL;
    JSContext *ctx = NULL;
    for (guint i = 0; i < g_exts->len; i++) {
        ns_ext *e = g_ptr_array_index(g_exts, i);
        if (!ns_ext_rules_stale(e)) continue;
        if (!rt) rt = ns_js_runtime_new();
        if (rt && !ctx) ctx = JS_NewContext(rt);
        if (!ctx) break;
        ns_ext_rules_rebuild(e, ctx);
    }
    if (ctx) JS_FreeContext(ctx);
    if (rt) ns_js_runtime_free(rt);
}

static void
ns_ext_parse_dnr(ns_ext *e, JSContext *ctx, JSValueConst manifest)
{
    JSValue dnr = JS_GetPropertyStr(ctx, manifest, "declarative_net_request");
    if (JS_IsObject(dnr)) {
        JSValue res = JS_GetPropertyStr(ctx, dnr, "rule_resources");
        if (JS_IsObject(res)) {
            JSValue lenv = JS_GetPropertyStr(ctx, res, "length");
            uint32_t n = 0;
            JS_ToUint32(ctx, &n, lenv);
            JS_FreeValue(ctx, lenv);
            for (uint32_t i = 0; i < n; i++) {
                JSValue item = JS_GetPropertyUint32(ctx, res, i);
                if (JS_IsObject(item)) {
                    gboolean enabled = TRUE;
                    JSValue ev = JS_GetPropertyStr(ctx, item, "enabled");
                    if (JS_IsBool(ev)) enabled = JS_ToBool(ctx, ev) > 0;
                    JS_FreeValue(ctx, ev);
                    char *path = ns_ext_js_string(ctx, item, "path");
                    char *id = ns_ext_js_string(ctx, item, "id");
                    if (path) {
                        ns_ext_static_ruleset *rs =
                            g_new0(ns_ext_static_ruleset, 1);
                        rs->id = id ? id : g_strdup(path);
                        rs->path = path;
                        rs->enabled = enabled;
                        g_ptr_array_add(e->static_rulesets, rs);
                    } else {
                        g_free(id);
                    }
                }
                JS_FreeValue(ctx, item);
            }
        }
        JS_FreeValue(ctx, res);
    }
    JS_FreeValue(ctx, dnr);
}

static void
ns_cosmetic_rule_free(gpointer p)
{
    ns_cosmetic_rule *c = p;
    if (c->domains) g_ptr_array_free(c->domains, TRUE);
    if (c->excluded_domains) g_ptr_array_free(c->excluded_domains, TRUE);
    g_free(c->selector);
    g_free(c);
}

static void
ns_cosmetic_control_free(gpointer p)
{
    ns_cosmetic_control *c = p;
    g_free(c->domain);
    g_free(c);
}

static void
ns_abp_split_domains(const char *spec, GPtrArray **inc, GPtrArray **exc)
{
    if (!spec || !*spec) return;
    gchar **parts = g_strsplit(spec, ",", -1);
    for (gchar **p = parts; *p; p++) {
        char *d = g_strstrip(*p);
        if (!*d) continue;
        if (*d == '~') {
            d++;
            if (!*d) continue;
            if (!*exc) *exc = g_ptr_array_new_with_free_func(g_free);
            g_ptr_array_add(*exc, g_ascii_strdown(d, -1));
        } else {
            if (!*inc) *inc = g_ptr_array_new_with_free_func(g_free);
            g_ptr_array_add(*inc, g_ascii_strdown(d, -1));
        }
    }
    g_strfreev(parts);
}

static gboolean
ns_abp_selector_usable(const char *selector)
{
    static const char *const procedural[] = {
        ":style(", ":remove(", ":has-text(", ":xpath(", ":matches-css",
        ":upward(", ":min-text-length(", ":watch-attr(", ":matches-path(",
        ":matches-attr(", ":matches-prop(", ":matches-media(", ":others(",
        ":-abp-", ":remove-attr(", ":remove-class(", ":shadow(", ":contains(",
        ":nth-ancestor(", ":if(", ":if-not(",
    };
    if (!*selector || *selector == '^' || *selector == '+' ||
        g_str_has_prefix(selector, "script:") ||
        strpbrk(selector, "{}") || strstr(selector, "/*") ||
        g_str_has_suffix(selector, "\\"))
        return FALSE;
    for (gsize i = 0; i < G_N_ELEMENTS(procedural); i++)
        if (strstr(selector, procedural[i])) return FALSE;
    return TRUE;
}

static void
ns_abp_parse_cosmetic(ns_ext *e, const char *line, const char *at,
                      gsize sep_len, gboolean exception)
{
    g_autofree char *dom_spec = g_strndup(line, at - line);
    const char *selector = at + sep_len;
    while (*selector == ' ') selector++;
    if (!ns_abp_selector_usable(selector)) return;
    for (const char *d = dom_spec; *d; d++)
        if (*d == '*' || *d == '/') return;

    ns_cosmetic_rule *c = g_new0(ns_cosmetic_rule, 1);
    ns_abp_split_domains(dom_spec, &c->domains, &c->excluded_domains);
    c->selector = g_strstrip(g_strdup(selector));
    c->exception = exception;
    g_ptr_array_add(e->cosmetic_rules, c);
}

static void
ns_abp_parse_cosmetic_control(ns_ext *e, const char *line)
{
    const char *dollar = strrchr(line, '$');
    if (!dollar || !g_str_has_prefix(line, "@@||")) return;
    g_autofree char *host = g_strndup(line + 4, dollar - line - 4);
    gsize hl = strlen(host);
    while (hl > 0 && (host[hl - 1] == '^' || host[hl - 1] == '|'))
        host[--hl] = '\0';
    for (gsize i = 0; i < hl; i++)
        if (!(g_ascii_isalnum((guchar)host[i]) || host[i] == '.' ||
              host[i] == '-' || host[i] == '_'))
            return;
    if (hl == 0) return;
    guint flags = 0;
    gchar **opts = g_strsplit(dollar + 1, ",", -1);
    for (gchar **o = opts; *o; o++) {
        const char *opt = g_strstrip(*o);
        if (strcmp(opt, "elemhide") == 0 || strcmp(opt, "ehide") == 0 ||
            strcmp(opt, "document") == 0 || strcmp(opt, "doc") == 0)
            flags |= NS_COSMETIC_OFF_ALL;
        else if (strcmp(opt, "generichide") == 0 || strcmp(opt, "ghide") == 0)
            flags |= NS_COSMETIC_OFF_GENERIC;
        else if (strcmp(opt, "specifichide") == 0 || strcmp(opt, "shide") == 0)
            flags |= NS_COSMETIC_OFF_SPECIFIC;
    }
    g_strfreev(opts);
    if (!flags) return;
    ns_cosmetic_control *c = g_new0(ns_cosmetic_control, 1);
    c->domain = g_ascii_strdown(host, -1);
    c->flags = flags;
    g_ptr_array_add(e->cosmetic_controls, c);
}

static void
ns_ext_parse_cosmetics(ns_ext *e, const char *text)
{
    gchar **lines = g_strsplit(text, "\n", -1);
    for (gchar **lp = lines; *lp; lp++) {
        char *line = g_strstrip(*lp);
        if (!*line || *line == '!' || *line == '[') continue;
        const char *at;
        if (g_str_has_prefix(line, "@@"))
            ns_abp_parse_cosmetic_control(e, line);
        else if ((at = strstr(line, "#@#")))
            ns_abp_parse_cosmetic(e, line, at, 3, TRUE);
        else if ((at = strstr(line, "##")))
            ns_abp_parse_cosmetic(e, line, at, 2, FALSE);
    }
    g_strfreev(lines);
}

static void
ns_ext_load_filter_list(ns_ext *e, const char *path)
{
    g_autofree char *text = ns_ext_read_text(e, path, NULL);
    if (!text) return;
    g_ptr_array_add(e->filter_lists, g_strdup(path));
    ns_ext_parse_cosmetics(e, text);
}

static void
ns_ext_parse_filter_lists(ns_ext *e, JSContext *ctx, JSValueConst manifest)
{
    JSValue arr = JS_GetPropertyStr(ctx, manifest, "nordstjernen_filter_lists");
    if (JS_IsObject(arr)) {
        GPtrArray *paths = g_ptr_array_new_with_free_func(g_free);
        ns_ext_collect_strings(ctx, arr, paths);
        for (guint i = 0; i < paths->len; i++)
            ns_ext_load_filter_list(e, g_ptr_array_index(paths, i));
        g_ptr_array_free(paths, TRUE);
    }
    JS_FreeValue(ctx, arr);
}

static void
ns_ext_parse_background(ns_ext *e, JSContext *ctx, JSValueConst manifest)
{
    JSValue bg = JS_GetPropertyStr(ctx, manifest, "background");
    if (JS_IsObject(bg)) {
        char *worker = ns_ext_js_string(ctx, bg, "service_worker");
        if (worker) {
            g_ptr_array_add(e->background_scripts, worker);
        } else {
            JSValue scripts = JS_GetPropertyStr(ctx, bg, "scripts");
            ns_ext_collect_strings(ctx, scripts, e->background_scripts);
            JS_FreeValue(ctx, scripts);
        }
        g_autofree char *type = ns_ext_js_string(ctx, bg, "type");
        e->background_module = type && strcmp(type, "module") == 0;
    }
    JS_FreeValue(ctx, bg);
}

static char *
ns_ext_nested_string(JSContext *ctx, JSValueConst manifest, const char *outer,
                     const char *inner)
{
    JSValue obj = JS_GetPropertyStr(ctx, manifest, outer);
    char *value = JS_IsObject(obj) ? ns_ext_js_string(ctx, obj, inner) : NULL;
    JS_FreeValue(ctx, obj);
    return value;
}

static void
ns_ext_parse_pages(ns_ext *e, JSContext *ctx, JSValueConst manifest)
{
    e->popup_page = ns_ext_nested_string(ctx, manifest, "action",
                                         "default_popup");
    if (!e->popup_page)
        e->popup_page = ns_ext_nested_string(ctx, manifest, "browser_action",
                                             "default_popup");
    e->options_page = ns_ext_nested_string(ctx, manifest, "options_ui", "page");
    if (!e->options_page)
        e->options_page = ns_ext_js_string(ctx, manifest, "options_page");
}

typedef struct {
    GPtrArray *resources;
    GPtrArray *matches;
} ns_ext_war;

static void
ns_ext_war_free(gpointer p)
{
    ns_ext_war *w = p;
    if (!w) return;
    if (w->resources) g_ptr_array_free(w->resources, TRUE);
    if (w->matches) g_ptr_array_free(w->matches, TRUE);
    g_free(w);
}

static gboolean ns_ext_patterns_match(const GPtrArray *patterns, const char *url);

static void
ns_ext_parse_web_accessible(ns_ext *e, JSContext *ctx, JSValueConst manifest)
{
    JSValue arr = JS_GetPropertyStr(ctx, manifest, "web_accessible_resources");
    if (JS_IsObject(arr)) {
        JSValue lenv = JS_GetPropertyStr(ctx, arr, "length");
        uint32_t n = 0;
        JS_ToUint32(ctx, &n, lenv);
        JS_FreeValue(ctx, lenv);
        for (uint32_t i = 0; i < n; i++) {
            JSValue item = JS_GetPropertyUint32(ctx, arr, i);
            if (JS_IsString(item)) {
                const char *s = JS_ToCString(ctx, item);
                if (s) {
                    ns_ext_war *w = g_new0(ns_ext_war, 1);
                    w->resources = g_ptr_array_new_with_free_func(g_free);
                    g_ptr_array_add(w->resources, g_strdup(s));
                    g_ptr_array_add(e->web_accessible, w);
                }
                JS_FreeCString(ctx, s);
            } else if (JS_IsObject(item)) {
                ns_ext_war *w = g_new0(ns_ext_war, 1);
                w->resources = g_ptr_array_new_with_free_func(g_free);
                w->matches = g_ptr_array_new_with_free_func(g_free);
                JSValue res = JS_GetPropertyStr(ctx, item, "resources");
                ns_ext_collect_strings(ctx, res, w->resources);
                JS_FreeValue(ctx, res);
                JSValue matches = JS_GetPropertyStr(ctx, item, "matches");
                ns_ext_collect_strings(ctx, matches, w->matches);
                JS_FreeValue(ctx, matches);
                g_ptr_array_add(e->web_accessible, w);
            }
            JS_FreeValue(ctx, item);
        }
    }
    JS_FreeValue(ctx, arr);
}

static gboolean
ns_ext_web_accessible(const ns_ext *e, const char *path, const char *initiator)
{
    for (guint i = 0; i < e->web_accessible->len; i++) {
        const ns_ext_war *w = g_ptr_array_index(e->web_accessible, i);
        if (w->matches &&
            (!initiator || !*initiator ||
             !ns_ext_patterns_match(w->matches, initiator)))
            continue;
        for (guint j = 0; j < w->resources->len; j++) {
            const char *pattern = g_ptr_array_index(w->resources, j);
            while (*pattern == '/') pattern++;
            if (ns_ext_wildcard(pattern, path)) return TRUE;
        }
    }
    return FALSE;
}

static char *
ns_ext_parse_id(JSContext *ctx, JSValueConst manifest, const char *dir)
{
    const char *keys[] = { "browser_specific_settings", "applications" };
    for (guint i = 0; i < G_N_ELEMENTS(keys); i++) {
        JSValue bss = JS_GetPropertyStr(ctx, manifest, keys[i]);
        if (JS_IsObject(bss)) {
            JSValue gecko = JS_GetPropertyStr(ctx, bss, "gecko");
            char *id = NULL;
            if (JS_IsObject(gecko))
                id = ns_ext_js_string(ctx, gecko, "id");
            JS_FreeValue(ctx, gecko);
            JS_FreeValue(ctx, bss);
            if (id) return id;
        } else {
            JS_FreeValue(ctx, bss);
        }
    }
    char *base = g_path_get_basename(dir);
    if (ns_ext_archive_is_package(base)) {
        char *dot = strrchr(base, '.');
        if (dot && dot != base) *dot = '\0';
    }
    return base;
}

static char *
ns_ext_localized(ns_ext *e, JSContext *ctx, JSValueConst manifest,
                 const char *key)
{
    char *value = ns_ext_js_string(ctx, manifest, key);
    if (!value || !g_str_has_prefix(value, "__MSG_") ||
        !g_str_has_suffix(value, "__") || strlen(value) <= 8)
        return value;
    g_autofree char *locale = ns_ext_js_string(ctx, manifest, "default_locale");
    if (!locale || strpbrk(locale, "/\\.")) return value;
    g_autofree char *rel = g_strdup_printf("_locales/%s/messages.json", locale);
    gsize len = 0;
    g_autofree char *raw = ns_ext_read_text(e, rel, &len);
    if (!raw) return value;
    JSValue msgs = JS_ParseJSON(ctx, raw, len, rel);
    if (JS_IsException(msgs)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return value;
    }
    g_autofree char *name = g_strndup(value + 6, strlen(value) - 8);
    char *found = NULL;
    JSPropertyEnum *tab = NULL;
    uint32_t n = 0;
    if (JS_IsObject(msgs) &&
        JS_GetOwnPropertyNames(ctx, &tab, &n, msgs,
                               JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) == 0) {
        for (uint32_t i = 0; i < n && !found; i++) {
            const char *k = JS_AtomToCString(ctx, tab[i].atom);
            if (k && g_ascii_strcasecmp(k, name) == 0) {
                JSValue entry = JS_GetProperty(ctx, msgs, tab[i].atom);
                if (JS_IsObject(entry))
                    found = ns_ext_js_string(ctx, entry, "message");
                JS_FreeValue(ctx, entry);
            }
            JS_FreeCString(ctx, k);
        }
        JS_FreePropertyEnum(ctx, tab, n);
    }
    JS_FreeValue(ctx, msgs);
    if (!found) return value;
    g_free(value);
    return found;
}

static void
ns_ext_load_one(const char *path, JSContext *ctx)
{
    ns_ext *e = g_new0(ns_ext, 1);
    if (ns_ext_archive_is_package(path) &&
        g_file_test(path, G_FILE_TEST_IS_REGULAR))
        e->archive = ns_ext_archive_open(path);
    else
        e->base_dir = g_strdup(path);
    gsize len = 0;
    char *raw = e->archive || e->base_dir
        ? ns_ext_read_text(e, "manifest.json", &len) : NULL;
    JSValue obj = JS_UNDEFINED;
    if (raw) {
        obj = JS_ParseJSON(ctx, raw, len, "manifest.json");
        if (JS_IsException(obj)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
            obj = JS_UNDEFINED;
        }
    }
    if (!JS_IsObject(obj)) {
        JS_FreeValue(ctx, obj);
        g_free(raw);
        ns_ext_archive_free(e->archive);
        g_free(e->base_dir);
        g_free(e);
        return;
    }
    e->manifest_json = raw;
    e->name = ns_ext_localized(e, ctx, obj, "name");
    e->version = ns_ext_js_string(ctx, obj, "version");
    e->id = ns_ext_parse_id(ctx, obj, path);
    if (ns_ext_lookup(e->id)) {
        g_printerr("nordstjernen: extension %s skipped: id %s is already "
                   "loaded\n", path, e->id);
        JS_FreeValue(ctx, obj);
        g_free(e->manifest_json);
        g_free(e->name);
        g_free(e->version);
        g_free(e->id);
        ns_ext_archive_free(e->archive);
        g_free(e->base_dir);
        g_free(e);
        return;
    }
    g_autofree char *id_hash =
        g_compute_checksum_for_string(G_CHECKSUM_SHA256, e->id, -1);
    id_hash[32] = '\0';
    e->host = g_strconcat(id_hash, NS_EXT_HOST_SUFFIX, NULL);
    e->origin = g_strconcat("https://", e->host, NULL);
    e->content_scripts = g_ptr_array_new_with_free_func(ns_ext_cs_free);
    e->web_accessible = g_ptr_array_new_with_free_func(ns_ext_war_free);
    e->background_scripts = g_ptr_array_new_with_free_func(g_free);
    e->static_rulesets =
        g_ptr_array_new_with_free_func(ns_ext_static_ruleset_free);
    e->filter_lists = g_ptr_array_new_with_free_func(g_free);
    e->cosmetic_rules = g_ptr_array_new_with_free_func(ns_cosmetic_rule_free);
    e->cosmetic_controls =
        g_ptr_array_new_with_free_func(ns_cosmetic_control_free);
    e->resources = g_hash_table_new_full(g_str_hash, g_str_equal, g_free,
                                         (GDestroyNotify)g_bytes_unref);
    ns_ext_parse_content_scripts(e, ctx, obj);
    ns_ext_parse_background(e, ctx, obj);
    ns_ext_parse_pages(e, ctx, obj);
    ns_ext_parse_web_accessible(e, ctx, obj);
    ns_ext_parse_dnr(e, ctx, obj);
    ns_ext_parse_filter_lists(e, ctx, obj);
    ns_ext_rules_rebuild(e, ctx);
    JS_FreeValue(ctx, obj);
    g_ptr_array_add(g_exts, e);
}

static int
ns_ext_path_cmp(const char *const *a, const char *const *b)
{
    return g_strcmp0(*a, *b);
}

static void
ns_ext_scan_root(const char *root, JSContext *ctx)
{
    if (!root || !*root) return;
    g_autofree char *self = g_build_filename(root, "manifest.json", NULL);
    if (g_file_test(self, G_FILE_TEST_EXISTS) ||
        (ns_ext_archive_is_package(root) &&
         g_file_test(root, G_FILE_TEST_IS_REGULAR))) {
        ns_ext_load_one(root, ctx);
        return;
    }
    GDir *d = g_dir_open(root, 0, NULL);
    if (!d) return;
    GPtrArray *children = g_ptr_array_new_with_free_func(g_free);
    const char *name;
    while ((name = g_dir_read_name(d))) {
        if (name[0] == '.' || g_str_has_suffix(name, NS_EXT_DISABLED_SUFFIX))
            continue;
        char *child = g_build_filename(root, name, NULL);
        if (g_file_test(child, G_FILE_TEST_IS_DIR) ||
            (ns_ext_archive_is_package(name) &&
             g_file_test(child, G_FILE_TEST_IS_REGULAR)))
            g_ptr_array_add(children, child);
        else
            g_free(child);
    }
    g_dir_close(d);
    g_ptr_array_sort(children, (GCompareFunc)ns_ext_path_cmp);
    for (guint i = 0; i < children->len; i++)
        ns_ext_load_one(g_ptr_array_index(children, i), ctx);
    g_ptr_array_free(children, TRUE);
}

static void
ns_ext_do_init(void)
{
    g_exts = g_ptr_array_new();

    JSRuntime *rt = ns_js_runtime_new();
    if (!rt) return;
    JSContext *ctx = JS_NewContext(rt);
    if (!ctx) { ns_js_runtime_free(rt); return; }

    const char *envd = g_getenv("NS_EXTENSIONS_DIR");
    if (envd && *envd) {
        gchar **parts = g_strsplit(envd, G_SEARCHPATH_SEPARATOR_S, -1);
        for (gchar **p = parts; *p; p++)
            if (**p) ns_ext_scan_root(*p, ctx);
        g_strfreev(parts);
    }
    g_autofree char *def = ns_ext_default_root();
    ns_ext_scan_root(def, ctx);

    JS_FreeContext(ctx);
    ns_js_runtime_free(rt);
}

static void
ns_ext_init(void)
{
    static gsize once;
    if (g_once_init_enter(&once)) {
        ns_ext_do_init();
        g_once_init_leave(&once, 1);
    }
}

static gpointer
ns_ext_preload_thread(gpointer data)
{
    (void)data;
    ns_ext_init();
    return NULL;
}

void
ns_ext_preload(void)
{
    GThread *t = g_thread_try_new("nd-ext-load", ns_ext_preload_thread, NULL,
                                  NULL);
    if (t) g_thread_unref(t);
}

guint
ns_ext_count(void)
{
    ns_ext_init();
    return g_exts ? g_exts->len : 0;
}

gboolean
ns_ext_get_info(guint index, ns_ext_info *out)
{
    ns_ext_init();
    if (!g_exts || index >= g_exts->len || !out) return FALSE;
    const ns_ext *e = g_ptr_array_index(g_exts, index);
    out->id = e->id;
    out->name = e->name;
    out->version = e->version;
    out->content_scripts = e->content_scripts ? e->content_scripts->len : 0;
    g_rw_lock_reader_lock(&g_ext_rules_lock);
    out->blocking_rules = ns_dnr_ruleset_size(e->rules) +
                          (e->cosmetic_rules ? e->cosmetic_rules->len : 0);
    g_rw_lock_reader_unlock(&g_ext_rules_lock);
    return TRUE;
}

static void
ns_ext_append_js_string(GString *out, const char *s)
{
    g_string_append_c(out, '"');
    for (const char *p = s; *p; p++) {
        switch (*p) {
        case '\\': g_string_append(out, "\\\\"); break;
        case '"':  g_string_append(out, "\\\""); break;
        case '\n': g_string_append(out, "\\n"); break;
        case '\r': g_string_append(out, "\\r"); break;
        case '\t': g_string_append(out, "\\t"); break;
        default:
            if ((guchar)*p < 0x20)
                g_string_append_printf(out, "\\u%04x", (guchar)*p);
            else
                g_string_append_c(out, *p);
        }
    }
    g_string_append_c(out, '"');
}

static char *ns_ext_cosmetic_css_for_host(const char *host);

static gboolean
ns_ext_domain_match(const char *domain, const char *host)
{
    if (!domain || !host) return FALSE;
    if (strcmp(domain, host) == 0) return TRUE;
    gsize dl = strlen(domain), hl = strlen(host);
    return hl > dl && host[hl - dl - 1] == '.' &&
           strcmp(host + hl - dl, domain) == 0;
}

static gboolean
ns_ext_domain_list_match(GPtrArray *list, const char *host)
{
    if (!list || !host) return FALSE;
    for (guint i = 0; i < list->len; i++)
        if (ns_ext_domain_match(g_ptr_array_index(list, i), host)) return TRUE;
    return FALSE;
}

static gboolean
ns_cosmetic_applies(const ns_cosmetic_rule *c, const char *host)
{
    if (c->excluded_domains && ns_ext_domain_list_match(c->excluded_domains, host))
        return FALSE;
    return !c->domains || ns_ext_domain_list_match(c->domains, host);
}

static void
ns_ext_cosmetic_css_append(const ns_ext *e, const char *host, GString *css)
{
    guint off = 0;
    for (guint i = 0; i < e->cosmetic_controls->len; i++) {
        const ns_cosmetic_control *c = g_ptr_array_index(e->cosmetic_controls, i);
        if (ns_ext_domain_match(c->domain, host)) off |= c->flags;
    }
    if (off & NS_COSMETIC_OFF_ALL) return;
    GHashTable *excepted = NULL;
    for (guint i = 0; i < e->cosmetic_rules->len; i++) {
        const ns_cosmetic_rule *c = g_ptr_array_index(e->cosmetic_rules, i);
        if (!c->exception || !ns_cosmetic_applies(c, host)) continue;
        if (!excepted) excepted = g_hash_table_new(g_str_hash, g_str_equal);
        g_hash_table_add(excepted, c->selector);
    }
    for (guint i = 0; i < e->cosmetic_rules->len; i++) {
        const ns_cosmetic_rule *c = g_ptr_array_index(e->cosmetic_rules, i);
        if (c->exception) continue;
        gboolean generic = c->domains == NULL;
        if (generic && (off & NS_COSMETIC_OFF_GENERIC)) continue;
        if (!generic && (off & NS_COSMETIC_OFF_SPECIFIC)) continue;
        if (!ns_cosmetic_applies(c, host)) continue;
        if (excepted && g_hash_table_contains(excepted, c->selector)) continue;
        g_string_append(css, c->selector);
        g_string_append(css, "{display:none !important}\n");
    }
    if (excepted) g_hash_table_destroy(excepted);
}

static char *
ns_ext_cosmetic_css_for_host(const char *host)
{
    if (!host || !*host || !g_exts) return NULL;
    GString *css = g_string_new(NULL);
    for (guint i = 0; i < g_exts->len; i++)
        ns_ext_cosmetic_css_append(g_ptr_array_index(g_exts, i), host, css);
    if (css->len == 0) { g_string_free(css, TRUE); return NULL; }
    return g_string_free(css, FALSE);
}

static const char *
ns_ext_suffix(const char *path)
{
    const char *end = strpbrk(path, "?#");
    const char *stop = end ? end : path + strlen(path);
    const char *dot = NULL;
    for (const char *p = path; p < stop; p++) {
        if (*p == '.') dot = p;
        else if (*p == '/') dot = NULL;
    }
    return dot ? dot + 1 : NULL;
}

static ns_dnr_type
ns_ext_infer_type(const char *url)
{
    const char *sfx = ns_ext_suffix(url);
    if (!sfx) return NS_DNR_OTHER;
    static const struct { const char *ext; ns_dnr_type type; } map[] = {
        { "js", NS_DNR_SCRIPT }, { "mjs", NS_DNR_SCRIPT },
        { "css", NS_DNR_STYLESHEET },
        { "png", NS_DNR_IMAGE }, { "jpg", NS_DNR_IMAGE }, { "jpeg", NS_DNR_IMAGE },
        { "gif", NS_DNR_IMAGE }, { "webp", NS_DNR_IMAGE }, { "svg", NS_DNR_IMAGE },
        { "ico", NS_DNR_IMAGE }, { "bmp", NS_DNR_IMAGE }, { "avif", NS_DNR_IMAGE },
        { "jxl", NS_DNR_IMAGE }, { "apng", NS_DNR_IMAGE },
        { "woff", NS_DNR_FONT }, { "woff2", NS_DNR_FONT }, { "ttf", NS_DNR_FONT },
        { "otf", NS_DNR_FONT }, { "eot", NS_DNR_FONT },
        { "mp4", NS_DNR_MEDIA }, { "webm", NS_DNR_MEDIA }, { "mp3", NS_DNR_MEDIA },
        { "ogg", NS_DNR_MEDIA }, { "oga", NS_DNR_MEDIA }, { "ogv", NS_DNR_MEDIA },
        { "wav", NS_DNR_MEDIA }, { "m4a", NS_DNR_MEDIA }, { "m4v", NS_DNR_MEDIA },
        { "mpg", NS_DNR_MEDIA }, { "mpeg", NS_DNR_MEDIA }, { "mov", NS_DNR_MEDIA },
        { "opus", NS_DNR_MEDIA }, { "m3u8", NS_DNR_MEDIA }, { "mpd", NS_DNR_MEDIA },
    };
    gsize len = strcspn(sfx, "?#");
    for (gsize i = 0; i < G_N_ELEMENTS(map); i++)
        if (strlen(map[i].ext) == len &&
            g_ascii_strncasecmp(sfx, map[i].ext, len) == 0)
            return map[i].type;
    return NS_DNR_OTHER;
}

static const char *
ns_ext_mime_type(const char *path)
{
    const char *sfx = ns_ext_suffix(path);
    static const struct { const char *ext; const char *mime; } map[] = {
        { "js", "text/javascript" },   { "mjs", "text/javascript" },
        { "css", "text/css" },         { "html", "text/html" },
        { "htm", "text/html" },        { "json", "application/json" },
        { "xml", "text/xml" },         { "txt", "text/plain" },
        { "gif", "image/gif" },        { "png", "image/png" },
        { "jpg", "image/jpeg" },       { "jpeg", "image/jpeg" },
        { "svg", "image/svg+xml" },    { "webp", "image/webp" },
        { "mp3", "audio/mpeg" },       { "mp4", "video/mp4" },
        { "webm", "video/webm" },      { "wasm", "application/wasm" },
        { "woff2", "font/woff2" },     { "woff", "font/woff" },
        { "ttf", "font/ttf" },         { "ico", "image/x-icon" },
    };
    for (gsize i = 0; sfx && i < G_N_ELEMENTS(map); i++)
        if (g_ascii_strcasecmp(sfx, map[i].ext) == 0) return map[i].mime;
    return "text/plain";
}

static const ns_ext *
ns_ext_for_url(const char *url, char **path_out)
{
    if (path_out) *path_out = NULL;
    if (!url || !g_exts || g_ascii_strncasecmp(url, "https://", 8) != 0)
        return NULL;
    const char *host = url + 8;
    gsize host_len = strcspn(host, "/?#");
    for (guint i = 0; i < g_exts->len; i++) {
        const ns_ext *e = g_ptr_array_index(g_exts, i);
        if (strlen(e->host) != host_len ||
            g_ascii_strncasecmp(host, e->host, host_len) != 0)
            continue;
        if (path_out) {
            const char *path = host + host_len;
            while (*path == '/') path++;
            *path_out = g_strndup(path, strcspn(path, "?#"));
        }
        return e;
    }
    return NULL;
}

static gboolean
ns_ext_take_grant(const ns_ext *e, const char *path)
{
    g_mutex_lock(&g_ext_grant_lock);
    g_autofree char *until = ns_ext_store_get(e->id, NS_EXT_GRANT_AREA, path);
    if (until) ns_ext_store_remove(e->id, NS_EXT_GRANT_AREA, path);
    g_mutex_unlock(&g_ext_grant_lock);
    return until && g_get_real_time() < g_ascii_strtoll(until, NULL, 10);
}

static void
ns_ext_serve(const ns_ext *e, const char *path, const char *initiator,
             const char *type, ns_ext_verdict *out)
{
    gboolean own = ns_ext_for_url(initiator, NULL) == e ||
                   ns_ext_take_grant(e, path);
    gboolean typed = type && strcmp(type, "main_frame") == 0 &&
        (!initiator || !*initiator ||
         g_str_has_prefix(initiator, "about:settings") ||
         g_str_has_prefix(initiator, "about:nordstjernen"));
    GBytes *body = (own || typed || ns_ext_web_accessible(e, path, initiator))
        ? ns_ext_read(e, path) : NULL;
    if (!body) {
        out->outcome = NS_EXT_BLOCK;
        return;
    }
    out->outcome = NS_EXT_RESOURCE;
    out->resource = body;
    out->resource_type = g_strdup(ns_ext_mime_type(path));
}

static void
ns_ext_header_op_free(gpointer p)
{
    ns_dnr_header_op *op = p;
    if (!op) return;
    g_free((char *)op->name);
    g_free((char *)op->value);
    g_free(op);
}

static void
ns_ext_collect_headers(GPtrArray *rules, ns_ext_verdict *out)
{
    for (guint i = 0; i < rules->len; i++) {
        const ns_dnr_rule *r = g_ptr_array_index(rules, i);
        for (int response = 0; response < 2; response++) {
            const GPtrArray *ops = ns_dnr_rule_headers(r, response);
            if (!ops || ops->len == 0) continue;
            GPtrArray **dst = response ? &out->response_headers
                                       : &out->request_headers;
            if (!*dst) *dst = g_ptr_array_new_with_free_func(ns_ext_header_op_free);
            for (guint k = 0; k < ops->len; k++) {
                const ns_dnr_header_op *src = g_ptr_array_index(ops, k);
                ns_dnr_header_op *copy = g_new0(ns_dnr_header_op, 1);
                copy->name = g_strdup(src->name);
                copy->value = g_strdup(src->value);
                copy->kind = src->kind;
                g_ptr_array_add(*dst, copy);
            }
        }
    }
}

static JSValue
ns_ext_js_store_get(JSContext *ctx, JSValueConst this_val,
                    int argc, JSValueConst *argv, int magic,
                    JSValueConst *func_data)
{
    (void)this_val; (void)magic;
    if (argc < 2) return JS_UNDEFINED;
    const char *id = JS_ToCString(ctx, func_data[0]);
    const char *area = JS_ToCString(ctx, argv[0]);
    const char *key = JS_ToCString(ctx, argv[1]);
    g_autofree char *json = ns_ext_store_get(id, area, key);
    JSValue v = ns_ext_parse_state(ctx, json);
    JS_FreeCString(ctx, id);
    JS_FreeCString(ctx, area);
    JS_FreeCString(ctx, key);
    return v;
}

static JSValue
ns_ext_js_store_set(JSContext *ctx, JSValueConst this_val,
                    int argc, JSValueConst *argv, int magic,
                    JSValueConst *func_data)
{
    (void)this_val; (void)magic;
    if (argc < 3) return JS_FALSE;
    JSValue json_v = JS_JSONStringify(ctx, argv[2], JS_UNDEFINED, JS_UNDEFINED);
    if (JS_IsException(json_v)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return JS_FALSE;
    }
    const char *json = JS_IsString(json_v) ? JS_ToCString(ctx, json_v) : NULL;
    const char *id = JS_ToCString(ctx, func_data[0]);
    const char *area = JS_ToCString(ctx, argv[0]);
    const char *key = JS_ToCString(ctx, argv[1]);
    gboolean ok = json && ns_ext_store_set(id, area, key, json);
    JS_FreeCString(ctx, id);
    JS_FreeCString(ctx, area);
    JS_FreeCString(ctx, key);
    JS_FreeCString(ctx, json);
    JS_FreeValue(ctx, json_v);
    return JS_NewBool(ctx, ok);
}

static JSValue
ns_ext_js_store_edit(JSContext *ctx, JSValueConst this_val,
                     int argc, JSValueConst *argv, int magic,
                     JSValueConst *func_data)
{
    (void)this_val;
    if (argc < 1) return JS_UNDEFINED;
    const char *id = JS_ToCString(ctx, func_data[0]);
    const char *area = JS_ToCString(ctx, argv[0]);
    const char *key = argc > 1 ? JS_ToCString(ctx, argv[1]) : NULL;
    JSValue result = JS_UNDEFINED;
    if (magic == 0) {
        ns_ext_store_remove(id, area, key);
    } else if (magic == 1) {
        ns_ext_store_clear(id, area);
    } else {
        GPtrArray *keys = ns_ext_store_keys(id, area);
        result = JS_NewArray(ctx);
        for (guint i = 0; i < keys->len; i++)
            JS_DefinePropertyValueUint32(ctx, result, i,
                JS_NewString(ctx, g_ptr_array_index(keys, i)), JS_PROP_C_W_E);
        g_ptr_array_free(keys, TRUE);
    }
    JS_FreeCString(ctx, id);
    JS_FreeCString(ctx, area);
    JS_FreeCString(ctx, key);
    return result;
}

static JSValue
ns_ext_js_file(JSContext *ctx, JSValueConst this_val,
               int argc, JSValueConst *argv, int magic,
               JSValueConst *func_data)
{
    (void)this_val; (void)magic;
    if (argc < 1) return JS_UNDEFINED;
    const char *id = JS_ToCString(ctx, func_data[0]);
    const char *path = JS_ToCString(ctx, argv[0]);
    const ns_ext *e = ns_ext_lookup(id);
    const char *rel = path;
    while (rel && *rel == '/') rel++;
    GBytes *body = e && rel && *rel ? ns_ext_resource(e, rel) : NULL;
    JSValue text = JS_UNDEFINED;
    if (body) {
        gsize len = 0;
        const char *data = g_bytes_get_data(body, &len);
        text = JS_NewStringLen(ctx, data ? data : "", len);
        g_bytes_unref(body);
    }
    JS_FreeCString(ctx, id);
    JS_FreeCString(ctx, path);
    return text;
}

static JSValue
ns_ext_js_rules_changed(JSContext *ctx, JSValueConst this_val,
                        int argc, JSValueConst *argv, int magic,
                        JSValueConst *func_data)
{
    (void)this_val; (void)argc; (void)argv; (void)magic;
    const char *id = JS_ToCString(ctx, func_data[0]);
    ns_ext *e = ns_ext_lookup(id);
    if (e) ns_ext_rules_rebuild(e, ctx);
    JS_FreeCString(ctx, id);
    return JS_UNDEFINED;
}

static JSValue
ns_ext_js_enabled_rulesets(JSContext *ctx, JSValueConst this_val,
                           int argc, JSValueConst *argv, int magic,
                           JSValueConst *func_data)
{
    (void)this_val; (void)argc; (void)argv; (void)magic;
    const char *id = JS_ToCString(ctx, func_data[0]);
    const ns_ext *e = ns_ext_lookup(id);
    JSValue list = JS_NewArray(ctx);
    if (e) {
        g_autofree char *json = ns_ext_store_get(e->id, "_dnr", "enabled");
        JSValue overrides = ns_ext_parse_state(ctx, json);
        uint32_t n = 0;
        for (guint i = 0; i < e->static_rulesets->len; i++) {
            const ns_ext_static_ruleset *rs =
                g_ptr_array_index(e->static_rulesets, i);
            if (ns_ext_static_ruleset_on(ctx, overrides, rs))
                JS_DefinePropertyValueUint32(ctx, list, n++,
                    JS_NewString(ctx, rs->id), JS_PROP_C_W_E);
        }
        JS_FreeValue(ctx, overrides);
    }
    JS_FreeCString(ctx, id);
    return list;
}

static JSValue
ns_ext_js_regex_ok(JSContext *ctx, JSValueConst this_val,
                   int argc, JSValueConst *argv)
{
    (void)this_val;
    if (argc < 1) return JS_FALSE;
    const char *pattern = JS_ToCString(ctx, argv[0]);
    gboolean caseless = argc > 1 && JS_IsBool(argv[1]) &&
                        JS_ToBool(ctx, argv[1]) == 0;
    GRegex *regex = pattern
        ? g_regex_new(pattern, caseless ? G_REGEX_CASELESS : 0, 0, NULL) : NULL;
    JS_FreeCString(ctx, pattern);
    if (!regex) return JS_FALSE;
    g_regex_unref(regex);
    return JS_TRUE;
}

static JSValue
ns_ext_js_spawn(JSContext *ctx, JSValueConst this_val,
                int argc, JSValueConst *argv, int magic,
                JSValueConst *func_data)
{
    (void)this_val; (void)argc; (void)argv; (void)magic;
    const char *id = JS_ToCString(ctx, func_data[0]);
    const ns_ext *e = ns_ext_lookup(id);
    JSValue worker = JS_NULL;
    if (e && e->background_scripts->len > 0) {
        GString *script = g_string_new(NULL);
        for (guint i = 0; i < e->background_scripts->len; i++) {
            const char *rel = g_ptr_array_index(e->background_scripts, i);
            while (*rel == '/') rel++;
            g_autofree char *url = g_strconcat(e->origin, "/", rel, NULL);
            g_string_append(script, e->background_module ? "import "
                                                         : "importScripts(");
            ns_ext_append_js_string(script, url);
            g_string_append(script, e->background_module ? ";\n" : ");\n");
        }
        g_autofree char *url =
            g_strconcat(e->origin, "/_generated_background_page.js", NULL);
        worker = ns_js_ext_spawn_background(ctx, e->id, url, script->str,
                                            e->background_module);
        g_string_free(script, TRUE);
    }
    JS_FreeCString(ctx, id);
    return worker;
}

static JSValue
ns_ext_js_grant(JSContext *ctx, JSValueConst this_val,
                int argc, JSValueConst *argv, int magic,
                JSValueConst *func_data)
{
    (void)this_val; (void)magic;
    if (argc < 1) return JS_UNDEFINED;
    const char *id = JS_ToCString(ctx, func_data[0]);
    const char *path = JS_ToCString(ctx, argv[0]);
    ns_ext *e = ns_ext_lookup(id);
    if (e && path) {
        const char *rel = path;
        while (*rel == '/') rel++;
        g_autofree char *granted = g_strndup(rel, strcspn(rel, "?#"));
        g_autofree char *until = g_strdup_printf(
            "%" G_GINT64_FORMAT, g_get_real_time() + 10 * G_USEC_PER_SEC);
        g_mutex_lock(&g_ext_grant_lock);
        ns_ext_store_set(e->id, NS_EXT_GRANT_AREA, granted, until);
        g_mutex_unlock(&g_ext_grant_lock);
    }
    JS_FreeCString(ctx, id);
    JS_FreeCString(ctx, path);
    return JS_UNDEFINED;
}

static JSValue
ns_ext_js_gesture(JSContext *ctx, JSValueConst this_val,
                  int argc, JSValueConst *argv, int magic,
                  JSValueConst *func_data)
{
    (void)this_val; (void)argc; (void)argv; (void)magic; (void)func_data;
    ns_js_ext_user_gesture(ctx);
    return JS_UNDEFINED;
}

static JSValue
ns_ext_js_tab_id(JSContext *ctx, JSValueConst this_val,
                 int argc, JSValueConst *argv)
{
    (void)this_val; (void)argc; (void)argv;
#ifdef G_OS_WIN32
    guint32 pid = (guint32)GetCurrentProcessId();
#else
    guint32 pid = (guint32)getpid();
#endif
    return JS_NewInt32(ctx, (int32_t)(pid & 0x3fffffff) + 1);
}

static JSValue
ns_ext_js_eval(JSContext *ctx, JSValueConst this_val,
               int argc, JSValueConst *argv)
{
    (void)this_val;
    if (argc < 1) return JS_UNDEFINED;
    size_t len = 0;
    const char *code = JS_ToCStringLen(ctx, &len, argv[0]);
    const char *name = argc > 1 ? JS_ToCString(ctx, argv[1]) : NULL;
    JSValue v = code
        ? JS_Eval(ctx, code, len, name ? name : "extension-script",
                  JS_EVAL_TYPE_GLOBAL)
        : JS_EXCEPTION;
    JS_FreeCString(ctx, code);
    JS_FreeCString(ctx, name);
    return v;
}

static JSValue
ns_ext_bridge_new(JSContext *ctx, const ns_ext *e)
{
    JSValue id = JS_NewString(ctx, e->id);
    JSValue bridge = JS_NewObjectProto(ctx, JS_NULL);
    JS_DefinePropertyValueStr(ctx, bridge, "id", JS_DupValue(ctx, id), 0);
    JS_DefinePropertyValueStr(ctx, bridge, "host",
                              JS_NewString(ctx, e->host), 0);
    JS_DefinePropertyValueStr(ctx, bridge, "origin",
                              JS_NewString(ctx, e->origin), 0);
    JS_DefinePropertyValueStr(ctx, bridge, "ver",
        JS_NewString(ctx, e->version ? e->version : ""), 0);
    JS_DefinePropertyValueStr(ctx, bridge, "hasBg",
        JS_NewBool(ctx, e->background_scripts->len > 0), 0);
    JS_DefinePropertyValueStr(ctx, bridge, "popup",
        e->popup_page ? JS_NewString(ctx, e->popup_page) : JS_NULL, 0);
    static const struct {
        const char         *name;
        JSCFunctionData    *fn;
        int                 magic;
    } fns[] = {
        { "m",     ns_ext_js_manifest,         0 },
        { "f",     ns_ext_js_file,             0 },
        { "kg",    ns_ext_js_store_get,        0 },
        { "ks",    ns_ext_js_store_set,        0 },
        { "kd",    ns_ext_js_store_edit,       0 },
        { "kc",    ns_ext_js_store_edit,       1 },
        { "kk",    ns_ext_js_store_edit,       2 },
        { "dr",    ns_ext_js_rules_changed,    0 },
        { "de",    ns_ext_js_enabled_rulesets, 0 },
        { "spawn", ns_ext_js_spawn,            0 },
        { "grant", ns_ext_js_grant,            0 },
        { "gesture", ns_ext_js_gesture,        0 },
    };
    for (guint i = 0; i < G_N_ELEMENTS(fns); i++)
        JS_DefinePropertyValueStr(ctx, bridge, fns[i].name,
            JS_NewCFunctionData(ctx, fns[i].fn, 0, fns[i].magic, 1, &id), 0);
    JS_DefinePropertyValueStr(ctx, bridge, "rx",
        JS_NewCFunction(ctx, ns_ext_js_regex_ok, "rx", 2), 0);
    JS_FreeValue(ctx, id);
    return bridge;
}

static JSValue
ns_ext_host_object(JSContext *ctx, JSContext *page)
{
    JSValue host = JS_NewObjectProto(ctx, JS_NULL);
    JS_DefinePropertyValueStr(ctx, host, "p",
        JS_NewCFunction(ctx, ns_ext_js_platform, "p", 0), 0);
    JS_DefinePropertyValueStr(ctx, host, "l",
        JS_NewCFunction(ctx, ns_ext_js_uilang, "l", 0), 0);
    JS_DefinePropertyValueStr(ctx, host, "tid",
        JS_NewCFunction(ctx, ns_ext_js_tab_id, "tid", 0), 0);
    JS_DefinePropertyValueStr(ctx, host, "e",
        JS_NewCFunction(page, ns_ext_js_eval, "e", 2), 0);
    JS_DefinePropertyValueStr(ctx, host, "dbg",
        JS_NewBool(ctx, g_getenv("NS_EXT_DEBUG") != NULL), 0);
    return host;
}

static void
ns_ext_registered_free(gpointer p)
{
    ns_ext_registered *r = p;
    g_ptr_array_free(r->matches, TRUE);
    g_ptr_array_free(r->exclude_matches, TRUE);
    g_ptr_array_free(r->js, TRUE);
    g_ptr_array_free(r->css, TRUE);
    g_free(r);
}

static GPtrArray *
ns_ext_string_list(JSContext *ctx, JSValueConst obj, const char *key)
{
    GPtrArray *out = g_ptr_array_new_with_free_func(g_free);
    JSValue v = JS_GetPropertyStr(ctx, obj, key);
    ns_ext_collect_strings(ctx, v, out);
    JS_FreeValue(ctx, v);
    return out;
}

static void
ns_ext_registered_refresh(ns_ext *e, JSContext *ctx)
{
    g_autofree char *stamp = ns_ext_store_stamp(e->id, "_scripting");
    if (e->registered && g_strcmp0(stamp, e->registered_stamp) == 0) return;
    if (e->registered) g_ptr_array_free(e->registered, TRUE);
    e->registered = g_ptr_array_new_with_free_func(ns_ext_registered_free);
    g_free(e->registered_stamp);
    e->registered_stamp = g_steal_pointer(&stamp);
    g_autofree char *json = ns_ext_store_get(e->id, "_scripting", "scripts");
    JSValue list = ns_ext_parse_state(ctx, json);
    uint32_t n = 0;
    if (JS_IsObject(list)) {
        JSValue lenv = JS_GetPropertyStr(ctx, list, "length");
        JS_ToUint32(ctx, &n, lenv);
        JS_FreeValue(ctx, lenv);
    }
    for (uint32_t i = 0; i < n; i++) {
        JSValue item = JS_GetPropertyUint32(ctx, list, i);
        if (JS_IsObject(item)) {
            ns_ext_registered *r = g_new0(ns_ext_registered, 1);
            r->matches = ns_ext_string_list(ctx, item, "matches");
            r->exclude_matches = ns_ext_string_list(ctx, item, "excludeMatches");
            r->js = ns_ext_string_list(ctx, item, "js");
            r->css = ns_ext_string_list(ctx, item, "css");
            g_autofree char *run_at = ns_ext_js_string(ctx, item, "runAt");
            g_autofree char *world = ns_ext_js_string(ctx, item, "world");
            r->at_start = run_at && strcmp(run_at, "document_start") == 0;
            r->main_world = world && strcmp(world, "MAIN") == 0;
            JSValue frames = JS_GetPropertyStr(ctx, item, "allFrames");
            r->all_frames = JS_ToBool(ctx, frames) > 0;
            JS_FreeValue(ctx, frames);
            g_ptr_array_add(e->registered, r);
        }
        JS_FreeValue(ctx, item);
    }
    JS_FreeValue(ctx, list);
}

static gboolean
ns_ext_patterns_match(const GPtrArray *patterns, const char *url)
{
    for (guint i = 0; i < patterns->len; i++)
        if (ns_ext_pattern_match(g_ptr_array_index(patterns, i), url))
            return TRUE;
    return FALSE;
}

static JSValue
ns_ext_job_new(JSContext *ctx, guint ext_index, int kind, gboolean main_world)
{
    JSValue job = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, job, "x", JS_NewUint32(ctx, ext_index));
    JS_SetPropertyStr(ctx, job, "k", JS_NewInt32(ctx, kind));
    JS_SetPropertyStr(ctx, job, "w", JS_NewString(ctx, main_world ? "M" : "I"));
    JS_SetPropertyStr(ctx, job, "css", JS_NewArray(ctx));
    JS_SetPropertyStr(ctx, job, "js", JS_NewArray(ctx));
    return job;
}

static void
ns_ext_job_push(JSContext *ctx, JSValueConst job, const char *list,
                const char *name, const char *text, gsize len)
{
    JSValue arr = JS_GetPropertyStr(ctx, job, list);
    JSValue lenv = JS_GetPropertyStr(ctx, arr, "length");
    uint32_t n = 0;
    JS_ToUint32(ctx, &n, lenv);
    JS_FreeValue(ctx, lenv);
    JSValue body = JS_NewStringLen(ctx, text, len);
    if (name) {
        JSValue pair = JS_NewArray(ctx);
        JS_DefinePropertyValueUint32(ctx, pair, 0, JS_NewString(ctx, name),
                                     JS_PROP_C_W_E);
        JS_DefinePropertyValueUint32(ctx, pair, 1, body, JS_PROP_C_W_E);
        body = pair;
    }
    JS_DefinePropertyValueUint32(ctx, arr, n, body, JS_PROP_C_W_E);
    JS_FreeValue(ctx, arr);
}

static void
ns_ext_job_push_files(JSContext *ctx, JSValueConst job, const ns_ext *e,
                      const GPtrArray *files, gboolean script)
{
    for (guint i = 0; i < files->len; i++) {
        const char *rel = g_ptr_array_index(files, i);
        const char *path = rel;
        while (*path == '/') path++;
        GBytes *body = *path ? ns_ext_resource(e, path) : NULL;
        if (!body) continue;
        gsize len = 0;
        const char *data = g_bytes_get_data(body, &len);
        ns_ext_job_push(ctx, job, script ? "js" : "css", script ? rel : NULL,
                        data ? data : "", len);
        g_bytes_unref(body);
    }
}

static char *
ns_ext_cosmetic_css_for_url(const char *url)
{
    g_autofree char *scheme = NULL, *host = NULL, *path = NULL;
    ns_ext_url_split(url, &scheme, &host, &path);
    char *colon = host ? strrchr(host, ':') : NULL;
    if (colon && !strchr(colon, ']')) *colon = '\0';
    return ns_ext_cosmetic_css_for_host(host);
}

const char *
ns_ext_api_source(void)
{
    return ns_ext_api_js;
}

gboolean
ns_ext_page_jobs(JSContext *ctx, JSContext *page, const char *url,
                 gboolean at_start, gboolean is_frame, JSValue *host_out)
{
    *host_out = JS_UNDEFINED;
    ns_ext_init();
    if (!url || !*url || g_exts->len == 0) return FALSE;
    JSValue jobs = JS_NewArray(ctx);
    uint32_t count = 0;
    gboolean wake = FALSE;
    g_autofree char *cosmetic =
        at_start ? ns_ext_cosmetic_css_for_url(url) : NULL;
    const ns_ext *page_owner = ns_ext_for_url(url, NULL);
    gboolean scriptable = !page_owner && ns_url_is_http_or_https(url);
    for (guint i = 0; i < g_exts->len; i++) {
        ns_ext *e = g_ptr_array_index(g_exts, i);
        if (at_start && page_owner == e)
            JS_DefinePropertyValueUint32(ctx, jobs, count++,
                ns_ext_job_new(ctx, i, 2, FALSE), JS_PROP_C_W_E);
        for (guint j = 0; scriptable && j < e->content_scripts->len; j++) {
            const ns_ext_cs *cs = g_ptr_array_index(e->content_scripts, j);
            if (cs->at_start != at_start || (is_frame && !cs->all_frames) ||
                !ns_ext_patterns_match(cs->matches, url))
                continue;
            JSValue job = ns_ext_job_new(ctx, i, 0, TRUE);
            if (cs->all_css)
                ns_ext_job_push(ctx, job, "css", NULL, cs->all_css,
                                strlen(cs->all_css));
            if (cs->all_js)
                ns_ext_job_push(ctx, job, "js", "content-script", cs->all_js,
                                strlen(cs->all_js));
            JS_DefinePropertyValueUint32(ctx, jobs, count++, job,
                                         JS_PROP_C_W_E);
        }
        ns_ext_registered_refresh(e, ctx);
        for (guint j = 0; scriptable && j < e->registered->len; j++) {
            const ns_ext_registered *r = g_ptr_array_index(e->registered, j);
            if (r->at_start != at_start || (is_frame && !r->all_frames) ||
                !ns_ext_patterns_match(r->matches, url) ||
                ns_ext_patterns_match(r->exclude_matches, url))
                continue;
            JSValue job = ns_ext_job_new(ctx, i, 1, r->main_world);
            ns_ext_job_push_files(ctx, job, e, r->css, FALSE);
            ns_ext_job_push_files(ctx, job, e, r->js, TRUE);
            JS_DefinePropertyValueUint32(ctx, jobs, count++, job,
                                         JS_PROP_C_W_E);
        }
        if (!is_frame && !at_start && e->background_scripts->len > 0)
            wake = TRUE;
    }
    if (count == 0 && !cosmetic && !wake) {
        JS_FreeValue(ctx, jobs);
        return FALSE;
    }
    JSValue host = ns_ext_host_object(ctx, page);
    g_autofree char *origin = ns_url_origin_from(url);
    JS_SetPropertyStr(ctx, host, "jobs", jobs);
    JS_SetPropertyStr(ctx, host, "start", JS_NewBool(ctx, at_start));
    JS_SetPropertyStr(ctx, host, "u", JS_NewString(ctx, url));
    JS_SetPropertyStr(ctx, host, "o", JS_NewString(ctx, origin ? origin : ""));
    JS_SetPropertyStr(ctx, host, "n", JS_NewUint32(ctx, g_exts->len));
    if (cosmetic)
        JS_SetPropertyStr(ctx, host, "cos", JS_NewString(ctx, cosmetic));
    for (guint i = 0; i < g_exts->len; i++)
        JS_DefinePropertyValueUint32(ctx, host, i,
            ns_ext_bridge_new(ctx, g_ptr_array_index(g_exts, i)),
            JS_PROP_C_W_E);
    *host_out = host;
    return TRUE;
}

void
ns_ext_background_install(JSContext *ctx, const char *ext_id)
{
    ns_ext_init();
    const ns_ext *e = ns_ext_lookup(ext_id);
    if (!e) return;
    JSValue host = ns_ext_host_object(ctx, ctx);
    JS_SetPropertyStr(ctx, host, "bg", JS_TRUE);
    JS_DefinePropertyValueUint32(ctx, host, 0, ns_ext_bridge_new(ctx, e),
                                 JS_PROP_C_W_E);
    JSValue shim = JS_Eval(ctx, ns_ext_api_js, strlen(ns_ext_api_js),
                           "extension-api", JS_EVAL_TYPE_GLOBAL);
    JSValue r = JS_IsFunction(ctx, shim)
        ? JS_Call(ctx, shim, JS_UNDEFINED, 1, &host)
        : JS_DupValue(ctx, shim);
    if (JS_IsException(r)) {
        JSValue ex = JS_GetException(ctx);
        const char *msg = JS_ToCString(ctx, ex);
        g_printerr("extension background host: %s\n", msg ? msg : "error");
        JS_FreeCString(ctx, msg);
        JS_FreeValue(ctx, ex);
    }
    JS_FreeValue(ctx, r);
    JS_FreeValue(ctx, shim);
    JS_FreeValue(ctx, host);
}

void
ns_ext_evaluate(const char *url, const char *initiator, const char *method,
                const char *type, ns_ext_verdict *out)
{
    memset(out, 0, sizeof *out);
    ns_ext_init();
    if (!url || !g_exts || g_exts->len == 0) return;
    g_autofree char *own_path = NULL;
    const ns_ext *owner = ns_ext_for_url(url, &own_path);
    if (owner) {
        ns_ext_serve(owner, own_path, initiator, type, out);
        return;
    }
    if (ns_ext_for_url(initiator, NULL)) return;
    if (type && strcmp(type, "main_frame") == 0) ns_ext_rules_refresh();
    ns_dnr_type t = type ? ns_dnr_type_from_name(type) : ns_ext_infer_type(url);
    ns_dnr_request *q = ns_dnr_request_new(url, initiator, method, t);
    if (!ns_dnr_request_applies(q)) {
        ns_dnr_request_free(q);
        return;
    }
    GPtrArray *header_rules = g_ptr_array_new();
    g_rw_lock_reader_lock(&g_ext_rules_lock);
    const ns_ext *redirect_ext = NULL;
    const ns_dnr_rule *redirect_rule = NULL;
    gboolean blocked = FALSE;
    for (guint i = 0; i < g_exts->len && !blocked; i++) {
        const ns_ext *e = g_ptr_array_index(g_exts, i);
        if (!e->rules || ns_dnr_ruleset_size(e->rules) == 0) continue;
        ns_dnr_match m;
        ns_dnr_ruleset_match(e->rules, q, &m, header_rules);
        if (m.action == NS_DNR_BLOCK) {
            blocked = TRUE;
        } else if (m.action == NS_DNR_REDIRECT || m.action == NS_DNR_UPGRADE) {
            redirect_ext = e;
            redirect_rule = m.rule;
        }
    }
    if (blocked) {
        out->outcome = NS_EXT_BLOCK;
    } else if (redirect_rule) {
        gboolean extension_path = FALSE;
        char *target = ns_dnr_rule_redirect(redirect_rule, q, &extension_path);
        if (target && extension_path && t == NS_DNR_MAIN_FRAME) {
            const char *rel = target;
            while (*rel == '/') rel++;
            out->outcome = NS_EXT_REDIRECT;
            out->redirect_url = g_strconcat(redirect_ext->origin, "/", rel, NULL);
            g_free(target);
        } else if (target && extension_path) {
            GBytes *resource = ns_ext_resource(redirect_ext, target);
            if (resource) {
                out->outcome = NS_EXT_RESOURCE;
                out->resource = resource;
                out->resource_type = g_strdup(ns_ext_mime_type(target));
            } else {
                out->outcome = NS_EXT_BLOCK;
            }
            g_free(target);
        } else if (target && !extension_path) {
            out->outcome = NS_EXT_REDIRECT;
            out->redirect_url = target;
        } else {
            g_free(target);
        }
    }
    if (out->outcome == NS_EXT_PASS)
        ns_ext_collect_headers(header_rules, out);
    g_rw_lock_reader_unlock(&g_ext_rules_lock);
    g_ptr_array_free(header_rules, TRUE);
    ns_dnr_request_free(q);
}

void
ns_ext_verdict_clear(ns_ext_verdict *v)
{
    if (!v) return;
    g_free(v->redirect_url);
    if (v->resource) g_bytes_unref(v->resource);
    g_free(v->resource_type);
    if (v->request_headers) g_ptr_array_free(v->request_headers, TRUE);
    if (v->response_headers) g_ptr_array_free(v->response_headers, TRUE);
    memset(v, 0, sizeof *v);
}

gboolean
ns_ext_blocks(const char *url, const char *initiator, const char *type)
{
    ns_ext_verdict v;
    ns_ext_evaluate(url, initiator, NULL, type, &v);
    gboolean blocked = v.outcome == NS_EXT_BLOCK;
    ns_ext_verdict_clear(&v);
    return blocked;
}

static void
ns_ext_installed_entry(GString *out, const char *root, const char *file,
                       JSContext *ctx)
{
    gboolean enabled = !g_str_has_suffix(file, NS_EXT_DISABLED_SUFFIX);
    g_autofree char *plain = enabled
        ? g_strdup(file)
        : g_strndup(file, strlen(file) - strlen(NS_EXT_DISABLED_SUFFIX));
    g_autofree char *path = g_build_filename(root, file, NULL);
    ns_ext probe = {0};
    if (g_file_test(path, G_FILE_TEST_IS_DIR))
        probe.base_dir = path;
    else if (ns_ext_archive_is_package(plain) &&
             g_file_test(path, G_FILE_TEST_IS_REGULAR))
        probe.archive = ns_ext_archive_open(path);
    if (!probe.base_dir && !probe.archive) return;
    gsize len = 0;
    g_autofree char *raw = ns_ext_read_text(&probe, "manifest.json", &len);
    JSValue obj = raw ? JS_ParseJSON(ctx, raw, len, "manifest.json")
                      : JS_UNDEFINED;
    if (JS_IsException(obj)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        obj = JS_UNDEFINED;
    }
    if (JS_IsObject(obj)) {
        g_autofree char *name = ns_ext_localized(&probe, ctx, obj, "name");
        g_autofree char *version = ns_ext_js_string(ctx, obj, "version");
        g_autofree char *id = ns_ext_parse_id(ctx, obj, plain);
        guint rules = 0;
        gboolean loaded = FALSE;
        g_autofree char *options = NULL;
        for (guint i = 0; enabled && g_exts && i < g_exts->len; i++) {
            const ns_ext *e = g_ptr_array_index(g_exts, i);
            if (g_strcmp0(e->id, id) != 0) continue;
            loaded = TRUE;
            g_rw_lock_reader_lock(&g_ext_rules_lock);
            rules = ns_dnr_ruleset_size(e->rules) +
                    (e->cosmetic_rules ? e->cosmetic_rules->len : 0);
            g_rw_lock_reader_unlock(&g_ext_rules_lock);
            if (e->options_page) {
                const char *rel = e->options_page;
                while (*rel == '/') rel++;
                options = g_strconcat(e->origin, "/", rel, NULL);
            }
        }
        if (out->len > 1) g_string_append_c(out, ',');
        g_string_append(out, "{\"file\":");
        ns_ext_append_js_string(out, file);
        g_string_append(out, ",\"name\":");
        ns_ext_append_js_string(out, name && *name ? name : plain);
        g_string_append(out, ",\"version\":");
        ns_ext_append_js_string(out, version ? version : "");
        g_string_append(out, ",\"id\":");
        ns_ext_append_js_string(out, id ? id : "");
        g_string_append(out, ",\"options\":");
        ns_ext_append_js_string(out, options ? options : "");
        g_string_append_printf(out,
                               ",\"enabled\":%s,\"loaded\":%s,\"rules\":%u}",
                               enabled ? "true" : "false",
                               loaded ? "true" : "false", rules);
    }
    JS_FreeValue(ctx, obj);
    ns_ext_archive_free(probe.archive);
}

char *
ns_ext_installed_json(void)
{
    ns_ext_init();
    GString *out = g_string_new("[");
    g_autofree char *root = ns_ext_default_root();
    GDir *d = g_dir_open(root, 0, NULL);
    JSRuntime *rt = d ? ns_js_runtime_new() : NULL;
    JSContext *ctx = rt ? JS_NewContext(rt) : NULL;
    if (ctx) {
        GPtrArray *names = g_ptr_array_new_with_free_func(g_free);
        const char *name;
        while ((name = g_dir_read_name(d)))
            if (name[0] != '.')
                g_ptr_array_add(names, g_strdup(name));
        g_ptr_array_sort(names, (GCompareFunc)ns_ext_path_cmp);
        for (guint i = 0; i < names->len; i++)
            ns_ext_installed_entry(out, root, g_ptr_array_index(names, i),
                                   ctx);
        g_ptr_array_free(names, TRUE);
        JS_FreeContext(ctx);
    }
    if (rt) ns_js_runtime_free(rt);
    if (d) g_dir_close(d);
    g_string_append_c(out, ']');
    return g_string_free(out, FALSE);
}

char *
ns_ext_staging_dir(void)
{
    return g_build_filename(g_get_user_cache_dir(), NS_APP_DIR_NAME,
                            "plugin-staging", NULL);
}

char *
ns_ext_stage_package(const guint8 *data, gsize len, const char *name)
{
    if (!data || !len || !name || !ns_ext_archive_is_package(name))
        return NULL;
    GString *safe = g_string_new(NULL);
    for (const char *p = name; *p; p++)
        g_string_append_c(safe, g_ascii_isalnum(*p) || strchr("._-", *p)
                                    ? *p : '_');
    if (safe->str[0] == '.') safe->str[0] = '_';
    g_autofree char *dir = ns_ext_staging_dir();
    g_autofree char *path = g_build_filename(dir, safe->str, NULL);
    gboolean ok = g_mkdir_with_parents(dir, 0700) == 0 &&
                  g_file_set_contents_full(path, (const char *)data,
                                           (gssize)len,
                                           G_FILE_SET_CONTENTS_CONSISTENT,
                                           0600, NULL);
    if (ok) {
        ns_ext_archive *archive = ns_ext_archive_open(path);
        GBytes *manifest = archive
            ? ns_ext_archive_read(archive, "manifest.json") : NULL;
        ok = manifest != NULL;
        if (manifest) g_bytes_unref(manifest);
        ns_ext_archive_free(archive);
        if (!ok) g_unlink(path);
    }
    return ok ? g_string_free(safe, FALSE)
              : (g_string_free(safe, TRUE), NULL);
}
