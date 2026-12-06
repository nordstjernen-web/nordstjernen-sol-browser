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
    if (!url || !*url) return NULL;
    if (url_has_scheme(url, "view-source:"))
        return ns_url_process_site(url + strlen("view-source:"));
    if (url_has_scheme(url, "blob:"))
        return ns_url_process_site(url + strlen("blob:"));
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

static char *
build_accept_language_from_locales(void)
{
#ifdef G_OS_WIN32
    WCHAR locale_name[LOCALE_NAME_MAX_LENGTH];
    if (GetUserDefaultLocaleName(locale_name, LOCALE_NAME_MAX_LENGTH) > 0) {
        char *locale = g_utf16_to_utf8((const gunichar2 *)locale_name,
                                       -1, NULL, NULL, NULL);
        if (locale && *locale) {
            char *dash = strchr(locale, '-');
            char *base = dash ? g_strndup(locale, dash - locale) : NULL;
            GString *windows_languages = g_string_new(locale);
            if (base && g_ascii_strcasecmp(base, locale) != 0)
                g_string_append_printf(windows_languages, ",%s;q=0.9", base);
            if (base && g_ascii_strcasecmp(base, "nb") == 0)
                g_string_append(windows_languages, ",no;q=0.8,nn;q=0.7");
            else if (base && g_ascii_strcasecmp(base, "nn") == 0)
                g_string_append(windows_languages, ",no;q=0.8,nb;q=0.7");
            else if (base && g_ascii_strcasecmp(base, "no") == 0)
                g_string_append(windows_languages, ",nb;q=0.8,nn;q=0.7");
            if (g_ascii_strncasecmp(locale, "en", 2) != 0)
                g_string_append(windows_languages,
                    base && (g_ascii_strcasecmp(base, "nb") == 0 ||
                             g_ascii_strcasecmp(base, "nn") == 0 ||
                             g_ascii_strcasecmp(base, "no") == 0)
                        ? ",en-US;q=0.6,en;q=0.5"
                        : ",en-US;q=0.8,en;q=0.7");
            g_free(base);
            g_free(locale);
            return g_string_free(windows_languages, FALSE);
        }
        g_free(locale);
    }
#endif
    const char *const *langs = g_get_language_names();
    if (!langs || !langs[0]) return NULL;
    GString *out = g_string_new(NULL);
    GHashTable *seen = g_hash_table_new_full(g_str_hash, g_str_equal,
                                             g_free, NULL);
    int n = 0;
    for (int i = 0; langs[i] && n < 6; i++) {
        char *tag = g_strdup(langs[i]);
        char *dot = strchr(tag, '.');
        if (dot) *dot = '\0';
        char *at = strchr(tag, '@');
        if (at) *at = '\0';
        for (char *p = tag; *p; p++) if (*p == '_') *p = '-';
        if (!*tag ||
            g_ascii_strcasecmp(tag, "C") == 0 ||
            g_ascii_strcasecmp(tag, "POSIX") == 0) {
            g_free(tag); continue;
        }
        char *lower = g_ascii_strdown(tag, -1);
        if (g_hash_table_contains(seen, lower)) {
            g_free(tag); g_free(lower); continue;
        }
        g_hash_table_insert(seen, lower, NULL);
        if (n == 0) {
            g_string_append(out, tag);
        } else {
            double q = 1.0 - (double)n * 0.1;
            if (q < 0.1) q = 0.1;
            g_string_append_printf(out, ",%s;q=%.1f", tag, q);
        }
        n++;
        g_free(tag);
    }
    g_hash_table_destroy(seen);
    if (n == 0) {
        g_string_free(out, TRUE);
        return NULL;
    }
    return g_string_free(out, FALSE);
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
        if (g_str_equal(out, known[i].site)) {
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
