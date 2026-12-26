/* Nordstjernen — decoded-image texture abstraction.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#include "texture.h"

#include <math.h>
#include <string.h>

struct ns_texture {
    gint           ref_count;
    int            width;
    int            height;
    gsize          stride;
    GBytes        *bytes;
    ns_nv12        nv12;
    GBytes        *converted;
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
ns_texture_new_nv12(int width, int height, GBytes *bytes, const ns_nv12 *layout)
{
    if (width <= 0 || height <= 0 || width % 2 || height % 2 || !bytes ||
        (layout->matrix != NS_YUV_BT709 && layout->matrix != NS_YUV_BT601 &&
         layout->matrix != NS_YUV_BT2020))
        return NULL;
    gsize rows = (gsize)height;
    if (layout->stride < (gsize)width || layout->chroma_stride < (gsize)width ||
        layout->stride > G_MAXSIZE / rows ||
        layout->chroma_stride > G_MAXSIZE / rows ||
        layout->chroma_offset < layout->stride * rows)
        return NULL;
    gsize chroma = layout->chroma_stride * (rows / 2);
    gsize len = g_bytes_get_size(bytes);
    if (len < chroma || len - chroma < layout->chroma_offset) return NULL;

    ns_texture *t = g_new0(ns_texture, 1);
    t->ref_count = 1;
    t->width = width;
    t->height = height;
    t->stride = (gsize)width * 4;
    t->bytes = g_bytes_ref(bytes);
    t->nv12 = *layout;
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
        if (texture->converted) g_bytes_unref(texture->converted);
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

const ns_nv12 *
ns_texture_nv12(ns_texture *texture)
{
    return texture && texture->nv12.stride ? &texture->nv12 : NULL;
}

gsize
ns_texture_packed_size(ns_texture *texture)
{
    if (!texture) return 0;
    gsize pixels = (gsize)texture->width * (gsize)texture->height;
    return ns_texture_nv12(texture) ? pixels / 2 * 3 : pixels * 4;
}

GBytes *
ns_texture_ref_planes(ns_texture *texture)
{
    return ns_texture_nv12(texture) ? g_bytes_ref(texture->bytes) : NULL;
}

void
ns_texture_copy_nv12(ns_texture *texture, guchar *dst)
{
    const ns_nv12 *p = ns_texture_nv12(texture);
    if (!p || !dst) return;
    const guchar *src = g_bytes_get_data(texture->bytes, NULL);
    gsize row = (gsize)texture->width;
    for (int y = 0; y < texture->height; y++, dst += row)
        memcpy(dst, src + (gsize)y * p->stride, row);
    for (int y = 0; y < texture->height / 2; y++, dst += row)
        memcpy(dst, src + p->chroma_offset + (gsize)y * p->chroma_stride, row);
}

typedef struct yuv_factors {
    gint16 luma, luma_floor;
    gint16 red_v, green_u, green_v, blue_u;
} yuv_factors;

#define YUV_BLOCK 64
#define YUV_LUMA_SHIFT 7
#define YUV_CHROMA_SHIFT 8
#define YUV_FRACTION 5

static gint16
yuv_factor(double factor, int shift)
{
    return (gint16)lrint(factor * (1 << (16 + YUV_FRACTION - shift)));
}

static yuv_factors
yuv_factors_for(const ns_nv12 *p)
{
    double kr = p->matrix == NS_YUV_BT601 ? 0.299
              : p->matrix == NS_YUV_BT2020 ? 0.2627 : 0.2126;
    double kb = p->matrix == NS_YUV_BT601 ? 0.114
              : p->matrix == NS_YUV_BT2020 ? 0.0593 : 0.0722;
    double kg = 1.0 - kr - kb;
    double luma = p->full_range ? 1.0 : 255.0 / 219.0;
    double chroma = p->full_range ? 1.0 : 255.0 / 224.0;
    return (yuv_factors){
        .luma = yuv_factor(luma, YUV_LUMA_SHIFT),
        .luma_floor = p->full_range ? 0 : 16,
        .red_v = yuv_factor(2.0 * (1.0 - kr) * chroma, YUV_CHROMA_SHIFT),
        .green_u = yuv_factor(-2.0 * kb * (1.0 - kb) / kg * chroma,
                              YUV_CHROMA_SHIFT),
        .green_v = yuv_factor(-2.0 * kr * (1.0 - kr) / kg * chroma,
                              YUV_CHROMA_SHIFT),
        .blue_u = yuv_factor(2.0 * (1.0 - kb) * chroma, YUV_CHROMA_SHIFT),
    };
}

static inline gint16
yuv_scale(gint16 value, gint16 factor)
{
    return (gint16)(((gint32)value * factor) >> 16);
}

static inline guchar
yuv_channel(gint16 value)
{
    value = (gint16)((value + (1 << (YUV_FRACTION - 1))) >> YUV_FRACTION);
    return (guchar)(value < 0 ? 0 : value > 255 ? 255 : value);
}

static inline void
yuv_block_chroma(gint16 *restrict red, gint16 *restrict green,
                 gint16 *restrict blue, const guchar *restrict chroma,
                 const yuv_factors *restrict f)
{
    for (int i = 0; i < YUV_BLOCK / 2; i++) {
        gint16 u = (gint16)((chroma[2 * i] - 128) * (1 << YUV_CHROMA_SHIFT));
        gint16 v = (gint16)((chroma[2 * i + 1] - 128) *
                            (1 << YUV_CHROMA_SHIFT));
        red[i] = yuv_scale(v, f->red_v);
        green[i] = (gint16)(yuv_scale(u, f->green_u) +
                            yuv_scale(v, f->green_v));
        blue[i] = yuv_scale(u, f->blue_u);
    }
}

static inline void
yuv_twice(gint16 *restrict dst, const gint16 *restrict src)
{
    for (int i = 0; i < YUV_BLOCK / 2; i++) {
        dst[2 * i] = src[i];
        dst[2 * i + 1] = src[i];
    }
}

static inline void
yuv_add_luma(guchar *restrict out, const gint16 *restrict luma,
             const gint16 *restrict chroma)
{
    for (int i = 0; i < YUV_BLOCK; i++)
        out[i] = yuv_channel((gint16)(luma[i] + chroma[i]));
}

static inline void
yuv_block_to_bgra(guchar *restrict dst, const guchar *restrict luma,
                  const guchar *restrict chroma, const yuv_factors *restrict f)
{
    gint16 half[3][YUV_BLOCK / 2], full[3][YUV_BLOCK], bright[YUV_BLOCK];
    guchar out[3][YUV_BLOCK];
    yuv_block_chroma(half[2], half[1], half[0], chroma, f);
    for (int i = 0; i < YUV_BLOCK; i++)
        bright[i] = yuv_scale((gint16)((luma[i] - f->luma_floor) *
                                       (1 << YUV_LUMA_SHIFT)), f->luma);
    for (int c = 0; c < 3; c++) {
        yuv_twice(full[c], half[c]);
        yuv_add_luma(out[c], bright, full[c]);
    }
    for (int i = 0; i < YUV_BLOCK; i++) {
        dst[4 * i] = out[0][i];
        dst[4 * i + 1] = out[1][i];
        dst[4 * i + 2] = out[2][i];
        dst[4 * i + 3] = 255;
    }
}

static void
yuv_row_to_bgra(guchar *dst, const guchar *luma, const guchar *chroma,
                int width, const yuv_factors *f)
{
    int x = 0;
    for (; x + YUV_BLOCK <= width; x += YUV_BLOCK)
        yuv_block_to_bgra(dst + 4 * x, luma + x, chroma + x, f);
    if (x == width) return;
    guchar last_luma[YUV_BLOCK] = { 0 }, last_chroma[YUV_BLOCK] = { 0 };
    guchar last[4 * YUV_BLOCK];
    memcpy(last_luma, luma + x, (gsize)(width - x));
    memcpy(last_chroma, chroma + x, (gsize)(width - x));
    yuv_block_to_bgra(last, last_luma, last_chroma, f);
    memcpy(dst + 4 * x, last, (gsize)(width - x) * 4);
}

static ns_nv12_converter g_nv12_converter;

void
ns_texture_set_nv12_converter(ns_nv12_converter converter)
{
    g_atomic_pointer_set(&g_nv12_converter, converter);
}

static void
texture_convert(const ns_texture *texture, guchar *dst, gsize dst_stride)
{
    const ns_nv12 *p = &texture->nv12;
    const guchar *src = g_bytes_get_data(texture->bytes, NULL);
    ns_nv12_converter converter = g_atomic_pointer_get(&g_nv12_converter);
    if (converter && dst_stride >= texture->stride &&
        converter(src, p, texture->width, texture->height, dst, dst_stride))
        return;
    yuv_factors f = yuv_factors_for(p);
    int width = (int)MIN((gsize)texture->width, dst_stride / 4) & ~1;
    for (int y = 0; y < texture->height; y++)
        yuv_row_to_bgra(dst + (gsize)y * dst_stride, src + (gsize)y * p->stride,
                        src + p->chroma_offset +
                            (gsize)(y / 2) * p->chroma_stride,
                        width, &f);
}

static GBytes *
texture_bgra(ns_texture *texture)
{
    static GMutex lock;
    if (!ns_texture_nv12(texture)) return texture->bytes;
    g_mutex_lock(&lock);
    if (!texture->converted) {
        gsize len = texture->stride * (gsize)texture->height;
        guchar *bgra = g_malloc(len);
        texture_convert(texture, bgra, texture->stride);
        texture->converted = g_bytes_new_take(bgra, len);
    }
    g_mutex_unlock(&lock);
    return texture->converted;
}

GBytes *
ns_texture_ref_bytes(ns_texture *texture, gsize *stride)
{
    *stride = texture->stride;
    return g_bytes_ref(texture_bgra(texture));
}

void
ns_texture_download(ns_texture *texture, guchar *dst, gsize dst_stride)
{
    if (!texture || !dst) return;
    if (ns_texture_nv12(texture)) {
        texture_convert(texture, dst, dst_stride);
        return;
    }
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
