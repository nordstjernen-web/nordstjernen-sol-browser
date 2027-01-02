/* Nordstjernen — declarativeNetRequest rules: parse, index and match requests against them.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#include "dnr.h"

#include <stdlib.h>
#include <string.h>

#include <libpsl.h>

#define DNR_ALL_TYPES     ((1u << NS_DNR_TYPE_COUNT) - 1u)
#define DNR_DEFAULT_TYPES (DNR_ALL_TYPES & ~(1u << NS_DNR_MAIN_FRAME))
#define DNR_FRAME_TYPES   ((1u << NS_DNR_MAIN_FRAME) | (1u << NS_DNR_SUB_FRAME))
#define DNR_ALL_METHODS   0x1ffu
#define DNR_LIST_SORTED_MIN 8u
#define DNR_MAX_TOKENS    96u
#define DNR_MAX_JSON_RULES 330000u
#define DNR_MAX_ARRAY_ITEMS 65536u
#define DNR_MAX_HEADERS   1024u

enum { DNR_ANCHOR_NONE, DNR_ANCHOR_LEFT, DNR_ANCHOR_DOMAIN };
enum { DNR_PARTY_ANY, DNR_PARTY_FIRST, DNR_PARTY_THIRD };

typedef struct {
    const char **items;
    guint32     *hashes;
    guint        n;
} dnr_domains;

typedef struct {
    const char *name;
    guint32     hash;
} dnr_name;

typedef struct {
    char      *scheme;
    char      *host;
    char      *port;
    char      *path;
    char      *query;
    char      *fragment;
    char      *username;
    char      *password;
    GPtrArray *remove_params;
    GPtrArray *add_keys;
    GPtrArray *add_values;
    GArray    *add_replace_only;
} dnr_transform;

struct ns_dnr_rule {
    int            priority;
    ns_dnr_action  action;
    guint32        types;
    guint16        methods;
    guint8         party;
    guint8         anchor;
    gboolean       end_anchor;
    gboolean       case_sensitive;
    gboolean       domain_indexed;
    const char    *filter;
    GRegex        *regex;
    dnr_domains    request_domains;
    dnr_domains    excluded_request_domains;
    dnr_domains    initiator_domains;
    dnr_domains    excluded_initiator_domains;
    const char    *redirect_url;
    const char    *extension_path;
    const char    *regex_substitution;
    dnr_transform *transform;
    GPtrArray     *request_headers;
    GPtrArray     *response_headers;
};

typedef struct {
    guint32            hash;
    const char        *key;
    const ns_dnr_rule *rule;
} dnr_entry;

typedef struct {
    guint32     hash;
    guint32     count;
    const char *key;
    guint32     start;
} dnr_bucket;

typedef struct {
    GArray             *pending;
    dnr_bucket         *buckets;
    guint               n_buckets;
    const ns_dnr_rule **rules;
} dnr_index;

struct ns_dnr_ruleset {
    GStringChunk *strings;
    GPtrArray    *rules;
    dnr_index     by_token;
    dnr_index     by_domain;
    GPtrArray    *generic;
    GHashTable   *host_blocks;
    GHashTable   *interned;
    guint         count;
    gboolean      finished;
};

struct ns_dnr_request {
    char           *url;
    char           *url_lower;
    char           *host;
    char           *initiator_host;
    dnr_name       *host_suffixes;
    guint           n_host_suffixes;
    dnr_name       *initiator_suffixes;
    guint           n_initiator_suffixes;
    gboolean        third_party;
    guint16         method;
    guint32         type_mask;
    guint32         tokens[DNR_MAX_TOKENS];
    guint           n_tokens;
    ns_dnr_request *frame;
};

static const char *const dnr_type_names[NS_DNR_TYPE_COUNT] = {
    "main_frame", "sub_frame", "stylesheet", "script", "image", "font",
    "object", "xmlhttprequest", "ping", "csp_report", "media", "websocket",
    "webtransport", "webbundle", "other",
};

static const char *const dnr_method_names[] = {
    "connect", "delete", "get", "head", "options", "patch", "post", "put",
    "other",
};

ns_dnr_type
ns_dnr_type_from_name(const char *name)
{
    if (!name) return NS_DNR_OTHER;
    for (int i = 0; i < NS_DNR_TYPE_COUNT; i++)
        if (g_ascii_strcasecmp(name, dnr_type_names[i]) == 0) return i;
    if (g_ascii_strcasecmp(name, "any") == 0) return NS_DNR_ANY;
    return NS_DNR_OTHER;
}

static int
dnr_type_index(const char *name)
{
    for (int i = 0; i < NS_DNR_TYPE_COUNT; i++)
        if (strcmp(name, dnr_type_names[i]) == 0) return i;
    return -1;
}

static guint16
dnr_method_bit(const char *method)
{
    if (!method || !*method) method = "get";
    for (gsize i = 0; i + 1 < G_N_ELEMENTS(dnr_method_names); i++)
        if (g_ascii_strcasecmp(method, dnr_method_names[i]) == 0)
            return (guint16)(1u << i);
    return (guint16)(1u << (G_N_ELEMENTS(dnr_method_names) - 1));
}

static int
dnr_method_index(const char *name)
{
    for (gsize i = 0; i < G_N_ELEMENTS(dnr_method_names); i++)
        if (g_ascii_strcasecmp(name, dnr_method_names[i]) == 0) return (int)i;
    return -1;
}

static gboolean
dnr_token_char(char c)
{
    return g_ascii_isalnum((guchar)c) || c == '%';
}

static gboolean
dnr_separator(char c)
{
    return !(g_ascii_isalnum((guchar)c) ||
             c == '_' || c == '-' || c == '.' || c == '%');
}

static guint32
dnr_hash(const char *s, gsize len)
{
    guint32 h = 2166136261u;
    for (gsize i = 0; i < len; i++) {
        h ^= (guchar)g_ascii_tolower(s[i]);
        h *= 16777619u;
    }
    return h | 1u;
}

static char *
dnr_host_of(const char *url)
{
    if (!url) return NULL;
    const char *sep = strstr(url, "://");
    if (!sep) return NULL;
    const char *a = sep + 3;
    const char *ae = a;
    while (*ae && *ae != '/' && *ae != '?' && *ae != '#') ae++;
    for (const char *p = ae; p > a; p--)
        if (p[-1] == '@') { a = p; break; }
    const char *he = ae;
    if (*a == '[') {
        const char *close = memchr(a, ']', ae - a);
        he = close ? close + 1 : ae;
    } else {
        const char *colon = memchr(a, ':', ae - a);
        if (colon) he = colon;
    }
    if (he <= a) return NULL;
    char *host = g_ascii_strdown(a, he - a);
    gsize hl = strlen(host);
    while (hl > 0 && host[hl - 1] == '.') host[--hl] = '\0';
    return host;
}

static gboolean
dnr_third_party(const char *host, const char *initiator_host)
{
    if (!host || !initiator_host) return FALSE;
    if (strcmp(host, initiator_host) == 0) return FALSE;
    const psl_ctx_t *psl = psl_builtin();
    const char *a = psl ? psl_registrable_domain(psl, host) : NULL;
    const char *b = psl ? psl_registrable_domain(psl, initiator_host) : NULL;
    if (!a || !b) return TRUE;
    return strcmp(a, b) != 0;
}

static void
dnr_request_tokenize(ns_dnr_request *q)
{
    const char *u = q->url_lower;
    for (const char *p = u; *p && q->n_tokens < DNR_MAX_TOKENS; ) {
        if (!dnr_token_char(*p)) { p++; continue; }
        const char *s = p;
        while (*p && dnr_token_char(*p)) p++;
        guint32 h = dnr_hash(s, p - s);
        gboolean seen = FALSE;
        for (guint i = 0; i < q->n_tokens && !seen; i++)
            seen = q->tokens[i] == h;
        if (!seen) q->tokens[q->n_tokens++] = h;
    }
}

static dnr_name *
dnr_suffixes_of(const char *host, guint *n)
{
    *n = 0;
    if (!host || !*host) return NULL;
    guint count = 1;
    for (const char *p = host; *p; p++)
        if (*p == '.' && p[1]) count++;
    dnr_name *out = g_new(dnr_name, count);
    for (const char *p = host; p && *p && *n < count; ) {
        out[*n].name = p;
        out[*n].hash = dnr_hash(p, strlen(p));
        (*n)++;
        p = strchr(p, '.');
        if (p) p++;
    }
    return out;
}

static ns_dnr_request *
dnr_request_build(const char *url, const char *initiator, const char *method,
                  guint32 type_mask)
{
    ns_dnr_request *q = g_new0(ns_dnr_request, 1);
    q->url = g_strdup(url);
    q->url_lower = g_ascii_strdown(url, -1);
    q->host = dnr_host_of(url);
    q->initiator_host = initiator && strcmp(initiator, "null") != 0
        ? dnr_host_of(initiator) : NULL;
    q->host_suffixes = dnr_suffixes_of(q->host, &q->n_host_suffixes);
    q->initiator_suffixes =
        dnr_suffixes_of(q->initiator_host, &q->n_initiator_suffixes);
    q->third_party = dnr_third_party(q->host, q->initiator_host);
    q->method = dnr_method_bit(method);
    q->type_mask = type_mask;
    dnr_request_tokenize(q);
    return q;
}

static gboolean
dnr_scheme_applies(const char *url)
{
    return url && (g_ascii_strncasecmp(url, "http://", 7) == 0 ||
                   g_ascii_strncasecmp(url, "https://", 8) == 0 ||
                   g_ascii_strncasecmp(url, "ws://", 5) == 0 ||
                   g_ascii_strncasecmp(url, "wss://", 6) == 0);
}

ns_dnr_request *
ns_dnr_request_new(const char *url, const char *initiator, const char *method,
                   ns_dnr_type type)
{
    if (!url) url = "";
    guint32 mask = type >= NS_DNR_TYPE_COUNT ? DNR_ALL_TYPES : (1u << type);
    ns_dnr_request *q = dnr_request_build(url, initiator, method, mask);
    if (initiator && dnr_scheme_applies(initiator) &&
        type != NS_DNR_MAIN_FRAME)
        q->frame = dnr_request_build(initiator, NULL, "get", DNR_FRAME_TYPES);
    return q;
}

void
ns_dnr_request_free(ns_dnr_request *q)
{
    if (!q) return;
    if (q->frame) ns_dnr_request_free(q->frame);
    g_free(q->url);
    g_free(q->url_lower);
    g_free(q->host);
    g_free(q->initiator_host);
    g_free(q->host_suffixes);
    g_free(q->initiator_suffixes);
    g_free(q);
}

gboolean
ns_dnr_request_applies(const ns_dnr_request *q)
{
    return q && q->host && *q->host && dnr_scheme_applies(q->url);
}

static gboolean
dnr_domains_has(const dnr_domains *d, const dnr_name *name)
{
    guint i = 0;
    if (d->n >= DNR_LIST_SORTED_MIN) {
        guint hi = d->n;
        while (i < hi) {
            guint mid = i + (hi - i) / 2;
            if (d->hashes[mid] < name->hash) i = mid + 1;
            else hi = mid;
        }
    }
    for (; i < d->n; i++) {
        if (d->hashes[i] == name->hash && strcmp(d->items[i], name->name) == 0)
            return TRUE;
        if (d->n >= DNR_LIST_SORTED_MIN && d->hashes[i] != name->hash)
            return FALSE;
    }
    return FALSE;
}

static gboolean
dnr_domains_match(const dnr_domains *d, const dnr_name *suffixes, guint n)
{
    if (d->n == 0) return FALSE;
    for (guint i = 0; i < n; i++)
        if (dnr_domains_has(d, &suffixes[i])) return TRUE;
    return FALSE;
}

static void
dnr_domains_clear(dnr_domains *d)
{
    g_free(d->items);
    g_free(d->hashes);
    memset(d, 0, sizeof *d);
}

static const char *
dnr_intern(ns_dnr_ruleset *rs, const char *s)
{
    const char *known = g_hash_table_lookup(rs->interned, s);
    if (known) return known;
    char *copy = g_string_chunk_insert(rs->strings, s);
    g_hash_table_add(rs->interned, copy);
    return copy;
}

static int
dnr_compare_names(const void *a, const void *b)
{
    const dnr_name *x = a, *y = b;
    if (x->hash != y->hash) return x->hash < y->hash ? -1 : 1;
    return strcmp(x->name, y->name);
}

static void
dnr_domains_from(ns_dnr_ruleset *rs, dnr_domains *d, GPtrArray *names)
{
    if (!names || names->len == 0) return;
    g_autofree dnr_name *sorted = g_new(dnr_name, names->len);
    for (guint i = 0; i < names->len; i++) {
        char *name = g_ptr_array_index(names, i);
        gsize l = 0;
        for (; name[l]; l++) name[l] = g_ascii_tolower(name[l]);
        while (l > 0 && name[l - 1] == '.') name[--l] = '\0';
        sorted[i].name = dnr_intern(rs, name);
        sorted[i].hash = dnr_hash(name, l);
    }
    d->n = names->len;
    if (d->n >= DNR_LIST_SORTED_MIN)
        qsort(sorted, d->n, sizeof *sorted, dnr_compare_names);
    d->items = g_new(const char *, d->n);
    d->hashes = g_new(guint32, d->n);
    for (guint i = 0; i < d->n; i++) {
        d->items[i] = sorted[i].name;
        d->hashes[i] = sorted[i].hash;
    }
}

static void
dnr_transform_free(dnr_transform *t)
{
    if (!t) return;
    g_free(t->scheme);
    g_free(t->host);
    g_free(t->port);
    g_free(t->path);
    g_free(t->query);
    g_free(t->fragment);
    g_free(t->username);
    g_free(t->password);
    if (t->remove_params) g_ptr_array_free(t->remove_params, TRUE);
    if (t->add_keys) g_ptr_array_free(t->add_keys, TRUE);
    if (t->add_values) g_ptr_array_free(t->add_values, TRUE);
    if (t->add_replace_only) g_array_free(t->add_replace_only, TRUE);
    g_free(t);
}

static void
dnr_rule_free(gpointer p)
{
    ns_dnr_rule *r = p;
    if (r->regex) g_regex_unref(r->regex);
    dnr_domains_clear(&r->request_domains);
    dnr_domains_clear(&r->excluded_request_domains);
    dnr_domains_clear(&r->initiator_domains);
    dnr_domains_clear(&r->excluded_initiator_domains);
    dnr_transform_free(r->transform);
    if (r->request_headers) g_ptr_array_free(r->request_headers, TRUE);
    if (r->response_headers) g_ptr_array_free(r->response_headers, TRUE);
    g_free(r);
}

static void
dnr_index_clear(dnr_index *ix)
{
    if (ix->pending) g_array_free(ix->pending, TRUE);
    g_free(ix->buckets);
    g_free(ix->rules);
    memset(ix, 0, sizeof *ix);
}

ns_dnr_ruleset *
ns_dnr_ruleset_new(void)
{
    ns_dnr_ruleset *rs = g_new0(ns_dnr_ruleset, 1);
    rs->strings = g_string_chunk_new(64 * 1024);
    rs->interned = g_hash_table_new(g_str_hash, g_str_equal);
    rs->rules = g_ptr_array_new_with_free_func(dnr_rule_free);
    rs->by_token.pending = g_array_new(FALSE, FALSE, sizeof(dnr_entry));
    rs->by_domain.pending = g_array_new(FALSE, FALSE, sizeof(dnr_entry));
    rs->generic = g_ptr_array_new();
    rs->host_blocks = g_hash_table_new(g_str_hash, g_str_equal);
    return rs;
}

void
ns_dnr_ruleset_free(ns_dnr_ruleset *rs)
{
    if (!rs) return;
    dnr_index_clear(&rs->by_token);
    dnr_index_clear(&rs->by_domain);
    g_ptr_array_free(rs->generic, TRUE);
    if (rs->host_blocks) g_hash_table_destroy(rs->host_blocks);
    g_ptr_array_free(rs->rules, TRUE);
    if (rs->interned) g_hash_table_destroy(rs->interned);
    g_string_chunk_free(rs->strings);
    g_free(rs);
}

guint
ns_dnr_ruleset_size(const ns_dnr_ruleset *rs)
{
    return rs ? rs->count : 0;
}

static gboolean
dnr_set_filter(ns_dnr_ruleset *rs, ns_dnr_rule *r, const char *filter)
{
    if (!filter) return TRUE;
    const char *p = filter;
    if (p[0] == '|' && p[1] == '|') { r->anchor = DNR_ANCHOR_DOMAIN; p += 2; }
    else if (p[0] == '|')           { r->anchor = DNR_ANCHOR_LEFT; p += 1; }
    g_autofree char *body = r->case_sensitive ? g_strdup(p)
                                              : g_ascii_strdown(p, -1);
    gsize bl = strlen(body);
    if (bl > 0 && body[bl - 1] == '|') { r->end_anchor = TRUE; body[--bl] = '\0'; }
    if (r->anchor == DNR_ANCHOR_NONE && !r->end_anchor) {
        gsize s = 0;
        while (body[s] == '*') s++;
        gsize e = strlen(body);
        while (e > s && body[e - 1] == '*') e--;
        body[e] = '\0';
        if (s > 0) memmove(body, body + s, e - s + 1);
    }
    if (*body || r->anchor != DNR_ANCHOR_NONE || r->end_anchor)
        r->filter = dnr_intern(rs, body);
    return TRUE;
}

static gboolean
dnr_match_here(const char *p, const char *s, gboolean end_anchor)
{
    const char *star_p = NULL, *star_s = NULL;
    for (;;) {
        if (*p == '*') {
            while (*p == '*') p++;
            if (!*p && !end_anchor) return TRUE;
            star_p = p;
            star_s = s;
            continue;
        }
        if (!*p) {
            if (!end_anchor || !*s) return TRUE;
        } else if (*p == '^') {
            if (!*s) { p++; continue; }
            if (dnr_separator(*s)) { p++; s++; continue; }
        } else if (*s && *s == *p) {
            p++;
            s++;
            continue;
        }
        if (!star_p || !*star_s) return FALSE;
        p = star_p;
        s = ++star_s;
    }
}

static gboolean
dnr_filter_match(const ns_dnr_rule *r, const ns_dnr_request *q)
{
    const char *u = r->case_sensitive ? q->url : q->url_lower;
    const char *body = r->filter;
    if (r->anchor == DNR_ANCHOR_DOMAIN) {
        const char *sep = strstr(u, "://");
        const char *hs = sep ? sep + 3 : u;
        const char *he = hs;
        while (*he && *he != '/' && *he != '?' && *he != '#') he++;
        for (const char *at = he; at > hs; at--)
            if (at[-1] == '@') { hs = at; break; }
        for (const char *pos = hs; pos < he; pos++)
            if ((pos == hs || pos[-1] == '.') &&
                dnr_match_here(body, pos, r->end_anchor))
                return TRUE;
        return FALSE;
    }
    if (r->anchor == DNR_ANCHOR_LEFT)
        return dnr_match_here(body, u, r->end_anchor);
    char first = body[0];
    gboolean literal = first && first != '*' && first != '^';
    for (const char *pos = u; ; pos++) {
        if (literal) {
            pos = strchr(pos, first);
            if (!pos) return FALSE;
        }
        if (dnr_match_here(body, pos, r->end_anchor)) return TRUE;
        if (!*pos) return FALSE;
    }
}

static gboolean
dnr_rule_matches(const ns_dnr_rule *r, const ns_dnr_request *q)
{
    if (!(r->types & q->type_mask)) return FALSE;
    if (!(r->methods & q->method)) return FALSE;
    if (r->party == DNR_PARTY_FIRST && q->third_party) return FALSE;
    if (r->party == DNR_PARTY_THIRD && !q->third_party) return FALSE;
    if (!r->domain_indexed && r->request_domains.n &&
        !dnr_domains_match(&r->request_domains, q->host_suffixes,
                           q->n_host_suffixes))
        return FALSE;
    if (dnr_domains_match(&r->excluded_request_domains, q->host_suffixes,
                          q->n_host_suffixes))
        return FALSE;
    if (r->initiator_domains.n &&
        !dnr_domains_match(&r->initiator_domains, q->initiator_suffixes,
                           q->n_initiator_suffixes))
        return FALSE;
    if (dnr_domains_match(&r->excluded_initiator_domains,
                          q->initiator_suffixes, q->n_initiator_suffixes))
        return FALSE;
    if (r->filter && !dnr_filter_match(r, q)) return FALSE;
    if (r->regex && !g_regex_match(r->regex, q->url, 0, NULL))
        return FALSE;
    return TRUE;
}

static gboolean
dnr_better(int priority, ns_dnr_action action, const ns_dnr_match *best)
{
    if (best->action == NS_DNR_NONE) return TRUE;
    if (priority != best->priority) return priority > best->priority;
    return action > best->action;
}

static void
dnr_consider(const ns_dnr_rule *r, const ns_dnr_request *q, ns_dnr_match *best,
             GPtrArray *headers)
{
    if (r->action == NS_DNR_MODIFY_HEADERS) {
        if (headers && !g_ptr_array_find(headers, r, NULL) &&
            dnr_rule_matches(r, q))
            g_ptr_array_add(headers, (gpointer)r);
        return;
    }
    if (best->action != NS_DNR_NONE && r->priority < best->priority) return;
    if (!dnr_better(r->priority, r->action, best)) return;
    if (!dnr_rule_matches(r, q)) return;
    best->rule = r;
    best->action = r->action;
    best->priority = r->priority;
}

static void
dnr_consider_list(GPtrArray *list, const ns_dnr_request *q, ns_dnr_match *best,
                  GPtrArray *headers)
{
    if (!list) return;
    for (guint i = 0; i < list->len; i++)
        dnr_consider(g_ptr_array_index(list, i), q, best, headers);
}

static void
dnr_index_scan(const dnr_index *ix, guint32 hash, const char *key,
               const ns_dnr_request *q, ns_dnr_match *best, GPtrArray *headers)
{
    if (!ix->n_buckets) return;
    for (guint slot = hash % ix->n_buckets; ix->buckets[slot].count;
         slot = (slot + 1) % ix->n_buckets) {
        const dnr_bucket *b = &ix->buckets[slot];
        if (b->hash != hash || (key && strcmp(b->key, key) != 0)) continue;
        for (guint k = 0; k < b->count; k++)
            dnr_consider(ix->rules[b->start + k], q, best, headers);
        return;
    }
}

static void
dnr_scan(const ns_dnr_ruleset *rs, const ns_dnr_request *q, ns_dnr_match *best,
         GPtrArray *headers)
{
    for (guint i = 0; i < q->n_tokens; i++)
        dnr_index_scan(&rs->by_token, q->tokens[i], NULL, q, best, headers);
    for (guint i = 0; i < q->n_host_suffixes; i++)
        dnr_index_scan(&rs->by_domain, q->host_suffixes[i].hash,
                       q->host_suffixes[i].name, q, best, headers);
    dnr_consider_list(rs->generic, q, best, headers);
}

static int
dnr_header_rule_cmp(gconstpointer a, gconstpointer b)
{
    const ns_dnr_rule *x = *(const ns_dnr_rule *const *)a;
    const ns_dnr_rule *y = *(const ns_dnr_rule *const *)b;
    return (y->priority > x->priority) - (y->priority < x->priority);
}

void
ns_dnr_ruleset_match(const ns_dnr_ruleset *rs, const ns_dnr_request *q,
                     ns_dnr_match *best, GPtrArray *header_rules)
{
    memset(best, 0, sizeof *best);
    if (!rs || !rs->finished || !ns_dnr_request_applies(q)) return;
    if (q->frame) {
        ns_dnr_match frame = {0};
        dnr_scan(rs, q->frame, &frame, NULL);
        if (frame.action == NS_DNR_ALLOW_ALL) {
            best->rule = frame.rule;
            best->action = NS_DNR_ALLOW_ALL;
            best->priority = frame.priority;
        }
    }
    guint first_header = header_rules ? header_rules->len : 0;
    dnr_scan(rs, q, best, header_rules);
    if (!header_rules) return;
    gboolean allowed = best->action == NS_DNR_ALLOW ||
                       best->action == NS_DNR_ALLOW_ALL;
    if (best->action != NS_DNR_NONE && !allowed) {
        g_ptr_array_set_size(header_rules, first_header);
        return;
    }
    for (guint i = first_header; i < header_rules->len; ) {
        const ns_dnr_rule *r = g_ptr_array_index(header_rules, i);
        if (allowed && r->priority <= best->priority)
            g_ptr_array_remove_index(header_rules, i);
        else
            i++;
    }
    if (header_rules->len - first_header > 1)
        qsort(header_rules->pdata + first_header,
              header_rules->len - first_header, sizeof(gpointer),
              dnr_header_rule_cmp);
}

static guint32
dnr_rule_token(const ns_dnr_rule *r, gboolean *good)
{
    static const char *const weak[] = {
        "http", "https", "www", "com", "net", "org", "js", "html", "php",
        "css", "png", "jpg", "gif", "ws", "wss", "min", "static", "cdn",
    };
    *good = FALSE;
    if (!r->filter) return 0;
    g_autofree char *body = g_ascii_strdown(r->filter, -1);
    gsize len = strlen(body);
    guint32 best = 0;
    gsize best_len = 0;
    gboolean best_good = FALSE;
    for (gsize i = 0; i < len; ) {
        if (!dnr_token_char(body[i])) { i++; continue; }
        gsize s = i;
        while (i < len && dnr_token_char(body[i])) i++;
        gboolean left = s == 0 ? r->anchor != DNR_ANCHOR_NONE
                               : body[s - 1] != '*';
        gboolean right = i == len ? r->end_anchor : body[i] != '*';
        if (!left || !right) continue;
        gsize tl = i - s;
        gboolean is_weak = tl < 3;
        for (gsize k = 0; k < G_N_ELEMENTS(weak) && !is_weak; k++)
            is_weak = strlen(weak[k]) == tl && strncmp(weak[k], body + s, tl) == 0;
        if ((!is_weak && (!best_good || tl > best_len)) ||
            (is_weak && !best_good && tl > best_len)) {
            best = dnr_hash(body + s, tl);
            best_len = tl;
            best_good = !is_weak;
        }
    }
    *good = best_good;
    return best;
}

static void
dnr_index_add(dnr_index *ix, guint32 hash, const char *key,
              const ns_dnr_rule *r)
{
    dnr_entry e = { hash, key, r };
    g_array_append_val(ix->pending, e);
}

static int
dnr_entry_cmp(const void *a, const void *b)
{
    const dnr_entry *x = a, *y = b;
    if (x->hash != y->hash) return x->hash < y->hash ? -1 : 1;
    if (x->key == y->key) return 0;
    if (!x->key || !y->key) return x->key ? 1 : -1;
    return strcmp(x->key, y->key);
}

static void
dnr_index_build(dnr_index *ix)
{
    guint n = ix->pending->len;
    dnr_entry *e = (dnr_entry *)(void *)ix->pending->data;
    qsort(e, n, sizeof *e, dnr_entry_cmp);
    guint groups = 0;
    for (guint i = 0; i < n; i++)
        if (i == 0 || dnr_entry_cmp(&e[i - 1], &e[i]) != 0) groups++;
    if (groups) {
        ix->rules = g_new(const ns_dnr_rule *, n);
        ix->n_buckets = groups + groups / 2 + 1;
        ix->buckets = g_new0(dnr_bucket, ix->n_buckets);
    }
    for (guint i = 0; i < n; ) {
        guint j = i;
        for (; j < n && dnr_entry_cmp(&e[i], &e[j]) == 0; j++)
            ix->rules[j] = e[j].rule;
        guint slot = e[i].hash % ix->n_buckets;
        while (ix->buckets[slot].count) slot = (slot + 1) % ix->n_buckets;
        ix->buckets[slot] = (dnr_bucket){ e[i].hash, j - i, e[i].key, i };
        i = j;
    }
    g_array_free(ix->pending, TRUE);
    ix->pending = NULL;
}

static void
dnr_index_rule(ns_dnr_ruleset *rs, ns_dnr_rule *r)
{
    gboolean good = FALSE;
    guint32 token = r->regex ? 0 : dnr_rule_token(r, &good);
    if (token && good) {
        dnr_index_add(&rs->by_token, token, NULL, r);
    } else if (r->request_domains.n) {
        for (guint i = 0; i < r->request_domains.n; i++) {
            const char *d = r->request_domains.items[i];
            dnr_index_add(&rs->by_domain, dnr_hash(d, strlen(d)), d, r);
        }
        r->domain_indexed = TRUE;
        dnr_domains_clear(&r->request_domains);
    } else if (token) {
        dnr_index_add(&rs->by_token, token, NULL, r);
    } else {
        g_ptr_array_add(rs->generic, r);
    }
}

static ns_dnr_rule *
dnr_rule_new(void)
{
    ns_dnr_rule *r = g_new0(ns_dnr_rule, 1);
    r->priority = 1;
    r->types = DNR_DEFAULT_TYPES;
    r->methods = DNR_ALL_METHODS;
    return r;
}

static void
dnr_add_rule(ns_dnr_ruleset *rs, ns_dnr_rule *r)
{
    g_ptr_array_add(rs->rules, r);
    rs->count++;
}

void
ns_dnr_ruleset_finish(ns_dnr_ruleset *rs)
{
    if (!rs || rs->finished) return;
    if (rs->host_blocks && g_hash_table_size(rs->host_blocks) > 0) {
        ns_dnr_rule *r = dnr_rule_new();
        r->action = NS_DNR_BLOCK;
        guint n = g_hash_table_size(rs->host_blocks);
        r->request_domains.items = (const char **)
            g_hash_table_get_keys_as_array(rs->host_blocks, NULL);
        r->request_domains.n = n;
        g_ptr_array_add(rs->rules, r);
    }
    if (rs->host_blocks) {
        g_hash_table_destroy(rs->host_blocks);
        rs->host_blocks = NULL;
    }
    for (guint i = 0; i < rs->rules->len; i++)
        dnr_index_rule(rs, g_ptr_array_index(rs->rules, i));
    dnr_index_build(&rs->by_token);
    dnr_index_build(&rs->by_domain);
    g_clear_pointer(&rs->interned, g_hash_table_destroy);
    rs->finished = TRUE;
}

char *
ns_dnr_js_string(JSContext *ctx, JSValueConst obj, const char *key)
{
    if (!key) return NULL;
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

static GPtrArray *
dnr_js_strings(JSContext *ctx, JSValueConst obj, const char *key,
               gboolean *present)
{
    if (present) *present = FALSE;
    if (!key) return NULL;
    JSValue v = JS_GetPropertyStr(ctx, obj, key);
    GPtrArray *out = NULL;
    if (present) *present = !JS_IsUndefined(v);
    if (JS_IsArray(v)) {
        out = g_ptr_array_new_with_free_func(g_free);
        JSValue lenv = JS_GetPropertyStr(ctx, v, "length");
        uint32_t n = 0;
        if (JS_IsException(lenv) || JS_ToUint32(ctx, &n, lenv) < 0) n = 0;
        JS_FreeValue(ctx, lenv);
        if (n > DNR_MAX_ARRAY_ITEMS) n = DNR_MAX_ARRAY_ITEMS;
        for (uint32_t i = 0; i < n; i++) {
            JSValue item = JS_GetPropertyUint32(ctx, v, i);
            if (JS_IsString(item)) {
                const char *s = JS_ToCString(ctx, item);
                if (s) g_ptr_array_add(out, g_strdup(s));
                JS_FreeCString(ctx, s);
            }
            JS_FreeValue(ctx, item);
        }
    }
    JS_FreeValue(ctx, v);
    return out;
}

static gboolean
dnr_js_type_mask(JSContext *ctx, JSValueConst cond, const char *key,
                 guint32 *mask, gboolean *present)
{
    g_autoptr(GPtrArray) names = dnr_js_strings(ctx, cond, key, present);
    if (!*present) return TRUE;
    if (!names || names->len == 0) return FALSE;
    *mask = 0;
    for (guint i = 0; i < names->len; i++) {
        int t = dnr_type_index(g_ptr_array_index(names, i));
        if (t >= 0) *mask |= 1u << t;
    }
    return TRUE;
}

static gboolean
dnr_js_method_mask(JSContext *ctx, JSValueConst cond, const char *key,
                   guint16 *mask, gboolean *present)
{
    g_autoptr(GPtrArray) names = dnr_js_strings(ctx, cond, key, present);
    if (!*present) return TRUE;
    if (!names || names->len == 0) return FALSE;
    *mask = 0;
    for (guint i = 0; i < names->len; i++) {
        int m = dnr_method_index(g_ptr_array_index(names, i));
        if (m < 0) return FALSE;
        *mask |= (guint16)(1u << m);
    }
    return TRUE;
}

static gboolean
dnr_js_domains(ns_dnr_ruleset *rs, JSContext *ctx, JSValueConst cond,
               const char *key, const char *alias, dnr_domains *out)
{
    gboolean present = FALSE;
    g_autoptr(GPtrArray) names = dnr_js_strings(ctx, cond, key, &present);
    if (!present && alias) {
        g_clear_pointer(&names, g_ptr_array_unref);
        names = dnr_js_strings(ctx, cond, alias, &present);
    }
    if (!present) return TRUE;
    if (!names) return FALSE;
    dnr_domains_from(rs, out, names);
    return TRUE;
}

enum {
    DNR_KEY_URL_FILTER,
    DNR_KEY_REGEX_FILTER,
    DNR_KEY_CASE_SENSITIVE,
    DNR_KEY_INITIATOR_DOMAINS,
    DNR_KEY_EXCLUDED_INITIATOR_DOMAINS,
    DNR_KEY_DOMAINS,
    DNR_KEY_EXCLUDED_DOMAINS,
    DNR_KEY_REQUEST_DOMAINS,
    DNR_KEY_EXCLUDED_REQUEST_DOMAINS,
    DNR_KEY_RESOURCE_TYPES,
    DNR_KEY_EXCLUDED_RESOURCE_TYPES,
    DNR_KEY_REQUEST_METHODS,
    DNR_KEY_EXCLUDED_REQUEST_METHODS,
    DNR_KEY_DOMAIN_TYPE,
};

static const char *const dnr_condition_keys[] = {
    "urlFilter", "regexFilter", "isUrlFilterCaseSensitive",
    "initiatorDomains", "excludedInitiatorDomains", "domains",
    "excludedDomains", "requestDomains", "excludedRequestDomains",
    "resourceTypes", "excludedResourceTypes", "requestMethods",
    "excludedRequestMethods", "domainType",
};

static gboolean
dnr_condition_present(JSContext *ctx, JSValueConst cond, guint32 *present)
{
    JSPropertyEnum *tab = NULL;
    uint32_t n = 0;
    *present = 0;
    if (JS_GetOwnPropertyNames(ctx, &tab, &n, cond,
                               JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) != 0)
        return FALSE;
    gboolean ok = TRUE;
    for (uint32_t i = 0; i < n && ok; i++) {
        const char *k = JS_AtomToCString(ctx, tab[i].atom);
        gboolean found = FALSE;
        for (guint j = 0; k && j < G_N_ELEMENTS(dnr_condition_keys) && !found; j++) {
            found = strcmp(k, dnr_condition_keys[j]) == 0;
            if (found) *present |= 1u << j;
        }
        ok = found;
        JS_FreeCString(ctx, k);
    }
    JS_FreePropertyEnum(ctx, tab, n);
    return ok;
}

static const char *
dnr_key(guint32 present, guint key)
{
    return present & (1u << key) ? dnr_condition_keys[key] : NULL;
}

static gboolean
dnr_parse_condition(ns_dnr_ruleset *rs, ns_dnr_rule *r, JSContext *ctx,
                    JSValueConst cond)
{
    guint32 keys = 0;
    if (!JS_IsObject(cond) || !dnr_condition_present(ctx, cond, &keys))
        return FALSE;
    if (keys & (1u << DNR_KEY_CASE_SENSITIVE)) {
        JSValue csv = JS_GetPropertyStr(ctx, cond, "isUrlFilterCaseSensitive");
        r->case_sensitive = JS_IsBool(csv) && JS_ToBool(ctx, csv) > 0;
        JS_FreeValue(ctx, csv);
    }

    g_autofree char *filter =
        ns_dnr_js_string(ctx, cond, dnr_key(keys, DNR_KEY_URL_FILTER));
    g_autofree char *regex =
        ns_dnr_js_string(ctx, cond, dnr_key(keys, DNR_KEY_REGEX_FILTER));
    if (filter && regex) return FALSE;
    if (filter && (!*filter || !dnr_set_filter(rs, r, filter))) return FALSE;
    if (regex) {
        r->regex = g_regex_new(regex,
                               r->case_sensitive ? 0 : G_REGEX_CASELESS,
                               0, NULL);
        if (!r->regex) return FALSE;
    }

    gboolean present = FALSE, excluded_present = FALSE;
    guint32 types = DNR_DEFAULT_TYPES, excluded = 0;
    if (!dnr_js_type_mask(ctx, cond, dnr_key(keys, DNR_KEY_RESOURCE_TYPES),
                          &types, &present) ||
        !dnr_js_type_mask(ctx, cond,
                          dnr_key(keys, DNR_KEY_EXCLUDED_RESOURCE_TYPES),
                          &excluded, &excluded_present))
        return FALSE;
    if (present && excluded_present) return FALSE;
    if (excluded_present) types = DNR_ALL_TYPES & ~excluded;
    r->types = types;
    if (!r->types) return FALSE;

    guint16 methods = DNR_ALL_METHODS, excluded_methods = 0;
    if (!dnr_js_method_mask(ctx, cond, dnr_key(keys, DNR_KEY_REQUEST_METHODS),
                            &methods, &present) ||
        !dnr_js_method_mask(ctx, cond,
                            dnr_key(keys, DNR_KEY_EXCLUDED_REQUEST_METHODS),
                            &excluded_methods, &excluded_present))
        return FALSE;
    if (present && excluded_present) return FALSE;
    if (excluded_present) methods = DNR_ALL_METHODS & ~excluded_methods;
    r->methods = methods;

    g_autofree char *party =
        ns_dnr_js_string(ctx, cond, dnr_key(keys, DNR_KEY_DOMAIN_TYPE));
    if (party) {
        if (strcmp(party, "firstParty") == 0) r->party = DNR_PARTY_FIRST;
        else if (strcmp(party, "thirdParty") == 0) r->party = DNR_PARTY_THIRD;
        else return FALSE;
    }
    return dnr_js_domains(rs, ctx, cond,
                          dnr_key(keys, DNR_KEY_REQUEST_DOMAINS), NULL,
                          &r->request_domains) &&
           dnr_js_domains(rs, ctx, cond,
                          dnr_key(keys, DNR_KEY_EXCLUDED_REQUEST_DOMAINS), NULL,
                          &r->excluded_request_domains) &&
           dnr_js_domains(rs, ctx, cond,
                          dnr_key(keys, DNR_KEY_INITIATOR_DOMAINS),
                          dnr_key(keys, DNR_KEY_DOMAINS),
                          &r->initiator_domains) &&
           dnr_js_domains(rs, ctx, cond,
                          dnr_key(keys, DNR_KEY_EXCLUDED_INITIATOR_DOMAINS),
                          dnr_key(keys, DNR_KEY_EXCLUDED_DOMAINS),
                          &r->excluded_initiator_domains);
}

static gboolean
dnr_parse_transform(JSContext *ctx, JSValueConst t, dnr_transform *out)
{
    out->scheme = ns_dnr_js_string(ctx, t, "scheme");
    out->host = ns_dnr_js_string(ctx, t, "host");
    out->port = ns_dnr_js_string(ctx, t, "port");
    out->path = ns_dnr_js_string(ctx, t, "path");
    out->query = ns_dnr_js_string(ctx, t, "query");
    out->fragment = ns_dnr_js_string(ctx, t, "fragment");
    out->username = ns_dnr_js_string(ctx, t, "username");
    out->password = ns_dnr_js_string(ctx, t, "password");
    if (out->scheme && strcmp(out->scheme, "http") != 0 &&
        strcmp(out->scheme, "https") != 0 && strcmp(out->scheme, "ws") != 0 &&
        strcmp(out->scheme, "wss") != 0)
        return FALSE;
    if (out->query && *out->query && out->query[0] != '?') return FALSE;
    if (out->fragment && *out->fragment && out->fragment[0] != '#') return FALSE;
    JSValue qt = JS_GetPropertyStr(ctx, t, "queryTransform");
    gboolean ok = TRUE;
    if (JS_IsObject(qt)) {
        if (out->query) ok = FALSE;
        gboolean present = FALSE;
        out->remove_params = dnr_js_strings(ctx, qt, "removeParams", &present);
        JSValue add = JS_GetPropertyStr(ctx, qt, "addOrReplaceParams");
        if (JS_IsArray(add)) {
            out->add_keys = g_ptr_array_new_with_free_func(g_free);
            out->add_values = g_ptr_array_new_with_free_func(g_free);
            out->add_replace_only = g_array_new(FALSE, FALSE, sizeof(gboolean));
            JSValue lenv = JS_GetPropertyStr(ctx, add, "length");
            uint32_t n = 0;
            if (JS_IsException(lenv) || JS_ToUint32(ctx, &n, lenv) < 0 ||
                n > DNR_MAX_HEADERS) {
                n = 0;
                ok = FALSE;
            }
            JS_FreeValue(ctx, lenv);
            for (uint32_t i = 0; i < n; i++) {
                JSValue item = JS_GetPropertyUint32(ctx, add, i);
                char *k = JS_IsObject(item) ? ns_dnr_js_string(ctx, item, "key") : NULL;
                char *v = JS_IsObject(item) ? ns_dnr_js_string(ctx, item, "value") : NULL;
                if (k && v) {
                    JSValue ro = JS_GetPropertyStr(ctx, item, "replaceOnly");
                    gboolean replace_only = JS_IsBool(ro) && JS_ToBool(ctx, ro) > 0;
                    JS_FreeValue(ctx, ro);
                    g_ptr_array_add(out->add_keys, k);
                    g_ptr_array_add(out->add_values, v);
                    g_array_append_val(out->add_replace_only, replace_only);
                } else {
                    g_free(k);
                    g_free(v);
                    ok = FALSE;
                }
                JS_FreeValue(ctx, item);
            }
        }
        JS_FreeValue(ctx, add);
    }
    JS_FreeValue(ctx, qt);
    return ok;
}

static gboolean
dnr_header_name_valid(const char *s)
{
    if (!s || !*s) return FALSE;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (g_ascii_isalnum(*p)) continue;
        if (strchr("!#$%&'*+-.^_`|~", (char)*p)) continue;
        return FALSE;
    }
    return TRUE;
}

static gboolean
dnr_parse_headers(ns_dnr_ruleset *rs, JSContext *ctx, JSValueConst action,
                  const char *key, GPtrArray **out)
{
    JSValue arr = JS_GetPropertyStr(ctx, action, key);
    gboolean ok = TRUE;
    if (JS_IsArray(arr)) {
        *out = g_ptr_array_new_with_free_func(g_free);
        JSValue lenv = JS_GetPropertyStr(ctx, arr, "length");
        uint32_t n = 0;
        if (JS_IsException(lenv) || JS_ToUint32(ctx, &n, lenv) < 0 ||
            n > DNR_MAX_HEADERS) {
            n = 0;
            ok = FALSE;
        }
        JS_FreeValue(ctx, lenv);
        for (uint32_t i = 0; i < n && ok; i++) {
            JSValue item = JS_GetPropertyUint32(ctx, arr, i);
            g_autofree char *name = JS_IsObject(item)
                ? ns_dnr_js_string(ctx, item, "header") : NULL;
            g_autofree char *op = JS_IsObject(item)
                ? ns_dnr_js_string(ctx, item, "operation") : NULL;
            g_autofree char *value = JS_IsObject(item)
                ? ns_dnr_js_string(ctx, item, "value") : NULL;
            JS_FreeValue(ctx, item);
            if (!dnr_header_name_valid(name) || !op) { ok = FALSE; break; }
            ns_dnr_header_op *h = g_new0(ns_dnr_header_op, 1);
            g_autofree char *low = g_ascii_strdown(name, -1);
            h->name = dnr_intern(rs, low);
            if (strcmp(op, "append") == 0) h->kind = NS_DNR_HEADER_APPEND;
            else if (strcmp(op, "set") == 0) h->kind = NS_DNR_HEADER_SET;
            else if (strcmp(op, "remove") == 0) h->kind = NS_DNR_HEADER_REMOVE;
            else ok = FALSE;
            if (h->kind != NS_DNR_HEADER_REMOVE) {
                if (!value || strpbrk(value, "\r\n")) ok = FALSE;
                else h->value = g_string_chunk_insert(rs->strings, value);
            }
            g_ptr_array_add(*out, h);
        }
    }
    JS_FreeValue(ctx, arr);
    return ok;
}

static gboolean
dnr_parse_action(ns_dnr_ruleset *rs, ns_dnr_rule *r, JSContext *ctx,
                 JSValueConst action)
{
    if (!JS_IsObject(action)) return FALSE;
    g_autofree char *type = ns_dnr_js_string(ctx, action, "type");
    if (!type) return FALSE;
    if (strcmp(type, "block") == 0) {
        r->action = NS_DNR_BLOCK;
    } else if (strcmp(type, "allow") == 0) {
        r->action = NS_DNR_ALLOW;
    } else if (strcmp(type, "allowAllRequests") == 0) {
        r->action = NS_DNR_ALLOW_ALL;
        return r->types && !(r->types & ~DNR_FRAME_TYPES);
    } else if (strcmp(type, "upgradeScheme") == 0) {
        r->action = NS_DNR_UPGRADE;
    } else if (strcmp(type, "redirect") == 0) {
        r->action = NS_DNR_REDIRECT;
        JSValue red = JS_GetPropertyStr(ctx, action, "redirect");
        gboolean ok = JS_IsObject(red);
        if (ok) {
            g_autofree char *url = ns_dnr_js_string(ctx, red, "url");
            g_autofree char *path = ns_dnr_js_string(ctx, red, "extensionPath");
            g_autofree char *subst = ns_dnr_js_string(ctx, red, "regexSubstitution");
            JSValue tv = JS_GetPropertyStr(ctx, red, "transform");
            if (url) {
                r->redirect_url = g_string_chunk_insert(rs->strings, url);
            } else if (path && path[0] == '/') {
                r->extension_path = g_string_chunk_insert(rs->strings, path);
            } else if (subst && r->regex) {
                r->regex_substitution = g_string_chunk_insert(rs->strings, subst);
            } else if (JS_IsObject(tv)) {
                r->transform = g_new0(dnr_transform, 1);
                ok = dnr_parse_transform(ctx, tv, r->transform);
            } else {
                ok = FALSE;
            }
            JS_FreeValue(ctx, tv);
        }
        JS_FreeValue(ctx, red);
        return ok;
    } else if (strcmp(type, "modifyHeaders") == 0) {
        r->action = NS_DNR_MODIFY_HEADERS;
        if (!dnr_parse_headers(rs, ctx, action, "requestHeaders",
                               &r->request_headers) ||
            !dnr_parse_headers(rs, ctx, action, "responseHeaders",
                               &r->response_headers))
            return FALSE;
        return (r->request_headers && r->request_headers->len) ||
               (r->response_headers && r->response_headers->len);
    } else {
        return FALSE;
    }
    return TRUE;
}

static ns_dnr_rule *
dnr_parse_rule(ns_dnr_ruleset *rs, JSContext *ctx, JSValueConst obj)
{
    if (!JS_IsObject(obj)) return NULL;
    ns_dnr_rule *r = dnr_rule_new();
    JSValue pv = JS_GetPropertyStr(ctx, obj, "priority");
    if (JS_IsNumber(pv)) {
        int32_t pr = 1;
        JS_ToInt32(ctx, &pr, pv);
        r->priority = pr;
    }
    JS_FreeValue(ctx, pv);
    JSValue cond = JS_GetPropertyStr(ctx, obj, "condition");
    JSValue action = JS_GetPropertyStr(ctx, obj, "action");
    gboolean ok = r->priority >= 1 &&
                  dnr_parse_condition(rs, r, ctx, cond) &&
                  dnr_parse_action(rs, r, ctx, action);
    JS_FreeValue(ctx, cond);
    JS_FreeValue(ctx, action);
    if (!ok) {
        dnr_rule_free(r);
        return NULL;
    }
    return r;
}

guint
ns_dnr_ruleset_add_json(ns_dnr_ruleset *rs, JSContext *ctx, JSValueConst rules)
{
    if (!rs || rs->finished || !JS_IsArray(rules)) return 0;
    JSValue lenv = JS_GetPropertyStr(ctx, rules, "length");
    uint32_t n = 0;
    if (JS_IsException(lenv) || JS_ToUint32(ctx, &n, lenv) < 0) n = 0;
    JS_FreeValue(ctx, lenv);
    if (n > DNR_MAX_JSON_RULES) n = DNR_MAX_JSON_RULES;
    guint added = 0;
    for (uint32_t i = 0; i < n; i++) {
        JSValue item = JS_GetPropertyUint32(ctx, rules, i);
        ns_dnr_rule *r = dnr_parse_rule(rs, ctx, item);
        JS_FreeValue(ctx, item);
        if (!r) continue;
        dnr_add_rule(rs, r);
        added++;
    }
    if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
    return added;
}

static gboolean
dnr_abp_is_cosmetic(const char *line)
{
    static const char *const markers[] = {
        "##", "#@#", "#?#", "#@?#", "#$#", "#@$#", "#%#", "#@%#", "#$?#",
    };
    for (gsize i = 0; i < G_N_ELEMENTS(markers); i++)
        if (strstr(line, markers[i])) return TRUE;
    return FALSE;
}

static gboolean
dnr_abp_split_domains(ns_dnr_ruleset *rs, const char *spec, char sep,
                      dnr_domains *inc, dnr_domains *exc)
{
    char seps[2] = { sep, '\0' };
    gchar **parts = g_strsplit(spec, seps, -1);
    g_autoptr(GPtrArray) yes = g_ptr_array_new();
    g_autoptr(GPtrArray) no = g_ptr_array_new();
    gboolean ok = TRUE;
    for (gchar **p = parts; *p && ok; p++) {
        char *d = g_strstrip(*p);
        gboolean neg = *d == '~';
        if (neg) d++;
        if (!*d) continue;
        if (g_str_has_suffix(d, ".*") || strchr(d, '/') || strchr(d, '*'))
            ok = FALSE;
        else
            g_ptr_array_add(neg ? no : yes, d);
    }
    if (ok) {
        dnr_domains_from(rs, inc, yes);
        dnr_domains_from(rs, exc, no);
    }
    g_strfreev(parts);
    return ok;
}

static guint32
dnr_abp_type(const char *opt)
{
    static const struct { const char *name; int type; } map[] = {
        { "script", NS_DNR_SCRIPT },          { "image", NS_DNR_IMAGE },
        { "stylesheet", NS_DNR_STYLESHEET },  { "css", NS_DNR_STYLESHEET },
        { "object", NS_DNR_OBJECT },          { "font", NS_DNR_FONT },
        { "media", NS_DNR_MEDIA },            { "ping", NS_DNR_PING },
        { "beacon", NS_DNR_PING },            { "websocket", NS_DNR_WEBSOCKET },
        { "xmlhttprequest", NS_DNR_XMLHTTPREQUEST },
        { "xhr", NS_DNR_XMLHTTPREQUEST },     { "subdocument", NS_DNR_SUB_FRAME },
        { "frame", NS_DNR_SUB_FRAME },        { "other", NS_DNR_OTHER },
        { "webtransport", NS_DNR_WEBTRANSPORT },
        { "webbundle", NS_DNR_WEBBUNDLE },
    };
    for (gsize i = 0; i < G_N_ELEMENTS(map); i++)
        if (strcmp(opt, map[i].name) == 0) return 1u << map[i].type;
    return 0;
}

static gboolean
dnr_abp_cosmetic_option(const char *opt)
{
    static const char *const names[] = {
        "elemhide", "ehide", "generichide", "ghide", "specifichide", "shide",
    };
    for (gsize i = 0; i < G_N_ELEMENTS(names); i++)
        if (strcmp(opt, names[i]) == 0) return TRUE;
    return FALSE;
}

static gboolean
dnr_abp_simple_host(const char *pattern, char **host)
{
    if (!g_str_has_prefix(pattern, "||")) return FALSE;
    const char *h = pattern + 2;
    gsize len = strlen(h);
    if (len < 2 || h[len - 1] != '^') return FALSE;
    len--;
    for (gsize i = 0; i < len; i++)
        if (!(g_ascii_isalnum((guchar)h[i]) || h[i] == '.' || h[i] == '-' ||
              h[i] == '_'))
            return FALSE;
    if (len == 0 || h[0] == '.' || !memchr(h, '.', len)) return FALSE;
    *host = g_ascii_strdown(h, len);
    return TRUE;
}

static gboolean
dnr_abp_hosts_line(const char *line, char **host)
{
    static const char *const sinks[] = { "0.0.0.0", "127.0.0.1", "::1", "::" };
    for (gsize i = 0; i < G_N_ELEMENTS(sinks); i++) {
        gsize l = strlen(sinks[i]);
        if (strncmp(line, sinks[i], l) != 0 || (line[l] != ' ' && line[l] != '\t'))
            continue;
        const char *h = line + l;
        while (*h == ' ' || *h == '\t') h++;
        const char *e = h;
        while (*e && *e != ' ' && *e != '\t' && *e != '#') e++;
        if (e == h) return FALSE;
        char *name = g_ascii_strdown(h, e - h);
        if (!strchr(name, '.') || strcmp(name, "localhost") == 0 ||
            strcmp(name, "0.0.0.0") == 0 || strcmp(name, "broadcasthost") == 0) {
            g_free(name);
            return FALSE;
        }
        *host = name;
        return TRUE;
    }
    return FALSE;
}

static char *
dnr_abp_badfilter_key(const char *line)
{
    const char *dollar = strrchr(line, '$');
    if (!dollar) return NULL;
    gchar **opts = g_strsplit(dollar + 1, ",", -1);
    gboolean bad = FALSE;
    GString *rest = g_string_new(NULL);
    for (gchar **o = opts; *o; o++) {
        char *opt = g_strstrip(*o);
        if (strcmp(opt, "badfilter") == 0) { bad = TRUE; continue; }
        if (rest->len) g_string_append_c(rest, ',');
        g_string_append(rest, opt);
    }
    g_strfreev(opts);
    if (!bad) { g_string_free(rest, TRUE); return NULL; }
    GString *key = g_string_new_len(line, dollar - line);
    if (rest->len) {
        g_string_append_c(key, '$');
        g_string_append(key, rest->str);
    }
    g_string_free(rest, TRUE);
    return g_string_free(key, FALSE);
}

static gboolean
dnr_abp_line(ns_dnr_ruleset *rs, const char *line)
{
    g_autofree char *hosts_host = NULL;
    if (dnr_abp_hosts_line(line, &hosts_host)) {
        g_hash_table_add(rs->host_blocks, (gpointer)dnr_intern(rs, hosts_host));
        rs->count++;
        return TRUE;
    }
    gboolean exception = g_str_has_prefix(line, "@@");
    const char *pat = exception ? line + 2 : line;

    g_autofree char *pattern = NULL;
    g_autofree char *options = NULL;
    gboolean is_regex = FALSE;
    if (*pat == '/') {
        const char *close = strrchr(pat, '/');
        if (close && close != pat &&
            (close[1] == '\0' || close[1] == '$')) {
            is_regex = TRUE;
            pattern = g_strndup(pat + 1, close - pat - 1);
            if (close[1] == '$') options = g_strdup(close + 2);
        }
    }
    if (!is_regex) {
        const char *dollar = strrchr(pat, '$');
        if (dollar) {
            pattern = g_strndup(pat, dollar - pat);
            options = g_strdup(dollar + 1);
        } else {
            pattern = g_strdup(pat);
        }
    }

    g_autofree char *simple_host = NULL;
    if (!exception && !options && !is_regex &&
        dnr_abp_simple_host(pattern, &simple_host)) {
        g_hash_table_add(rs->host_blocks, (gpointer)dnr_intern(rs, simple_host));
        rs->count++;
        return TRUE;
    }

    ns_dnr_rule *r = dnr_rule_new();
    r->action = exception ? NS_DNR_ALLOW : NS_DNR_BLOCK;
    r->priority = exception ? 2 : 1;
    guint32 types = 0, excluded_types = 0;
    guint16 methods = 0, excluded_methods = 0;
    gboolean important = FALSE, document = FALSE, ok = TRUE;
    gboolean csp = FALSE;
    g_autofree char *csp_value = NULL;
    g_autofree char *remove_param = NULL;

    if (options) {
        gchar **opts = g_strsplit(options, ",", -1);
        for (gchar **o = opts; *o && ok; o++) {
            char *opt = g_strstrip(*o);
            if (strspn(opt, "_") == strlen(opt)) continue;
            gboolean neg = *opt == '~';
            const char *name = neg ? opt + 1 : opt;
            guint32 t = dnr_abp_type(name);
            if (t) {
                if (neg) excluded_types |= t;
                else types |= t;
            } else if (strcmp(name, "third-party") == 0 || strcmp(name, "3p") == 0) {
                r->party = neg ? DNR_PARTY_FIRST : DNR_PARTY_THIRD;
            } else if (strcmp(name, "first-party") == 0 || strcmp(name, "1p") == 0) {
                r->party = neg ? DNR_PARTY_THIRD : DNR_PARTY_FIRST;
            } else if (neg) {
                ok = FALSE;
            } else if (g_str_has_prefix(opt, "domain=") ||
                       g_str_has_prefix(opt, "from=")) {
                ok = dnr_abp_split_domains(rs, strchr(opt, '=') + 1, '|',
                                           &r->initiator_domains,
                                           &r->excluded_initiator_domains);
            } else if (g_str_has_prefix(opt, "to=")) {
                ok = dnr_abp_split_domains(rs, opt + 3, '|',
                                           &r->request_domains,
                                           &r->excluded_request_domains);
            } else if (g_str_has_prefix(opt, "denyallow=")) {
                dnr_domains unused = {0};
                ok = dnr_abp_split_domains(rs, opt + 10, '|',
                                           &r->excluded_request_domains,
                                           &unused);
                dnr_domains_clear(&unused);
            } else if (g_str_has_prefix(opt, "method=")) {
                gchar **ms = g_strsplit(opt + 7, "|", -1);
                for (gchar **m = ms; *m && ok; m++) {
                    gboolean mneg = **m == '~';
                    int idx = dnr_method_index(mneg ? *m + 1 : *m);
                    if (idx < 0) ok = FALSE;
                    else if (mneg) excluded_methods |= (guint16)(1u << idx);
                    else methods |= (guint16)(1u << idx);
                }
                g_strfreev(ms);
            } else if (strcmp(opt, "match-case") == 0) {
                r->case_sensitive = TRUE;
            } else if (strcmp(opt, "important") == 0) {
                important = TRUE;
            } else if (strcmp(opt, "document") == 0 || strcmp(opt, "doc") == 0) {
                document = TRUE;
            } else if (strcmp(opt, "all") == 0) {
                types |= DNR_DEFAULT_TYPES;
            } else if (strcmp(opt, "csp") == 0 || g_str_has_prefix(opt, "csp=")) {
                csp = TRUE;
                if (opt[3] == '=') csp_value = g_strdup(opt + 4);
            } else if (g_str_has_prefix(opt, "removeparam=")) {
                remove_param = g_strdup(opt + 12);
            } else if (g_str_has_prefix(opt, "reason=")) {
                continue;
            } else {
                ok = FALSE;
            }
        }
        g_strfreev(opts);
    }
    if (ok && is_regex) {
        r->regex = g_regex_new(pattern,
                               r->case_sensitive ? 0 : G_REGEX_CASELESS, 0, NULL);
        ok = r->regex != NULL;
    } else if (ok) {
        const char *body = pattern;
        if (strcmp(body, "*") == 0) body = "";
        if (*body) ok = dnr_set_filter(rs, r, body);
    }
    if (ok && document) {
        if (!exception || types || csp || remove_param) ok = FALSE;
        r->action = NS_DNR_ALLOW_ALL;
        types = DNR_FRAME_TYPES;
    }
    if (ok && csp) {
        if (exception || !csp_value || !*csp_value ||
            strpbrk(csp_value, "\r\n")) {
            ok = FALSE;
        } else {
            r->action = NS_DNR_MODIFY_HEADERS;
            r->response_headers = g_ptr_array_new_with_free_func(g_free);
            ns_dnr_header_op *h = g_new0(ns_dnr_header_op, 1);
            h->name = "content-security-policy";
            h->value = g_string_chunk_insert(rs->strings, csp_value);
            h->kind = NS_DNR_HEADER_APPEND;
            g_ptr_array_add(r->response_headers, h);
            if (!types) types = DNR_FRAME_TYPES;
        }
    }
    if (ok && remove_param) {
        if (exception || r->filter || r->regex || !*remove_param ||
            remove_param[0] == '/' || remove_param[0] == '~' ||
            strpbrk(remove_param, "|=^*")) {
            ok = FALSE;
        } else {
            g_autofree char *present = g_strdup_printf("^%s=", remove_param);
            ok = dnr_set_filter(rs, r, present);
        }
        if (ok) {
            r->action = NS_DNR_REDIRECT;
            r->transform = g_new0(dnr_transform, 1);
            r->transform->remove_params = g_ptr_array_new_with_free_func(g_free);
            g_ptr_array_add(r->transform->remove_params, g_strdup(remove_param));
            if (!types) types = DNR_ALL_TYPES;
        }
    }
    if (ok) {
        if (types) r->types = types;
        if (excluded_types) r->types = (types ? types : DNR_DEFAULT_TYPES) &
                                       ~excluded_types;
        if (methods) r->methods = methods;
        if (excluded_methods) r->methods = DNR_ALL_METHODS & ~excluded_methods;
        if (important && r->action == NS_DNR_BLOCK) r->priority = 3;
        ok = r->types != 0 && r->methods != 0;
    }
    if (!ok) {
        dnr_rule_free(r);
        return FALSE;
    }
    dnr_add_rule(rs, r);
    return TRUE;
}

guint
ns_dnr_ruleset_add_filter_list(ns_dnr_ruleset *rs, const char *text)
{
    if (!rs || rs->finished || !text) return 0;
    gchar **lines = g_strsplit(text, "\n", -1);
    GHashTable *bad = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (gchar **lp = lines; *lp; lp++) {
        char *line = g_strstrip(*lp);
        if (!*line || *line == '!' || *line == '[' || dnr_abp_is_cosmetic(line))
            continue;
        char *key = dnr_abp_badfilter_key(line);
        if (key) g_hash_table_add(bad, key);
    }
    guint added = 0;
    for (gchar **lp = lines; *lp; lp++) {
        const char *line = *lp;
        if (!*line || *line == '!' || *line == '[' || *line == '#' ||
            dnr_abp_is_cosmetic(line))
            continue;
        g_autofree char *bad_key = dnr_abp_badfilter_key(line);
        if (bad_key || g_hash_table_contains(bad, line)) continue;
        const char *dollar = strrchr(line, '$');
        gboolean cosmetic_only = FALSE;
        if (dollar && g_str_has_prefix(line, "@@")) {
            gchar **opts = g_strsplit(dollar + 1, ",", -1);
            for (gchar **o = opts; *o; o++)
                if (dnr_abp_cosmetic_option(g_strstrip(*o))) cosmetic_only = TRUE;
            g_strfreev(opts);
        }
        if (cosmetic_only) continue;
        if (dnr_abp_line(rs, line)) added++;
    }
    g_hash_table_destroy(bad);
    g_strfreev(lines);
    return added;
}

const GPtrArray *
ns_dnr_rule_headers(const ns_dnr_rule *r, gboolean response)
{
    if (!r) return NULL;
    return response ? r->response_headers : r->request_headers;
}

typedef struct {
    char *scheme;
    char *username;
    char *password;
    char *host;
    char *port;
    char *path;
    char *query;
    char *fragment;
} dnr_url;

static void
dnr_url_clear(dnr_url *u)
{
    g_free(u->scheme);
    g_free(u->username);
    g_free(u->password);
    g_free(u->host);
    g_free(u->port);
    g_free(u->path);
    g_free(u->query);
    g_free(u->fragment);
}

static gboolean
dnr_url_parse(const char *url, dnr_url *u)
{
    memset(u, 0, sizeof *u);
    const char *sep = strstr(url, "://");
    if (!sep) return FALSE;
    u->scheme = g_strndup(url, sep - url);
    const char *a = sep + 3;
    const char *ae = a;
    while (*ae && *ae != '/' && *ae != '?' && *ae != '#') ae++;
    const char *at = NULL;
    for (const char *p = a; p < ae; p++)
        if (*p == '@') at = p;
    if (at) {
        const char *colon = memchr(a, ':', at - a);
        u->username = g_strndup(a, (colon ? colon : at) - a);
        if (colon) u->password = g_strndup(colon + 1, at - colon - 1);
        a = at + 1;
    }
    const char *he = ae;
    if (*a == '[') {
        const char *close = memchr(a, ']', ae - a);
        he = close ? close + 1 : ae;
        if (he < ae && *he == ':') u->port = g_strndup(he + 1, ae - he - 1);
    } else {
        const char *colon = memchr(a, ':', ae - a);
        if (colon) {
            he = colon;
            u->port = g_strndup(colon + 1, ae - colon - 1);
        }
    }
    u->host = g_strndup(a, he - a);
    const char *p = ae;
    const char *pe = p;
    while (*pe && *pe != '?' && *pe != '#') pe++;
    u->path = g_strndup(p, pe - p);
    if (*pe == '?') {
        const char *qe = pe;
        while (*qe && *qe != '#') qe++;
        u->query = g_strndup(pe, qe - pe);
        pe = qe;
    }
    if (*pe == '#') u->fragment = g_strdup(pe);
    return *u->host != '\0';
}

static char *
dnr_url_build(const dnr_url *u)
{
    GString *s = g_string_new(u->scheme);
    g_string_append(s, "://");
    if (u->username && *u->username) {
        g_string_append(s, u->username);
        if (u->password && *u->password) {
            g_string_append_c(s, ':');
            g_string_append(s, u->password);
        }
        g_string_append_c(s, '@');
    }
    g_string_append(s, u->host);
    if (u->port && *u->port) {
        g_string_append_c(s, ':');
        g_string_append(s, u->port);
    }
    if (u->path && *u->path) {
        if (u->path[0] != '/') g_string_append_c(s, '/');
        g_string_append(s, u->path);
    } else {
        g_string_append_c(s, '/');
    }
    if (u->query && *u->query) g_string_append(s, u->query);
    if (u->fragment && *u->fragment) g_string_append(s, u->fragment);
    return g_string_free(s, FALSE);
}

static void
dnr_replace(char **slot, const char *value)
{
    if (!value) return;
    g_free(*slot);
    *slot = g_strdup(value);
}

static char *
dnr_query_transform(const char *query, const dnr_transform *t)
{
    const char *q = query && query[0] == '?' ? query + 1 : (query ? query : "");
    gchar **parts = *q ? g_strsplit(q, "&", -1) : g_new0(gchar *, 1);
    GPtrArray *kept = g_ptr_array_new_with_free_func(g_free);
    guint n_add = t->add_keys ? t->add_keys->len : 0;
    g_autofree gboolean *replaced = g_new0(gboolean, n_add + 1);
    for (gchar **p = parts; *p; p++) {
        if (!**p) continue;
        const char *eq = strchr(*p, '=');
        g_autofree char *key = eq ? g_strndup(*p, eq - *p) : g_strdup(*p);
        gboolean drop = FALSE;
        for (guint i = 0; t->remove_params && i < t->remove_params->len && !drop; i++)
            drop = strcmp(key, g_ptr_array_index(t->remove_params, i)) == 0;
        if (drop) continue;
        gboolean done = FALSE;
        for (guint i = 0; i < n_add && !done; i++) {
            if (strcmp(key, g_ptr_array_index(t->add_keys, i)) != 0) continue;
            done = TRUE;
            if (!replaced[i]) {
                replaced[i] = TRUE;
                g_ptr_array_add(kept, g_strdup_printf("%s=%s", key,
                                (const char *)g_ptr_array_index(t->add_values, i)));
            }
        }
        if (!done) g_ptr_array_add(kept, g_strdup(*p));
    }
    for (guint i = 0; i < n_add; i++)
        if (!replaced[i] && !g_array_index(t->add_replace_only, gboolean, i))
            g_ptr_array_add(kept, g_strdup_printf("%s=%s",
                            (const char *)g_ptr_array_index(t->add_keys, i),
                            (const char *)g_ptr_array_index(t->add_values, i)));
    GString *out = g_string_new(NULL);
    for (guint i = 0; i < kept->len; i++) {
        g_string_append_c(out, i == 0 ? '?' : '&');
        g_string_append(out, g_ptr_array_index(kept, i));
    }
    g_ptr_array_free(kept, TRUE);
    g_strfreev(parts);
    return g_string_free(out, FALSE);
}

static gboolean
dnr_default_port(const char *scheme, const char *port)
{
    if (!scheme || !port) return FALSE;
    if (g_ascii_strcasecmp(scheme, "http") == 0 ||
        g_ascii_strcasecmp(scheme, "ws") == 0)
        return strcmp(port, "80") == 0;
    if (g_ascii_strcasecmp(scheme, "https") == 0 ||
        g_ascii_strcasecmp(scheme, "wss") == 0)
        return strcmp(port, "443") == 0;
    return FALSE;
}

static char *
dnr_apply_transform(const char *url, const dnr_transform *t)
{
    dnr_url u;
    if (!dnr_url_parse(url, &u)) {
        dnr_url_clear(&u);
        return NULL;
    }
    if (u.port && dnr_default_port(u.scheme, u.port))
        g_clear_pointer(&u.port, g_free);
    dnr_replace(&u.scheme, t->scheme);
    dnr_replace(&u.host, t->host);
    dnr_replace(&u.port, t->port);
    dnr_replace(&u.path, t->path);
    dnr_replace(&u.query, t->query);
    dnr_replace(&u.fragment, t->fragment);
    dnr_replace(&u.username, t->username);
    dnr_replace(&u.password, t->password);
    if (t->remove_params || t->add_keys) {
        char *nq = dnr_query_transform(u.query, t);
        g_free(u.query);
        u.query = nq;
    }
    char *out = *u.host ? dnr_url_build(&u) : NULL;
    dnr_url_clear(&u);
    return out;
}

static char *
dnr_regex_substitute(const ns_dnr_rule *r, const char *url)
{
    GMatchInfo *mi = NULL;
    if (!g_regex_match(r->regex, url, 0, &mi)) {
        g_match_info_free(mi);
        return NULL;
    }
    GString *out = g_string_new(NULL);
    for (const char *p = r->regex_substitution; *p; p++) {
        if (*p == '\\' && g_ascii_isdigit((guchar)p[1])) {
            char *grp = g_match_info_fetch(mi, p[1] - '0');
            if (grp) g_string_append(out, grp);
            g_free(grp);
            p++;
        } else if (*p == '\\' && p[1] == '\\') {
            g_string_append_c(out, '\\');
            p++;
        } else {
            g_string_append_c(out, *p);
        }
    }
    g_match_info_free(mi);
    return g_string_free(out, FALSE);
}

char *
ns_dnr_rule_redirect(const ns_dnr_rule *r, const ns_dnr_request *q,
                     gboolean *extension_path)
{
    *extension_path = FALSE;
    if (!r || !q) return NULL;
    if (r->action == NS_DNR_UPGRADE) {
        char https[] = "https", wss[] = "wss";
        dnr_transform upgrade = {0};
        if (g_ascii_strncasecmp(q->url, "http://", 7) == 0)
            upgrade.scheme = https;
        else if (g_ascii_strncasecmp(q->url, "ws://", 5) == 0)
            upgrade.scheme = wss;
        else
            return NULL;
        return dnr_apply_transform(q->url, &upgrade);
    }
    if (r->action != NS_DNR_REDIRECT) return NULL;
    char *out = NULL;
    if (r->extension_path) {
        *extension_path = TRUE;
        out = g_strdup(r->extension_path);
    } else if (r->redirect_url) {
        out = g_strdup(r->redirect_url);
    } else if (r->regex_substitution) {
        out = dnr_regex_substitute(r, q->url);
    } else if (r->transform) {
        out = dnr_apply_transform(q->url, r->transform);
    }
    if (out && !*extension_path && strcmp(out, q->url) == 0)
        g_clear_pointer(&out, g_free);
    return out;
}
