/* Nordstjernen — curl-free network helpers shared by the engine and the
 * thin browser shells: Accept-Language, search-URL building, proxy masking. */

#include "netutil.h"
#include "config.h"

#include <gio/gio.h>
#include <glib/gstdio.h>
#include <string.h>
#include <libpsl.h>

#ifdef G_OS_WIN32
#include <windows.h>
#endif
#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#endif

gboolean
ns_host_is_loopback(const char *host)
{
    if (!host || !*host) return FALSE;
    size_t len = strlen(host);
    if (g_ascii_strcasecmp(host, "localhost") == 0 ||
        (len > 10 && g_ascii_strcasecmp(host + len - 10, ".localhost") == 0))
        return TRUE;
    g_autofree char *literal = host[0] == '[' && host[len - 1] == ']'
        ? g_strndup(host + 1, len - 2) : g_strdup(host);
    GInetAddress *addr = g_inet_address_new_from_string(literal);
    if (!addr) return FALSE;
    gboolean loopback = g_inet_address_get_is_loopback(addr);
    g_object_unref(addr);
    return loopback;
}

static gboolean
url_has_scheme(const char *url, const char *scheme)
{
    return g_ascii_strncasecmp(url, scheme, strlen(scheme)) == 0;
}

static char *
process_site_of_about(const char *url)
{
    gsize page = strcspn(url, "?#");
    if (page == strlen("about:") ||
        (page == strlen("about:blank") && url_has_scheme(url, "about:blank")) ||
        (page == strlen("about:srcdoc") && url_has_scheme(url, "about:srcdoc")))
        return NULL;
    return g_ascii_strdown(url, (gssize)page);
}

static char *
process_site_host(const char *host)
{
    g_autofree char *lower = g_ascii_strdown(host, -1);
    gsize len = strlen(lower);
    if (len > 1 && lower[len - 1] == '.') lower[len - 1] = '\0';
    if (lower[0] == '[' || g_hostname_is_ip_address(lower))
        return g_steal_pointer(&lower);
    const psl_ctx_t *psl = psl_builtin();
    const char *reg = psl ? psl_registrable_domain(psl, lower) : NULL;
    return reg && *reg ? g_strdup(reg) : g_steal_pointer(&lower);
}

char *
ns_url_process_site(const char *url)
{
    if (!url) return NULL;
    for (;;) {
        if (url_has_scheme(url, "view-source:"))
            url += strlen("view-source:");
        else if (url_has_scheme(url, "blob:"))
            url += strlen("blob:");
        else
            break;
    }
    if (!*url) return NULL;
    if (url_has_scheme(url, "data:") || url_has_scheme(url, "javascript:"))
        return NULL;
    if (url_has_scheme(url, "about:"))
        return process_site_of_about(url);
    if (url_has_scheme(url, "file:"))
        return g_strdup("file:");
    GUri *uri = g_uri_parse(url, G_URI_FLAGS_ENCODED, NULL);
    if (!uri) return NULL;
    const char *scheme = g_uri_get_scheme(uri);
    const char *host = g_uri_get_host(uri);
    char *site = NULL;
    if (scheme && host && *host) {
        g_autofree char *lscheme = g_ascii_strdown(scheme, -1);
        g_autofree char *lhost = process_site_host(host);
        gboolean v6 = strchr(lhost, ':') != NULL && lhost[0] != '[';
        site = g_strdup_printf("%s://%s%s%s", lscheme, v6 ? "[" : "", lhost,
                               v6 ? "]" : "");
    } else if (scheme) {
        g_autofree char *lscheme = g_ascii_strdown(scheme, -1);
        site = g_strconcat(lscheme, ":", NULL);
    }
    g_uri_unref(uri);
    return site;
}

