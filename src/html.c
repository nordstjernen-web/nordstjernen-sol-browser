/* Nordstjernen — HTML helper utilities shared across the HTML frontend.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#include "html.h"
#include "net.h"
#include "pdf.h"

#include <math.h>
#include <errno.h>
#include <string.h>
#include <uchardet.h>


static void
ns_html_append_digits(GString *num, const char **p)
{
    while (g_ascii_isdigit(**p)) g_string_append_c(num, *(*p)++);
}

gboolean
ns_html_parse_float(const char *s, double *out)
{
    if (!s) return FALSE;
    while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\f' || *s == '\r')
        s++;
    const char *p = s;
    GString *num = g_string_new(NULL);
    if (*p == '-') g_string_append_c(num, *p++);
    else if (*p == '+') p++;
    if (!g_ascii_isdigit(*p) && !(*p == '.' && g_ascii_isdigit(p[1]))) {
        g_string_free(num, TRUE);
        return FALSE;
    }
    ns_html_append_digits(num, &p);
    if (*p == '.') {
        if (g_ascii_isdigit(p[1])) {
            g_string_append_c(num, *p++);
            ns_html_append_digits(num, &p);
        } else if (p[1] == 'e' || p[1] == 'E') {
            p++;
        }
    }
    if (*p == 'e' || *p == 'E') {
        const char *q = p + 1;
        gboolean negative = *q == '-';
        if (*q == '-' || *q == '+') q++;
        if (g_ascii_isdigit(*q)) {
            g_string_append(num, negative ? "e-" : "e");
            ns_html_append_digits(num, &q);
        }
    }
    double v = g_ascii_strtod(num->str, NULL);
    g_string_free(num, TRUE);
    if (!isfinite(v)) return FALSE;
    *out = v == 0 ? 0.0 : v;
    return TRUE;
}

gboolean
ns_html_is_void(const char *tag)
{
    if (!tag) return FALSE;
    static const char *const voids[] = {
        "area", "base", "basefont", "bgsound", "br", "col", "embed",
        "frame", "hr", "img", "input", "keygen", "link", "meta",
        "param", "source", "track", "wbr",
        NULL,
    };
    for (int i = 0; voids[i]; i++)
        if (strcmp(tag, voids[i]) == 0)
            return TRUE;
    return FALSE;
}

gboolean
ns_html_is_raw_text(const char *tag)
{
    if (!tag) return FALSE;
    static const char *const raws[] = {
        "script", "style", "xmp", "iframe", "noembed", "noframes",
        "noscript", "plaintext",
        NULL,
    };
    for (int i = 0; raws[i]; i++)
        if (g_ascii_strcasecmp(tag, raws[i]) == 0)
            return TRUE;
    return FALSE;
}

void
ns_html_escape_append(GString *out, const char *s, gboolean escape_quotes)
{
    for (const char *p = s ? s : ""; *p; p++) {
        switch (*p) {
        case '&': g_string_append(out, "&amp;"); break;
        case '<': g_string_append(out, "&lt;");  break;
        case '>': g_string_append(out, "&gt;");  break;
        case '"':
            if (escape_quotes) g_string_append(out, "&quot;");
            else               g_string_append_c(out, '"');
            break;
        case '\xc2':
            if ((unsigned char)p[1] == 0xa0) {
                g_string_append(out, "&nbsp;");
                p++;
            } else {
                g_string_append_c(out, *p);
            }
            break;
        default:  g_string_append_c(out, *p);    break;
        }
    }
}

char *
ns_html_escape_text(const char *s)
{
    GString *g = g_string_new(NULL);
    ns_html_escape_append(g, s, TRUE);
    return g_string_free(g, FALSE);
}

char *
ns_html_image_document(const char *url)
{
    const char *u = url ? url : "";
    char *esc = ns_html_escape_text(u);
    char *name = g_path_get_basename(u);
    char *query = strchr(name, '?');
    if (query) *query = '\0';
    char *esc_name = ns_html_escape_text(*name ? name : "image");
    char *html = g_strdup_printf(
        "<!DOCTYPE html><html><head><title>%s</title><style>"
        "html,body{margin:0;min-height:100vh}"
        "body{background:#1c1d1e;text-align:center}"
        "img{max-width:100vw;max-height:100vh}"
        "</style></head><body><img src=\"%s\" alt=\"\"></body></html>",
        esc_name, esc);
    g_free(esc);
    g_free(esc_name);
    g_free(name);
    return html;
}

static const char NS_DOC_VIEWER_STYLE[] =
    "<style>"
    "body{margin:0;background:#fbfbfd;color:#1a1a1a;"
    "font:13px/1.55 ui-monospace,SFMono-Regular,Menlo,Consolas,monospace}"
    "pre{margin:0;padding:14px;white-space:pre;tab-size:2}"
    ".k{color:#9b2393}.s{color:#1a7f37}.n{color:#0b69c7}.b{color:#b35900}"
    ".p{color:#6e7781}.tag{color:#116329}.at{color:#6f42c1}.av{color:#1a7f37}"
    ".cm{color:#6a737d;font-style:italic}.pi{color:#6e7781}"
    "</style>";

static void
doc_append_escaped(GString *o, const char *s, const char *e)
{
    for (const char *p = s; p < e; p++) {
        switch (*p) {
        case '<': g_string_append(o, "&lt;"); break;
        case '>': g_string_append(o, "&gt;"); break;
        case '&': g_string_append(o, "&amp;"); break;
        default:  g_string_append_c(o, *p);
        }
    }
}

static void
doc_indent(GString *o, int depth)
{
    for (int i = 0; i < depth && i < 64; i++) g_string_append(o, "  ");
}

typedef struct {
    const char *p;
    const char *end;
    GString    *o;
    gboolean    ok;
} json_ctx;

static void
json_ws(json_ctx *c)
{
    while (c->p < c->end &&
           (*c->p == ' ' || *c->p == '\t' || *c->p == '\n' || *c->p == '\r'))
        c->p++;
}

static void
json_string(json_ctx *c, const char *cls)
{
    const char *s = c->p;
    c->p++;
    while (c->p < c->end && *c->p != '"') {
        if (*c->p == '\\' && c->p + 1 < c->end) c->p++;
        c->p++;
    }
    if (c->p >= c->end) { c->ok = FALSE; return; }
    c->p++;
    g_string_append_printf(c->o, "<span class=%s>", cls);
    doc_append_escaped(c->o, s, c->p);
    g_string_append(c->o, "</span>");
}

static gboolean
json_literal(json_ctx *c, const char *lit)
{
    size_t n = strlen(lit);
    if ((size_t)(c->end - c->p) >= n && strncmp(c->p, lit, n) == 0) {
        g_string_append_printf(c->o, "<span class=b>%s</span>", lit);
        c->p += n;
        return TRUE;
    }
    return FALSE;
}

static void json_value(json_ctx *c, int depth);

static void
json_value(json_ctx *c, int depth)
{
    if (depth > 256) { c->ok = FALSE; return; }
    json_ws(c);
    if (c->p >= c->end) { c->ok = FALSE; return; }
    char ch = *c->p;
    if (ch == '{' || ch == '[') {
        char close = ch == '{' ? '}' : ']';
        gboolean obj = ch == '{';
        g_string_append_printf(c->o, "<span class=p>%c</span>", ch);
        c->p++;
        json_ws(c);
        if (c->p < c->end && *c->p == close) {
            c->p++;
            g_string_append_printf(c->o, "<span class=p>%c</span>", close);
            return;
        }
        for (;;) {
            g_string_append_c(c->o, '\n');
            doc_indent(c->o, depth + 1);
            json_ws(c);
            if (obj) {
                if (c->p >= c->end || *c->p != '"') { c->ok = FALSE; return; }
                json_string(c, "k");
                json_ws(c);
                if (c->p >= c->end || *c->p != ':') { c->ok = FALSE; return; }
                c->p++;
                g_string_append(c->o, "<span class=p>: </span>");
            }
            json_value(c, depth + 1);
            if (!c->ok) return;
            json_ws(c);
            if (c->p < c->end && *c->p == ',') {
                c->p++;
                g_string_append(c->o, "<span class=p>,</span>");
                continue;
            }
            break;
        }
        g_string_append_c(c->o, '\n');
        doc_indent(c->o, depth);
        if (c->p >= c->end || *c->p != close) { c->ok = FALSE; return; }
        c->p++;
        g_string_append_printf(c->o, "<span class=p>%c</span>", close);
        return;
    }
    if (ch == '"') { json_string(c, "s"); return; }
    if (ch == '-' || (ch >= '0' && ch <= '9')) {
        const char *s = c->p;
        if (*c->p == '-') c->p++;
        while (c->p < c->end &&
               ((*c->p >= '0' && *c->p <= '9') || *c->p == '.' ||
                *c->p == 'e' || *c->p == 'E' || *c->p == '+' || *c->p == '-'))
            c->p++;
        if (c->p == s) { c->ok = FALSE; return; }
        g_string_append(c->o, "<span class=n>");
        doc_append_escaped(c->o, s, c->p);
        g_string_append(c->o, "</span>");
        return;
    }
    if (json_literal(c, "true") || json_literal(c, "false") ||
        json_literal(c, "null"))
        return;
    c->ok = FALSE;
}

static char *
ns_html_json_document(const char *url, const char *json, gsize len)
{
    if (!json) return NULL;
    GString *o = g_string_new(NULL);
    json_ctx c = { json, json + len, o, TRUE };
    json_ws(&c);
    json_value(&c, 0);
    json_ws(&c);
    if (!c.ok || c.p < c.end) { g_string_free(o, TRUE); return NULL; }
    char *esc_url = ns_html_escape_text(url && *url ? url : "");
    char *html = g_strconcat(
        "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>",
        esc_url, "</title>", NS_DOC_VIEWER_STYLE,
        "</head><body><pre>", o->str, "</pre></body></html>", NULL);
    g_free(esc_url);
    g_string_free(o, TRUE);
    return html;
}

static const char *
xml_tag_end(const char *p, const char *end)
{
    char quote = 0;
    while (p < end) {
        char c = *p;
        if (quote) { if (c == quote) quote = 0; }
        else if (c == '"' || c == '\'') quote = c;
        else if (c == '>') return p;
        p++;
    }
    return NULL;
}

static void
xml_emit_line(GString *o, int depth, const char *cls,
              const char *s, const char *e)
{
    if (o->len) g_string_append_c(o, '\n');
    doc_indent(o, depth);
    if (cls) g_string_append_printf(o, "<span class=%s>", cls);
    doc_append_escaped(o, s, e);
    if (cls) g_string_append(o, "</span>");
}

static char *
ns_html_xml_document(const char *url, const char *xml, gsize len)
{
    if (!xml) return NULL;
    GString *o = g_string_new(NULL);
    const char *p = xml, *end = xml + len;
    int depth = 0;
    while (p < end) {
        if (*p != '<') {
            const char *t = p;
            while (p < end && *p != '<') p++;
            const char *ts = t, *te = p;
            while (ts < te && g_ascii_isspace(*ts)) ts++;
            while (te > ts && g_ascii_isspace(*(te - 1))) te--;
            if (te > ts) xml_emit_line(o, depth, NULL, ts, te);
            continue;
        }
        if (end - p >= 4 && strncmp(p, "<!--", 4) == 0) {
            const char *e = g_strstr_len(p, end - p, "-->");
            const char *te = e ? e + 3 : end;
            xml_emit_line(o, depth, "cm", p, te);
            p = te;
            continue;
        }
        if (end - p >= 9 && strncmp(p, "<![CDATA[", 9) == 0) {
            const char *e = g_strstr_len(p, end - p, "]]>");
            const char *te = e ? e + 3 : end;
            xml_emit_line(o, depth, "s", p, te);
            p = te;
            continue;
        }
        if (p + 1 < end && (p[1] == '!' || p[1] == '?')) {
            const char *e = xml_tag_end(p, end);
            const char *te = e ? e + 1 : end;
            xml_emit_line(o, depth, "pi", p, te);
            p = te;
            continue;
        }
        const char *e = xml_tag_end(p, end);
        if (!e) { xml_emit_line(o, depth, "tag", p, end); break; }
        gboolean is_end = (p + 1 < end && p[1] == '/');
        gboolean self_close = (e > p && *(e - 1) == '/');
        if (is_end && depth > 0) depth--;
        xml_emit_line(o, depth, "tag", p, e + 1);
        if (!is_end && !self_close) depth++;
        p = e + 1;
    }
    char *esc_url = ns_html_escape_text(url && *url ? url : "");
    char *html = g_strconcat(
        "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>",
        esc_url, "</title>", NS_DOC_VIEWER_STYLE,
        "</head><body><pre>", o->str, "</pre></body></html>", NULL);
    g_free(esc_url);
    g_string_free(o, TRUE);
    return html;
}

char *
ns_html_iconv_name(const char *name)
{
    static const struct { const char *label; const char *iconv_name; } map[] = {
        { "gb2312",          "GBK" },
        { "gb_2312-80",      "GBK" },
        { "csgb2312",        "GBK" },
        { "iso-8859-1",      "WINDOWS-1252" },
        { "latin1",          "WINDOWS-1252" },
        { "ascii",           "WINDOWS-1252" },
        { "us-ascii",        "WINDOWS-1252" },
        { "utf8",            "UTF-8" },
        { "big5-hkscs",      "BIG5-HKSCS" },
        { "x-cp1251",        "WINDOWS-1251" },
        { "koi8_r",          "KOI8-R" },
        { "koi",             "KOI8-R" },
        { "iso-8859-8-i",    "ISO-8859-8" },
        { "x-mac-cyrillic",  "MACCYRILLIC" },
        { "x-mac-ukrainian", "MACCYRILLIC" },
        { "maccyrillic",     "MACCYRILLIC" },
        { "x-cp1252",        "WINDOWS-1252" },
        { "x-cp1250",        "WINDOWS-1250" },
        { "shift_jis",       "CP932" },
        { "shift-jis",       "CP932" },
        { "sjis",            "CP932" },
        { "x-sjis",          "CP932" },
        { "ms_kanji",        "CP932" },
        { "csshiftjis",      "CP932" },
        { "windows-31j",     "CP932" },
        { "x-euc-jp",        "EUC-JP" },
        { "eucjp",           "EUC-JP" },
    };
    for (gsize i = 0; i < G_N_ELEMENTS(map); i++)
        if (g_ascii_strcasecmp(name, map[i].label) == 0)
            return g_strdup(map[i].iconv_name);
    return g_ascii_strup(name, -1);
}

static char *
charset_value_in(const char *s, gsize len)
{
    for (gsize i = 0; i + 7 <= len; i++) {
        if (g_ascii_strncasecmp(s + i, "charset", 7) != 0) continue;
        gsize p = i + 7;
        while (p < len && g_ascii_isspace(s[p])) p++;
        if (p >= len || s[p] != '=') continue;
        p++;
        while (p < len && g_ascii_isspace(s[p])) p++;
        if (p < len && (s[p] == '"' || s[p] == '\'')) p++;
        gsize start = p;
        while (p < len && (g_ascii_isalnum(s[p]) || s[p] == '-' ||
                           s[p] == '_' || s[p] == ':' || s[p] == '.'))
            p++;
        if (p > start && p - start < 40)
            return g_strndup(s + start, p - start);
    }
    return NULL;
}

static void
charset_report(char **charset_out, const char *name)
{
    if (!charset_out || *charset_out) return;
    const char *standard = ns_html_encoding_for_label_utf16(name);
    *charset_out = g_strdup(standard ? standard : name);
}

static const struct {
    const char *label;
    const char *name;
} ns_encoding_labels[] = {
    { "866", "IBM866" },
    { "ansi_x3.4-1968", "windows-1252" },
    { "arabic", "ISO-8859-6" },
    { "ascii", "windows-1252" },
    { "asmo-708", "ISO-8859-6" },
    { "big5", "Big5" },
    { "big5-hkscs", "Big5" },
    { "chinese", "GBK" },
    { "cn-big5", "Big5" },
    { "cp1250", "windows-1250" },
    { "cp1251", "windows-1251" },
    { "cp1252", "windows-1252" },
    { "cp1253", "windows-1253" },
    { "cp1254", "windows-1254" },
    { "cp1255", "windows-1255" },
    { "cp1256", "windows-1256" },
    { "cp1257", "windows-1257" },
    { "cp1258", "windows-1258" },
    { "cp819", "windows-1252" },
    { "cp866", "IBM866" },
    { "csbig5", "Big5" },
    { "cseuckr", "EUC-KR" },
    { "cseucpkdfmtjapanese", "EUC-JP" },
    { "csgb2312", "GBK" },
    { "csibm866", "IBM866" },
    { "csiso2022jp", "ISO-2022-JP" },
    { "csiso2022kr", "replacement" },
    { "csiso58gb231280", "GBK" },
    { "csiso88596e", "ISO-8859-6" },
    { "csiso88596i", "ISO-8859-6" },
    { "csiso88598e", "ISO-8859-8" },
    { "csiso88598i", "ISO-8859-8-I" },
    { "csisolatin1", "windows-1252" },
    { "csisolatin2", "ISO-8859-2" },
    { "csisolatin3", "ISO-8859-3" },
    { "csisolatin4", "ISO-8859-4" },
    { "csisolatin5", "windows-1254" },
    { "csisolatin6", "ISO-8859-10" },
    { "csisolatin9", "ISO-8859-15" },
    { "csisolatinarabic", "ISO-8859-6" },
    { "csisolatincyrillic", "ISO-8859-5" },
    { "csisolatingreek", "ISO-8859-7" },
    { "csisolatinhebrew", "ISO-8859-8" },
    { "cskoi8r", "KOI8-R" },
    { "csksc56011987", "EUC-KR" },
    { "csmacintosh", "macintosh" },
    { "csshiftjis", "Shift_JIS" },
    { "cyrillic", "ISO-8859-5" },
    { "dos-874", "windows-874" },
    { "ecma-114", "ISO-8859-6" },
    { "ecma-118", "ISO-8859-7" },
    { "elot_928", "ISO-8859-7" },
    { "euc-jp", "EUC-JP" },
    { "euc-kr", "EUC-KR" },
    { "gb18030", "gb18030" },
    { "gb2312", "GBK" },
    { "gb_2312", "GBK" },
    { "gb_2312-80", "GBK" },
    { "gbk", "GBK" },
    { "greek", "ISO-8859-7" },
    { "greek8", "ISO-8859-7" },
    { "hebrew", "ISO-8859-8" },
    { "hz-gb-2312", "replacement" },
    { "ibm819", "windows-1252" },
    { "ibm866", "IBM866" },
    { "iso-2022-cn", "replacement" },
    { "iso-2022-cn-ext", "replacement" },
    { "iso-2022-jp", "ISO-2022-JP" },
    { "iso-2022-kr", "replacement" },
    { "iso-8859-1", "windows-1252" },
    { "iso-8859-10", "ISO-8859-10" },
    { "iso-8859-11", "windows-874" },
    { "iso-8859-13", "ISO-8859-13" },
    { "iso-8859-14", "ISO-8859-14" },
    { "iso-8859-15", "ISO-8859-15" },
    { "iso-8859-16", "ISO-8859-16" },
    { "iso-8859-2", "ISO-8859-2" },
    { "iso-8859-3", "ISO-8859-3" },
    { "iso-8859-4", "ISO-8859-4" },
    { "iso-8859-5", "ISO-8859-5" },
    { "iso-8859-6", "ISO-8859-6" },
    { "iso-8859-6-e", "ISO-8859-6" },
    { "iso-8859-6-i", "ISO-8859-6" },
    { "iso-8859-7", "ISO-8859-7" },
    { "iso-8859-8", "ISO-8859-8" },
    { "iso-8859-8-e", "ISO-8859-8" },
    { "iso-8859-8-i", "ISO-8859-8-I" },
    { "iso-8859-9", "windows-1254" },
    { "iso-ir-100", "windows-1252" },
    { "iso-ir-101", "ISO-8859-2" },
    { "iso-ir-109", "ISO-8859-3" },
    { "iso-ir-110", "ISO-8859-4" },
    { "iso-ir-126", "ISO-8859-7" },
    { "iso-ir-127", "ISO-8859-6" },
    { "iso-ir-138", "ISO-8859-8" },
    { "iso-ir-144", "ISO-8859-5" },
    { "iso-ir-148", "windows-1254" },
    { "iso-ir-149", "EUC-KR" },
    { "iso-ir-157", "ISO-8859-10" },
    { "iso-ir-58", "GBK" },
    { "iso8859-1", "windows-1252" },
    { "iso8859-10", "ISO-8859-10" },
    { "iso8859-11", "windows-874" },
    { "iso8859-13", "ISO-8859-13" },
    { "iso8859-14", "ISO-8859-14" },
    { "iso8859-15", "ISO-8859-15" },
    { "iso8859-2", "ISO-8859-2" },
    { "iso8859-3", "ISO-8859-3" },
    { "iso8859-4", "ISO-8859-4" },
    { "iso8859-5", "ISO-8859-5" },
    { "iso8859-6", "ISO-8859-6" },
    { "iso8859-7", "ISO-8859-7" },
    { "iso8859-8", "ISO-8859-8" },
    { "iso8859-9", "windows-1254" },
    { "iso88591", "windows-1252" },
    { "iso885910", "ISO-8859-10" },
    { "iso885911", "windows-874" },
    { "iso885913", "ISO-8859-13" },
    { "iso885914", "ISO-8859-14" },
    { "iso885915", "ISO-8859-15" },
    { "iso88592", "ISO-8859-2" },
    { "iso88593", "ISO-8859-3" },
    { "iso88594", "ISO-8859-4" },
    { "iso88595", "ISO-8859-5" },
    { "iso88596", "ISO-8859-6" },
    { "iso88597", "ISO-8859-7" },
    { "iso88598", "ISO-8859-8" },
    { "iso88599", "windows-1254" },
    { "iso_8859-1", "windows-1252" },
    { "iso_8859-15", "ISO-8859-15" },
    { "iso_8859-1:1987", "windows-1252" },
    { "iso_8859-2", "ISO-8859-2" },
    { "iso_8859-2:1987", "ISO-8859-2" },
    { "iso_8859-3", "ISO-8859-3" },
    { "iso_8859-3:1988", "ISO-8859-3" },
    { "iso_8859-4", "ISO-8859-4" },
    { "iso_8859-4:1988", "ISO-8859-4" },
    { "iso_8859-5", "ISO-8859-5" },
    { "iso_8859-5:1988", "ISO-8859-5" },
    { "iso_8859-6", "ISO-8859-6" },
    { "iso_8859-6:1987", "ISO-8859-6" },
    { "iso_8859-7", "ISO-8859-7" },
    { "iso_8859-7:1987", "ISO-8859-7" },
    { "iso_8859-8", "ISO-8859-8" },
    { "iso_8859-8:1988", "ISO-8859-8" },
    { "iso_8859-9", "windows-1254" },
    { "iso_8859-9:1989", "windows-1254" },
    { "koi", "KOI8-R" },
    { "koi8", "KOI8-R" },
    { "koi8-r", "KOI8-R" },
    { "koi8-ru", "KOI8-U" },
    { "koi8-u", "KOI8-U" },
    { "koi8_r", "KOI8-R" },
    { "korean", "EUC-KR" },
    { "ks_c_5601-1987", "EUC-KR" },
    { "ks_c_5601-1989", "EUC-KR" },
    { "ksc5601", "EUC-KR" },
    { "ksc_5601", "EUC-KR" },
    { "l1", "windows-1252" },
    { "l2", "ISO-8859-2" },
    { "l3", "ISO-8859-3" },
    { "l4", "ISO-8859-4" },
    { "l5", "windows-1254" },
    { "l6", "ISO-8859-10" },
    { "l9", "ISO-8859-15" },
    { "latin1", "windows-1252" },
    { "latin2", "ISO-8859-2" },
    { "latin3", "ISO-8859-3" },
    { "latin4", "ISO-8859-4" },
    { "latin5", "windows-1254" },
    { "latin6", "ISO-8859-10" },
    { "logical", "ISO-8859-8-I" },
    { "mac", "macintosh" },
    { "macintosh", "macintosh" },
    { "ms932", "Shift_JIS" },
    { "ms_kanji", "Shift_JIS" },
    { "replacement", "replacement" },
    { "shift-jis", "Shift_JIS" },
    { "shift_jis", "Shift_JIS" },
    { "sjis", "Shift_JIS" },
    { "sun_eu_greek", "ISO-8859-7" },
    { "tis-620", "windows-874" },
    { "unicode-1-1-utf-8", "UTF-8" },
    { "unicode11utf8", "UTF-8" },
    { "unicode20utf8", "UTF-8" },
    { "us-ascii", "windows-1252" },
    { "utf-16", "UTF-8" },
    { "utf-16be", "UTF-8" },
    { "utf-16le", "UTF-8" },
    { "utf-8", "UTF-8" },
    { "utf8", "UTF-8" },
    { "visual", "ISO-8859-8" },
    { "windows-1250", "windows-1250" },
    { "windows-1251", "windows-1251" },
    { "windows-1252", "windows-1252" },
    { "windows-1253", "windows-1253" },
    { "windows-1254", "windows-1254" },
    { "windows-1255", "windows-1255" },
    { "windows-1256", "windows-1256" },
    { "windows-1257", "windows-1257" },
    { "windows-1258", "windows-1258" },
    { "windows-31j", "Shift_JIS" },
    { "windows-874", "windows-874" },
    { "windows-949", "EUC-KR" },
    { "x-cp1250", "windows-1250" },
    { "x-cp1251", "windows-1251" },
    { "x-cp1252", "windows-1252" },
    { "x-cp1253", "windows-1253" },
    { "x-cp1254", "windows-1254" },
    { "x-cp1255", "windows-1255" },
    { "x-cp1256", "windows-1256" },
    { "x-cp1257", "windows-1257" },
    { "x-cp1258", "windows-1258" },
    { "x-euc-jp", "EUC-JP" },
    { "x-gbk", "GBK" },
    { "x-mac-cyrillic", "x-mac-cyrillic" },
    { "x-mac-roman", "macintosh" },
    { "x-mac-ukrainian", "x-mac-cyrillic" },
    { "x-sjis", "Shift_JIS" },
    { "x-unicode20utf8", "UTF-8" },
    { "x-user-defined", "windows-1252" },
    { "x-x-big5", "Big5" },
};

static const char *
ns_encoding_label_to_name(const char *label)
{
    if (!label) return NULL;
    while (*label == ' ' || *label == '\t' || *label == '\n' ||
           *label == '\f' || *label == '\r')
        label++;
    gsize len = strlen(label);
    while (len > 0 && (label[len - 1] == ' ' || label[len - 1] == '\t' ||
                       label[len - 1] == '\n' || label[len - 1] == '\f' ||
                       label[len - 1] == '\r'))
        len--;
    for (gsize i = 0; i < G_N_ELEMENTS(ns_encoding_labels); i++) {
        if (strlen(ns_encoding_labels[i].label) == len &&
            g_ascii_strncasecmp(ns_encoding_labels[i].label, label, len) == 0)
            return ns_encoding_labels[i].name;
    }
    return NULL;
}

const char *
ns_html_encoding_for_label(const char *label)
{
    return ns_encoding_label_to_name(label);
}

const char *
ns_html_encoding_for_label_utf16(const char *label)
{
    static const struct { const char *label; const char *name; } utf16[] = {
        { "unicodefffe", "UTF-16BE" },
        { "utf-16be", "UTF-16BE" },
        { "csunicode", "UTF-16LE" },
        { "iso-10646-ucs-2", "UTF-16LE" },
        { "ucs-2", "UTF-16LE" },
        { "unicode", "UTF-16LE" },
        { "unicodefeff", "UTF-16LE" },
        { "utf-16", "UTF-16LE" },
        { "utf-16le", "UTF-16LE" },
        { "x-user-defined", "x-user-defined" },
    };
    if (!label) return NULL;
    g_autofree char *trimmed = g_strstrip(g_strdup(label));
    for (gsize i = 0; i < G_N_ELEMENTS(utf16); i++)
        if (g_ascii_strcasecmp(trimmed, utf16[i].label) == 0)
            return utf16[i].name;
    return ns_encoding_label_to_name(trimmed);
}

char *
ns_html_content_type_charset(const char *content_type)
{
    return content_type ? charset_value_in(content_type, strlen(content_type))
                        : NULL;
}

const char *
ns_html_content_type_encoding(const char *content_type)
{
    g_autofree char *label = ns_html_content_type_charset(content_type);
    return ns_html_encoding_for_label_utf16(label);
}

static char *
charset_in_xml_declaration(const char *body, gsize len)
{
    const char *end = len >= 5 && memcmp(body, "<?xml", 5) == 0
        ? memchr(body, '>', len) : NULL;
    const char *at = end ? g_strstr_len(body, end - body, "encoding") : NULL;
    if (!at) return NULL;
    for (at += strlen("encoding"); at < end && (guchar)*at <= ' '; at++);
    if (at == end || *at++ != '=') return NULL;
    while (at < end && (guchar)*at <= ' ') at++;
    if (at == end || (*at != '"' && *at != '\'')) return NULL;
    const char *close = memchr(at + 1, *at, (gsize)(end - at - 1));
    if (!close) return NULL;
    for (const char *p = at + 1; p < close; p++)
        if ((guchar)*p <= ' ') return NULL;
    return g_strndup(at + 1, (gsize)(close - at - 1));
}

static gboolean html_content_type_is_json(const char *content_type);

static char *
charset_in_meta(const char *s, gsize len)
{
    const char *p = s, *end = s + len;
    while (p < end && (p = memchr(p, '<', (gsize)(end - p)))) {
        gsize left = (gsize)(end - p);
        if (left >= 4 && memcmp(p, "<!--", 4) == 0) {
            p = g_strstr_len(p + 2, (gssize)(left - 2), "-->");
            if (!p) return NULL;
            p += 3;
            continue;
        }
        gboolean meta = left > 5 && g_ascii_strncasecmp(p, "<meta", 5) == 0 &&
                        (g_ascii_isspace(p[5]) || p[5] == '/');
        p++;
        if (!meta) continue;
        const char *close = memchr(p, '>', (gsize)(end - p));
        gsize tag = (gsize)((close ? close : end) - p);
        char *label = charset_value_in(p, tag);
        if (label) return label;
        p += tag;
    }
    return NULL;
}

char *
ns_html_declared_charset(const char *body, gsize len, const char *content_type)
{
    if (html_content_type_is_json(content_type)) return g_strdup("UTF-8");
    const char *name = ns_html_content_type_encoding(content_type);
    if (!name && body) {
        gsize scan = MIN(len, 1024);
        g_autofree char *label = charset_in_meta(body, scan);
        if (!label) label = charset_in_xml_declaration(body, scan);
        name = ns_encoding_label_to_name(label);
    }
    if (!name && ns_mime_xml_essence(content_type)) name = "UTF-8";
    return g_strdup(name);
}

static gboolean
charset_is_dangerous(const char *cs)
{
    if (!cs || !*cs) return TRUE;
    char *up = g_ascii_strup(cs, -1);
    gboolean bad =
        strstr(up, "UTF-7") || strstr(up, "UTF7") ||
        strstr(up, "REPLACEMENT") ||
        g_str_has_prefix(up, "HZ") ||
        strstr(up, "2022-CN") || strstr(up, "2022CN") ||
        strstr(up, "2022-KR") || strstr(up, "2022KR") ||
        strstr(up, "IMAP") ||
        strstr(up, "CESU") || strstr(up, "BOCU") || strstr(up, "SCSU");
    g_free(up);
    return bad;
}

static gsize
utf8_valid_span(const char *text, gsize len)
{
    gsize at = 0;
    while (at < len) {
        const char *stop = NULL;
        if (g_utf8_validate(text + at, (gssize)(len - at), &stop))
            return len;
        at = (gsize)(stop - text);
        if (at >= len || text[at] != '\0') return at;
        at++;
    }
    return len;
}

static char *
utf8_make_valid_keeping_nul(const char *text, gsize len, gsize *len_out)
{
    GString *out = g_string_sized_new(len + 1);
    gsize at = 0;
    while (at < len) {
        gsize valid = utf8_valid_span(text + at, len - at);
        g_string_append_len(out, text + at, (gssize)valid);
        at += valid;
        if (at < len) {
            g_string_append(out, "\xef\xbf\xbd");
            at++;
        }
    }
    *len_out = out->len;
    return g_string_free(out, FALSE);
}

static GIConv
charset_open_decoder(const char *declared)
{
    static const struct { const char *name; const char *codecs[4]; } map[] = {
        { "EUC-JP",      { "EUC-JP-MS", "EUC-JP", NULL } },
        { "EUC-KR",      { "CP949", "UHC", "EUC-KR", NULL } },
        { "Big5",        { "BIG5-HKSCS", "BIG5", NULL } },
        { "GBK",         { "GB18030", "GBK", NULL } },
        { "gb18030",     { "GB18030", NULL } },
        { "ISO-2022-JP", { "CP50221", "ISO-2022-JP-MS", "ISO-2022-JP", NULL } },
        { "Shift_JIS",   { "CP932", "SHIFT_JIS", NULL } },
    };
    const char *name = ns_encoding_label_to_name(declared);
    for (gsize i = 0; name && i < G_N_ELEMENTS(map); i++) {
        if (g_ascii_strcasecmp(name, map[i].name) != 0) continue;
        for (gsize k = 0; map[i].codecs[k]; k++) {
            GIConv cd = g_iconv_open("UTF-8", map[i].codecs[k]);
            if (cd != (GIConv)-1) return cd;
        }
    }
    g_autofree char *fallback = ns_html_iconv_name(name ? name : declared);
    return g_iconv_open("UTF-8", fallback);
}

static char *
charset_decode_utf16(const char *name, const char *body, gsize len,
                     gsize *len_out)
{
    GIConv cd = g_iconv_open("UTF-8", name);
    if (cd == (GIConv)-1) return NULL;
    GString *out = g_string_sized_new(len + len / 2 + 16);
    char *in = (char *)body;
    gsize in_left = len;
    char chunk[4096];
    while (in_left > 0) {
        char *to = chunk;
        gsize to_left = sizeof chunk;
        gsize converted = g_iconv(cd, &in, &in_left, &to, &to_left);
        int reason = errno;
        g_string_append_len(out, chunk, to - chunk);
        if (converted != (gsize)-1 || reason == E2BIG) continue;
        g_string_append(out, "\xef\xbf\xbd");
        if (reason != EILSEQ || in_left < 2) break;
        in += 2;
        in_left -= 2;
    }
    char *to = chunk;
    gsize to_left = sizeof chunk;
    if (g_iconv(cd, NULL, NULL, &to, &to_left) != (gsize)-1)
        g_string_append_len(out, chunk, to - chunk);
    g_iconv_close(cd);
    *len_out = out->len;
    return g_string_free(out, FALSE);
}

static char *
charset_decode_legacy(const char *name, const char *body, gsize len,
                      gboolean fatal, gsize *len_out)
{
    GByteArray *in = g_byte_array_sized_new((guint)len);
    GByteArray *out = g_byte_array_sized_new((guint)(len + len / 2 + 1));
    g_byte_array_append(in, (const guint8 *)body, (guint)len);
    gboolean ok = ns_html_text_decode(name, in, fatal, FALSE, out);
    g_byte_array_unref(in);
    *len_out = ok ? out->len : 0;
    g_byte_array_append(out, (const guint8 *)"", 1);
    return (char *)g_byte_array_free(out, !ok);
}

static const char *
charset_from_bom(const char *body, gsize len, gsize *bom_len)
{
    *bom_len = 3;
    if (len >= 3 && memcmp(body, "\xef\xbb\xbf", 3) == 0) return "UTF-8";
    *bom_len = 2;
    if (len >= 2 && memcmp(body, "\xff\xfe", 2) == 0) return "UTF-16LE";
    if (len >= 2 && memcmp(body, "\xfe\xff", 2) == 0) return "UTF-16BE";
    *bom_len = 0;
    return NULL;
}

static char *
charset_decode_page(const char *name, const char *body, gsize len,
                    gsize *len_out)
{
    if (g_str_has_prefix(name, "UTF-16") || strcmp(name, "ISO-2022-JP") == 0 ||
        strcmp(name, "replacement") == 0 || utf8_valid_span(body, len) != len)
        return ns_html_decode_with_encoding(body, len, name, len_out);
    return charset_decode_legacy(name, body, len, TRUE, len_out);
}

char *
ns_html_decode_body_len(const char *body, gsize len,
                        const char *content_type, char **charset_out,
                        gsize *len_out)
{
    gsize unused_len;
    if (!len_out) len_out = &unused_len;
    *len_out = 0;
    if (charset_out) *charset_out = NULL;
    if (!body || len == 0) return g_strdup("");

    gsize bom = 0;
    const char *marked = charset_from_bom(body, len, &bom);
    if (marked) {
        charset_report(charset_out, marked);
        return ns_html_decode_with_encoding(body + bom, len - bom, marked,
                                            len_out);
    }

    g_autofree char *declared = ns_html_declared_charset(body, len,
                                                         content_type);
    gboolean declared_utf8 = g_strcmp0(declared, "UTF-8") == 0;
    if (declared && !declared_utf8) {
        char *out = charset_decode_page(declared, body, len, len_out);
        if (out) {
            charset_report(charset_out, declared);
            return out;
        }
    }

    if (utf8_valid_span(body, len) == len) {
        charset_report(charset_out, "UTF-8");
        char *copy = g_malloc(len + 1);
        memcpy(copy, body, len);
        copy[len] = '\0';
        *len_out = len;
        return copy;
    }

    if (declared_utf8) {
        charset_report(charset_out, "UTF-8");
        return utf8_make_valid_keeping_nul(body, len, len_out);
    }

    char *charset = NULL;
    uchardet_t det = uchardet_new();
    if (det) {
        gsize scan = len < (gsize)1024 * 1024 ? len : (gsize)1024 * 1024;
        if (uchardet_handle_data(det, body, scan) == 0) {
            uchardet_data_end(det);
            const char *name = uchardet_get_charset(det);
            if (name && *name
                && g_ascii_strcasecmp(name, "ASCII") != 0
                && g_ascii_strcasecmp(name, "UTF-8") != 0)
                charset = g_strdup(name);
        }
        uchardet_delete(det);
    }

    if (charset) {
        if (!charset_is_dangerous(charset)) {
            char *out = g_convert(body, (gssize)len, "UTF-8", charset,
                                  NULL, len_out, NULL);
            if (out) {
                charset_report(charset_out, strcmp(charset, "UHC") == 0
                                                ? "EUC-KR" : charset);
                g_free(charset);
                return out;
            }
        }
        g_free(charset);
    }

    char *latin1 = g_convert(body, (gssize)len, "UTF-8", "WINDOWS-1252",
                             NULL, len_out, NULL);
    if (latin1) {
        charset_report(charset_out, "WINDOWS-1252");
        return latin1;
    }

    charset_report(charset_out, "UTF-8");
    return utf8_make_valid_keeping_nul(body, len, len_out);
}

char *
ns_html_decode_body_full(const char *body, gsize len,
                         const char *content_type, char **charset_out)
{
    return ns_html_decode_body_len(body, len, content_type, charset_out, NULL);
}

char *
ns_html_decode_with_encoding(const char *body, gsize len,
                             const char *encoding, gsize *len_out)
{
    if (g_ascii_strcasecmp(encoding, "replacement") == 0)
        return utf8_make_valid_keeping_nul("\xef\xbf\xbd", len ? 3 : 0,
                                           len_out);
    char *out = NULL;
    if (g_ascii_strncasecmp(encoding, "UTF-16", 6) == 0)
        out = charset_decode_utf16(encoding, body, len, len_out);
    else if (g_ascii_strcasecmp(encoding, "UTF-8") != 0)
        out = charset_decode_legacy(encoding, body, len, FALSE, len_out);
    return out ? out : utf8_make_valid_keeping_nul(body, len, len_out);
}

char *
ns_html_decode_text(const char *body, gsize len, const char *encoding,
                    gsize *len_out)
{
    gsize bom = 0;
    const char *marked = charset_from_bom(body, len, &bom);
    if (marked) encoding = marked;
    return ns_html_decode_with_encoding(body + bom, len - bom,
                                        encoding ? encoding : "UTF-8", len_out);
}

static gunichar
single_byte_code_point(const char *name, guint8 byte)
{
    static const struct { const char *name; guint8 from, to; gunichar cp; } map[] = {
        { "KOI8-U",       0xAE, 0xAE, 0x045E },
        { "KOI8-U",       0xBE, 0xBE, 0x040E },
        { "windows-1255", 0xCA, 0xCA, 0x05BA },
        { "windows-874",  0xDB, 0xDE, 0 },
        { "windows-874",  0xFC, 0xFF, 0 },
        { "macintosh",    0xBD, 0xBD, 0x03A9 },
        { "macintosh",    0xC6, 0xC6, 0x2206 },
        { "macintosh",    0xDB, 0xDB, 0x20AC },
        { "macintosh",    0xF0, 0xF0, 0xF8FF },
        { "x-mac-cyrillic", 0xA2, 0xA2, 0x0490 },
        { "x-mac-cyrillic", 0xB6, 0xB6, 0x0491 },
        { "x-mac-cyrillic", 0xFF, 0xFF, 0x20AC },
    };
    if (strcmp(name, "x-user-defined") == 0) return 0xF700u + byte;
    for (gsize i = 0; i < G_N_ELEMENTS(map); i++)
        if (byte >= map[i].from && byte <= map[i].to &&
            strcmp(name, map[i].name) == 0)
            return map[i].cp;
    g_autofree char *codec = ns_html_iconv_name(name);
    g_autofree char *utf8 = g_convert((const char *)&byte, 1, "UTF-8", codec,
                                      NULL, NULL, NULL);
    if (utf8 && *utf8) return g_utf8_get_char(utf8);
    return byte < 0xA0 ? byte : 0;
}

static gboolean
text_decode_single_byte(const char *name, const guint8 *data, gsize len,
                        gboolean fatal, GByteArray *out)
{
    gunichar high[128];
    guint8 known[128] = { 0 };
    for (gsize i = 0; i < len; i++) {
        gunichar cp = data[i];
        if (cp >= 0x80) {
            guint at = cp - 0x80;
            if (!known[at]) {
                high[at] = single_byte_code_point(name, data[i]);
                known[at] = 1;
            }
            cp = high[at];
            if (!cp && fatal) return FALSE;
            if (!cp) cp = 0xFFFD;
        }
        char utf8[6];
        g_byte_array_append(out, (const guint8 *)utf8,
                            (guint)g_unichar_to_utf8(cp, utf8));
    }
    return TRUE;
}

static gunichar
jis_pair_code_point(GIConv shift_jis, guint8 lead, guint8 trail)
{
    guint row = lead - 0x21u, cell = trail - 0x21u;
    char pair[2] = {
        (char)(row / 2 + (row < 62 ? 0x81 : 0xC1)),
        (char)(row % 2 ? cell + 0x9F : cell + (cell < 63 ? 0x40 : 0x41)),
    };
    char utf8[8];
    char *in = pair, *to = utf8;
    gsize in_left = sizeof pair, to_left = sizeof utf8;
    g_iconv(shift_jis, NULL, NULL, NULL, NULL);
    if (g_iconv(shift_jis, &in, &in_left, &to, &to_left) == (gsize)-1 ||
        to == utf8)
        return 0xFFFD;
    return g_utf8_get_char(utf8);
}

static char
iso2022jp_escape_set(const guint8 *at, gsize left)
{
    if (left < 3 || at[0] != 0x1B) return 0;
    if (at[1] == '$' && (at[2] == '@' || at[2] == 'B')) return '$';
    return at[1] == '(' && (at[2] == 'B' || at[2] == 'J' || at[2] == 'I')
        ? (char)at[2] : 0;
}

static guint
iso2022jp_next(GIConv shift_jis, char set, const guint8 *at, gsize left,
               gunichar *cp)
{
    guint8 b = at[0];
    *cp = 0xFFFD;
    if (b == 0x1B) return 1;
    if (set == '$') {
        if (b < 0x21 || b > 0x7E || left < 2 || at[1] == 0x1B) return 1;
        if (at[1] >= 0x21 && at[1] <= 0x7E)
            *cp = jis_pair_code_point(shift_jis, b, at[1]);
        return 2;
    }
    if (set == 'I') {
        if (b >= 0x21 && b <= 0x5F) *cp = 0xFF61 + b - 0x21;
    } else if (b < 0x80 && b != 0x0E && b != 0x0F) {
        *cp = set == 'J' && b == 0x5C ? 0xA5
            : set == 'J' && b == 0x7E ? 0x203E : b;
    }
    return 1;
}

static gboolean
text_decode_iso2022jp(GByteArray *buf, gboolean fatal, gboolean stream,
                      GByteArray *out)
{
    GIConv shift_jis = charset_open_decoder("Shift_JIS");
    if (shift_jis == (GIConv)-1) return FALSE;
    gboolean ok = TRUE;
    char set = 'B';
    guint escape = 0, at = 0;
    while (at < buf->len) {
        const guint8 *next = buf->data + at;
        guint left = buf->len - at;
        if (stream && left < (next[0] == 0x1B ? 3u : set == '$' ? 2u : 1u))
            break;
        char new_set = iso2022jp_escape_set(next, left);
        if (new_set) {
            set = new_set;
            escape = at;
            at += 3;
            continue;
        }
        gunichar cp;
        at += iso2022jp_next(shift_jis, set, next, left, &cp);
        if (cp == 0xFFFD) ok = FALSE;
        if (!ok && fatal) break;
        char utf8[6];
        g_byte_array_append(out, (const guint8 *)utf8,
                            (guint)g_unichar_to_utf8(cp, utf8));
    }
    g_iconv_close(shift_jis);
    if (set == 'B') {
        g_byte_array_remove_range(buf, 0, at);
    } else {
        g_byte_array_remove_range(buf, escape + 3, at - escape - 3);
        g_byte_array_remove_range(buf, 0, escape);
    }
    return ok || !fatal;
}

static gboolean
is_lead_byte(const char *name, guint8 b)
{
    if (strcmp(name, "Shift_JIS") == 0)
        return (b >= 0x81 && b <= 0x9F) || (b >= 0xE0 && b <= 0xFC);
    if (strcmp(name, "EUC-JP") == 0)
        return b == 0x8E || b == 0x8F || (b >= 0xA1 && b <= 0xFE);
    return b >= 0x81 && b <= 0xFE;
}

static gsize
text_decode_error(const char *name, const guint8 *at, gsize left,
                  GByteArray *out, gboolean *ok)
{
    const char *lone = at[0] != 0x80 ? NULL
        : strcmp(name, "Shift_JIS") == 0 ? "\xc2\x80"
        : g_ascii_strncasecmp(name, "GB", 2) == 0 ? "\xe2\x82\xac" : NULL;
    if (!lone) *ok = FALSE;
    const char *text = lone ? lone : "\xef\xbf\xbd";
    g_byte_array_append(out, (const guint8 *)text, (guint)strlen(text));
    return left > 1 && at[1] >= 0x80 && is_lead_byte(name, at[0]) ? 2 : 1;
}

static gboolean
text_decode_multi_byte(const char *name, GByteArray *buf, gboolean fatal,
                       gboolean stream, GByteArray *out)
{
    GIConv cd = charset_open_decoder(name);
    if (cd == (GIConv)-1) return FALSE;
    char *in = (char *)buf->data;
    gsize in_left = buf->len;
    gboolean one_by_one = strcmp(name, "Shift_JIS") == 0;
    gboolean ok = TRUE;
    char chunk[4096];
    while ((ok || !fatal) && in_left > 0) {
        char *to = chunk;
        gsize to_left = sizeof chunk;
        gsize unit = !one_by_one ? in_left
            : in_left > 1 && is_lead_byte(name, (guint8)*in) ? 2 : 1;
        gsize unit_left = unit;
        gsize converted = g_iconv(cd, &in, &unit_left, &to, &to_left);
        int reason = errno;
        in_left -= unit - unit_left;
        g_byte_array_append(out, (const guint8 *)chunk, (guint)(to - chunk));
        if (converted != (gsize)-1 || reason == E2BIG) continue;
        if (one_by_one && !is_lead_byte(name, (guint8)*in)) reason = EILSEQ;
        if (stream && (reason == EINVAL ||
                       (in_left == 1 && is_lead_byte(name, (guint8)*in))))
            break;
        gsize skip = text_decode_error(name, (const guint8 *)in, in_left, out,
                                       &ok);
        if (reason != EILSEQ) skip = in_left;
        in += skip;
        in_left -= skip;
    }
    char *to = chunk;
    gsize to_left = sizeof chunk;
    if (g_iconv(cd, NULL, NULL, &to, &to_left) != (gsize)-1)
        g_byte_array_append(out, (const guint8 *)chunk, (guint)(to - chunk));
    g_iconv_close(cd);
    g_byte_array_remove_range(buf, 0, buf->len - (guint)in_left);
    return ok || !fatal;
}

gboolean
ns_html_text_decode(const char *label, GByteArray *buf, gboolean fatal,
                    gboolean stream, GByteArray *out)
{
    static const char *const multi_byte[] = {
        "Big5", "EUC-JP", "EUC-KR", "GBK", "gb18030", "Shift_JIS", NULL,
    };
    const char *name = ns_html_encoding_for_label_utf16(label);
    if (!name) name = "windows-1252";
    if (strcmp(name, "ISO-2022-JP") == 0)
        return text_decode_iso2022jp(buf, fatal, stream, out);
    if (g_strv_contains(multi_byte, name))
        return text_decode_multi_byte(name, buf, fatal, stream, out);
    gboolean ok = text_decode_single_byte(name, buf->data, buf->len, fatal, out);
    g_byte_array_set_size(buf, 0);
    return ok;
}

static gboolean
html_content_type_starts(const char *content_type, const char *prefix)
{
    return content_type && prefix &&
        g_ascii_strncasecmp(content_type, prefix, strlen(prefix)) == 0;
}

static gboolean
html_content_type_is_plain_html(const char *content_type)
{
    if (!html_content_type_starts(content_type, "text/html")) return FALSE;
    char next = content_type[9];
    return next == '\0' || next == ';' || g_ascii_isspace(next);
}

#define NS_HTML_LOAD_PRESCAN 1024

typedef enum {
    NS_HTML_LOAD_UNDECIDED,
    NS_HTML_LOAD_STREAMING,
    NS_HTML_LOAD_OFF,
} ns_html_load_state;

struct ns_html_load {
    ns_html_load_state state;
    gboolean        scripting;
    char           *url;
    char           *content_type;
    GByteArray     *prescan;
    ns_html_stream *stream;
    guint8          carry[4];
    gsize           carry_len;
    gsize           seen;
};

static gboolean
html_load_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0)
        enabled = g_strcmp0(g_getenv("NS_HTML_STREAM_LOAD"), "0") != 0;
    return enabled;
}

ns_html_load *
ns_html_load_new(gboolean scripting)
{
    if (!html_load_enabled()) return NULL;
    ns_html_load *load = g_new0(ns_html_load, 1);
    load->scripting = scripting;
    return load;
}

static void
html_load_stop(ns_html_load *load)
{
    load->state = NS_HTML_LOAD_OFF;
    load->carry_len = 0;
    g_clear_pointer(&load->stream, ns_html_stream_cancel);
    g_clear_pointer(&load->prescan, g_byte_array_unref);
}

static void
html_load_restart(ns_html_load *load, const char *url, const char *raw_headers)
{
    html_load_stop(load);
    g_free(load->url);
    g_free(load->content_type);
    load->url = g_strdup(url ? url : "");
    load->content_type = ns_net_raw_header_values(raw_headers, "Content-Type");
    load->seen = 0;
    load->state = html_content_type_is_plain_html(load->content_type)
        ? NS_HTML_LOAD_UNDECIDED : NS_HTML_LOAD_OFF;
    if (load->state == NS_HTML_LOAD_UNDECIDED)
        load->prescan = g_byte_array_new();
}

static void
html_load_feed(ns_html_load *load, const guint8 *data, gsize len)
{
    g_autofree guint8 *joined = NULL;
    if (load->carry_len > 0) {
        joined = g_malloc(load->carry_len + len);
        memcpy(joined, load->carry, load->carry_len);
        memcpy(joined + load->carry_len, data, len);
        data = joined;
        len += load->carry_len;
        load->carry_len = 0;
    }
    gsize valid = utf8_valid_span((const char *)data, len);
    gsize rest = len - valid;
    if (rest > 0) {
        gboolean incomplete = rest < sizeof load->carry &&
            g_utf8_get_char_validated((const char *)data + valid,
                                      (gssize)rest) == (gunichar)-2;
        if (!incomplete) {
            html_load_stop(load);
            return;
        }
        memcpy(load->carry, data + valid, rest);
        load->carry_len = rest;
    }
    ns_html_stream_feed(load->stream, (const char *)data, valid);
}

static gboolean
html_load_declares_other_charset(const ns_html_load *load)
{
    char *label = charset_value_in(load->content_type,
                                   strlen(load->content_type));
    if (!label)
        label = charset_in_meta((const char *)load->prescan->data,
                                 MIN(load->prescan->len, NS_HTML_LOAD_PRESCAN));
    if (!label)
        label = charset_in_xml_declaration(
            (const char *)load->prescan->data,
            MIN(load->prescan->len, NS_HTML_LOAD_PRESCAN));
    if (!label) return FALSE;
    char *name = ns_html_iconv_name(label);
    gboolean other = g_ascii_strcasecmp(name, "UTF-8") != 0;
    g_free(label);
    g_free(name);
    return other;
}

static void
html_load_decide(ns_html_load *load)
{
    GByteArray *head = g_steal_pointer(&load->prescan);
    const guint8 *data = head->data;
    gsize len = head->len;
    gboolean utf8_bom = len >= 3 && memcmp(data, "\xef\xbb\xbf", 3) == 0;
    gboolean utf16_bom = len >= 2 && (memcmp(data, "\xff\xfe", 2) == 0 ||
                                      memcmp(data, "\xfe\xff", 2) == 0);
    load->prescan = head;
    gboolean other = utf16_bom ||
                     (!utf8_bom && html_load_declares_other_charset(load));
    load->prescan = NULL;
    if (other) {
        html_load_stop(load);
    } else {
        load->state = NS_HTML_LOAD_STREAMING;
        load->stream = ns_html_stream_new(load->scripting);
        gsize skip = utf8_bom ? 3 : 0;
        html_load_feed(load, data + skip, len - skip);
    }
    g_byte_array_unref(head);
}

void
ns_html_load_chunk(ns_html_load *load, const char *url,
                   const char *raw_headers, const guint8 *data, gsize len)
{
    if (!load) return;
    if (!load->url || g_strcmp0(load->url, url ? url : "") != 0)
        html_load_restart(load, url, raw_headers);
    load->seen += len;
    if (load->state == NS_HTML_LOAD_UNDECIDED) {
        g_byte_array_append(load->prescan, data, (guint)len);
        if (load->prescan->len >= NS_HTML_LOAD_PRESCAN)
            html_load_decide(load);
    } else if (load->state == NS_HTML_LOAD_STREAMING) {
        html_load_feed(load, data, len);
    }
}

void
ns_html_load_finish(ns_html_load *load, ns_response *resp)
{
    if (!load) return;
    gboolean whole = resp && !resp->error && resp->body &&
                     resp->status >= 200 && resp->status < 300 &&
                     load->seen == resp->body->len &&
                     html_content_type_is_plain_html(resp->content_type) &&
                     g_strcmp0(load->content_type, resp->content_type) == 0;
    if (whole && load->state == NS_HTML_LOAD_UNDECIDED)
        html_load_decide(load);
    if (whole && load->state == NS_HTML_LOAD_STREAMING &&
        load->carry_len == 0) {
        resp->document = ns_html_stream_finish(g_steal_pointer(&load->stream));
        resp->document_bytes = resp->body->len;
        resp->document_free = (GDestroyNotify)ns_node_free;
    }
    html_load_stop(load);
    g_free(load->url);
    g_free(load->content_type);
    g_free(load);
}

ns_node *
ns_html_take_loaded_document(ns_response *resp, gboolean scripting)
{
    if (!resp || !resp->document) return NULL;
    ns_node *doc = g_steal_pointer(&resp->document);
    gboolean parsed_with_scripting =
        !(doc->flags & NS_NODE_SCRIPTING_DISABLED);
    if (resp->body && resp->body->len == resp->document_bytes &&
        html_content_type_is_plain_html(resp->content_type) &&
        parsed_with_scripting == !!scripting)
        return doc;
    ns_node_free(doc);
    return NULL;
}

static gboolean
html_content_type_is_html(const char *content_type)
{
    return html_content_type_starts(content_type, "text/html") ||
           html_content_type_starts(content_type, "application/xhtml");
}

static gboolean
html_content_type_is_json(const char *content_type)
{
    return html_content_type_starts(content_type, "application/json") ||
           html_content_type_starts(content_type, "text/json") ||
           (content_type && strstr(content_type, "+json") != NULL);
}

static gboolean
html_content_type_is_xml(const char *content_type)
{
    if (!content_type) return FALSE;
    if (strstr(content_type, "xhtml") || strstr(content_type, "svg"))
        return FALSE;
    return html_content_type_starts(content_type, "text/xml") ||
           html_content_type_starts(content_type, "application/xml") ||
           strstr(content_type, "+xml") != NULL;
}

static gboolean
html_content_type_is_pdf(const char *content_type)
{
    return html_content_type_starts(content_type, "application/pdf") ||
           html_content_type_starts(content_type, "application/x-pdf");
}

static char *
html_text_document(const char *url, const char *text)
{
    char *esc_url = ns_html_escape_text(url && *url ? url : "text file");
    char *esc_text = ns_html_escape_text(text ? text : "");
    char *html = g_strconcat(
        "<!doctype html><html><head><meta charset=\"utf-8\"><title>",
        esc_url,
        "</title><style>"
        "body{margin:0;background:#fff;color:#111}"
        "pre{margin:0;padding:12px;font:13px/1.45 ui-monospace,"
        "\"SF Mono\",Menlo,Consolas,monospace;white-space:pre-wrap;"
        "overflow-wrap:anywhere}"
        "</style></head><body><pre>",
        esc_text,
        "</pre></body></html>",
        NULL);
    g_free(esc_url);
    g_free(esc_text);
    return html;
}

static gboolean
html_xml_root_is_renderable(const char *xml, gsize len)
{
    char *root_ns = NULL;
    gboolean ok = xml && ns_xml_well_formed(xml, (gssize)len, &root_ns) && root_ns &&
        (strcmp(root_ns, "http://www.w3.org/1999/xhtml") == 0 ||
         strcmp(root_ns, "http://www.w3.org/2000/svg") == 0);
    g_free(root_ns);
    return ok;
}

void
ns_html_prepare_document_response(ns_response *resp)
{
    if (!resp || !resp->body || !resp->content_type)
        return;
    const char *final_url = resp->final_url ? resp->final_url : "";
    char *html = NULL;
    if (html_content_type_starts(resp->content_type, "image/")) {
        if (ns_mime_xml_essence(resp->content_type)) {
            gsize svg_len = 0;
            g_autofree char *svg = ns_html_decode_body_len(
                (const char *)resp->body->data, resp->body->len,
                resp->content_type, NULL, &svg_len);
            if (html_xml_root_is_renderable(svg, svg_len)) return;
        }
        html = ns_html_image_document(final_url);
    } else if (html_content_type_is_pdf(resp->content_type)) {
        g_free(resp->csp_header);
        html = ns_pdf_document_html(resp->body->data, resp->body->len,
                                    final_url, &resp->csp_header);
    } else if (html_content_type_is_json(resp->content_type)) {
        char *decoded = ns_html_decode_body_full((const char *)resp->body->data,
                                                 resp->body->len,
                                                 resp->content_type, NULL);
        html = ns_html_json_document(final_url, decoded,
                                     decoded ? strlen(decoded) : 0);
        if (!html) html = html_text_document(final_url, decoded);
        g_free(decoded);
    } else if (html_content_type_is_xml(resp->content_type)) {
        gsize decoded_len = 0;
        char *decoded = ns_html_decode_body_len((const char *)resp->body->data,
                                                resp->body->len,
                                                resp->content_type, NULL,
                                                &decoded_len);
        if (html_xml_root_is_renderable(decoded, decoded_len)) {
            g_free(decoded);
            return;
        }
        html = ns_html_xml_document(final_url, decoded,
                                    decoded ? strlen(decoded) : 0);
        if (!html) html = html_text_document(final_url, decoded);
        g_free(decoded);
    } else if (html_content_type_starts(resp->content_type, "text/") &&
               !html_content_type_is_html(resp->content_type)) {
        char *decoded = ns_html_decode_body_full((const char *)resp->body->data,
                                                 resp->body->len,
                                                 resp->content_type, NULL);
        html = html_text_document(final_url, decoded);
        g_free(decoded);
    }
    if (!html)
        return;
    g_byte_array_set_size(resp->body, 0);
    g_byte_array_append(resp->body, (const guint8 *)html, strlen(html));
    g_free(html);
    g_free(resp->content_type);
    resp->content_type = g_strdup("text/html; charset=utf-8");
}
