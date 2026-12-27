/* Nordstjernen — read files out of packed extensions (.zip, .xpi, .crx) in place.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#include "ext_archive.h"

#include <string.h>

#include <gio/gio.h>

#define ARCHIVE_MAX_ENTRY (64u * 1024u * 1024u)

typedef struct {
    guint16 method;
    guint32 compressed;
    guint32 size;
    guint32 local_offset;
} archive_entry;

struct ns_ext_archive {
    GMappedFile  *map;
    const guint8 *zip;
    gsize         zip_len;
    GHashTable   *entries;
};

static guint16
rd16(const guint8 *p)
{
    return (guint16)(p[0] | (p[1] << 8));
}

static guint32
rd32(const guint8 *p)
{
    return (guint32)p[0] | ((guint32)p[1] << 8) | ((guint32)p[2] << 16) |
           ((guint32)p[3] << 24);
}

gboolean
ns_ext_archive_is_package(const char *path)
{
    if (!path) return FALSE;
    g_autofree char *low = g_ascii_strdown(path, -1);
    return g_str_has_suffix(low, ".zip") || g_str_has_suffix(low, ".xpi") ||
           g_str_has_suffix(low, ".crx");
}

static gboolean
archive_locate_zip(ns_ext_archive *a, const guint8 *data, gsize len)
{
    gsize start = 0;
    if (len >= 16 && memcmp(data, "Cr24", 4) == 0) {
        guint32 version = rd32(data + 4);
        guint64 skip;
        if (version == 3)
            skip = 12 + (guint64)rd32(data + 8);
        else if (version == 2)
            skip = 16 + (guint64)rd32(data + 8) + (guint64)rd32(data + 12);
        else
            return FALSE;
        if (skip >= len) return FALSE;
        start = (gsize)skip;
    }
    a->zip = data + start;
    a->zip_len = len - start;
    return a->zip_len >= 22;
}

static gboolean
archive_name_ok(const char *name)
{
    if (!*name || name[0] == '/' || strchr(name, '\\')) return FALSE;
    gchar **parts = g_strsplit(name, "/", -1);
    gboolean ok = TRUE;
    for (gchar **p = parts; *p && ok; p++)
        ok = strcmp(*p, "..") != 0;
    g_strfreev(parts);
    return ok;
}

static gboolean
archive_index(ns_ext_archive *a)
{
    const guint8 *z = a->zip;
    gsize len = a->zip_len;
    gsize floor = len > 22 + 65535 ? len - 22 - 65535 : 0;
    gssize eocd = -1;
    for (gsize i = len - 22 + 1; i-- > floor; ) {
        if (rd32(z + i) == 0x06054b50u) { eocd = (gssize)i; break; }
    }
    if (eocd < 0) return FALSE;
    guint16 count = rd16(z + eocd + 10);
    guint32 cd_size = rd32(z + eocd + 12);
    guint32 cd_offset = rd32(z + eocd + 16);
    if ((guint64)cd_offset + cd_size > (guint64)eocd) return FALSE;
    a->entries = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    gsize p = cd_offset;
    gsize end = (gsize)cd_offset + cd_size;
    for (guint i = 0; i < count; i++) {
        if (p + 46 > end || rd32(z + p) != 0x02014b50u) return FALSE;
        guint16 flags = rd16(z + p + 8);
        guint16 name_len = rd16(z + p + 28);
        gsize next = p + 46 + name_len + rd16(z + p + 30) + rd16(z + p + 32);
        if (next < p || next > end) return FALSE;
        archive_entry *e = g_new0(archive_entry, 1);
        e->method = rd16(z + p + 10);
        e->compressed = rd32(z + p + 20);
        e->size = rd32(z + p + 24);
        e->local_offset = rd32(z + p + 42);
        char *name = g_strndup((const char *)z + p + 46, name_len);
        gboolean usable = !(flags & 1u) && (e->method == 0 || e->method == 8) &&
                          e->size <= ARCHIVE_MAX_ENTRY &&
                          !memchr(z + p + 46, '\0', name_len) &&
                          g_utf8_validate(name, -1, NULL) && archive_name_ok(name) &&
                          !g_str_has_suffix(name, "/");
        if (usable) {
            g_hash_table_replace(a->entries, name, e);
        } else {
            g_free(name);
            g_free(e);
        }
        p = next;
    }
    return TRUE;
}

ns_ext_archive *
ns_ext_archive_open(const char *path)
{
    GMappedFile *map = g_mapped_file_new(path, FALSE, NULL);
    if (!map) return NULL;
    ns_ext_archive *a = g_new0(ns_ext_archive, 1);
    a->map = map;
    const guint8 *data = (const guint8 *)g_mapped_file_get_contents(map);
    gsize len = g_mapped_file_get_length(map);
    if (!data || !archive_locate_zip(a, data, len) || !archive_index(a)) {
        ns_ext_archive_free(a);
        return NULL;
    }
    return a;
}

void
ns_ext_archive_free(ns_ext_archive *a)
{
    if (!a) return;
    if (a->entries) g_hash_table_destroy(a->entries);
    if (a->map) g_mapped_file_unref(a->map);
    g_free(a);
}

static GBytes *
archive_inflate(const guint8 *src, gsize src_len, gsize size)
{
    GZlibDecompressor *dec = g_zlib_decompressor_new(G_ZLIB_COMPRESSOR_FORMAT_RAW);
    guint8 *out = g_try_malloc(size + 1);
    if (!out) {
        g_object_unref(dec);
        return NULL;
    }
    gsize in_done = 0, out_done = 0;
    gboolean ok = FALSE;
    for (;;) {
        gsize r = 0, w = 0;
        GError *err = NULL;
        GConverterResult res = g_converter_convert(
            G_CONVERTER(dec), src + in_done, src_len - in_done,
            out + out_done, size + 1 - out_done, G_CONVERTER_INPUT_AT_END,
            &r, &w, &err);
        in_done += r;
        out_done += w;
        if (res == G_CONVERTER_ERROR) {
            g_error_free(err);
            break;
        }
        if (res == G_CONVERTER_FINISHED) {
            ok = out_done == size;
            break;
        }
        if (out_done > size || (r == 0 && w == 0)) break;
    }
    g_object_unref(dec);
    if (!ok) {
        g_free(out);
        return NULL;
    }
    return g_bytes_new_take(out, size);
}

GBytes *
ns_ext_archive_read(ns_ext_archive *a, const char *name)
{
    if (!a || !name) return NULL;
    while (*name == '/') name++;
    if (g_str_has_prefix(name, "./")) name += 2;
    const archive_entry *e = g_hash_table_lookup(a->entries, name);
    if (!e) return NULL;
    gsize off = e->local_offset;
    if ((guint64)off + 30 > a->zip_len || rd32(a->zip + off) != 0x04034b50u)
        return NULL;
    guint64 data = (guint64)off + 30 + rd16(a->zip + off + 26) +
                   rd16(a->zip + off + 28);
    if (data + e->compressed > a->zip_len) return NULL;
    const guint8 *src = a->zip + data;
    if (e->method == 0) {
        if (e->compressed != e->size) return NULL;
        return g_bytes_new(src, e->size);
    }
    return archive_inflate(src, e->compressed, e->size);
}