static const struct {
    const char *locale;
    const char *list;
} chrome_languages[] = {
    { "af", "en-US,en" },
    { "am", "am,en-GB,en" },
    { "ar", "ar,en-US,en" },
    { "bg", "bg-BG,bg" },
    { "bn", "bn-IN,bn,en-US,en" },
    { "ca", "ca-ES,ca" },
    { "cs", "cs-CZ,cs" },
    { "da", "da-DK,da,en-US,en" },
    { "de", "de-DE,de,en-US,en" },
    { "el", "el-GR,el" },
    { "en-GB", "en-GB,en-US,en" },
    { "en-US", "en-US,en" },
    { "es", "es-ES,es" },
    { "es-419", "es-419,es" },
    { "et", "et-EE,et,en-US,en" },
    { "fa", "fa,en-US,en" },
    { "fi", "fi-FI,fi,en-US,en" },
    { "fil", "fil,fil-PH,tl,en-US,en" },
    { "fr", "fr-FR,fr,en-US,en" },
    { "gu", "gu-IN,gu,hi-IN,hi,en-US,en" },
    { "he", "he-IL,he,en-US,en" },
    { "hi", "hi-IN,hi,en-US,en" },
    { "hr", "hr-HR,hr,en-US,en" },
    { "hu", "hu-HU,hu,en-US,en" },
    { "id", "id-ID,id,en-US,en" },
    { "it", "it-IT,it,en-US,en" },
    { "ja", "ja,en-US,en" },
    { "kn", "kn-IN,kn,en-US,en" },
    { "ko", "ko-KR,ko,en-US,en" },
    { "lt", "lt,en-US,en,ru,pl" },
    { "lv", "lv-LV,lv,en-US,en" },
    { "ml", "ml-IN,ml,en-US,en" },
    { "mr", "mr-IN,mr,hi-IN,hi,en-US,en" },
    { "ms", "en-US,en" },
    { "nb", "nb-NO,nb,no,nn,en-US,en" },
    { "nl", "nl-NL,nl,en-US,en" },
    { "pl", "pl-PL,pl,en-US,en" },
    { "pt-BR", "pt-BR,pt,en-US,en" },
    { "pt-PT", "pt-PT,pt,en-US,en" },
    { "ro", "ro-RO,ro,en-US,en" },
    { "ru", "ru-RU,ru,en-US,en" },
    { "sk", "sk-SK,sk,cs,en-US,en" },
    { "sl", "sl-SI,sl,en-GB,en" },
    { "sr", "sr-RS,sr,en-US,en" },
    { "sv", "sv-SE,sv,en-US,en" },
    { "sw", "sw,en-GB,en" },
    { "ta", "ta-IN,ta,en-US,en" },
    { "te", "te-IN,te,hi-IN,hi,en-US,en" },
    { "th", "th-TH,th" },
    { "tr", "tr-TR,tr,en-US,en" },
    { "uk", "uk-UA,uk,en-US,en" },
    { "ur", "en-US,en" },
    { "vi", "vi-VN,vi,fr-FR,fr,en-US,en" },
    { "zh-CN", "zh-CN,zh" },
    { "zh-TW", "zh-TW,zh,en-US,en" },
};

static const char *
chrome_list_for(const char *locale)
{
    for (gsize i = 0; i < G_N_ELEMENTS(chrome_languages); i++)
        if (g_ascii_strcasecmp(chrome_languages[i].locale, locale) == 0)
            return chrome_languages[i].list;
    return NULL;
}

static const char *
chrome_ui_list(const char *locale)
{
    const char *list = chrome_list_for(locale);
    if (list) return list;
    const char *dash = strchr(locale, '-');
    g_autofree char *lang = g_strndup(locale, strcspn(locale, "-"));
    if (dash) {
        const char *region = dash + 1;
        const char *mapped = lang;
        if (g_ascii_strcasecmp(lang, "es") == 0)
            mapped = g_ascii_strcasecmp(region, "es") == 0 ? "es" : "es-419";
        else if (g_ascii_strcasecmp(lang, "pt") == 0)
            mapped = "pt-PT";
        else if (g_ascii_strcasecmp(lang, "zh") == 0)
            mapped = g_ascii_strcasecmp(region, "hk") == 0 ||
                     g_ascii_strcasecmp(region, "mo") == 0 ? "zh-TW" : "zh-CN";
        else if (g_ascii_strcasecmp(lang, "en") == 0)
            mapped = g_ascii_strcasecmp(region, "lr") == 0 ||
                     g_ascii_strcasecmp(region, "ph") == 0 ? "en-US" : "en-GB";
        if ((list = chrome_list_for(mapped))) return list;
    }
    static const struct { const char *lang; const char *ui; } aliases[] = {
        { "en", "en-US" }, { "iw", "he" }, { "nn", "nb" }, { "no", "nb" },
        { "pt", "pt-BR" }, { "tl", "fil" }, { "zh", "zh-CN" },
    };
    for (gsize i = 0; i < G_N_ELEMENTS(aliases); i++)
        if (g_ascii_strcasecmp(lang, aliases[i].lang) == 0)
            return chrome_list_for(aliases[i].ui);
    return chrome_list_for(lang);
}

