/* Nordstjernen — WebExtensions loader and content-script host.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#include "ext.h"
#include "ext_archive.h"
#include "js_cage.h"

#include <stdlib.h>
#include <string.h>

#include <glib/gstdio.h>
#ifdef G_OS_WIN32
#include <windows.h>
#endif
#include <libpsl.h>

#include "config.h"

typedef struct {
    GPtrArray *matches;
    char      *all_js;
    char      *all_css;
    gboolean   at_start;
} ns_ext_cs;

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
} ns_ext;

static GMutex g_ext_resource_lock;

static GPtrArray *g_exts;

static gboolean
ns_ext_area_ok(const char *area)
{
    return area && (strcmp(area, "local") == 0 ||
                    strcmp(area, "sync") == 0 ||
                    strcmp(area, "managed") == 0);
}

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

static char *
ns_ext_storage_path(const char *id, const char *area)
{
    const ns_config *c = ns_config_get();
    if (c && c->private_mode) return NULL;
    if (!id || !ns_ext_area_ok(area)) return NULL;
    g_autofree char *hash =
        g_compute_checksum_for_string(G_CHECKSUM_SHA256, id, -1);
    g_autofree char *dir = g_build_filename(g_get_user_data_dir(),
                                            NS_APP_DIR_NAME,
                                            "ext-storage", hash, NULL);
    g_mkdir_with_parents(dir, 0700);
    g_chmod(dir, 0700);
    g_autofree char *file = g_strdup_printf("%s.json", area);
    return g_build_filename(dir, file, NULL);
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
ns_ext_js_base(JSContext *ctx, JSValueConst this_val,
               int argc, JSValueConst *argv, int magic,
               JSValueConst *func_data)
{
    (void)this_val; (void)argc; (void)argv; (void)magic;
    const char *id = JS_ToCString(ctx, func_data[0]);
    ns_ext *e = ns_ext_lookup(id);
    JSValue r = JS_NewString(ctx, e && e->base_dir ? e->base_dir : "");
    JS_FreeCString(ctx, id);
    return r;
}

static JSValue
ns_ext_resolved(JSContext *ctx, JSValue value)
{
    JSValue funcs[2];
    JSValue promise = JS_NewPromiseCapability(ctx, funcs);
    if (JS_IsException(promise)) {
        JS_FreeValue(ctx, value);
        return promise;
    }
    JSValue r = JS_Call(ctx, funcs[0], JS_UNDEFINED, 1, (JSValueConst *)&value);
    JS_FreeValue(ctx, r);
    JS_FreeValue(ctx, value);
    JS_FreeValue(ctx, funcs[0]);
    JS_FreeValue(ctx, funcs[1]);
    return promise;
}

static JSValue
ns_ext_storage_load(JSContext *ctx, const char *id, const char *area)
{
    g_autofree char *path = ns_ext_storage_path(id, area);
    char *data = NULL;
    gsize len = 0;
    JSValue v = JS_UNDEFINED;
    if (path && g_file_get_contents(path, &data, &len, NULL)) {
        v = JS_ParseJSON(ctx, data, len, "<extension-storage>");
        if (JS_IsException(v)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
            v = JS_UNDEFINED;
        }
        g_free(data);
    }
    if (!JS_IsObject(v) || JS_IsArray(v)) {
        JS_FreeValue(ctx, v);
        v = JS_NewObject(ctx);
    }
    return v;
}

static gboolean
ns_ext_storage_save(JSContext *ctx, const char *id, const char *area,
                    JSValueConst obj)
{
    g_autofree char *path = ns_ext_storage_path(id, area);
    if (!path) return FALSE;
    JSValue json_v = JS_JSONStringify(ctx, obj, JS_UNDEFINED, JS_UNDEFINED);
    if (JS_IsException(json_v)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return FALSE;
    }
    const char *json = JS_IsString(json_v) ? JS_ToCString(ctx, json_v) : NULL;
    gboolean ok = json && g_file_set_contents_full(path, json, -1,
                                                   G_FILE_SET_CONTENTS_CONSISTENT |
                                                   G_FILE_SET_CONTENTS_ONLY_EXISTING,
                                                   0600, NULL);
    if (json) JS_FreeCString(ctx, json);
    JS_FreeValue(ctx, json_v);
    return ok;
}

static void
ns_ext_copy_own(JSContext *ctx, JSValueConst dst, JSValueConst src,
                JSAtom atom, JSValueConst fallback, gboolean use_fallback)
{
    JSPropertyDescriptor desc;
    int has = JS_GetOwnProperty(ctx, &desc, src, atom);
    if (has < 0) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return;
    }
    if (has > 0) {
        JS_DefinePropertyValue(ctx, dst, atom, JS_DupValue(ctx, desc.value),
                               JS_PROP_C_W_E);
        JS_FreeValue(ctx, desc.value);
        JS_FreeValue(ctx, desc.getter);
        JS_FreeValue(ctx, desc.setter);
    } else if (use_fallback) {
        JS_DefinePropertyValue(ctx, dst, atom, JS_DupValue(ctx, fallback),
                               JS_PROP_C_W_E);
    }
}

static JSValue
ns_ext_js_storage_op(JSContext *ctx, JSValueConst this_val,
                     int argc, JSValueConst *argv, int magic,
                     JSValueConst *func_data)
{
    (void)this_val;
    const char *id = JS_ToCString(ctx, func_data[0]);
    const char *area = argc > 0 ? JS_ToCString(ctx, argv[0]) : NULL;
    JSValueConst arg = argc > 1 ? argv[1] : JS_UNDEFINED;
    JSValue stored = ns_ext_storage_load(ctx, id, area);
    JSValue result = JS_UNDEFINED;
    if (magic == 0) {
        if (JS_IsUndefined(arg) || JS_IsNull(arg)) {
            result = JS_DupValue(ctx, stored);
        } else {
            result = JS_NewObject(ctx);
            if (JS_IsString(arg)) {
                JSAtom atom = JS_ValueToAtom(ctx, arg);
                ns_ext_copy_own(ctx, result, stored, atom, JS_UNDEFINED, FALSE);
                JS_FreeAtom(ctx, atom);
            } else if (JS_IsObject(arg)) {
                gboolean is_array = JS_IsArray(arg);
                JSPropertyEnum *tab = NULL;
                uint32_t n = 0;
                if (JS_GetOwnPropertyNames(ctx, &tab, &n, arg,
                                           JS_GPN_STRING_MASK |
                                           JS_GPN_ENUM_ONLY) == 0) {
                    for (uint32_t i = 0; i < n; i++) {
                        JSValue key_or_default =
                            JS_GetProperty(ctx, arg, tab[i].atom);
                        if (is_array) {
                            JSAtom k = JS_ValueToAtom(ctx, key_or_default);
                            ns_ext_copy_own(ctx, result, stored, k,
                                            JS_UNDEFINED, FALSE);
                            JS_FreeAtom(ctx, k);
                        } else {
                            ns_ext_copy_own(ctx, result, stored, tab[i].atom,
                                            key_or_default, TRUE);
                        }
                        JS_FreeValue(ctx, key_or_default);
                    }
                    JS_FreePropertyEnum(ctx, tab, n);
                }
            }
        }
    } else {
        if (magic == 1 && JS_IsObject(arg)) {
            JSPropertyEnum *tab = NULL;
            uint32_t n = 0;
            if (JS_GetOwnPropertyNames(ctx, &tab, &n, arg,
                                       JS_GPN_STRING_MASK |
                                       JS_GPN_ENUM_ONLY) == 0) {
                for (uint32_t i = 0; i < n; i++)
                    JS_DefinePropertyValue(ctx, stored, tab[i].atom,
                        JS_GetProperty(ctx, arg, tab[i].atom), JS_PROP_C_W_E);
                JS_FreePropertyEnum(ctx, tab, n);
            }
        } else if (magic == 2) {
            JSValue list = JS_IsArray(arg) ? JS_DupValue(ctx, arg)
                                           : JS_NewArray(ctx);
            if (!JS_IsArray(arg))
                JS_DefinePropertyValueUint32(ctx, list, 0, JS_DupValue(ctx, arg),
                                             JS_PROP_C_W_E);
            uint32_t n = 0;
            JSValue len_v = JS_GetPropertyStr(ctx, list, "length");
            JS_ToUint32(ctx, &n, len_v);
            JS_FreeValue(ctx, len_v);
            for (uint32_t i = 0; i < n && i < 100000; i++) {
                JSValue k = JS_GetPropertyUint32(ctx, list, i);
                JSAtom atom = JS_ValueToAtom(ctx, k);
                JS_DeleteProperty(ctx, stored, atom, 0);
                JS_FreeAtom(ctx, atom);
                JS_FreeValue(ctx, k);
            }
            JS_FreeValue(ctx, list);
        } else if (magic == 3) {
            JS_FreeValue(ctx, stored);
            stored = JS_NewObject(ctx);
        }
        ns_ext_storage_save(ctx, id, area, stored);
    }
    if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
    JS_FreeValue(ctx, stored);
    if (id) JS_FreeCString(ctx, id);
    if (area) JS_FreeCString(ctx, area);
    return ns_ext_resolved(ctx, result);
}

static JSValue
ns_ext_js_sread(JSContext *ctx, JSValueConst this_val,
                int argc, JSValueConst *argv, int magic,
                JSValueConst *func_data)
{
    (void)this_val; (void)magic;
    if (argc < 1) return JS_NewObject(ctx);
    const char *id = JS_ToCString(ctx, func_data[0]);
    const char *area = JS_ToCString(ctx, argv[0]);
    char *out = NULL;
    gsize out_len = 0;
    g_autofree char *path = ns_ext_storage_path(id, area);
    if (path) {
        char *data = NULL;
        if (g_file_get_contents(path, &data, &out_len, NULL)) out = data;
    }
    JSValue r = out ? JS_ParseJSON(ctx, out, out_len, "<extension-storage>")
                    : JS_NewObject(ctx);
    if (JS_IsException(r)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        r = JS_NewObject(ctx);
    }
    g_free(out);
    JS_FreeCString(ctx, id);
    JS_FreeCString(ctx, area);
    return r;
}

static JSValue
ns_ext_js_swrite(JSContext *ctx, JSValueConst this_val,
                 int argc, JSValueConst *argv, int magic,
                 JSValueConst *func_data)
{
    (void)this_val; (void)magic;
    if (argc < 2) return JS_FALSE;
    const char *id = JS_ToCString(ctx, func_data[0]);
    const char *area = JS_ToCString(ctx, argv[0]);
    JSValue json_v = JS_JSONStringify(ctx, argv[1], JS_UNDEFINED, JS_UNDEFINED);
    if (JS_IsException(json_v)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        json_v = JS_UNDEFINED;
    }
    const char *json = JS_IsString(json_v) ? JS_ToCString(ctx, json_v) : NULL;
    JS_FreeValue(ctx, json_v);
    gboolean ok = FALSE;
    g_autofree char *path = ns_ext_storage_path(id, area);
    if (path && json && g_file_set_contents_full(path, json, -1,
                                                 G_FILE_SET_CONTENTS_CONSISTENT |
                                                 G_FILE_SET_CONTENTS_ONLY_EXISTING, 0600, NULL)) {
        g_chmod(path, 0600);
        ok = TRUE;
    }
    JS_FreeCString(ctx, id);
    JS_FreeCString(ctx, area);
    JS_FreeCString(ctx, json);
    return JS_NewBool(ctx, ok);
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

static const char ns_ext_shim_prelude[] =
";(function(N){"
"var PL=N.p,UL=N.l,OK=Object.keys,AI=Array.isArray,P=Promise;"
"function each(l,f){for(var i=0;i<l.length;i++)f(l[i]);}"
"function area(X,name){"
"var g=X.sg,s=X.ss,d=X.sd,c=X.sc;"
"return {get:function(keys){return g(name,keys);},"
"set:function(items){return s(name,items);},"
"remove:function(keys){return d(name,keys);},"
"clear:function(){return c(name);}};}"
"function make_api(X){"
"var id=X.id,man=null;"
"function getManifest(){if(man===null){try{man=JSON.parse(X.m());}catch(e){man={};}}return man;}"
"function getURL(p){var b=X.b();p=String(p==null?'':p);"
"if(p.charAt(0)==='/')p=p.slice(1);return b?('file://'+b+'/'+p):p;}"
"var listeners=[];"
"var runtime={id:id,lastError:null,getManifest:getManifest,getURL:getURL,"
"getPlatformInfo:function(){return Promise.resolve({os:PL(),arch:'x86-64'});},"
"sendMessage:function(){var msg=arguments.length>1?arguments[1]:arguments[0];"
"return new Promise(function(res){var s={id:id},rep;"
"for(var i=0;i<listeners.length;i++){try{var r=listeners[i](msg,s,function(x){rep=x;});"
"if(r&&typeof r.then==='function'){r.then(res);return;}}catch(e){}}"
"res(rep);});},"
"onMessage:{addListener:function(f){if(typeof f==='function')listeners.push(f);},"
"removeListener:function(f){var i=listeners.indexOf(f);if(i>=0)listeners.splice(i,1);},"
"hasListener:function(f){return listeners.indexOf(f)>=0;}}};"
"var i18n={getMessage:function(k){return k==null?'':String(k);},"
"getUILanguage:function(){return UL();},"
"getAcceptLanguages:function(){return Promise.resolve([UL()]);}};"
"return {runtime:runtime,i18n:i18n,extension:{getURL:getURL},"
"storage:{local:area(X,'local'),sync:area(X,'sync'),managed:area(X,'managed')}};"
"}\n";

static const char ns_ext_shim_epilogue[] = "})\n";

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
ns_ext_load_rule_file(ns_ext *e, JSContext *ctx, const char *path)
{
    gsize len = 0;
    g_autofree char *raw = ns_ext_read_text(e, path, &len);
    if (!raw) return;
    JSValue arr = JS_ParseJSON(ctx, raw, len, path);
    if (JS_IsException(arr)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return;
    }
    ns_dnr_ruleset_add_json(e->rules, ctx, arr);
    JS_FreeValue(ctx, arr);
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
                    g_autofree char *path = ns_ext_js_string(ctx, item, "path");
                    if (enabled && path)
                        ns_ext_load_rule_file(e, ctx, path);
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
    ns_dnr_ruleset_add_filter_list(e->rules, text);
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
    e->content_scripts = g_ptr_array_new_with_free_func(ns_ext_cs_free);
    e->rules = ns_dnr_ruleset_new();
    e->cosmetic_rules = g_ptr_array_new_with_free_func(ns_cosmetic_rule_free);
    e->cosmetic_controls =
        g_ptr_array_new_with_free_func(ns_cosmetic_control_free);
    e->resources = g_hash_table_new_full(g_str_hash, g_str_equal, g_free,
                                         (GDestroyNotify)g_bytes_unref);
    ns_ext_parse_content_scripts(e, ctx, obj);
    ns_ext_parse_dnr(e, ctx, obj);
    ns_ext_parse_filter_lists(e, ctx, obj);
    ns_dnr_ruleset_finish(e->rules);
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
    out->blocking_rules = ns_dnr_ruleset_size(e->rules) +
                          (e->cosmetic_rules ? e->cosmetic_rules->len : 0);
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

static JSValue
ns_ext_bridge_new(JSContext *ctx, const ns_ext *e)
{
    JSValue id = JS_NewString(ctx, e->id);
    JSValue bridge = JS_NewObjectProto(ctx, JS_NULL);
    JS_DefinePropertyValueStr(ctx, bridge, "id", JS_DupValue(ctx, id), 0);
    JS_DefinePropertyValueStr(ctx, bridge, "m",
        JS_NewCFunctionData(ctx, ns_ext_js_manifest, 0, 0, 1, &id), 0);
    JS_DefinePropertyValueStr(ctx, bridge, "b",
        JS_NewCFunctionData(ctx, ns_ext_js_base, 0, 0, 1, &id), 0);
    JS_DefinePropertyValueStr(ctx, bridge, "r",
        JS_NewCFunctionData(ctx, ns_ext_js_sread, 1, 0, 1, &id), 0);
    JS_DefinePropertyValueStr(ctx, bridge, "w",
        JS_NewCFunctionData(ctx, ns_ext_js_swrite, 2, 0, 1, &id), 0);
    static const char *const op_names[] = { "sg", "ss", "sd", "sc" };
    for (int op = 0; op < 4; op++)
        JS_DefinePropertyValueStr(ctx, bridge, op_names[op],
            JS_NewCFunctionData(ctx, ns_ext_js_storage_op, 2, op, 1, &id), 0);
    JS_FreeValue(ctx, id);
    return bridge;
}

char *
ns_ext_content_scripts_for_url(JSContext *ctx, const char *url,
                               gboolean at_start, JSValue *bridges)
{
    *bridges = JS_UNDEFINED;
    ns_ext_init();
    if (!url || !*url || g_exts->len == 0) return NULL;
    GString *body = g_string_new(NULL);
    g_autofree gboolean *bridged = g_new0(gboolean, g_exts->len);
    if (at_start) {
        g_autofree char *s = NULL, *h = NULL, *pth = NULL;
        ns_ext_url_split(url, &s, &h, &pth);
        char *colon = h ? strrchr(h, ':') : NULL;
        if (colon && !strchr(colon, ']')) *colon = '\0';
        g_autofree char *cosmetic = ns_ext_cosmetic_css_for_host(h);
        if (cosmetic) {
            g_string_append(body,
                ";(function(){try{var __ndch=document.createElement('style');"
                "__ndch.textContent=");
            ns_ext_append_js_string(body, cosmetic);
            g_string_append(body,
                ";(document.head||document.documentElement||document)"
                ".appendChild(__ndch);}catch(e){}})();\n");
        }
    }
    for (guint i = 0; i < g_exts->len; i++) {
        ns_ext *e = g_ptr_array_index(g_exts, i);
        for (guint j = 0; j < e->content_scripts->len; j++) {
            ns_ext_cs *cs = g_ptr_array_index(e->content_scripts, j);
            if (cs->at_start != at_start) continue;
            gboolean hit = FALSE;
            for (guint k = 0; k < cs->matches->len && !hit; k++)
                hit = ns_ext_pattern_match(g_ptr_array_index(cs->matches, k),
                                           url);
            if (!hit) continue;
            g_string_append(body,
                ";(function(browser){var chrome=browser,"
                "make_api,area,N,PL,UL;try{\n");
            if (cs->all_css) {
                g_string_append(body,
                    "var __ndcss=document.createElement('style');"
                    "__ndcss.textContent=");
                ns_ext_append_js_string(body, cs->all_css);
                g_string_append(body,
                    ";(document.head||document.documentElement||document)"
                    ".appendChild(__ndcss);\n");
            }
            if (cs->all_js) {
                g_string_append(body, cs->all_js);
                g_string_append(body, "\n");
            }
            g_string_append(body,
                "}catch(e){try{console.error(\"[nordstjernen ext]\",e);}"
                "catch(_){}}})(");
            if (cs->all_js) {
                g_string_append_printf(body, "make_api(N[%u])", i);
                bridged[i] = TRUE;
            } else {
                g_string_append(body, "null");
            }
            g_string_append(body, ");\n");
        }
    }
    if (body->len == 0) { g_string_free(body, TRUE); return NULL; }

    *bridges = JS_NewObjectProto(ctx, JS_NULL);
    JS_DefinePropertyValueStr(ctx, *bridges, "p",
        JS_NewCFunction(ctx, ns_ext_js_platform, "p", 0), 0);
    JS_DefinePropertyValueStr(ctx, *bridges, "l",
        JS_NewCFunction(ctx, ns_ext_js_uilang, "l", 0), 0);
    for (guint i = 0; i < g_exts->len; i++)
        if (bridged[i])
            JS_DefinePropertyValueUint32(ctx, *bridges, i,
                ns_ext_bridge_new(ctx, g_ptr_array_index(g_exts, i)), 0);

    GString *out = g_string_new(ns_ext_shim_prelude);
    g_string_append(out, body->str);
    g_string_append(out, ns_ext_shim_epilogue);
    g_string_free(body, TRUE);
    return g_string_free(out, FALSE);
}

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
    };
    for (gsize i = 0; sfx && i < G_N_ELEMENTS(map); i++)
        if (g_ascii_strcasecmp(sfx, map[i].ext) == 0) return map[i].mime;
    return "text/plain";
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
            if (!*dst) *dst = g_ptr_array_new();
            for (guint k = 0; k < ops->len; k++)
                g_ptr_array_add(*dst, g_ptr_array_index(ops, k));
        }
    }
}

void
ns_ext_evaluate(const char *url, const char *initiator, const char *method,
                const char *type, ns_ext_verdict *out)
{
    memset(out, 0, sizeof *out);
    ns_ext_init();
    if (!url || !g_exts || g_exts->len == 0) return;
    ns_dnr_type t = type ? ns_dnr_type_from_name(type) : ns_ext_infer_type(url);
    ns_dnr_request *q = ns_dnr_request_new(url, initiator, method, t);
    if (!ns_dnr_request_applies(q)) {
        ns_dnr_request_free(q);
        return;
    }
    GPtrArray *header_rules = g_ptr_array_new();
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
        if (target && extension_path && t != NS_DNR_MAIN_FRAME) {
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
        for (guint i = 0; enabled && g_exts && i < g_exts->len; i++) {
            const ns_ext *e = g_ptr_array_index(g_exts, i);
            if (g_strcmp0(e->id, id) != 0) continue;
            loaded = TRUE;
            rules = ns_dnr_ruleset_size(e->rules) +
                    (e->cosmetic_rules ? e->cosmetic_rules->len : 0);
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
