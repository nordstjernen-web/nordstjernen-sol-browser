/* Nordstjernen — IndexedDB key order over the JSON encoding that polyfills.js encodeKey() writes.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#include "idb_key.h"

#include <math.h>
#include <string.h>

typedef enum {
    NS_IDB_KEY_INVALID,
    NS_IDB_KEY_ARRAY_END,
    NS_IDB_KEY_NUMBER,
    NS_IDB_KEY_DATE,
    NS_IDB_KEY_STRING,
    NS_IDB_KEY_BINARY,
    NS_IDB_KEY_ARRAY,
} ns_idb_key_type;

typedef struct {
    const char *p;
    const char *end;
    gunichar2   low_surrogate;
} ns_idb_key_cursor;

static int
three_way(double a, double b)
{
    return (a > b) - (a < b);
}

static gboolean
skip_literal(ns_idb_key_cursor *c, const char *literal)
{
    gsize len = strlen(literal);
    if ((gsize)(c->end - c->p) < len || memcmp(c->p, literal, len) != 0)
        return FALSE;
    c->p += len;
    return TRUE;
}

static ns_idb_key_type
next_type(ns_idb_key_cursor *c)
{
    if (skip_literal(c, "]}")) return NS_IDB_KEY_ARRAY_END;
    skip_literal(c, ",");
    if (skip_literal(c, "{\"t\":\"n\",\"v\":"))   return NS_IDB_KEY_NUMBER;
    if (skip_literal(c, "{\"t\":\"d\",\"v\":"))   return NS_IDB_KEY_DATE;
    if (skip_literal(c, "{\"t\":\"s\",\"v\":\"")) return NS_IDB_KEY_STRING;
    if (skip_literal(c, "{\"t\":\"b\",\"v\":["))  return NS_IDB_KEY_BINARY;
    if (skip_literal(c, "{\"t\":\"a\",\"v\":["))  return NS_IDB_KEY_ARRAY;
    return NS_IDB_KEY_INVALID;
}

static double
read_number(ns_idb_key_cursor *c)
{
    char text[40];
    gsize len = 0;
    while (c->p < c->end && *c->p != ',' && *c->p != '}' && *c->p != ']') {
        if (len < sizeof(text) - 1) text[len++] = *c->p;
        c->p++;
    }
    text[len] = '\0';
    double value = g_ascii_strtod(text, NULL);
    if (skip_literal(c, ",\"inf\":1")) value = INFINITY;
    else if (skip_literal(c, ",\"inf\":-1")) value = -INFINITY;
    skip_literal(c, "}");
    return value;
}

static int
read_escape(ns_idb_key_cursor *c)
{
    if (c->p >= c->end) return -1;
    char e = *c->p++;
    switch (e) {
    case 'b': return '\b';
    case 'f': return '\f';
    case 'n': return '\n';
    case 'r': return '\r';
    case 't': return '\t';
    case 'u': break;
    default:  return (guchar)e;
    }
    int unit = 0;
    for (int i = 0; i < 4; i++) {
        int digit = c->p < c->end ? g_ascii_xdigit_value(*c->p) : -1;
        if (digit < 0) return -1;
        unit = unit * 16 + digit;
        c->p++;
    }
    return unit;
}

static int
next_utf16_unit(ns_idb_key_cursor *c)
{
    if (c->low_surrogate) {
        int unit = c->low_surrogate;
        c->low_surrogate = 0;
        return unit;
    }
    if (c->p >= c->end) return -1;
    if (*c->p == '"') {
        c->p++;
        skip_literal(c, "}");
        return -1;
    }
    if (*c->p == '\\') {
        c->p++;
        return read_escape(c);
    }
    if ((guchar)*c->p < 0x80) return *c->p++;
    gunichar ch = g_utf8_get_char_validated(c->p, c->end - c->p);
    if (ch == (gunichar)-1 || ch == (gunichar)-2) return (guchar)*c->p++;
    c->p = g_utf8_next_char(c->p);
    if (ch < 0x10000) return (int)ch;
    c->low_surrogate = (gunichar2)(0xDC00 + ((ch - 0x10000) & 0x3FF));
    return (int)(0xD800 + ((ch - 0x10000) >> 10));
}

static int
compare_strings(ns_idb_key_cursor *a, ns_idb_key_cursor *b)
{
    for (;;) {
        int ua = next_utf16_unit(a);
        int ub = next_utf16_unit(b);
        if (ua != ub) return ua < ub ? -1 : 1;
        if (ua < 0) return 0;
    }
}

static int
next_byte(ns_idb_key_cursor *c)
{
    if (skip_literal(c, "]}")) return -1;
    skip_literal(c, ",");
    if (c->p >= c->end || !g_ascii_isdigit(*c->p)) return -1;
    int value = 0;
    for (; c->p < c->end && g_ascii_isdigit(*c->p); c->p++)
        value = MIN(value * 10 + (*c->p - '0'), 255);
    return value;
}

static int
compare_binary(ns_idb_key_cursor *a, ns_idb_key_cursor *b)
{
    for (;;) {
        int ba = next_byte(a);
        int bb = next_byte(b);
        if (ba != bb) return ba < bb ? -1 : 1;
        if (ba < 0) return 0;
    }
}

static int
compare_bytes(const void *a, int a_len, const void *b, int b_len)
{
    int order = memcmp(a, b, (gsize)MIN(a_len, b_len));
    return order ? order : (a_len > b_len) - (a_len < b_len);
}

static int
collate_keys(void *user_data, int a_len, const void *a, int b_len, const void *b)
{
    (void)user_data;
    if (a_len == b_len && memcmp(a, b, (gsize)a_len) == 0) return 0;
    ns_idb_key_cursor ca = { a, (const char *)a + a_len, 0 };
    ns_idb_key_cursor cb = { b, (const char *)b + b_len, 0 };
    guint depth = 0;
    do {
        ns_idb_key_type ta = next_type(&ca);
        ns_idb_key_type tb = next_type(&cb);
        if (ta != tb) return ta < tb ? -1 : 1;
        int order = 0;
        switch (ta) {
        case NS_IDB_KEY_INVALID:
            return compare_bytes(a, a_len, b, b_len);
        case NS_IDB_KEY_ARRAY_END:
            if (depth == 0) return compare_bytes(a, a_len, b, b_len);
            depth--;
            break;
        case NS_IDB_KEY_NUMBER:
        case NS_IDB_KEY_DATE:
            order = three_way(read_number(&ca), read_number(&cb));
            break;
        case NS_IDB_KEY_STRING:
            order = compare_strings(&ca, &cb);
            break;
        case NS_IDB_KEY_BINARY:
            order = compare_binary(&ca, &cb);
            break;
        case NS_IDB_KEY_ARRAY:
            depth++;
            break;
        }
        if (order) return order;
    } while (depth > 0);
    return compare_bytes(a, a_len, b, b_len);
}

gboolean
ns_idb_key_register_collation(sqlite3 *db)
{
    return sqlite3_create_collation_v2(db, "ns_idb_key", SQLITE_UTF8, NULL,
                                       collate_keys, NULL) == SQLITE_OK;
}