static void
add_language(GPtrArray *tags, const char *tag)
{
    for (guint i = 0; i < tags->len; i++)
        if (g_ascii_strcasecmp(g_ptr_array_index(tags, i), tag) == 0) return;
    g_ptr_array_add(tags, g_strdup(tag));
}

static char *
chrome_accept_language(const char *locale)
{
    const char *list = chrome_ui_list(locale);
    g_autofree char *generic = NULL;
    if (!list) {
        generic = g_strdup_printf("%s,%.*s,en-US,en", locale,
                                  (int)strcspn(locale, "-"), locale);
        list = generic;
    }
    GPtrArray *tags = g_ptr_array_new_with_free_func(g_free);
    g_auto(GStrv) parts = g_strsplit(list, ",", -1);
    for (int i = 0; parts[i]; i++) add_language(tags, parts[i]);
    GString *out = g_string_new(NULL);
    for (guint i = 0; i < tags->len; i++) {
        if (i == 0) {
            g_string_append(out, g_ptr_array_index(tags, 0));
        } else {
            int q = 10 - (int)i;
            g_string_append_printf(out, ",%s;q=0.%d",
                                   (char *)g_ptr_array_index(tags, i),
                                   q < 1 ? 1 : q);
        }
    }
    g_ptr_array_free(tags, TRUE);
    return g_string_free(out, FALSE);
}

static char *
env_locale(void)
{
    const char *const *langs = g_get_language_names();
    for (int i = 0; langs && langs[i]; i++) {
        char *tag = g_strdup(langs[i]);
        tag[strcspn(tag, ".@")] = '\0';
        for (char *p = tag; *p; p++) if (*p == '_') *p = '-';
        if (*tag && g_ascii_strcasecmp(tag, "C") != 0 &&
            g_ascii_strcasecmp(tag, "POSIX") != 0)
            return tag;
        g_free(tag);
    }
    return NULL;
}

#ifdef __APPLE__
static char *
system_preferred_locale(void)
{
    CFArrayRef preferred = CFLocaleCopyPreferredLanguages();
    if (!preferred) return NULL;
    char *tag = NULL;
    if (CFArrayGetCount(preferred) > 0) {
        char buf[64];
        CFStringRef first = CFArrayGetValueAtIndex(preferred, 0);
        if (CFStringGetCString(first, buf, sizeof buf,
                               kCFStringEncodingUTF8) && *buf)
            tag = g_strdup(buf);
    }
    CFRelease(preferred);
    char *script = tag ? strchr(tag, '-') : NULL;
    if (script && strspn(script + 1, "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
                         "abcdefghijklmnopqrstuvwxyz") == 4 &&
        (script[5] == '-' || script[5] == '\0')) {
        gboolean zh = g_ascii_strncasecmp(tag, "zh-", 3) == 0;
        gboolean hant = g_ascii_strncasecmp(script + 1, "Hant", 4) == 0;
        if (zh) {
            g_free(tag);
            return g_strdup(hant ? "zh-TW" : "zh-CN");
        }
        memmove(script, script + 5, strlen(script + 5) + 1);
    }
    return tag;
}
#endif

static char *
primary_locale(void)
{
#ifdef G_OS_WIN32
    WCHAR locale_name[LOCALE_NAME_MAX_LENGTH];
    if (GetUserDefaultLocaleName(locale_name, LOCALE_NAME_MAX_LENGTH) > 0) {
        char *locale = g_utf16_to_utf8((const gunichar2 *)locale_name,
                                       -1, NULL, NULL, NULL);
        if (locale && *locale) {
            locale[strcspn(locale, "_")] = '\0';
            return locale;
        }
        g_free(locale);
    }
#endif
#ifdef __APPLE__
    const char *lc_all = g_getenv("LC_ALL");
    if (!lc_all || !*lc_all) {
        char *tag = system_preferred_locale();
        if (tag) return tag;
    }
#endif
    return env_locale();
}

static char *
build_accept_language_from_locales(void)
{
    g_autofree char *locale = primary_locale();
    return locale ? chrome_accept_language(locale) : NULL;
}

const char *
ns_net_default_accept_language(void)
{
    static char *cached;
    static gboolean tried;
    if (!tried) {
        tried = TRUE;
        cached = build_accept_language_from_locales();
        if (!cached) cached = g_strdup("en-US,en;q=0.9");
    }
    return cached;
}

