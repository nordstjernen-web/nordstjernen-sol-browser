/* Nordstjernen — decoded-image texture abstraction.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#include "texture.h"

#include <string.h>

struct ns_texture {
    gint           ref_count;
    int            width;
    int            height;
    gsize          stride;
    GBytes        *bytes;
    void          *user_data;
    GDestroyNotify user_data_destroy;
};

ns_texture *
ns_texture_new(int width, int height, ns_texture_format format,
               GBytes *bytes, gsize stride)
{
    (void)format;
    if (width <= 0 || height <= 0 || !bytes) return NULL;

    gsize src_len = 0;
    const guchar *src = g_bytes_get_data(bytes, &src_len);
    if (stride > G_MAXSIZE / (gsize)height) return NULL;
    gsize needed = stride * (gsize)height;
    if (!src || src_len < needed) return NULL;

    ns_texture *t = g_new0(ns_texture, 1);
    t->ref_count = 1;
    t->width = width;
    t->height = height;
    t->stride = stride;
    t->bytes = g_bytes_ref(bytes);
    return t;
}

ns_texture *
ns_texture_ref(ns_texture *texture)
{
    if (texture) g_atomic_int_inc(&texture->ref_count);
    return texture;
}

void
ns_texture_unref(ns_texture *texture)
{
    if (texture && g_atomic_int_dec_and_test(&texture->ref_count)) {
        if (texture->user_data_destroy && texture->user_data)
            texture->user_data_destroy(texture->user_data);
        g_bytes_unref(texture->bytes);
        g_free(texture);
    }
}

void
ns_texture_clear(ns_texture **texture)
{
    if (texture && *texture) {
        ns_texture_unref(*texture);
        *texture = NULL;
    }
}

int
ns_texture_get_width(ns_texture *texture)
{
    return texture ? texture->width : 0;
}

int
ns_texture_get_height(ns_texture *texture)
{
    return texture ? texture->height : 0;
}

GBytes *
ns_texture_ref_bytes(ns_texture *texture, gsize *stride)
{
    *stride = texture->stride;
    return g_bytes_ref(texture->bytes);
}

void
ns_texture_download(ns_texture *texture, guchar *dst, gsize dst_stride)
{
    if (!texture || !dst) return;
    gsize row = (gsize)texture->width * 4;
    if (row > dst_stride) row = dst_stride;
    if (row > texture->stride) row = texture->stride;
    const guchar *bgra = g_bytes_get_data(texture->bytes, NULL);
    for (int y = 0; y < texture->height; y++)
        memcpy(dst + (gsize)y * dst_stride,
               bgra + (gsize)y * texture->stride, row);
}

void *
ns_texture_get_user_data(ns_texture *texture)
{
    return texture ? texture->user_data : NULL;
}

void
ns_texture_set_user_data(ns_texture *texture, void *data,
                         GDestroyNotify destroy)
{
    if (!texture) {
        if (destroy && data) destroy(data);
        return;
    }
    if (texture->user_data_destroy && texture->user_data &&
        texture->user_data != data)
        texture->user_data_destroy(texture->user_data);
    texture->user_data = data;
    texture->user_data_destroy = destroy;
}