const char *
ns_net_effective_accept_language(void)
{
    const ns_config *cfg = ns_config_get();
    return cfg && cfg->accept_language && *cfg->accept_language
        ? cfg->accept_language : ns_net_default_accept_language();
}

char **
ns_net_navigator_languages(void)
{
    char **parts = g_strsplit(ns_net_effective_accept_language(), ",", -1);
    GPtrArray *langs = g_ptr_array_new_with_free_func(g_free);
    GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal,
                                             g_free, NULL);
    for (guint i = 0; parts && parts[i] && langs->len < 20; i++) {
        char *part = g_strstrip(parts[i]);
        char *semi = strchr(part, ';');
        if (semi) *semi = '\0';
        part = g_strstrip(part);
        if (!*part || strcmp(part, "*") == 0) continue;
        gboolean valid = TRUE;
        for (const char *p = part; *p; p++) {
            if (!g_ascii_isalnum(*p) && *p != '-') {
                valid = FALSE;
                break;
            }
        }
        if (!valid) continue;
        char *lower = g_ascii_strdown(part, -1);
        if (g_hash_table_contains(seen, lower)) {
            g_free(lower);
            continue;
        }
        g_hash_table_add(seen, lower);
        g_ptr_array_add(langs, g_strdup(part));
    }
    g_strfreev(parts);
    g_hash_table_destroy(seen);
    if (langs->len == 0)
        g_ptr_array_add(langs, g_strdup("en-US"));
    g_ptr_array_add(langs, NULL);
    return (char **)g_ptr_array_free(langs, FALSE);
}

gboolean
ns_address_is_search(const char *s)
{
    if (!s || !*s) return FALSE;
    if (g_str_has_prefix(s, "about:") || g_str_has_prefix(s, "file:") ||
        g_str_has_prefix(s, "data:") || strstr(s, "://"))
        return FALSE;
    for (const char *p = s; *p; p++)
        if (*p == ' ' || *p == '\t')
            return TRUE;
    if (strstr(s, "\xe3\x80\x80"))
        return TRUE;
    if (g_str_has_prefix(s, "localhost") &&
        (s[9] == '\0' || s[9] == ':' || s[9] == '/'))
        return FALSE;
    g_autofree char *local = ns_url_from_local_path(s);
    if (local)
        return FALSE;
    if (strchr(s, '.') || strchr(s, ':'))
        return FALSE;
    return TRUE;
}

char *
ns_search_url_for(const char *query)
{
    const ns_config *cfg = ns_config_get();
    const char *engine = (cfg && cfg->search_engine && *cfg->search_engine)
        ? cfg->search_engine : NS_DEFAULT_SEARCH_ENGINE;
    char *enc = g_uri_escape_string(query ? query : "", NULL, TRUE);
    const char *pct = strstr(engine, "%s");
    char *out;
    if (pct) {
        char *prefix = g_strndup(engine, (gsize)(pct - engine));
        out = g_strconcat(prefix, enc, pct + 2, NULL);
        g_free(prefix);
    } else {
        out = g_strconcat(engine, enc, NULL);
    }
    g_free(enc);
    return out;
}

char *
ns_search_engine_name(void)
{
    static const struct { const char *site, *name; } known[] = {
        { "google.com", "Google" },       { "duckduckgo.com", "DuckDuckGo" },
        { "startpage.com", "Startpage" }, { "bing.com", "Bing" },
        { "brave.com", "Brave" },         { "wikipedia.org", "Wikipedia" },
        { "yandex.ru", "Yandex" },         { "yandex.com", "Yandex" },
        { "ya.ru", "Yandex" },             { "baidu.com", "Baidu" },
        { "yahoo.co.jp", "Yahoo! JAPAN" },
        { "gronnfalk.segfault.eu.cc", "GronnFalk" },
        { "liamprosser77.github.io", "GronnFalk" },
    };
    const ns_config *cfg = ns_config_get();
    const char *engine = (cfg && cfg->search_engine && *cfg->search_engine)
        ? cfg->search_engine : NS_DEFAULT_SEARCH_ENGINE;
    GUri *uri = g_uri_parse(engine, G_URI_FLAGS_PARSE_RELAXED |
                                    G_URI_FLAGS_ENCODED, NULL);
    const char *host = uri ? g_uri_get_host(uri) : NULL;
    if (!host || !*host) {
        if (uri) g_uri_unref(uri);
        return NULL;
    }
    char *lower = g_ascii_strdown(host, -1);
    g_uri_unref(uri);
    const psl_ctx_t *psl = psl_builtin();
    const char *site = psl ? psl_registrable_domain(psl, lower) : NULL;
    char *out = g_strdup(site && *site ? site : lower);
    for (gsize i = 0; i < G_N_ELEMENTS(known); i++) {
        if (g_str_equal(lower, known[i].site) ||
            g_str_equal(out, known[i].site)) {
            g_free(out);
            out = g_strdup(known[i].name);
            break;
        }
    }
    g_free(lower);
    return out;
}

char *
ns_url_from_local_path(const char *path)
{
    if (!path || !*path) return NULL;
    if (g_str_has_prefix(path, "about:") || g_str_has_prefix(path, "file:") ||
        g_str_has_prefix(path, "data:") || strstr(path, "://"))
        return NULL;

    char *candidate = NULL;
#ifdef G_OS_WIN32
    if (g_ascii_isalpha((guchar)path[0]) && path[1] == ':' && path[2] == '\0') {
        char root[4] = { path[0], ':', G_DIR_SEPARATOR, '\0' };
        candidate = g_strdup(root);
    }
#endif

    if (!candidate) {
        if (!g_file_test(path, G_FILE_TEST_EXISTS))
            return NULL;
        candidate = g_canonicalize_filename(path, NULL);
    }
    if (!candidate)
        return NULL;

    if (g_file_test(candidate, G_FILE_TEST_IS_DIR) &&
        !g_str_has_suffix(candidate, G_DIR_SEPARATOR_S)) {
        char *with_sep = g_strconcat(candidate, G_DIR_SEPARATOR_S, NULL);
        g_free(candidate);
        candidate = with_sep;
    }

    char *uri = g_filename_to_uri(candidate, NULL, NULL);
    g_free(candidate);
    return uri;
}

char *
ns_net_proxy_mask(const char *proxy_url)
{
    if (!proxy_url || !*proxy_url) return g_strdup("");
    const char *scheme_sep = strstr(proxy_url, "://");
    const char *cursor = scheme_sep ? scheme_sep + 3 : proxy_url;
    const char *at = strchr(cursor, '@');
    if (!at) return g_strdup(proxy_url);
    const char *colon = memchr(cursor, ':', (gsize)(at - cursor));
    if (!colon) return g_strdup(proxy_url);
    GString *s = g_string_new(NULL);
    g_string_append_len(s, proxy_url, (gssize)(colon - proxy_url));
    g_string_append(s, ":***");
    g_string_append(s, at);
    return g_string_free(s, FALSE);
}

gboolean
ns_url_is_settings_page(const char *url)
{
    if (!url || g_ascii_strncasecmp(url, "about:", 6) != 0)
        return FALSE;
    const char *page = url + 6;
    gsize len = 0;
    if (g_ascii_strncasecmp(page, "settings", 8) == 0)
        len = 8;
    else if (g_ascii_strncasecmp(page, "config", 6) == 0)
        len = 6;
    else
        return FALSE;
    char c = page[len];
    return c == '\0' || c == '?' || c == '#';
}

gboolean
ns_url_renderer_nav_allowed(const char *from_url, const char *to_url)
{
    if (!to_url || !*to_url) return FALSE;
    if (g_ascii_strncasecmp(to_url, "http://", 7) == 0 ||
        g_ascii_strncasecmp(to_url, "https://", 8) == 0 ||
        g_ascii_strncasecmp(to_url, "data:", 5) == 0 ||
        g_ascii_strncasecmp(to_url, "blob:", 5) == 0 ||
        g_ascii_strcasecmp(to_url, "about:blank") == 0)
        return TRUE;
    if (g_ascii_strncasecmp(to_url, "file:", 5) == 0)
        return from_url && g_ascii_strncasecmp(from_url, "file:", 5) == 0;
    if (g_ascii_strncasecmp(to_url, "about:", 6) == 0)
        return from_url && g_ascii_strncasecmp(from_url, "about:", 6) == 0 &&
               g_ascii_strcasecmp(from_url, "about:blank") != 0;
    return FALSE;
}

char *
ns_path_resolve_links(const char *path)
{
    if (!path) return NULL;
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
