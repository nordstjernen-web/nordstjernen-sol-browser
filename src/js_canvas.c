/* Nordstjernen — HTML canvas 2D, Path2D, ImageBitmap (QuickJS).
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */
#include "js_internal.h"
#include "js_classid.h"

#include <math.h>
#include <string.h>

#include <gio/gio.h>
#include "ns_pango.h"

#include "css.h"
#include "net.h"
#include "paint.h"
#include "video.h"
#include "texture.h"
#include "image.h"
#include "webgl.h"
#ifdef ND_HAVE_WEBGPU
#include "webgpu.h"
#endif

static cairo_surface_t *ns_ctx_drawimage_source(JSContext *ctx, JSValueConst src,
                                                int *out_w, int *out_h,
                                                gboolean *origin_clean);

/* Cairo stores path points in 24.8 fixed point, so a point beyond about
 * 2^23 device pixels wraps around, and filling or clipping such a path
 * crashes inside Cairo. The rasterizer also takes differences of two
 * points in the same format, so an edge spanning 2^23 pixels fills the
 * wrong side even when both ends fit. Page script can pass any
 * coordinate, and the current transform can scale a small one up, so
 * every point that goes into a path is held within 2^21 device pixels,
 * far outside any canvas.
 * Points already in range, and non-finite ones, are passed on untouched,
 * so ordinary drawing is unchanged. */
#define NS_CR_COORD_MAX 2097152.0

static void
ns_cr_bound_point(cairo_t *cr, double *x, double *y)
{
    if (!isfinite(*x) || !isfinite(*y)) return;
    double dx = *x, dy = *y;
    cairo_user_to_device(cr, &dx, &dy);
    if (fabs(dx) <= NS_CR_COORD_MAX && fabs(dy) <= NS_CR_COORD_MAX) return;
    dx = fmax(-NS_CR_COORD_MAX, fmin(NS_CR_COORD_MAX, dx));
    dy = fmax(-NS_CR_COORD_MAX, fmin(NS_CR_COORD_MAX, dy));
    cairo_device_to_user(cr, &dx, &dy);
    *x = dx;
    *y = dy;
}

static int
ns_args_finite(JSContext *ctx, JSValueConst *argv, int n, double *out)
{
    int finite = 1;
    for (int i = 0; i < n; i++) {
        if (JS_ToFloat64(ctx, &out[i], argv[i])) return -1;
        if (!isfinite(out[i])) finite = 0;
    }
    return finite;
}

#define NS_RETURN_UNLESS_FINITE(ctx, argv, n, out)                      \
    do {                                                                \
        int finite_ = ns_args_finite(ctx, argv, n, out);                \
        if (finite_ < 0) return JS_EXCEPTION;                           \
        if (!finite_) return JS_UNDEFINED;                              \
    } while (0)

#define NS_THROW_UNLESS_FINITE(ctx, argv, n, out)                       \
    do {                                                                \
        int finite_ = ns_args_finite(ctx, argv, n, out);                \
        if (finite_ < 0) return JS_EXCEPTION;                           \
        if (!finite_)                                                   \
            return JS_ThrowTypeError(ctx,                               \
                "The provided double value is non-finite.");            \
    } while (0)

static gboolean
ns_enforce_range_long(JSContext *ctx, JSValueConst v, int32_t *out)
{
    double d;
    if (JS_ToFloat64(ctx, &d, v)) return FALSE;
    if (!isfinite(d) || trunc(d) < -2147483648.0 || trunc(d) > 2147483647.0) {
        JS_ThrowTypeError(ctx, "The provided value is outside the range of a long.");
        return FALSE;
    }
    *out = (int32_t)trunc(d);
    return TRUE;
}

static void
ns_cr_move_to(cairo_t *cr, double x, double y)
{
    ns_cr_bound_point(cr, &x, &y);
    cairo_move_to(cr, x, y);
}

static void
ns_cr_line_to(cairo_t *cr, double x, double y)
{
    ns_cr_bound_point(cr, &x, &y);
    cairo_line_to(cr, x, y);
}

static void
ns_cr_curve_to(cairo_t *cr, double x1, double y1, double x2, double y2,
               double x3, double y3)
{
    ns_cr_bound_point(cr, &x1, &y1);
    ns_cr_bound_point(cr, &x2, &y2);
    ns_cr_bound_point(cr, &x3, &y3);
    cairo_curve_to(cr, x1, y1, x2, y2, x3, y3);
}

/* cairo_append_path through the same bound: a copied path can land on a
 * context with another transform (a Path2D drawn under a scale, addPath
 * with a matrix, a shadow layer). */
static void
ns_cr_append_path(cairo_t *cr, const cairo_path_t *path)
{
    for (int i = 0; i < path->num_data; i += path->data[i].header.length) {
        const cairo_path_data_t *d = &path->data[i];
        switch (d->header.type) {
        case CAIRO_PATH_MOVE_TO:
            ns_cr_move_to(cr, d[1].point.x, d[1].point.y);
            break;
        case CAIRO_PATH_LINE_TO:
            ns_cr_line_to(cr, d[1].point.x, d[1].point.y);
            break;
        case CAIRO_PATH_CURVE_TO:
            ns_cr_curve_to(cr, d[1].point.x, d[1].point.y,
                           d[2].point.x, d[2].point.y,
                           d[3].point.x, d[3].point.y);
            break;
        case CAIRO_PATH_CLOSE_PATH:
            cairo_close_path(cr);
            break;
        }
    }
}

static gboolean
ns_segment_is_empty(const cairo_path_data_t *d, double cx, double cy)
{
    if (d->header.type == CAIRO_PATH_LINE_TO)
        return d[1].point.x == cx && d[1].point.y == cy;
    return d[1].point.x == cx && d[1].point.y == cy &&
           d[2].point.x == cx && d[2].point.y == cy &&
           d[3].point.x == cx && d[3].point.y == cy;
}

static gboolean
ns_path_has_degenerate(const cairo_path_t *path)
{
    double cx = 0, cy = 0;
    gboolean drawn = FALSE;
    for (int i = 0; i < path->num_data; i += path->data[i].header.length) {
        const cairo_path_data_t *d = &path->data[i];
        switch (d->header.type) {
        case CAIRO_PATH_MOVE_TO:
            cx = d[1].point.x;
            cy = d[1].point.y;
            drawn = FALSE;
            break;
        case CAIRO_PATH_LINE_TO:
            if (ns_segment_is_empty(d, cx, cy)) return TRUE;
            drawn = TRUE;
            cx = d[1].point.x;
            cy = d[1].point.y;
            break;
        case CAIRO_PATH_CURVE_TO:
            if (ns_segment_is_empty(d, cx, cy))
                return TRUE;
            drawn = TRUE;
            cx = d[3].point.x;
            cy = d[3].point.y;
            break;
        case CAIRO_PATH_CLOSE_PATH:
            if (!drawn) return TRUE;
            break;
        }
    }
    return FALSE;
}

static void
ns_cr_append_pruned_path(cairo_t *cr, const cairo_path_t *path)
{
    double cx = 0, cy = 0, mx = 0, my = 0;
    gboolean held = FALSE, kept = FALSE;
    for (int i = 0; i < path->num_data; i += path->data[i].header.length) {
        const cairo_path_data_t *d = &path->data[i];
        switch (d->header.type) {
        case CAIRO_PATH_MOVE_TO:
            mx = cx = d[1].point.x;
            my = cy = d[1].point.y;
            held = TRUE;
            kept = FALSE;
            break;
        case CAIRO_PATH_LINE_TO:
            if (ns_segment_is_empty(d, cx, cy)) break;
            if (held) ns_cr_move_to(cr, cx, cy);
            held = FALSE;
            kept = TRUE;
            ns_cr_line_to(cr, d[1].point.x, d[1].point.y);
            cx = d[1].point.x;
            cy = d[1].point.y;
            break;
        case CAIRO_PATH_CURVE_TO:
            if (ns_segment_is_empty(d, cx, cy))
                break;
            if (held) ns_cr_move_to(cr, cx, cy);
            held = FALSE;
            kept = TRUE;
            ns_cr_curve_to(cr, d[1].point.x, d[1].point.y,
                           d[2].point.x, d[2].point.y,
                           d[3].point.x, d[3].point.y);
            cx = d[3].point.x;
            cy = d[3].point.y;
            break;
        case CAIRO_PATH_CLOSE_PATH:
            if (kept) cairo_close_path(cr);
            kept = FALSE;
            held = TRUE;
            cx = mx;
            cy = my;
            break;
        }
    }
}

static JSClassID ns_path2d_class_id;

static void
ns_path2d_finalizer(JSRuntime *rt, JSValue val)
{
    (void)rt;
    ns_path2d *p = JS_GetOpaque(val, ns_path2d_class_id);
    if (!p) return;
    if (p->cr) cairo_destroy(p->cr);
    if (p->rs) cairo_surface_destroy(p->rs);
    g_free(p);
}

static JSClassDef ns_path2d_class = {
    "Path2D",
    .finalizer = ns_path2d_finalizer,
};

static JSClassID ns_image_bitmap_class_id;

static void
ns_image_bitmap_finalizer(JSRuntime *rt, JSValue val)
{
    (void)rt;
    ns_image_bitmap *b = JS_GetOpaque(val, ns_image_bitmap_class_id);
    if (!b) return;
    if (b->surf) cairo_surface_destroy(b->surf);
    g_free(b);
}

static JSClassDef ns_image_bitmap_class = {
    "ImageBitmap",
    .finalizer = ns_image_bitmap_finalizer,
};

static void
ns_canvas_state_free(gpointer data)
{
    ns_canvas_state *st = data;
    if (!st) return;
    if (st->fill_pattern)   cairo_pattern_destroy(st->fill_pattern);
    if (st->stroke_pattern) cairo_pattern_destroy(st->stroke_pattern);
    if (st->cr)   cairo_destroy(st->cr);
    if (st->surf) cairo_surface_destroy(st->surf);
    if (st->owned_node) ns_node_free(st->owned_node);
    if (st->link && !st->link_source) ns_offscreen_link_close(st->link);
    ns_offscreen_link_unref(st->link);
    g_free(st->font);
    g_free(st);
}

static void
ns_canvas_state_reset(ns_canvas_state *st, int w, int h)
{
    if (st->fill_pattern)   { cairo_pattern_destroy(st->fill_pattern);   st->fill_pattern = NULL; }
    if (st->stroke_pattern) { cairo_pattern_destroy(st->stroke_pattern); st->stroke_pattern = NULL; }
    if (st->cr)   cairo_destroy(st->cr);
    if (st->surf) cairo_surface_destroy(st->surf);
    g_free(st->font);
    st->w = w;
    st->h = h;
    st->surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    st->cr   = cairo_create(st->surf);
    st->fill_r = st->fill_g = st->fill_b = 0; st->fill_a = 1;
    st->stroke_r = st->stroke_g = st->stroke_b = 0; st->stroke_a = 1;
    st->line_width = 1;
    st->font = g_strdup("10px sans-serif");
    st->shadow_r = st->shadow_g = st->shadow_b = st->shadow_a = 0;
    st->shadow_blur = st->shadow_ox = st->shadow_oy = 0;
    st->origin_clean = TRUE;
    st->layer_depth = 0;
    if (JS_IsObject(st->ctx2d)) ns_ctx2d_init_state(st->jsctx, st->ctx2d);
}

gboolean
ns_image_bitmap_is(JSValueConst v)
{
    return JS_GetOpaque(v, ns_image_bitmap_class_id) != NULL;
}

JSValue
ns_image_bitmap_close(JSContext *ctx, JSValueConst this_val,
                      int argc, JSValueConst *argv)
{
    (void)argc; (void)argv;
    ns_image_bitmap *b = JS_GetOpaque(this_val, ns_image_bitmap_class_id);
    if (!b) return JS_ThrowTypeError(ctx, "Illegal invocation");
    if (b->surf) {
        cairo_surface_destroy(b->surf);
        b->surf = NULL;
        b->w = b->h = 0;
    }
    return JS_UNDEFINED;
}

static JSValue
ns_image_bitmap_get_size(JSContext *ctx, JSValueConst this_val, int argc,
                         JSValueConst *argv, int magic)
{
    (void)argc; (void)argv;
    ns_image_bitmap *b = JS_GetOpaque(this_val, ns_image_bitmap_class_id);
    if (!b) return JS_ThrowTypeError(ctx, "Illegal invocation");
    return JS_NewInt32(ctx, magic ? b->h : b->w);
}

void
ns_image_bitmap_define_members(JSContext *ctx, JSValueConst global)
{
    JSValue proto = ns_api_proto(ctx, "ImageBitmap");
    static const char *const names[2] = { "width", "height" };
    for (int i = 0; i < 2; i++) {
        char *get_name = g_strconcat("get ", names[i], NULL);
        JSAtom atom = JS_NewAtom(ctx, names[i]);
        JS_DefinePropertyGetSet(ctx, proto, atom,
            JS_NewCFunctionMagic(ctx, ns_image_bitmap_get_size, get_name, 0,
                                 JS_CFUNC_generic_magic, i),
            JS_UNDEFINED, JS_PROP_CONFIGURABLE | JS_PROP_ENUMERABLE);
        JS_FreeAtom(ctx, atom);
        g_free(get_name);
    }
    JS_FreeValue(ctx, proto);
    (void)global;
}

static JSValue
ns_image_bitmap_make(JSContext *ctx, cairo_surface_t *surf, int w, int h,
                     gboolean origin_clean)
{
    if (!surf || w <= 0 || h <= 0) {
        if (surf) cairo_surface_destroy(surf);
        return JS_NULL;
    }
    ns_image_bitmap *b = g_new0(ns_image_bitmap, 1);
    b->surf = surf;
    b->w = w;
    b->h = h;
    b->origin_clean = origin_clean;
    JSValue proto = ns_api_proto(ctx, "ImageBitmap");
    JSValue obj = JS_IsObject(proto)
        ? JS_NewObjectProtoClass(ctx, proto, ns_image_bitmap_class_id)
        : JS_NewObjectClass(ctx, ns_image_bitmap_class_id);
    JS_FreeValue(ctx, proto);
    JS_SetOpaque(obj, b);
    return obj;
}

JSValue
ns_image_bitmap_wire_pixels(JSContext *ctx, JSValueConst v, int *w, int *h,
                            gboolean *origin_clean)
{
    ns_image_bitmap *b = JS_GetOpaque(v, ns_image_bitmap_class_id);
    if (!b || !b->surf)
        return ns_canvas_throw_dom(ctx, "DataCloneError", "The ImageBitmap is closed.");
    cairo_surface_t *copy = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, b->w, b->h);
    cairo_t *cr = cairo_create(copy);
    cairo_set_source_surface(cr, b->surf, 0, 0);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_flush(copy);
    const unsigned char *rows = cairo_image_surface_get_data(copy);
    int stride = cairo_image_surface_get_stride(copy);
    gsize row_bytes = (gsize)b->w * 4;
    guint8 *packed = rows ? g_try_malloc(row_bytes * (gsize)b->h) : NULL;
    JSValue out = JS_NULL;
    if (packed) {
        for (int y = 0; y < b->h; y++)
            memcpy(packed + (gsize)y * row_bytes, rows + (gsize)y * stride,
                   row_bytes);
        out = JS_NewArrayBufferCopy(ctx, packed, row_bytes * (gsize)b->h);
        g_free(packed);
    }
    cairo_surface_destroy(copy);
    *w = b->w;
    *h = b->h;
    *origin_clean = b->origin_clean;
    return out;
}

JSValue
ns_image_bitmap_from_wire_pixels(JSContext *ctx, const uint8_t *bytes,
                                 size_t size, int w, int h,
                                 gboolean origin_clean)
{
    if (!bytes || w <= 0 || h <= 0 || w > 32767 || h > 32767 ||
        size != (size_t)w * (size_t)h * 4)
        return JS_NULL;
    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    if (cairo_surface_status(surf) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surf);
        return JS_NULL;
    }
    unsigned char *rows = cairo_image_surface_get_data(surf);
    int stride = cairo_image_surface_get_stride(surf);
    for (int y = 0; y < h; y++)
        memcpy(rows + (gsize)y * stride, bytes + (gsize)y * w * 4,
               (gsize)w * 4);
    cairo_surface_mark_dirty(surf);
    return ns_image_bitmap_make(ctx, surf, w, h, origin_clean);
}

JSValue
ns_image_bitmap_clone(JSContext *ctx, JSValueConst v)
{
    ns_image_bitmap *b = JS_GetOpaque(v, ns_image_bitmap_class_id);
    if (!b || !b->surf)
        return ns_canvas_throw_dom(ctx, "DataCloneError", "The ImageBitmap is closed.");
    cairo_surface_t *copy = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, b->w, b->h);
    cairo_t *cr = cairo_create(copy);
    cairo_set_source_surface(cr, b->surf, 0, 0);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_paint(cr);
    cairo_destroy(cr);
    return ns_image_bitmap_make(ctx, copy, b->w, b->h, b->origin_clean);
}

static cairo_surface_t *
ns_image_bitmap_from_imagedata(JSContext *ctx, JSValueConst src,
                               int *out_w, int *out_h)
{
    JSValue wv = JS_GetPropertyStr(ctx, src, "width");
    JSValue hv = JS_GetPropertyStr(ctx, src, "height");
    JSValue dv = JS_GetPropertyStr(ctx, src, "data");
    int iw = 0, ih = 0;
    JS_ToInt32(ctx, &iw, wv); JS_ToInt32(ctx, &ih, hv);
    JS_FreeValue(ctx, wv); JS_FreeValue(ctx, hv);
    if (iw <= 0 || ih <= 0 || iw > 32767 || ih > 32767) {
        JS_FreeValue(ctx, dv); return NULL;
    }
    size_t byte_offset = 0, byte_len = 0, bpe = 0;
    JSValue ab = JS_GetTypedArrayBuffer(ctx, dv, &byte_offset, &byte_len, &bpe);
    if (JS_IsException(ab)) { JS_FreeValue(ctx, dv); return NULL; }
    size_t ab_len = 0;
    uint8_t *base = JS_GetArrayBuffer(ctx, &ab_len, ab);
    if (!base || byte_offset + byte_len > ab_len ||
        byte_len < (size_t)iw * (size_t)ih * 4u) {
        JS_FreeValue(ctx, ab); JS_FreeValue(ctx, dv); return NULL;
    }
    const uint8_t *rgba = base + byte_offset;
    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, iw, ih);
    if (cairo_surface_status(surf) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surf);
        JS_FreeValue(ctx, ab); JS_FreeValue(ctx, dv); return NULL;
    }
    uint8_t *dst = cairo_image_surface_get_data(surf);
    int stride = cairo_image_surface_get_stride(surf);
    for (int y = 0; y < ih; y++) {
        const uint8_t *s = rgba + (size_t)y * (size_t)iw * 4u;
        uint8_t *d = dst + (size_t)y * (size_t)stride;
        for (int x = 0; x < iw; x++) {
            uint8_t r = s[0], g = s[1], b = s[2], a = s[3];
            uint8_t pr, pg, pb;
            if (a == 0)        { pr = 0; pg = 0; pb = 0; }
            else if (a == 255) { pr = r; pg = g; pb = b; }
            else {
                pr = (uint8_t)((r * a + 127) / 255);
                pg = (uint8_t)((g * a + 127) / 255);
                pb = (uint8_t)((b * a + 127) / 255);
            }
            d[0] = pb; d[1] = pg; d[2] = pr; d[3] = a;
            s += 4; d += 4;
        }
    }
    cairo_surface_mark_dirty(surf);
    JS_FreeValue(ctx, ab); JS_FreeValue(ctx, dv);
    *out_w = iw;
    *out_h = ih;
    return surf;
}

static cairo_surface_t *
ns_image_bitmap_crop(cairo_surface_t *src, int sw, int sh,
                     int sx, int sy, int rw, int rh)
{
    cairo_surface_t *out = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, rw, rh);
    if (cairo_surface_status(out) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(out);
        return NULL;
    }
    cairo_t *cr = cairo_create(out);
    cairo_set_source_surface(cr, src, -sx, -sy);
    cairo_paint(cr);
    cairo_destroy(cr);
    (void)sw; (void)sh;
    return out;
}

static guint8 *
ns_blob_byte_array(JSContext *ctx, JSValueConst src, gsize *out_len)
{
    *out_len = 0;
    JSValue b = JS_GetPropertyStr(ctx, src, "__ndBlobBytes");
    if (!JS_IsObject(b)) { JS_FreeValue(ctx, b); return NULL; }
    JSValue lv = JS_GetPropertyStr(ctx, b, "length");
    uint32_t len = 0;
    JS_ToUint32(ctx, &len, lv);
    JS_FreeValue(ctx, lv);
    if (len == 0 || len > 256u * 1024u * 1024u) { JS_FreeValue(ctx, b); return NULL; }
    guint8 *out = g_try_malloc(len);
    if (!out) { JS_FreeValue(ctx, b); return NULL; }
    for (uint32_t i = 0; i < len; i++) {
        JSValue v = JS_GetPropertyUint32(ctx, b, i);
        int32_t bv = 0;
        JS_ToInt32(ctx, &bv, v);
        JS_FreeValue(ctx, v);
        out[i] = (guint8)(bv & 0xff);
    }
    JS_FreeValue(ctx, b);
    *out_len = len;
    return out;
}

static cairo_surface_t *
ns_image_bitmap_from_blob(JSContext *ctx, JSValueConst src, int *out_w, int *out_h)
{
    gsize len = 0;
    guint8 *bytes = ns_blob_byte_array(ctx, src, &len);
    if (!bytes) return NULL;
    int w = 0, h = 0;
    gsize stride = 0, buf_len = 0;
    ns_texture_format fmt;
    guint8 *pix = ns_image_decode_bytes_to_pixels(bytes, len, &w, &h,
                                                  &stride, &buf_len, &fmt);
    g_free(bytes);
    if (!pix || w <= 0 || h <= 0 || w > 32767 || h > 32767) {
        g_free(pix);
        return NULL;
    }
    if (stride < (gsize)w * 4u || (gsize)h > buf_len / stride) {
        g_free(pix);
        return NULL;
    }
    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    if (cairo_surface_status(surf) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surf);
        g_free(pix);
        return NULL;
    }
    uint8_t *dst = cairo_image_surface_get_data(surf);
    int dst_stride = cairo_image_surface_get_stride(surf);
    for (int y = 0; y < h; y++)
        memcpy(dst + (size_t)y * (size_t)dst_stride,
               pix + (size_t)y * stride, (size_t)w * 4u);
    cairo_surface_mark_dirty(surf);
    g_free(pix);
    *out_w = w;
    *out_h = h;
    return surf;
}

static void
ns_reject_image_decode(JSContext *ctx, JSValue resolvers[2])
{
    JSValue g = JS_GetGlobalObject(ctx);
    JSValue ctor = JS_GetPropertyStr(ctx, g, "DOMException");
    JSValue args[2] = {
        JS_NewString(ctx, "The source image could not be decoded."),
        JS_NewString(ctx, "InvalidStateError"),
    };
    JSValue exc = JS_CallConstructor(ctx, ctor, 2, args);
    JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, args[1]);
    if (JS_IsException(exc) || !JS_IsObject(exc)) {
        if (JS_IsException(exc)) JS_FreeValue(ctx, JS_GetException(ctx));
        JS_FreeValue(ctx, exc);
        exc = JS_NewError(ctx);
        JS_SetPropertyStr(ctx, exc, "name",
                          JS_NewString(ctx, "InvalidStateError"));
    }
    JS_Call(ctx, resolvers[1], JS_UNDEFINED, 1, &exc);
    JS_FreeValue(ctx, exc);
    JS_FreeValue(ctx, ctor);
    JS_FreeValue(ctx, g);
    JS_FreeValue(ctx, resolvers[0]);
    JS_FreeValue(ctx, resolvers[1]);
}

JSValue
ns_canvas_throw_dom(JSContext *ctx, const char *name, const char *msg)
{
    JSValue g = JS_GetGlobalObject(ctx);
    JSValue ctor = JS_GetPropertyStr(ctx, g, "DOMException");
    JS_FreeValue(ctx, g);
    JSValue args[2] = { JS_NewString(ctx, msg), JS_NewString(ctx, name) };
    JSValue exc = JS_CallConstructor(ctx, ctor, 2, args);
    JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, args[1]);
    JS_FreeValue(ctx, ctor);
    if (JS_IsException(exc) || !JS_IsObject(exc)) {
        if (JS_IsException(exc)) JS_FreeValue(ctx, JS_GetException(ctx));
        JS_FreeValue(ctx, exc);
        exc = JS_NewError(ctx);
        JS_SetPropertyStr(ctx, exc, "name", JS_NewString(ctx, name));
        JS_SetPropertyStr(ctx, exc, "message", JS_NewString(ctx, msg));
    }
    return JS_Throw(ctx, exc);
}

gboolean
ns_canvas_state_layer_open(const ns_canvas_state *st)
{
    return st && st->layer_depth > 0;
}

static JSValue
ns_canvas_throw_layer_open(JSContext *ctx)
{
    return ns_canvas_throw_dom(ctx, "InvalidStateError",
        "The canvas has an open layer; call endLayer() first.");
}

static gboolean
ns_canvas_source_layer_open(JSContext *ctx, JSValueConst src)
{
    if (!JS_IsObject(src)) return FALSE;
    const ns_node *n = ns_offscreen_node(src);
    if (!n) n = ns_unwrap_element(src);
    ns_js *js = js_from_ctx(ctx);
    if (!n || !js || !ns_node_is_tag(n, NS_TAG_CANVAS)) return FALSE;
    return ns_canvas_state_layer_open(ns_canvas_state_for(js, n));
}

JSValue
ns_window_create_image_bitmap(JSContext *ctx, JSValueConst this_val,
                              int argc, JSValueConst *argv)
{
    (void)this_val;
    JSValue resolvers[2];
    JSValue promise = JS_NewPromiseCapability(ctx, resolvers);
    if (JS_IsException(promise)) return promise;
    if (argc < 1 || !JS_IsObject(argv[0])) {
        ns_js_promise_reject(ctx, resolvers, "createImageBitmap: source required");
        return promise;
    }
    if (ns_canvas_source_layer_open(ctx, argv[0])) {
        ns_canvas_throw_layer_open(ctx);
        JSValue error = JS_GetException(ctx);
        JS_FreeValue(ctx, JS_Call(ctx, resolvers[1], JS_UNDEFINED, 1, &error));
        JS_FreeValue(ctx, error);
        JS_FreeValue(ctx, resolvers[0]);
        JS_FreeValue(ctx, resolvers[1]);
        return promise;
    }
    int sw = 0, sh = 0;
    gboolean origin_clean = TRUE;
    cairo_surface_t *surf = NULL;
    JSValue dv = JS_GetPropertyStr(ctx, argv[0], "data");
    gboolean is_imagedata = JS_IsObject(dv);
    JS_FreeValue(ctx, dv);
    gboolean is_blob = FALSE;
    if (!is_imagedata) {
        JSValue bv = JS_GetPropertyStr(ctx, argv[0], "__ndBlobBytes");
        is_blob = JS_IsObject(bv);
        JS_FreeValue(ctx, bv);
    }
    if (is_imagedata)
        surf = ns_image_bitmap_from_imagedata(ctx, argv[0], &sw, &sh);
    else if (is_blob)
        surf = ns_image_bitmap_from_blob(ctx, argv[0], &sw, &sh);
    else
        surf = ns_ctx_drawimage_source(ctx, argv[0], &sw, &sh, &origin_clean);
    if (!surf) {
        ns_reject_image_decode(ctx, resolvers);
        return promise;
    }
    int crop = 0;
    int sx = 0, sy = 0, rw = sw, rh = sh;
    if (argc >= 5) {
        JS_ToInt32(ctx, &sx, argv[1]);
        JS_ToInt32(ctx, &sy, argv[2]);
        JS_ToInt32(ctx, &rw, argv[3]);
        JS_ToInt32(ctx, &rh, argv[4]);
        crop = 1;
    }
    if (crop && (rw <= 0 || rh <= 0 || rw > 32767 || rh > 32767)) {
        cairo_surface_destroy(surf);
        ns_js_promise_reject(ctx, resolvers, "createImageBitmap: invalid crop size");
        return promise;
    }
    if (crop) {
        cairo_surface_t *out = ns_image_bitmap_crop(surf, sw, sh, sx, sy, rw, rh);
        cairo_surface_destroy(surf);
        if (!out) {
            ns_js_promise_reject(ctx, resolvers, "createImageBitmap: crop failed");
            return promise;
        }
        surf = out;
        sw = rw; sh = rh;
    }
    JSValue bm = ns_image_bitmap_make(ctx, surf, sw, sh, origin_clean);
    JS_Call(ctx, resolvers[0], JS_UNDEFINED, 1, &bm);
    JS_FreeValue(ctx, bm);
    JS_FreeValue(ctx, resolvers[0]);
    JS_FreeValue(ctx, resolvers[1]);
    return promise;
}

static cairo_surface_t *
ns_canvas_surface_copy(cairo_surface_t *src, int w, int h)
{
    cairo_surface_t *copy = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    if (cairo_surface_status(copy) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(copy);
        return NULL;
    }
    cairo_t *cr = cairo_create(copy);
    cairo_set_source_surface(cr, src, 0, 0);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_paint(cr);
    cairo_destroy(cr);
    return copy;
}

static void
ns_canvas_state_clear_surface(ns_canvas_state *st)
{
    if (!st || !st->surf) return;
    cairo_t *clear = cairo_create(st->surf);
    cairo_set_operator(clear, CAIRO_OPERATOR_CLEAR);
    cairo_paint(clear);
    cairo_destroy(clear);
}

JSValue
ns_offscreen_transferToImageBitmap(JSContext *ctx, JSValueConst this_val,
                                   int argc, JSValueConst *argv)
{
    (void)argc; (void)argv;
    ns_js *js = js_from_ctx(ctx);
    const ns_node *el = ns_offscreen_node(this_val);
    if (!js || !el) return JS_NULL;
    if (ns_canvas_state_layer_open(ns_canvas_state_for(js, el)))
        return ns_canvas_throw_layer_open(ctx);
    cairo_surface_t *src = ns_js_canvas_surface(js, el);
    if (!src) return JS_NULL;
    int w = cairo_image_surface_get_width(src);
    int h = cairo_image_surface_get_height(src);
    if (w <= 0 || h <= 0) return JS_NULL;
    cairo_surface_t *copy = ns_canvas_surface_copy(src, w, h);
    if (!copy) return JS_NULL;
    ns_canvas_state *st = js->canvas_states
        ? g_hash_table_lookup(js->canvas_states, el) : NULL;
    ns_canvas_state_clear_surface(st);
    return ns_image_bitmap_make(ctx, copy, w, h, !st || st->origin_clean);
}

JSValue
ns_dommatrix_make(JSContext *ctx, double a, double b, double c, double d,
                  double e, double f)
{
    const double v[6] = { a, b, c, d, e, f };
    JSValue init = JS_NewArray(ctx);
    for (uint32_t i = 0; i < 6; i++)
        JS_SetPropertyUint32(ctx, init, i, JS_NewFloat64(ctx, v[i]));
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue ctor = JS_GetPropertyStr(ctx, global, "DOMMatrix");
    JS_FreeValue(ctx, global);
    JSValue m = JS_IsFunction(ctx, ctor)
        ? JS_CallConstructor(ctx, ctor, 1, &init) : JS_UNDEFINED;
    JS_FreeValue(ctx, ctor);
    JS_FreeValue(ctx, init);
    if (JS_IsException(m)) JS_FreeValue(ctx, JS_GetException(ctx));
    if (JS_IsObject(m)) return m;
    JS_FreeValue(ctx, m);
    static const char *const keys[6] = { "a", "b", "c", "d", "e", "f" };
    JSValue plain = JS_NewObject(ctx);
    for (int i = 0; i < 6; i++)
        JS_SetPropertyStr(ctx, plain, keys[i], JS_NewFloat64(ctx, v[i]));
    return plain;
}

static int
ns_canvas_dim_from_attr(const ns_node *el, const char *name, int defv)
{
    const char *v = ns_element_get_attr(el, name);
    if (!v || !*v) return defv;
    int n = ns_parse_int(v, defv, 0, 8192);
    if (n < 1) return defv;
    return n;
}

int
ns_gl_canvas_dim(const ns_node *canvas, const char *name, int defv)
{
    if (!canvas) return defv;
    const char *s = ns_element_get_attr(canvas, name);
    if (!s || !*s) return defv;
    long v = strtol(s, NULL, 10);
    if (v <= 0) return defv;
    if (v > 8192) v = 8192;
    return (int)v;
}

static double
ns_srgb_encode(double v)
{
    if (v <= 0) return 0;
    if (v >= 1) return 1;
    return v <= 0.0031308 ? 12.92 * v : 1.055 * pow(v, 1 / 2.4) - 0.055;
}

static double
ns_srgb_decode(double v)
{
    return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4);
}

static gboolean
ns_color_component(const char *tok, double *out)
{
    if (strcmp(tok, "none") == 0) {
        *out = 0;
        return TRUE;
    }
    char *end = NULL;
    double v = g_ascii_strtod(tok, &end);
    if (end == tok) return FALSE;
    if (strcmp(end, "%") == 0) v /= 100.0;
    else if (*end) return FALSE;
    *out = v;
    return TRUE;
}

static char **
ns_color_fn_split(const char *body, gsize len)
{
    char *copy = g_strndup(body, len);
    GString *spaced = g_string_new(NULL);
    for (const char *q = copy; *q; q++) {
        if (*q == '/') g_string_append(spaced, " / ");
        else g_string_append_c(spaced, g_ascii_isspace(*q) ? ' ' : g_ascii_tolower(*q));
    }
    g_free(copy);
    char **tok = g_strsplit_set(spaced->str, " ", -1);
    g_string_free(spaced, TRUE);
    return tok;
}

static GPtrArray *
ns_color_fn_parts(char **tok)
{
    GPtrArray *parts = g_ptr_array_new();
    for (char **t = tok; *t; t++)
        if (**t) g_ptr_array_add(parts, *t);
    return parts;
}

static gboolean
ns_color_fn_shape(GPtrArray *parts, gboolean *p3)
{
    if (parts->len < 4) return FALSE;
    const char *space = g_ptr_array_index(parts, 0);
    *p3 = strcmp(space, "display-p3") == 0;
    if (!*p3 && strcmp(space, "srgb") != 0) return FALSE;
    return parts->len == 4 ||
           (parts->len == 6 && strcmp(g_ptr_array_index(parts, 4), "/") == 0);
}

static gboolean
ns_color_fn_values(GPtrArray *parts, double *c, double *alpha)
{
    for (int i = 0; i < 3; i++)
        if (!ns_color_component(g_ptr_array_index(parts, (guint)(i + 1)), &c[i]))
            return FALSE;
    return parts->len != 6 || ns_color_component(g_ptr_array_index(parts, 5), alpha);
}

static void
ns_display_p3_to_srgb(double *c)
{
    double lr = ns_srgb_decode(c[0]), lg = ns_srgb_decode(c[1]), lb = ns_srgb_decode(c[2]);
    c[0] = ns_srgb_encode(1.2249401 * lr - 0.2249404 * lg);
    c[1] = ns_srgb_encode(-0.0420569 * lr + 1.0420571 * lg);
    c[2] = ns_srgb_encode(-0.0196376 * lr - 0.0786361 * lg + 1.0982735 * lb);
}

static gboolean
ns_canvas_parse_color_function(const char *s, double *r, double *g, double *b, double *a)
{
    while (g_ascii_isspace(*s)) s++;
    const char *close = strrchr(s, ')');
    if (g_ascii_strncasecmp(s, "color(", 6) != 0 || !close) return FALSE;
    char **tok = ns_color_fn_split(s + 6, (gsize)(close - s - 6));
    GPtrArray *parts = ns_color_fn_parts(tok);
    gboolean p3 = FALSE;
    double c[3] = { 0, 0, 0 }, alpha = 1;
    gboolean ok = ns_color_fn_shape(parts, &p3) && ns_color_fn_values(parts, c, &alpha);
    if (ok && p3) ns_display_p3_to_srgb(c);
    g_ptr_array_free(parts, TRUE);
    g_strfreev(tok);
    if (!ok) return FALSE;
    *r = CLAMP(c[0], 0, 1);
    *g = CLAMP(c[1], 0, 1);
    *b = CLAMP(c[2], 0, 1);
    *a = CLAMP(alpha, 0, 1);
    return TRUE;
}

gboolean
ns_canvas_color_is_literal(const char *s)
{
    const char *p;
    if (s[0] == '#') {
        for (p = s + 1; *p; p++)
            if (!g_ascii_isxdigit(*p)) return FALSE;
        return p - s > 1;
    }
    if (g_ascii_strncasecmp(s, "rgb", 3) != 0) return FALSE;
    p = s + 3;
    if (*p == 'a' || *p == 'A') p++;
    if (*p != '(') return FALSE;
    for (p++; *p && *p != ')'; p++)
        if (!g_ascii_isdigit(*p) && !strchr(" .,%/+-eE", *p)) return FALSE;
    return *p == ')' && p[1] == '\0';
}

typedef struct {
    char css[48];
    gboolean ok;
    double r, g, b, a;
} ns_canvas_color_memo;

static __thread ns_canvas_color_memo g_canvas_color_memo[16];
static __thread guint g_canvas_color_memo_next;

static gboolean
ns_canvas_parse_color_uncached(const char *s, double *r, double *g, double *b,
                               double *a)
{
    guint8 cr, cg, cb, ca;
    if (!ns_css_parse_color(s, &cr, &cg, &cb, &ca))
        return ns_canvas_parse_color_function(s, r, g, b, a);
    *r = cr / 255.0;
    *g = cg / 255.0;
    *b = cb / 255.0;
    *a = ca / 255.0;
    return TRUE;
}

gboolean
ns_canvas_parse_color(const char *s, double *r, double *g, double *b, double *a)
{
    gboolean memo = strlen(s) < sizeof g_canvas_color_memo[0].css &&
                    ns_canvas_color_is_literal(s);
    if (memo) {
        for (guint i = 0; i < G_N_ELEMENTS(g_canvas_color_memo); i++) {
            const ns_canvas_color_memo *m = &g_canvas_color_memo[i];
            if (strcmp(m->css, s) != 0) continue;
            if (!m->ok) return FALSE;
            *r = m->r;
            *g = m->g;
            *b = m->b;
            *a = m->a;
            return TRUE;
        }
    }
    double pr = 0, pg = 0, pb = 0, pa = 0;
    gboolean ok = ns_canvas_parse_color_uncached(s, &pr, &pg, &pb, &pa);
    if (memo) {
        ns_canvas_color_memo *m = &g_canvas_color_memo[
            g_canvas_color_memo_next++ % G_N_ELEMENTS(g_canvas_color_memo)];
        g_strlcpy(m->css, s, sizeof m->css);
        m->ok = ok;
        m->r = pr;
        m->g = pg;
        m->b = pb;
        m->a = pa;
    }
    if (!ok) return FALSE;
    *r = pr;
    *g = pg;
    *b = pb;
    *a = pa;
    return TRUE;
}

ns_canvas_state *
ns_canvas_state_for(ns_js *js, const ns_node *el)
{
    if (!js || !el) return NULL;
    if (!js->canvas_states)
        js->canvas_states = g_hash_table_new_full(g_direct_hash, g_direct_equal,
                                                  NULL, ns_canvas_state_free);
    ns_canvas_state *st = g_hash_table_lookup(js->canvas_states, el);
    int w = ns_canvas_dim_from_attr(el, "width",  300);
    int h = ns_canvas_dim_from_attr(el, "height", 150);
    if (st && (st->w != w || st->h != h)) {
        ns_canvas_state_reset(st, w, h);
    } else if (!st) {
        st = g_new0(ns_canvas_state, 1);
        ns_canvas_state_reset(st, w, h);
        g_hash_table_insert(js->canvas_states, (gpointer)el, st);
    }
    return st;
}

void
ns_canvas_state_context_gone(ns_js *js, const ns_node *el, JSValueConst context)
{
    ns_canvas_state *st = js && js->canvas_states && el
        ? g_hash_table_lookup(js->canvas_states, el) : NULL;
    if (st && JS_IsObject(st->ctx2d) &&
        JS_VALUE_GET_PTR(st->ctx2d) == JS_VALUE_GET_PTR(context))
        st->ctx2d = JS_UNDEFINED;
}

void
ns_canvas_state_drop_owned(ns_js *js, const ns_node *el)
{
    if (!js || !el) return;
    if (js->linked_canvases)
        g_ptr_array_remove(js->linked_canvases, (gpointer)el);
    ns_canvas_state *st = js->canvas_states
        ? g_hash_table_lookup(js->canvas_states, el) : NULL;
    if (st && st->owned_node == el)
        g_hash_table_remove(js->canvas_states, el);
}

void
ns_canvas_state_forget_node(ns_js *js, const ns_node *n)
{
    if (!js || !js->canvas_states || !n) return;
    ns_canvas_state *st = g_hash_table_lookup(js->canvas_states, n);
    if (!st || st->owned_node == n) return;
    g_hash_table_remove(js->canvas_states, n);
}

cairo_surface_t *
ns_js_canvas_surface(ns_js *js, const ns_node *n)
{
    if (!n) return NULL;
    ns_canvas_state *st = js && js->canvas_states
        ? g_hash_table_lookup(js->canvas_states, n) : NULL;
    if (st && st->link && !st->link_source) {
        cairo_surface_t *frame = ns_offscreen_link_frame(st->link);
        if (ns_offscreen_link_is_tainted(st->link))
            st->origin_clean = FALSE;
        return frame ? frame : st->surf;
    }
    cairo_surface_t *gl = ns_webgl_canvas_surface(n);
    if (gl) return gl;
#ifdef ND_HAVE_WEBGPU
    cairo_surface_t *gpu = js && js->worker_host ? NULL : ns_webgpu_canvas_surface(n);
    if (gpu) return gpu;
#endif
    return st ? st->surf : NULL;
}

void
ns_canvas_links_present(ns_js *js)
{
    if (!js || !js->linked_canvases || !js->canvas_states) return;
    for (guint i = 0; i < js->linked_canvases->len; i++) {
        const ns_node *n = g_ptr_array_index(js->linked_canvases, i);
        ns_canvas_state *st = g_hash_table_lookup(js->canvas_states, n);
        if (!st || !st->link || !st->link_source) continue;
        cairo_surface_t *src = ns_js_canvas_surface(js, n);
        if (!src) continue;
        int w = cairo_image_surface_get_width(src);
        int h = cairo_image_surface_get_height(src);
        if (w <= 0 || h <= 0) continue;
        cairo_surface_t *copy = ns_canvas_surface_copy(src, w, h);
        if (copy) ns_offscreen_link_push(st->link, copy, !st->origin_clean);
    }
}

void
ns_canvas_links_clear(ns_js *js)
{
    if (js && js->linked_canvases) g_ptr_array_set_size(js->linked_canvases, 0);
}

static ns_canvas_state *
ns_ctx_state(JSContext *ctx, JSValueConst this_val)
{
    if (!js_from_ctx(ctx) || !ns_ctx2d_is(this_val)) return NULL;
    return ns_canvas_state_for(js_from_ctx(ctx), ns_hidden_ptr(this_val));
}

typedef struct { double pos, r, g, b, a; } ns_conic_stop;

static int
ns_conic_stop_cmp(const void *pa, const void *pb)
{
    double da = ((const ns_conic_stop *)pa)->pos;
    double db = ((const ns_conic_stop *)pb)->pos;
    return da < db ? -1 : da > db ? 1 : 0;
}

static void
ns_conic_color_at(const ns_conic_stop *stops, guint n, double t,
                  double *r, double *g, double *b, double *a)
{
    if (n == 0) { *r = *g = *b = 0; *a = 0; return; }
    if (t <= stops[0].pos) {
        *r = stops[0].r; *g = stops[0].g; *b = stops[0].b; *a = stops[0].a;
        return;
    }
    if (t >= stops[n - 1].pos) {
        *r = stops[n - 1].r; *g = stops[n - 1].g;
        *b = stops[n - 1].b; *a = stops[n - 1].a;
        return;
    }
    for (guint i = 1; i < n; i++) {
        if (t <= stops[i].pos) {
            double span = stops[i].pos - stops[i - 1].pos;
            double f = span > 0 ? (t - stops[i - 1].pos) / span : 0;
            *r = stops[i - 1].r + (stops[i].r - stops[i - 1].r) * f;
            *g = stops[i - 1].g + (stops[i].g - stops[i - 1].g) * f;
            *b = stops[i - 1].b + (stops[i].b - stops[i - 1].b) * f;
            *a = stops[i - 1].a + (stops[i].a - stops[i - 1].a) * f;
            return;
        }
    }
}

static cairo_pattern_t *
ns_ctx_build_conic_pattern(JSContext *ctx, JSValueConst obj)
{
    double cx = 0, cy = 0, angle = 0;
    JSValue v;
    v = ns_hget(ctx, obj, "_x0"); JS_ToFloat64(ctx, &cx, v); JS_FreeValue(ctx, v);
    v = ns_hget(ctx, obj, "_y0"); JS_ToFloat64(ctx, &cy, v); JS_FreeValue(ctx, v);
    v = ns_hget(ctx, obj, "_angle"); JS_ToFloat64(ctx, &angle, v); JS_FreeValue(ctx, v);

    GArray *sa = g_array_new(FALSE, FALSE, sizeof(ns_conic_stop));
    JSValue stops = ns_hget(ctx, obj, "_stops");
    if (JS_IsArray(stops)) {
        JSValue lenv = JS_GetPropertyStr(ctx, stops, "length");
        uint32_t n = 0; JS_ToUint32(ctx, &n, lenv); JS_FreeValue(ctx, lenv);
        for (uint32_t i = 0; i < n; i++) {
            JSValue s = JS_GetPropertyUint32(ctx, stops, i);
            if (JS_IsObject(s)) {
                ns_conic_stop cs = { 0, 0, 0, 0, 1 };
                JSValue f;
                f = JS_GetPropertyStr(ctx, s, "pos"); JS_ToFloat64(ctx, &cs.pos, f); JS_FreeValue(ctx, f);
                f = JS_GetPropertyStr(ctx, s, "r");   JS_ToFloat64(ctx, &cs.r,   f); JS_FreeValue(ctx, f);
                f = JS_GetPropertyStr(ctx, s, "g");   JS_ToFloat64(ctx, &cs.g,   f); JS_FreeValue(ctx, f);
                f = JS_GetPropertyStr(ctx, s, "b");   JS_ToFloat64(ctx, &cs.b,   f); JS_FreeValue(ctx, f);
                f = JS_GetPropertyStr(ctx, s, "a");   JS_ToFloat64(ctx, &cs.a,   f); JS_FreeValue(ctx, f);
                g_array_append_val(sa, cs);
            }
            JS_FreeValue(ctx, s);
        }
    }
    JS_FreeValue(ctx, stops);
    if (sa->len == 0) { g_array_free(sa, TRUE); return NULL; }
    g_array_sort(sa, ns_conic_stop_cmp);
    const ns_conic_stop *cs = &g_array_index(sa, ns_conic_stop, 0);

    cairo_pattern_t *pat = cairo_pattern_create_mesh();
    const int sectors = 256;
    const double radius = 1e5;
    for (int i = 0; i < sectors; i++) {
        double t0 = (double)i / sectors;
        double t1 = (double)(i + 1) / sectors;
        double a0 = angle + t0 * 2.0 * G_PI;
        double a1 = angle + t1 * 2.0 * G_PI;
        double r0, g0, b0, al0, r1, g1, b1, al1;
        ns_conic_color_at(cs, sa->len, t0, &r0, &g0, &b0, &al0);
        ns_conic_color_at(cs, sa->len, t1, &r1, &g1, &b1, &al1);
        cairo_mesh_pattern_begin_patch(pat);
        cairo_mesh_pattern_move_to(pat, cx, cy);
        cairo_mesh_pattern_line_to(pat, cx + radius * cos(a0), cy + radius * sin(a0));
        cairo_mesh_pattern_line_to(pat, cx + radius * cos(a1), cy + radius * sin(a1));
        cairo_mesh_pattern_line_to(pat, cx, cy);
        cairo_mesh_pattern_set_corner_color_rgba(pat, 0, r0, g0, b0, al0);
        cairo_mesh_pattern_set_corner_color_rgba(pat, 1, r0, g0, b0, al0);
        cairo_mesh_pattern_set_corner_color_rgba(pat, 2, r1, g1, b1, al1);
        cairo_mesh_pattern_set_corner_color_rgba(pat, 3, r1, g1, b1, al1);
        cairo_mesh_pattern_end_patch(pat);
    }
    g_array_free(sa, TRUE);
    return pat;
}

static cairo_pattern_t *
ns_ctx_build_pattern(JSContext *ctx, JSValueConst obj, gboolean *origin_clean)
{
    *origin_clean = TRUE;
    if (!JS_IsObject(obj)) return NULL;
    JSValue t = ns_hget(ctx, obj, "_type");
    if (!JS_IsString(t)) { JS_FreeValue(ctx, t); return NULL; }
    const char *type = JS_ToCString(ctx, t);
    JS_FreeValue(ctx, t);
    if (!type) return NULL;
    cairo_pattern_t *pat = NULL;
    if (strcmp(type, "linear") == 0) {
        double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        JSValue v;
        v = ns_hget(ctx, obj, "_x0"); JS_ToFloat64(ctx, &x0, v); JS_FreeValue(ctx, v);
        v = ns_hget(ctx, obj, "_y0"); JS_ToFloat64(ctx, &y0, v); JS_FreeValue(ctx, v);
        v = ns_hget(ctx, obj, "_x1"); JS_ToFloat64(ctx, &x1, v); JS_FreeValue(ctx, v);
        v = ns_hget(ctx, obj, "_y1"); JS_ToFloat64(ctx, &y1, v); JS_FreeValue(ctx, v);
        pat = cairo_pattern_create_linear(x0, y0, x1, y1);
    } else if (strcmp(type, "pattern") == 0) {
        JS_FreeCString(ctx, type);
        JSValue node_v = ns_hget(ctx, obj, "_node");
        int iw = 0, ih = 0;
        cairo_surface_t *img =
            ns_ctx_drawimage_source(ctx, node_v, &iw, &ih, origin_clean);
        JS_FreeValue(ctx, node_v);
        if (!img) return NULL;
        pat = cairo_pattern_create_for_surface(img);
        cairo_surface_destroy(img);
        cairo_extend_t ext = CAIRO_EXTEND_REPEAT;
        JSValue rep_v = ns_hget(ctx, obj, "_rep");
        if (JS_IsString(rep_v)) {
            const char *r = JS_ToCString(ctx, rep_v);
            if (r) {
                if      (!strcmp(r, "repeat-x"))  ext = CAIRO_EXTEND_REPEAT;
                else if (!strcmp(r, "repeat-y"))  ext = CAIRO_EXTEND_REPEAT;
                else if (!strcmp(r, "no-repeat")) ext = CAIRO_EXTEND_NONE;
                else                              ext = CAIRO_EXTEND_REPEAT;
                JS_FreeCString(ctx, r);
            }
        }
        JS_FreeValue(ctx, rep_v);
        cairo_pattern_set_extend(pat, ext);
        JSValue m = ns_hget(ctx, obj, "_matrix");
        if (JS_IsArray(m)) {
            double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
            JSValue vv;
            vv = JS_GetPropertyUint32(ctx, m, 0); JS_ToFloat64(ctx, &a, vv); JS_FreeValue(ctx, vv);
            vv = JS_GetPropertyUint32(ctx, m, 1); JS_ToFloat64(ctx, &b, vv); JS_FreeValue(ctx, vv);
            vv = JS_GetPropertyUint32(ctx, m, 2); JS_ToFloat64(ctx, &c, vv); JS_FreeValue(ctx, vv);
            vv = JS_GetPropertyUint32(ctx, m, 3); JS_ToFloat64(ctx, &d, vv); JS_FreeValue(ctx, vv);
            vv = JS_GetPropertyUint32(ctx, m, 4); JS_ToFloat64(ctx, &e, vv); JS_FreeValue(ctx, vv);
            vv = JS_GetPropertyUint32(ctx, m, 5); JS_ToFloat64(ctx, &f, vv); JS_FreeValue(ctx, vv);
            cairo_matrix_t cm;
            cairo_matrix_init(&cm, a, b, c, d, e, f);
            cairo_matrix_t inv = cm;
            if (cairo_matrix_invert(&inv) == CAIRO_STATUS_SUCCESS)
                cairo_pattern_set_matrix(pat, &inv);
        }
        JS_FreeValue(ctx, m);
        return pat;
    } else if (strcmp(type, "radial") == 0) {
        double x0 = 0, y0 = 0, r0 = 0, x1 = 0, y1 = 0, r1 = 0;
        JSValue v;
        v = ns_hget(ctx, obj, "_x0"); JS_ToFloat64(ctx, &x0, v); JS_FreeValue(ctx, v);
        v = ns_hget(ctx, obj, "_y0"); JS_ToFloat64(ctx, &y0, v); JS_FreeValue(ctx, v);
        v = ns_hget(ctx, obj, "_r0"); JS_ToFloat64(ctx, &r0, v); JS_FreeValue(ctx, v);
        v = ns_hget(ctx, obj, "_x1"); JS_ToFloat64(ctx, &x1, v); JS_FreeValue(ctx, v);
        v = ns_hget(ctx, obj, "_y1"); JS_ToFloat64(ctx, &y1, v); JS_FreeValue(ctx, v);
        v = ns_hget(ctx, obj, "_r1"); JS_ToFloat64(ctx, &r1, v); JS_FreeValue(ctx, v);
        pat = cairo_pattern_create_radial(x0, y0, r0, x1, y1, r1);
    } else if (strcmp(type, "conic") == 0) {
        JS_FreeCString(ctx, type);
        return ns_ctx_build_conic_pattern(ctx, obj);
    }
    JS_FreeCString(ctx, type);
    if (!pat) return NULL;
    JSValue stops = ns_hget(ctx, obj, "_stops");
    if (JS_IsArray(stops)) {
        JSValue lenv = JS_GetPropertyStr(ctx, stops, "length");
        uint32_t n = 0; JS_ToUint32(ctx, &n, lenv); JS_FreeValue(ctx, lenv);
        for (uint32_t i = 0; i < n; i++) {
            JSValue s = JS_GetPropertyUint32(ctx, stops, i);
            if (JS_IsObject(s)) {
                double pos = 0, r = 0, g = 0, b = 0, a = 1;
                JSValue f;
                f = JS_GetPropertyStr(ctx, s, "pos"); JS_ToFloat64(ctx, &pos, f); JS_FreeValue(ctx, f);
                f = JS_GetPropertyStr(ctx, s, "r");   JS_ToFloat64(ctx, &r,   f); JS_FreeValue(ctx, f);
                f = JS_GetPropertyStr(ctx, s, "g");   JS_ToFloat64(ctx, &g,   f); JS_FreeValue(ctx, f);
                f = JS_GetPropertyStr(ctx, s, "b");   JS_ToFloat64(ctx, &b,   f); JS_FreeValue(ctx, f);
                f = JS_GetPropertyStr(ctx, s, "a");   JS_ToFloat64(ctx, &a,   f); JS_FreeValue(ctx, f);
                cairo_pattern_add_color_stop_rgba(pat, pos, r, g, b, a);
            }
            JS_FreeValue(ctx, s);
        }
    }
    JS_FreeValue(ctx, stops);
    return pat;
}

static double
ns_ctx_global_alpha(JSContext *ctx, JSValueConst this_val)
{
    JSValue v = ns_hget(ctx, this_val, "globalAlpha");
    double ga = 1.0;
    JS_ToFloat64(ctx, &ga, v);
    JS_FreeValue(ctx, v);
    if (ga < 0) ga = 0;
    if (ga > 1) ga = 1;
    return ga;
}

static cairo_operator_t
ns_ctx_parse_composite(const char *s)
{
    if (!s)                                    return CAIRO_OPERATOR_OVER;
    if (!strcmp(s, "source-over"))             return CAIRO_OPERATOR_OVER;
    if (!strcmp(s, "source-in"))               return CAIRO_OPERATOR_IN;
    if (!strcmp(s, "source-out"))              return CAIRO_OPERATOR_OUT;
    if (!strcmp(s, "source-atop"))             return CAIRO_OPERATOR_ATOP;
    if (!strcmp(s, "destination-over"))        return CAIRO_OPERATOR_DEST_OVER;
    if (!strcmp(s, "destination-in"))          return CAIRO_OPERATOR_DEST_IN;
    if (!strcmp(s, "destination-out"))         return CAIRO_OPERATOR_DEST_OUT;
    if (!strcmp(s, "destination-atop"))        return CAIRO_OPERATOR_DEST_ATOP;
    if (!strcmp(s, "lighter"))                 return CAIRO_OPERATOR_ADD;
    if (!strcmp(s, "copy"))                    return CAIRO_OPERATOR_SOURCE;
    if (!strcmp(s, "xor"))                     return CAIRO_OPERATOR_XOR;
    if (!strcmp(s, "clear"))                   return CAIRO_OPERATOR_CLEAR;
    if (!strcmp(s, "multiply"))                return CAIRO_OPERATOR_MULTIPLY;
    if (!strcmp(s, "screen"))                  return CAIRO_OPERATOR_SCREEN;
    if (!strcmp(s, "overlay"))                 return CAIRO_OPERATOR_OVERLAY;
    if (!strcmp(s, "darken"))                  return CAIRO_OPERATOR_DARKEN;
    if (!strcmp(s, "lighten"))                 return CAIRO_OPERATOR_LIGHTEN;
    if (!strcmp(s, "color-dodge"))             return CAIRO_OPERATOR_COLOR_DODGE;
    if (!strcmp(s, "color-burn"))              return CAIRO_OPERATOR_COLOR_BURN;
    if (!strcmp(s, "hard-light"))              return CAIRO_OPERATOR_HARD_LIGHT;
    if (!strcmp(s, "soft-light"))              return CAIRO_OPERATOR_SOFT_LIGHT;
    if (!strcmp(s, "difference"))              return CAIRO_OPERATOR_DIFFERENCE;
    if (!strcmp(s, "exclusion"))               return CAIRO_OPERATOR_EXCLUSION;
    if (!strcmp(s, "hue"))                     return CAIRO_OPERATOR_HSL_HUE;
    if (!strcmp(s, "saturation"))              return CAIRO_OPERATOR_HSL_SATURATION;
    if (!strcmp(s, "color"))                   return CAIRO_OPERATOR_HSL_COLOR;
    if (!strcmp(s, "luminosity"))              return CAIRO_OPERATOR_HSL_LUMINOSITY;
    return CAIRO_OPERATOR_OVER;
}

static void
ns_ctx_apply_composite(JSContext *ctx, JSValueConst this_val, cairo_t *cr)
{
    JSValue v = ns_hget(ctx, this_val, "globalCompositeOperation");
    cairo_operator_t op = CAIRO_OPERATOR_OVER;
    if (JS_IsString(v)) {
        const char *s = JS_ToCString(ctx, v);
        if (s) { op = ns_ctx_parse_composite(s); JS_FreeCString(ctx, s); }
    }
    JS_FreeValue(ctx, v);
    cairo_set_operator(cr, op);
}

static gboolean
ns_ctx_image_smoothing(JSContext *ctx, JSValueConst this_val)
{
    JSValue v = ns_hget(ctx, this_val, "imageSmoothingEnabled");
    gboolean on = TRUE;
    if (!JS_IsUndefined(v) && !JS_IsNull(v))
        on = JS_ToBool(ctx, v) ? TRUE : FALSE;
    JS_FreeValue(ctx, v);
    return on;
}

static void
ns_ctx_sync_styles(JSContext *ctx, JSValueConst this_val, ns_canvas_state *st)
{
    JSValue v;
    if (st->fill_pattern) { cairo_pattern_destroy(st->fill_pattern); st->fill_pattern = NULL; }
    if (st->stroke_pattern) { cairo_pattern_destroy(st->stroke_pattern); st->stroke_pattern = NULL; }
    v = ns_hget(ctx, this_val, "fillStyle");
    if (JS_IsString(v)) {
        const char *s = JS_ToCString(ctx, v);
        if (s) {
            double r, g, b, a;
            if (ns_canvas_parse_color(s, &r, &g, &b, &a)) {
                st->fill_r = r; st->fill_g = g; st->fill_b = b; st->fill_a = a;
            }
            JS_FreeCString(ctx, s);
        }
    } else if (JS_IsObject(v)) {
        gboolean clean = TRUE;
        st->fill_pattern = ns_ctx_build_pattern(ctx, v, &clean);
        if (!clean) st->origin_clean = FALSE;
    }
    JS_FreeValue(ctx, v);
    v = ns_hget(ctx, this_val, "strokeStyle");
    if (JS_IsString(v)) {
        const char *s = JS_ToCString(ctx, v);
        if (s) {
            double r, g, b, a;
            if (ns_canvas_parse_color(s, &r, &g, &b, &a)) {
                st->stroke_r = r; st->stroke_g = g; st->stroke_b = b; st->stroke_a = a;
            }
            JS_FreeCString(ctx, s);
        }
    } else if (JS_IsObject(v)) {
        gboolean clean = TRUE;
        st->stroke_pattern = ns_ctx_build_pattern(ctx, v, &clean);
        if (!clean) st->origin_clean = FALSE;
    }
    JS_FreeValue(ctx, v);
    v = ns_hget(ctx, this_val, "lineWidth");
    double lw;
    if (JS_ToFloat64(ctx, &lw, v) == 0 && lw > 0) st->line_width = lw;
    JS_FreeValue(ctx, v);
    v = ns_hget(ctx, this_val, "font");
    if (JS_IsString(v)) {
        const char *s = JS_ToCString(ctx, v);
        if (s) { g_free(st->font); st->font = g_strdup(s); JS_FreeCString(ctx, s); }
    }
    JS_FreeValue(ctx, v);
    v = ns_hget(ctx, this_val, "lineCap");
    if (JS_IsString(v)) {
        const char *s = JS_ToCString(ctx, v);
        if (s) {
            if      (strcmp(s, "round")  == 0) cairo_set_line_cap(st->cr, CAIRO_LINE_CAP_ROUND);
            else if (strcmp(s, "square") == 0) cairo_set_line_cap(st->cr, CAIRO_LINE_CAP_SQUARE);
            else                                cairo_set_line_cap(st->cr, CAIRO_LINE_CAP_BUTT);
            JS_FreeCString(ctx, s);
        }
    }
    JS_FreeValue(ctx, v);
    v = ns_hget(ctx, this_val, "lineJoin");
    if (JS_IsString(v)) {
        const char *s = JS_ToCString(ctx, v);
        if (s) {
            if      (strcmp(s, "round") == 0) cairo_set_line_join(st->cr, CAIRO_LINE_JOIN_ROUND);
            else if (strcmp(s, "bevel") == 0) cairo_set_line_join(st->cr, CAIRO_LINE_JOIN_BEVEL);
            else                              cairo_set_line_join(st->cr, CAIRO_LINE_JOIN_MITER);
            JS_FreeCString(ctx, s);
        }
    }
    JS_FreeValue(ctx, v);
    v = ns_hget(ctx, this_val, "miterLimit");
    double ml;
    if (JS_ToFloat64(ctx, &ml, v) == 0 && ml > 0) cairo_set_miter_limit(st->cr, ml);
    JS_FreeValue(ctx, v);
    st->shadow_r = st->shadow_g = st->shadow_b = 0;
    st->shadow_a = 0;
    st->shadow_blur = st->shadow_ox = st->shadow_oy = 0;
    v = ns_hget(ctx, this_val, "shadowColor");
    if (JS_IsString(v)) {
        const char *s = JS_ToCString(ctx, v);
        if (s) {
            double r, g, b, a;
            if (ns_canvas_parse_color(s, &r, &g, &b, &a)) {
                st->shadow_r = r; st->shadow_g = g;
                st->shadow_b = b; st->shadow_a = a;
            }
            JS_FreeCString(ctx, s);
        }
    }
    JS_FreeValue(ctx, v);
    v = ns_hget(ctx, this_val, "shadowBlur");
    double sb = 0;
    if (JS_ToFloat64(ctx, &sb, v) == 0 && sb >= 0) st->shadow_blur = sb;
    JS_FreeValue(ctx, v);
    v = ns_hget(ctx, this_val, "shadowOffsetX");
    double sox = 0;
    if (JS_ToFloat64(ctx, &sox, v) == 0) st->shadow_ox = sox;
    JS_FreeValue(ctx, v);
    v = ns_hget(ctx, this_val, "shadowOffsetY");
    double soy = 0;
    if (JS_ToFloat64(ctx, &soy, v) == 0) st->shadow_oy = soy;
    JS_FreeValue(ctx, v);
    double dash_offset = 0;
    v = ns_hget(ctx, this_val, "lineDashOffset");
    JS_ToFloat64(ctx, &dash_offset, v);
    JS_FreeValue(ctx, v);
    v = ns_hget(ctx, this_val, "_dashes");
    if (JS_IsArray(v)) {
        uint32_t n = ns_js_array_length(ctx, v);
        if (n == 0) {
            cairo_set_dash(st->cr, NULL, 0, 0);
        } else {
            if (n > 64) n = 64;
            double dashes[64];
            double dash_sum = 0;
            for (uint32_t i = 0; i < n; i++) {
                JSValue e = JS_GetPropertyUint32(ctx, v, i);
                double d = 0; JS_ToFloat64(ctx, &d, e); JS_FreeValue(ctx, e);
                if (d < 0) d = 0;
                dashes[i] = d;
                dash_sum += d;
            }
            if (dash_sum > 0)
                cairo_set_dash(st->cr, dashes, (int)n, dash_offset);
            else
                cairo_set_dash(st->cr, NULL, 0, 0);
        }
    } else {
        cairo_set_dash(st->cr, NULL, 0, 0);
    }
    JS_FreeValue(ctx, v);
}

static gboolean
ns_ctx_has_shadow(const ns_canvas_state *st)
{
    if (!st || st->shadow_a <= 0) return FALSE;
    return st->shadow_ox != 0 || st->shadow_oy != 0 || st->shadow_blur > 0;
}

static void
ns_gauss_box_sizes(double sigma, int sizes[3])
{
    double ideal = sqrt(4.0 * sigma * sigma + 1.0);
    int lower = (int)floor(ideal);
    if (lower % 2 == 0) lower--;
    if (lower < 1) lower = 1;
    int upper = lower + 2;
    double m_ideal = (12.0 * sigma * sigma - 3.0 * lower * lower -
                      12.0 * lower - 9.0) / (-4.0 * lower - 4.0);
    int m = (int)lround(m_ideal);
    for (int i = 0; i < 3; i++) sizes[i] = i < m ? lower : upper;
}

static void
ns_box_blur_line(const uint8_t *src, uint8_t *dst, int n, int step, int radius)
{
    int size = radius * 2 + 1;
    int sum = 0;
    for (int i = 0; i < radius && i < n; i++) sum += src[i * step];
    for (int i = 0; i < n; i++) {
        int in = i + radius;
        int out = i - radius - 1;
        if (in < n) sum += src[in * step];
        if (out >= 0) sum -= src[out * step];
        dst[i * step] = (uint8_t)((sum + size / 2) / size);
    }
}

static void
ns_gaussian_blur_a8(uint8_t *data, int w, int h, int stride, double sigma)
{
    if (sigma <= 0 || w <= 0 || h <= 0) return;
    int sizes[3];
    ns_gauss_box_sizes(sigma, sizes);
    int line_max = w > h ? w : h;
    uint8_t *line = g_try_malloc((size_t)line_max * 2u);
    if (!line) return;
    uint8_t *tmp = line + line_max;
    for (int y = 0; y < h; y++) {
        uint8_t *row = data + (size_t)y * stride;
        for (int pass = 0; pass < 3; pass++) {
            int radius = (sizes[pass] - 1) / 2;
            memcpy(line, row, (size_t)w);
            ns_box_blur_line(line, row, w, 1, radius);
        }
    }
    for (int x = 0; x < w; x++) {
        for (int pass = 0; pass < 3; pass++) {
            int radius = (sizes[pass] - 1) / 2;
            for (int y = 0; y < h; y++) tmp[y] = data[(size_t)y * stride + x];
            ns_box_blur_line(tmp, line, h, 1, radius);
            for (int y = 0; y < h; y++) data[(size_t)y * stride + x] = line[y];
        }
    }
    g_free(line);
}

#define NS_SHADOW_MAX_SIGMA 256.0

static void
ns_ctx_with_shadow(JSContext *ctx, JSValueConst this_val, ns_canvas_state *st,
                   ns_ctx_drawfn draw, void *ud)
{
    if (!ns_ctx_has_shadow(st) || st->w <= 0 || st->h <= 0) {
        draw(st->cr, ud);
        return;
    }
    double sigma = MIN(st->shadow_blur / 2.0, NS_SHADOW_MAX_SIGMA);
    int pad = (int)ceil(sigma * 3.0) + 2;
    double ox = CLAMP(st->shadow_ox, -1e7, 1e7);
    double oy = CLAMP(st->shadow_oy, -1e7, 1e7);
    double ox_floor = floor(ox), oy_floor = floor(oy);
    int x0 = -(int)ox_floor - pad;
    int y0 = -(int)oy_floor - pad;
    int sw = st->w + 2 * pad + 1;
    int sh = st->h + 2 * pad + 1;
    cairo_surface_t *off = cairo_image_surface_create(CAIRO_FORMAT_A8, sw, sh);
    if (cairo_surface_status(off) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(off);
        draw(st->cr, ud);
        return;
    }
    cairo_t *ocr = cairo_create(off);
    cairo_matrix_t m;
    cairo_get_matrix(st->cr, &m);
    cairo_translate(ocr, -x0 + (ox - ox_floor), -y0 + (oy - oy_floor));
    cairo_transform(ocr, &m);
    draw(ocr, ud);
    cairo_destroy(ocr);
    cairo_surface_flush(off);
    uint8_t *data = cairo_image_surface_get_data(off);
    if (data && sigma > 0)
        ns_gaussian_blur_a8(data, sw, sh, cairo_image_surface_get_stride(off),
                            sigma);
    cairo_surface_mark_dirty(off);
    cairo_save(st->cr);
    cairo_identity_matrix(st->cr);
    ns_ctx_apply_composite(ctx, this_val, st->cr);
    cairo_set_source_rgba(st->cr, st->shadow_r, st->shadow_g, st->shadow_b,
                          st->shadow_a);
    cairo_mask_surface(st->cr, off, x0 + ox_floor, y0 + oy_floor);
    cairo_restore(st->cr);
    cairo_surface_destroy(off);
    draw(st->cr, ud);
}

static void
ns_ctx_set_fill_source_on(JSContext *ctx, JSValueConst this_val,
                          ns_canvas_state *st, cairo_t *cr)
{
    double ga = ns_ctx_global_alpha(ctx, this_val);
    if (st->fill_pattern) cairo_set_source(cr, st->fill_pattern);
    else cairo_set_source_rgba(cr, st->fill_r, st->fill_g, st->fill_b,
                               st->fill_a * ga);
}

static void
ns_ctx_set_stroke_source_on(JSContext *ctx, JSValueConst this_val,
                            ns_canvas_state *st, cairo_t *cr)
{
    double ga = ns_ctx_global_alpha(ctx, this_val);
    if (st->stroke_pattern) cairo_set_source(cr, st->stroke_pattern);
    else cairo_set_source_rgba(cr, st->stroke_r, st->stroke_g, st->stroke_b,
                               st->stroke_a * ga);
}

static void
ns_ctx_set_fill_source(JSContext *ctx, JSValueConst this_val, ns_canvas_state *st)
{
    ns_ctx_set_fill_source_on(ctx, this_val, st, st->cr);
}

static void
ns_ctx_set_stroke_source(JSContext *ctx, JSValueConst this_val, ns_canvas_state *st)
{
    ns_ctx_set_stroke_source_on(ctx, this_val, st, st->cr);
}

static void
ns_ctx_apply_draw_operator(JSContext *ctx, JSValueConst this_val,
                           const ns_canvas_state *st, cairo_t *cr)
{
    if (cr == st->cr) ns_ctx_apply_composite(ctx, this_val, cr);
    else cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
}

static void
ns_ctx_copy_line_style(cairo_t *from, cairo_t *to)
{
    cairo_set_line_cap(to, cairo_get_line_cap(from));
    cairo_set_line_join(to, cairo_get_line_join(from));
    cairo_set_miter_limit(to, cairo_get_miter_limit(from));
    int dash_count = cairo_get_dash_count(from);
    if (dash_count <= 0) {
        cairo_set_dash(to, NULL, 0, 0);
        return;
    }
    double *dashes = g_new(double, dash_count);
    double offset = 0;
    cairo_get_dash(from, dashes, &offset);
    cairo_set_dash(to, dashes, dash_count, offset);
    g_free(dashes);
}

static void
ns_paint_rect_keeping_path(cairo_t *cr, double x, double y, double w, double h,
                           gboolean stroke)
{
    cairo_path_t *current = cairo_copy_path(cr);
    cairo_new_path(cr);
    cairo_rectangle(cr, x, y, w, h);
    if (stroke) cairo_stroke(cr);
    else cairo_fill(cr);
    ns_cr_append_path(cr, current);
    cairo_path_destroy(current);
}

static void
ns_draw_fillrect(cairo_t *cr, void *vud)
{
    ns_draw_rect_ud *u = vud;
    ns_ctx_set_fill_source_on(u->ctx, u->this_val, u->st, cr);
    ns_ctx_apply_draw_operator(u->ctx, u->this_val, u->st, cr);
    ns_paint_rect_keeping_path(cr, u->x, u->y, u->w, u->h, FALSE);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
}

static void
ns_draw_strokerect(cairo_t *cr, void *vud)
{
    ns_draw_rect_ud *u = vud;
    ns_ctx_set_stroke_source_on(u->ctx, u->this_val, u->st, cr);
    ns_ctx_apply_draw_operator(u->ctx, u->this_val, u->st, cr);
    if (cr != u->st->cr) ns_ctx_copy_line_style(u->st->cr, cr);
    cairo_set_line_width(cr, u->lw);
    ns_paint_rect_keeping_path(cr, u->x, u->y, u->w, u->h, TRUE);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
}

JSValue
ns_ctx_fillRect(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    double v[4];
    if (argc < 4) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 4, v);
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    ns_ctx_sync_styles(ctx, this_val, st);
    ns_draw_rect_ud u = {
        .x = v[0], .y = v[1], .w = v[2], .h = v[3],
        .lw = st->line_width, .ctx = ctx, .this_val = this_val, .st = st,
    };
    ns_ctx_with_shadow(ctx, this_val, st, ns_draw_fillrect, &u);
    ns_js_request_repaint(js_from_ctx(ctx));
    return JS_UNDEFINED;
}

JSValue
ns_ctx_strokeRect(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    double v[4];
    if (argc < 4) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 4, v);
    if (v[2] == 0 && v[3] == 0) return JS_UNDEFINED;
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    ns_ctx_sync_styles(ctx, this_val, st);
    ns_draw_rect_ud u = {
        .x = v[0], .y = v[1], .w = v[2], .h = v[3],
        .lw = st->line_width, .ctx = ctx, .this_val = this_val, .st = st,
    };
    ns_ctx_with_shadow(ctx, this_val, st, ns_draw_strokerect, &u);
    ns_js_request_repaint(js_from_ctx(ctx));
    return JS_UNDEFINED;
}

JSValue
ns_ctx_clearRect(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    double v[4];
    if (argc < 4) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 4, v);
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    cairo_save(st->cr);
    cairo_set_operator(st->cr, CAIRO_OPERATOR_CLEAR);
    ns_paint_rect_keeping_path(st->cr, v[0], v[1], v[2], v[3], FALSE);
    cairo_restore(st->cr);
    ns_js_request_repaint(js_from_ctx(ctx));
    return JS_UNDEFINED;
}

JSValue
ns_ctx_beginPath(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    (void)argc; (void)argv;
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (st) cairo_new_path(st->cr);
    return JS_UNDEFINED;
}

JSValue
ns_ctx_closePath(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    (void)argc; (void)argv;
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (st) cairo_close_path(st->cr);
    return JS_UNDEFINED;
}

JSValue
ns_ctx_moveTo(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    double v[2];
    if (argc < 2) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 2, v);
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (st) ns_cr_move_to(st->cr, v[0], v[1]);
    return JS_UNDEFINED;
}

JSValue
ns_ctx_lineTo(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    double v[2];
    if (argc < 2) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 2, v);
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (st) ns_cr_line_to(st->cr, v[0], v[1]);
    return JS_UNDEFINED;
}

JSValue
ns_ctx_arc(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    double v[5];
    if (argc < 5) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 5, v);
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    double x = v[0], y = v[1], r = v[2], a0 = v[3], a1 = v[4];
    if (r < 0)
        return ns_canvas_throw_dom(ctx, "IndexSizeError",
                                   "arc radius must not be negative");
    gboolean ccw = argc >= 6 && JS_ToBool(ctx, argv[5]);
    if (ccw) cairo_arc_negative(st->cr, x, y, r, a0, a1);
    else     cairo_arc(st->cr, x, y, r, a0, a1);
    return JS_UNDEFINED;
}

JSValue
ns_ctx_rect(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    double v[4];
    if (argc < 4) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 4, v);
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (st) cairo_rectangle(st->cr, v[0], v[1], v[2], v[3]);
    return JS_UNDEFINED;
}

gboolean
ns_value_is_path2d(JSValueConst v)
{
    if (!JS_IsObject(v)) return FALSE;
    return JS_GetOpaque(v, ns_path2d_class_id) != NULL;
}

static void
ns_replay_path2d(cairo_t *target, JSValueConst path_v)
{
    ns_path2d *p = JS_GetOpaque(path_v, ns_path2d_class_id);
    if (!p) return;
    cairo_path_t *cp = cairo_copy_path(p->cr);
    cairo_new_path(target);
    ns_cr_append_path(target, cp);
    cairo_path_destroy(cp);
}

static gboolean
ns_str_is(const char *s, size_t len, const char *lit)
{
    return strlen(lit) == len && memcmp(s, lit, len) == 0;
}

static gboolean
ns_fill_rule_arg(JSContext *ctx, JSValueConst v, cairo_fill_rule_t *out)
{
    *out = CAIRO_FILL_RULE_WINDING;
    if (JS_IsUndefined(v)) return TRUE;
    size_t len = 0;
    const char *s = JS_ToCStringLen(ctx, &len, v);
    if (!s) return FALSE;
    gboolean ok = TRUE;
    if (ns_str_is(s, len, "evenodd")) *out = CAIRO_FILL_RULE_EVEN_ODD;
    else if (!ns_str_is(s, len, "nonzero")) {
        JS_ThrowTypeError(ctx,
            "The provided value '%s' is not a valid enum value of type "
            "CanvasFillRule.", s);
        ok = FALSE;
    }
    JS_FreeCString(ctx, s);
    return ok;
}

static gboolean
ns_ctx_path_and_rule_args(JSContext *ctx, int argc, JSValueConst *argv,
                          JSValueConst *path_v, cairo_fill_rule_t *rule)
{
    JSValueConst rule_v = JS_UNDEFINED;
    *path_v = JS_UNDEFINED;
    if (argc >= 1 && ns_value_is_path2d(argv[0])) {
        *path_v = argv[0];
        if (argc >= 2) rule_v = argv[1];
    } else if (argc >= 1) {
        rule_v = argv[0];
    }
    return ns_fill_rule_arg(ctx, rule_v, rule);
}

static cairo_path_t *
ns_ctx_apply_path_and_rule(cairo_t *cr, JSValueConst path_v,
                           cairo_fill_rule_t rule)
{
    cairo_path_t *saved = NULL;
    if (!JS_IsUndefined(path_v)) {
        saved = cairo_copy_path(cr);
        ns_replay_path2d(cr, path_v);
    }
    cairo_set_fill_rule(cr, rule);
    return saved;
}

static void
ns_ctx_restore_path(cairo_t *cr, cairo_path_t *saved)
{
    if (!saved) return;
    cairo_new_path(cr);
    ns_cr_append_path(cr, saved);
    cairo_path_destroy(saved);
}

static void
ns_draw_fillpath(cairo_t *cr, void *vud)
{
    ns_draw_path_ud *u = vud;
    if (cr != u->st->cr) {
        cairo_new_path(cr);
        if (u->snapshot) ns_cr_append_path(cr, u->snapshot);
    }
    ns_ctx_set_fill_source_on(u->ctx, u->this_val, u->st, cr);
    cairo_set_fill_rule(cr, u->fill_rule);
    ns_ctx_apply_draw_operator(u->ctx, u->this_val, u->st, cr);
    cairo_fill_preserve(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
}

static void
ns_draw_strokepath(cairo_t *cr, void *vud)
{
    ns_draw_path_ud *u = vud;
    if (cr != u->st->cr) {
        cairo_new_path(cr);
        if (u->snapshot) ns_cr_append_path(cr, u->snapshot);
        ns_ctx_copy_line_style(u->st->cr, cr);
    }
    ns_ctx_set_stroke_source_on(u->ctx, u->this_val, u->st, cr);
    ns_ctx_apply_draw_operator(u->ctx, u->this_val, u->st, cr);
    cairo_set_line_width(cr, u->lw);
    cairo_path_t *full = cairo_copy_path(cr);
    if (ns_path_has_degenerate(full)) {
        cairo_new_path(cr);
        ns_cr_append_pruned_path(cr, full);
        cairo_stroke(cr);
        ns_cr_append_path(cr, full);
    } else {
        cairo_stroke_preserve(cr);
    }
    cairo_path_destroy(full);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
}

JSValue
ns_ctx_fill(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    JSValueConst path_v;
    cairo_fill_rule_t rule;
    if (!ns_ctx_path_and_rule_args(ctx, argc, argv, &path_v, &rule))
        return JS_EXCEPTION;
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    ns_ctx_sync_styles(ctx, this_val, st);
    cairo_path_t *saved = ns_ctx_apply_path_and_rule(st->cr, path_v, rule);
    cairo_path_t *snap = ns_ctx_has_shadow(st) ? cairo_copy_path(st->cr) : NULL;
    ns_draw_path_ud u = {
        .ctx = ctx, .this_val = this_val, .st = st,
        .lw = st->line_width, .snapshot = snap,
        .fill_rule = cairo_get_fill_rule(st->cr),
    };
    ns_ctx_with_shadow(ctx, this_val, st, ns_draw_fillpath, &u);
    if (snap) cairo_path_destroy(snap);
    ns_ctx_restore_path(st->cr, saved);
    ns_js_request_repaint(js_from_ctx(ctx));
    return JS_UNDEFINED;
}

JSValue
ns_ctx_stroke(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    ns_ctx_sync_styles(ctx, this_val, st);
    cairo_path_t *saved = NULL;
    if (argc >= 1 && ns_value_is_path2d(argv[0])) {
        saved = cairo_copy_path(st->cr);
        ns_replay_path2d(st->cr, argv[0]);
    }
    cairo_path_t *snap = ns_ctx_has_shadow(st) ? cairo_copy_path(st->cr) : NULL;
    ns_draw_path_ud u = {
        .ctx = ctx, .this_val = this_val, .st = st,
        .lw = st->line_width, .snapshot = snap,
        .fill_rule = cairo_get_fill_rule(st->cr),
    };
    ns_ctx_with_shadow(ctx, this_val, st, ns_draw_strokepath, &u);
    if (snap) cairo_path_destroy(snap);
    ns_ctx_restore_path(st->cr, saved);
    ns_js_request_repaint(js_from_ctx(ctx));
    return JS_UNDEFINED;
}

static const char *ns_ctx_savable_props[] = {
    "fillStyle", "strokeStyle", "font", "textAlign", "textBaseline",
    "direction", "globalAlpha", "globalCompositeOperation",
    "shadowColor", "shadowBlur", "shadowOffsetX", "shadowOffsetY",
    "imageSmoothingEnabled", "imageSmoothingQuality",
    "lineWidth", "lineCap", "lineJoin", "miterLimit", "lineDashOffset",
    "filter", "letterSpacing", "wordSpacing",
    "fontKerning", "fontStretch", "fontVariantCaps", "textRendering",
    "_dashes",
};

static void
ns_ctx_push_state(JSContext *ctx, JSValueConst this_val, ns_canvas_state *st,
                  gboolean layer)
{
    cairo_save(st->cr);
    JSValue stack = ns_hget(ctx, this_val, "_stateStack");
    if (!JS_IsArray(stack)) {
        JS_FreeValue(ctx, stack);
        stack = JS_NewArray(ctx);
        ns_hset(ctx, this_val, "_stateStack", JS_DupValue(ctx, stack));
    }
    JSValue snap = JS_NewObjectProto(ctx, JS_NULL);
    for (gsize i = 0; i < G_N_ELEMENTS(ns_ctx_savable_props); i++) {
        JSValue v = ns_hget(ctx, this_val, ns_ctx_savable_props[i]);
        JS_DefinePropertyValueStr(ctx, snap, ns_ctx_savable_props[i], v,
                                  JS_PROP_C_W_E);
    }
    if (layer)
        JS_DefinePropertyValueStr(ctx, snap, "_layer", JS_TRUE, JS_PROP_C_W_E);
    uint32_t n = ns_js_array_length(ctx, stack);
    JS_DefinePropertyValueUint32(ctx, stack, n, snap, JS_PROP_C_W_E);
    JS_FreeValue(ctx, stack);
}

static int
ns_ctx_top_state_kind(JSContext *ctx, JSValueConst this_val)
{
    JSValue stack = ns_hget(ctx, this_val, "_stateStack");
    uint32_t n = JS_IsArray(stack) ? ns_js_array_length(ctx, stack) : 0;
    int kind = 0;
    if (n > 0) {
        JSValue snap = JS_GetPropertyUint32(ctx, stack, n - 1);
        JSValue layer = JS_GetPropertyStr(ctx, snap, "_layer");
        kind = JS_ToBool(ctx, layer) > 0 ? 2 : 1;
        JS_FreeValue(ctx, layer);
        JS_FreeValue(ctx, snap);
    }
    JS_FreeValue(ctx, stack);
    return kind;
}

static void
ns_ctx_pop_state(JSContext *ctx, JSValueConst this_val, ns_canvas_state *st)
{
    JSValue stack = ns_hget(ctx, this_val, "_stateStack");
    uint32_t n = JS_IsArray(stack) ? ns_js_array_length(ctx, stack) : 0;
    if (n == 0) {
        JS_FreeValue(ctx, stack);
        return;
    }
    JSValue snap = JS_GetPropertyUint32(ctx, stack, n - 1);
    for (gsize i = 0; i < G_N_ELEMENTS(ns_ctx_savable_props); i++) {
        JSValue v = JS_GetPropertyStr(ctx, snap, ns_ctx_savable_props[i]);
        ns_hset(ctx, this_val, ns_ctx_savable_props[i], v);
    }
    JS_FreeValue(ctx, snap);
    JSAtom len_atom = JS_NewAtom(ctx, "length");
    JS_SetProperty(ctx, stack, len_atom, JS_NewUint32(ctx, n - 1));
    JS_FreeAtom(ctx, len_atom);
    JS_FreeValue(ctx, stack);
    cairo_restore(st->cr);
}

static void
ns_ctx_unwind_states(JSContext *ctx, JSValueConst this_val, ns_canvas_state *st)
{
    int kind;
    while ((kind = ns_ctx_top_state_kind(ctx, this_val)) != 0) {
        if (kind == 2) {
            cairo_pattern_destroy(cairo_pop_group(st->cr));
            st->layer_depth--;
        }
        ns_ctx_pop_state(ctx, this_val, st);
    }
    st->layer_depth = 0;
}

JSValue
ns_ctx_save(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    (void)argc; (void)argv;
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    ns_ctx_push_state(ctx, this_val, st, FALSE);
    return JS_UNDEFINED;
}

JSValue
ns_ctx_restore(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    (void)argc; (void)argv;
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    int kind = ns_ctx_top_state_kind(ctx, this_val);
    if (kind == 2)
        return ns_canvas_throw_dom(ctx, "InvalidStateError",
            "restore() cannot close a layer; call endLayer() first.");
    if (kind == 1) ns_ctx_pop_state(ctx, this_val, st);
    return JS_UNDEFINED;
}

JSValue
ns_ctx_beginLayer(JSContext *ctx, JSValueConst this_val, int argc,
                  JSValueConst *argv)
{
    if (argc >= 1 && !JS_IsUndefined(argv[0]) && !JS_IsNull(argv[0]) &&
        !JS_IsObject(argv[0]))
        return JS_ThrowTypeError(ctx,
            "beginLayer: options must be a dictionary");
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    ns_ctx_push_state(ctx, this_val, st, TRUE);
    ns_hset(ctx, this_val, "globalAlpha", JS_NewFloat64(ctx, 1));
    ns_hset(ctx, this_val, "globalCompositeOperation",
            JS_NewString(ctx, "source-over"));
    ns_hset(ctx, this_val, "shadowColor", JS_NewString(ctx, "rgba(0, 0, 0, 0)"));
    ns_hset(ctx, this_val, "shadowBlur", JS_NewFloat64(ctx, 0));
    ns_hset(ctx, this_val, "shadowOffsetX", JS_NewFloat64(ctx, 0));
    ns_hset(ctx, this_val, "shadowOffsetY", JS_NewFloat64(ctx, 0));
    ns_hset(ctx, this_val, "filter", JS_NewString(ctx, "none"));
    cairo_push_group(st->cr);
    st->layer_depth++;
    return JS_UNDEFINED;
}

typedef struct ns_draw_layer_ud {
    JSContext *ctx;
    JSValueConst this_val;
    ns_canvas_state *st;
    cairo_pattern_t *layer;
    double ga;
} ns_draw_layer_ud;

static void
ns_draw_layer(cairo_t *cr, void *vud)
{
    ns_draw_layer_ud *u = vud;
    cairo_save(cr);
    ns_ctx_apply_draw_operator(u->ctx, u->this_val, u->st, cr);
    cairo_set_source(cr, u->layer);
    if (u->ga < 1.0 - 1e-6) cairo_paint_with_alpha(cr, u->ga);
    else                     cairo_paint(cr);
    cairo_restore(cr);
}

JSValue
ns_ctx_endLayer(JSContext *ctx, JSValueConst this_val, int argc,
                JSValueConst *argv)
{
    (void)argc; (void)argv;
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    if (ns_ctx_top_state_kind(ctx, this_val) != 2)
        return ns_canvas_throw_dom(ctx, "InvalidStateError",
            "endLayer() has no matching beginLayer().");
    cairo_pattern_t *layer = cairo_pop_group(st->cr);
    st->layer_depth--;
    ns_ctx_pop_state(ctx, this_val, st);
    ns_ctx_sync_styles(ctx, this_val, st);
    cairo_matrix_t ctm, identity;
    cairo_get_matrix(st->cr, &ctm);
    cairo_matrix_init_identity(&identity);
    cairo_pattern_set_matrix(layer, &identity);
    cairo_identity_matrix(st->cr);
    ns_draw_layer_ud u = {
        .ctx = ctx, .this_val = this_val, .st = st, .layer = layer,
        .ga = ns_ctx_global_alpha(ctx, this_val),
    };
    ns_ctx_with_shadow(ctx, this_val, st, ns_draw_layer, &u);
    cairo_set_matrix(st->cr, &ctm);
    cairo_pattern_destroy(layer);
    ns_js_request_repaint(js_from_ctx(ctx));
    return JS_UNDEFINED;
}


JSValue
ns_ctx_translate(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    double v[2];
    if (argc < 2) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 2, v);
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (st) cairo_translate(st->cr, v[0], v[1]);
    return JS_UNDEFINED;
}

JSValue
ns_ctx_scale(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    double v[2];
    if (argc < 2) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 2, v);
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (st) cairo_scale(st->cr, v[0], v[1]);
    return JS_UNDEFINED;
}

JSValue
ns_ctx_rotate(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    double angle;
    if (argc < 1) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 1, &angle);
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (st) cairo_rotate(st->cr, angle);
    return JS_UNDEFINED;
}

static gboolean
ns_canvas_font_size_token(const char *tok, double *size_px)
{
    static const struct { const char *name; double px; } keywords[] = {
        { "xx-small", 9 }, { "x-small", 10 }, { "small", 13 },
        { "medium", 16 }, { "large", 18 }, { "x-large", 24 },
        { "xx-large", 32 }, { "xxx-large", 48 },
        { "smaller", 13 }, { "larger", 19 },
    };
    for (gsize i = 0; i < G_N_ELEMENTS(keywords); i++) {
        gsize n = strlen(keywords[i].name);
        if (g_ascii_strncasecmp(tok, keywords[i].name, n) == 0 &&
            (tok[n] == '\0' || tok[n] == '/')) {
            *size_px = keywords[i].px;
            return TRUE;
        }
    }
    if (!g_ascii_isdigit(tok[0]) && tok[0] != '.') return FALSE;
    char *endp = NULL;
    double v = g_ascii_strtod(tok, &endp);
    if (!endp || endp == tok) return FALSE;
    static const struct { const char *unit; double scale; } units[] = {
        { "px", 1.0 }, { "pt", 96.0 / 72.0 }, { "pc", 16.0 },
        { "in", 96.0 }, { "cm", 96.0 / 2.54 }, { "mm", 96.0 / 25.4 },
        { "q", 96.0 / 101.6 }, { "rem", 16.0 }, { "em", 16.0 },
        { "ex", 8.0 }, { "ch", 8.0 }, { "%", 0.16 },
    };
    for (gsize i = 0; i < G_N_ELEMENTS(units); i++) {
        gsize n = strlen(units[i].unit);
        if (g_ascii_strncasecmp(endp, units[i].unit, n) == 0 &&
            (endp[n] == '\0' || endp[n] == '/')) {
            *size_px = v * units[i].scale;
            return TRUE;
        }
    }
    return FALSE;
}

static gboolean
ns_canvas_font_prefix_token(const char *tok, NsPangoFontDescription *desc)
{
    if (g_ascii_strcasecmp(tok, "italic") == 0) {
        ns_pango_font_description_set_style(desc, NS_PANGO_STYLE_ITALIC);
        return TRUE;
    }
    if (g_ascii_strcasecmp(tok, "oblique") == 0) {
        ns_pango_font_description_set_style(desc, NS_PANGO_STYLE_OBLIQUE);
        return TRUE;
    }
    if (g_ascii_strcasecmp(tok, "bold") == 0 ||
        g_ascii_strcasecmp(tok, "bolder") == 0) {
        ns_pango_font_description_set_weight(desc, NS_PANGO_WEIGHT_BOLD);
        return TRUE;
    }
    if (g_ascii_strcasecmp(tok, "lighter") == 0) {
        ns_pango_font_description_set_weight(desc, NS_PANGO_WEIGHT_LIGHT);
        return TRUE;
    }
    if (g_ascii_isdigit(tok[0])) {
        char *endp = NULL;
        gint64 weight = g_ascii_strtoll(tok, &endp, 10);
        if (endp && *endp == '\0' && weight >= 1 && weight <= 1000) {
            ns_pango_font_description_set_weight(desc, (NsPangoWeight)weight);
            return TRUE;
        }
        return FALSE;
    }
    static const char *const ignored[] = {
        "normal", "small-caps", "ultra-condensed", "extra-condensed", "condensed",
        "semi-condensed", "semi-expanded", "expanded", "extra-expanded",
        "ultra-expanded",
    };
    for (gsize i = 0; i < G_N_ELEMENTS(ignored); i++)
        if (g_ascii_strcasecmp(tok, ignored[i]) == 0) return TRUE;
    return FALSE;
}

static NsPangoFontDescription *
ns_canvas_font_desc(const char *css_font)
{
    const char *src = css_font && *css_font ? css_font : "10px sans-serif";
    NsPangoFontDescription *desc = ns_pango_font_description_new();
    char **tokens = g_strsplit_set(src, " \t\n\r\f", -1);
    double size_px = 10.0;
    gboolean found_size = FALSE;
    gboolean skip_line_height = FALSE;
    GString *family = g_string_new(NULL);
    for (char **t = tokens; *t; t++) {
        const char *tok = *t;
        if (!*tok) continue;
        if (!found_size) {
            if (ns_canvas_font_size_token(tok, &size_px)) {
                found_size = TRUE;
                const char *slash = strchr(tok, '/');
                skip_line_height = slash && slash[1] == '\0';
                continue;
            }
            if (ns_canvas_font_prefix_token(tok, desc)) continue;
            found_size = TRUE;
        }
        if (skip_line_height) {
            skip_line_height = FALSE;
            continue;
        }
        if (!family->len && tok[0] == '/') {
            skip_line_height = tok[1] == '\0';
            continue;
        }
        if (family->len) g_string_append_c(family, ' ');
        g_string_append(family, tok);
    }
    g_strfreev(tokens);
    char *pango_family = ns_css_font_family_for_pango(
        family->len ? family->str : "sans-serif");
    ns_pango_font_description_set_family(desc,
        pango_family && *pango_family ? pango_family : "sans-serif");
    g_free(pango_family);
    g_string_free(family, TRUE);
    if (!(size_px > 0)) size_px = 10;
    ns_pango_font_description_set_absolute_size(
        desc, ns_paint_pango_font_size(size_px));
    return desc;
}

static gboolean
ns_ctx_direction_is_rtl(JSContext *ctx, JSValueConst this_val)
{
    JSValue v = ns_hget(ctx, this_val, "direction");
    gboolean rtl = FALSE;
    if (JS_IsString(v)) {
        const char *s = JS_ToCString(ctx, v);
        if (s) { rtl = strcmp(s, "rtl") == 0; JS_FreeCString(ctx, s); }
    }
    JS_FreeValue(ctx, v);
    return rtl;
}

static void
ns_ctx_paint_text(JSContext *ctx, JSValueConst this_val,
                  ns_canvas_state *st, const char *text,
                  double x, double y, double max_width,
                  gboolean stroke)
{
    NsPangoLayout *layout = ns_pango_cairo_create_layout(st->cr);
    NsPangoFontDescription *desc = ns_canvas_font_desc(st->font);
    ns_pango_layout_set_font_description(layout, desc);
    ns_pango_layout_set_text(layout, text, -1);
    NsPangoRectangle ink, logical;
    ns_pango_layout_get_extents(layout, &ink, &logical);
    double baseline_offset =
        (double)ns_pango_layout_get_baseline(layout) / NS_PANGO_SCALE;
    JSValue baseline_v = ns_hget(ctx, this_val, "textBaseline");
    double dy = 0;
    if (JS_IsString(baseline_v)) {
        const char *bs = JS_ToCString(ctx, baseline_v);
        if (bs) {
            if      (!strcmp(bs, "top"))         dy = 0;
            else if (!strcmp(bs, "hanging"))     dy = -baseline_offset * 0.2;
            else if (!strcmp(bs, "middle"))      dy = -baseline_offset * 0.5;
            else if (!strcmp(bs, "ideographic")) dy = -(double)(logical.y + logical.height) / NS_PANGO_SCALE;
            else                                  dy = -baseline_offset;
            JS_FreeCString(ctx, bs);
        }
    } else {
        dy = -baseline_offset;
    }
    JS_FreeValue(ctx, baseline_v);
    gboolean rtl = ns_ctx_direction_is_rtl(ctx, this_val);
    JSValue align_v = ns_hget(ctx, this_val, "textAlign");
    double dx = 0;
    double tw = (double)logical.width / NS_PANGO_SCALE;
    const char *align = "start";
    char align_buf[16];
    if (JS_IsString(align_v)) {
        const char *as = JS_ToCString(ctx, align_v);
        if (as) {
            g_strlcpy(align_buf, as, sizeof align_buf);
            align = align_buf;
            JS_FreeCString(ctx, as);
        }
    }
    JS_FreeValue(ctx, align_v);
    if      (!strcmp(align, "center"))                       dx = -tw / 2;
    else if (!strcmp(align, "right"))                        dx = -tw;
    else if (!strcmp(align, "left"))                         dx = 0;
    else if (!strcmp(align, "end")   && !rtl)                dx = -tw;
    else if (!strcmp(align, "end")   &&  rtl)                dx = 0;
    else if (!strcmp(align, "start") &&  rtl)                dx = -tw;
    double xscale = 1.0;
    if (max_width > 0 && tw > max_width) xscale = max_width / tw;
    cairo_save(st->cr);
    ns_ctx_apply_composite(ctx, this_val, st->cr);
    cairo_translate(st->cr, x + dx * xscale, y + dy);
    if (xscale < 1.0) cairo_scale(st->cr, xscale, 1.0);
    if (stroke) {
        ns_ctx_set_stroke_source(ctx, this_val, st);
        cairo_set_line_width(st->cr, st->line_width);
        ns_cr_move_to(st->cr, 0, 0);
        ns_pango_cairo_layout_path(st->cr, layout);
        cairo_stroke(st->cr);
    } else {
        ns_ctx_set_fill_source(ctx, this_val, st);
        ns_cr_move_to(st->cr, 0, 0);
        ns_pango_cairo_show_layout(st->cr, layout);
    }
    cairo_restore(st->cr);
    ns_pango_font_description_free(desc);
    g_object_unref(layout);
}

JSValue
ns_ctx_fillText(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    if (argc < 3) return JS_UNDEFINED;
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    ns_ctx_sync_styles(ctx, this_val, st);
    const char *text = JS_ToCString(ctx, argv[0]);
    if (!text) return JS_UNDEFINED;
    double v[3];
    int n = argc >= 4 && !JS_IsUndefined(argv[3]) ? 3 : 2;
    int finite = ns_args_finite(ctx, argv + 1, n, v);
    if (finite <= 0) {
        JS_FreeCString(ctx, text);
        return finite < 0 ? JS_EXCEPTION : JS_UNDEFINED;
    }
    ns_ctx_paint_text(ctx, this_val, st, text, v[0], v[1], n == 3 ? v[2] : 0, FALSE);
    JS_FreeCString(ctx, text);
    ns_js_request_repaint(js_from_ctx(ctx));
    return JS_UNDEFINED;
}

JSValue
ns_ctx_measureText(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    double width = 0, ascent = 0, descent = 0;
    double font_ascent = 0, font_descent = 0;
    ns_canvas_state *st = argc >= 1 ? ns_ctx_state(ctx, this_val) : NULL;
    const char *text = argc >= 1 ? JS_ToCString(ctx, argv[0]) : NULL;
    if (text && st) {
        ns_ctx_sync_styles(ctx, this_val, st);
        NsPangoLayout *layout = ns_pango_cairo_create_layout(st->cr);
        NsPangoFontDescription *desc = ns_canvas_font_desc(st->font);
        ns_pango_layout_set_font_description(layout, desc);
        ns_pango_layout_set_text(layout, text, -1);
        NsPangoRectangle ink, logical;
        ns_pango_layout_get_extents(layout, &ink, &logical);
        double baseline_y = (double)ns_pango_layout_get_baseline(layout);
        width = (double)logical.width / NS_PANGO_SCALE;
        ascent  = (baseline_y - (double)ink.y) / NS_PANGO_SCALE;
        descent = ((double)(ink.y + ink.height) - baseline_y) / NS_PANGO_SCALE;
        if (ascent < 0) ascent = 0;
        if (descent < 0) descent = 0;
        NsPangoContext *pctx = ns_pango_layout_get_context(layout);
        NsPangoFontMetrics *fm = ns_pango_context_get_metrics(pctx, desc, NULL);
        if (fm) {
            font_ascent  = (double)ns_pango_font_metrics_get_ascent(fm)  / NS_PANGO_SCALE;
            font_descent = (double)ns_pango_font_metrics_get_descent(fm) / NS_PANGO_SCALE;
            ns_pango_font_metrics_unref(fm);
        }
        ns_pango_font_description_free(desc);
        g_object_unref(layout);
    }
    if (text) JS_FreeCString(ctx, text);
    const double metrics[10] = {
        width, 0, width, ascent, descent, font_ascent, font_descent,
        font_ascent * 0.8, 0, -font_descent,
    };
    return ns_textmetrics_new(ctx, ns_ctx_realm(ctx, this_val), metrics);
}

JSValue
ns_ctx_quadraticCurveTo(JSContext *ctx, JSValueConst this_val,
                        int argc, JSValueConst *argv)
{
    double v[4];
    if (argc < 4) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 4, v);
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    double cpx = v[0], cpy = v[1], x = v[2], y = v[3];
    double x0, y0;
    if (!cairo_has_current_point(st->cr))
        ns_cr_move_to(st->cr, cpx, cpy);
    cairo_get_current_point(st->cr, &x0, &y0);
    ns_cr_curve_to(st->cr,
                   x0 + 2.0 / 3.0 * (cpx - x0), y0 + 2.0 / 3.0 * (cpy - y0),
                   x  + 2.0 / 3.0 * (cpx - x),  y  + 2.0 / 3.0 * (cpy - y),
                   x, y);
    return JS_UNDEFINED;
}

JSValue
ns_ctx_bezierCurveTo(JSContext *ctx, JSValueConst this_val,
                     int argc, JSValueConst *argv)
{
    double v[6];
    if (argc < 6) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 6, v);
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (st) ns_cr_curve_to(st->cr, v[0], v[1], v[2], v[3], v[4], v[5]);
    return JS_UNDEFINED;
}

JSValue
ns_ctx_arcTo(JSContext *ctx, JSValueConst this_val,
             int argc, JSValueConst *argv)
{
    double v[5];
    if (argc < 5) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 5, v);
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    double x1 = v[0], y1 = v[1], x2 = v[2], y2 = v[3], r = v[4];
    if (r < 0)
        return ns_canvas_throw_dom(ctx, "IndexSizeError",
                                   "arcTo radius must not be negative");
    double x0, y0;
    if (!cairo_has_current_point(st->cr))
        ns_cr_move_to(st->cr, x1, y1);
    cairo_get_current_point(st->cr, &x0, &y0);
    double a1x = x0 - x1, a1y = y0 - y1;
    double a2x = x2 - x1, a2y = y2 - y1;
    double l1 = hypot(a1x, a1y), l2 = hypot(a2x, a2y);
    if (l1 == 0 || l2 == 0 || r == 0) { ns_cr_line_to(st->cr, x1, y1); return JS_UNDEFINED; }
    double u1x = a1x / l1, u1y = a1y / l1;
    double u2x = a2x / l2, u2y = a2y / l2;
    double cos_t = u1x * u2x + u1y * u2y;
    if (cos_t >= 1.0 || cos_t <= -1.0) {
        ns_cr_line_to(st->cr, x1, y1);
        return JS_UNDEFINED;
    }
    double tan_half = sqrt((1 - cos_t) / (1 + cos_t));
    double dist = r / tan_half;
    double t1x = x1 + u1x * dist, t1y = y1 + u1y * dist;
    double t2x = x1 + u2x * dist, t2y = y1 + u2y * dist;
    double bisx = (u1x + u2x), bisy = (u1y + u2y);
    double blen = hypot(bisx, bisy);
    if (blen == 0) { ns_cr_line_to(st->cr, t1x, t1y); return JS_UNDEFINED; }
    bisx /= blen; bisy /= blen;
    double cdist = sqrt(r * r + dist * dist);
    double cx = x1 + bisx * cdist, cy = y1 + bisy * cdist;
    double ang1 = atan2(t1y - cy, t1x - cx);
    double ang2 = atan2(t2y - cy, t2x - cx);
    double cross = u1x * u2y - u1y * u2x;
    ns_cr_line_to(st->cr, t1x, t1y);
    if (cross < 0) cairo_arc_negative(st->cr, cx, cy, r, ang1, ang2);
    else           cairo_arc(st->cr, cx, cy, r, ang1, ang2);
    return JS_UNDEFINED;
}

JSValue
ns_ctx_ellipse(JSContext *ctx, JSValueConst this_val,
               int argc, JSValueConst *argv)
{
    double v[7];
    if (argc < 7) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 7, v);
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    double x = v[0], y = v[1], rx = v[2], ry = v[3], rot = v[4];
    double a0 = v[5], a1 = v[6];
    if (rx < 0 || ry < 0)
        return ns_canvas_throw_dom(ctx, "IndexSizeError",
                                   "ellipse radius must not be negative");
    gboolean ccw = argc >= 8 && JS_ToBool(ctx, argv[7]);
    cairo_save(st->cr);
    cairo_translate(st->cr, x, y);
    cairo_rotate(st->cr, rot);
    cairo_scale(st->cr, rx, ry);
    if (ccw) cairo_arc_negative(st->cr, 0, 0, 1.0, a0, a1);
    else     cairo_arc(st->cr, 0, 0, 1.0, a0, a1);
    cairo_restore(st->cr);
    return JS_UNDEFINED;
}

JSValue
ns_ctx_clip(JSContext *ctx, JSValueConst this_val,
            int argc, JSValueConst *argv)
{
    JSValueConst path_v;
    cairo_fill_rule_t rule;
    if (!ns_ctx_path_and_rule_args(ctx, argc, argv, &path_v, &rule))
        return JS_EXCEPTION;
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    cairo_path_t *saved = ns_ctx_apply_path_and_rule(st->cr, path_v, rule);
    cairo_clip_preserve(st->cr);
    ns_ctx_restore_path(st->cr, saved);
    return JS_UNDEFINED;
}

static gboolean
ns_matrix_is_finite(const cairo_matrix_t *m)
{
    return isfinite(m->xx) && isfinite(m->yx) && isfinite(m->xy) &&
           isfinite(m->yy) && isfinite(m->x0) && isfinite(m->y0);
}

static int
ns_matrix_member(JSContext *ctx, JSValueConst obj, const char *name, double *out)
{
    JSValue v = JS_GetPropertyStr(ctx, obj, name);
    if (JS_IsException(v)) return -1;
    if (JS_IsUndefined(v)) return 0;
    int failed = JS_ToFloat64(ctx, out, v);
    JS_FreeValue(ctx, v);
    return failed ? -1 : 1;
}

static int
ns_matrix_from_obj(JSContext *ctx, JSValueConst v, cairo_matrix_t *m)
{
    if (!JS_IsObject(v)) return 0;
    static const char *const short_names[6] = { "a", "b", "c", "d", "e", "f" };
    static const char *const long_names[6] = { "m11", "m12", "m21", "m22", "m41", "m42" };
    double out[6] = { 1, 0, 0, 1, 0, 0 };
    for (int i = 0; i < 6; i++) {
        double s = 0, l = 0;
        int has_s = ns_matrix_member(ctx, v, short_names[i], &s);
        if (has_s < 0) return -1;
        int has_l = ns_matrix_member(ctx, v, long_names[i], &l);
        if (has_l < 0) return -1;
        if (has_s && has_l && !(s == l || (isnan(s) && isnan(l)))) {
            JS_ThrowTypeError(ctx,
                "The '%s' and '%s' members of the matrix must be equal when both are present.",
                short_names[i], long_names[i]);
            return -1;
        }
        if (has_s) out[i] = s;
        else if (has_l) out[i] = l;
    }
    cairo_matrix_init(m, out[0], out[1], out[2], out[3], out[4], out[5]);
    return 1;
}

JSValue
ns_ctx_setTransform(JSContext *ctx, JSValueConst this_val,
                    int argc, JSValueConst *argv)
{
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    cairo_matrix_t m;
    if (argc == 0) {
        cairo_identity_matrix(st->cr);
        return JS_UNDEFINED;
    }
    if (argc == 1) {
        if (JS_IsNull(argv[0]) || JS_IsUndefined(argv[0])) {
            cairo_identity_matrix(st->cr);
            return JS_UNDEFINED;
        }
        int parsed = ns_matrix_from_obj(ctx, argv[0], &m);
        if (parsed < 0) return JS_EXCEPTION;
        if (parsed == 0)
            return JS_ThrowTypeError(ctx,
                "Failed to execute 'setTransform': parameter 1 is not of type 'DOMMatrix2DInit'.");
        if (!ns_matrix_is_finite(&m)) return JS_UNDEFINED;
        cairo_set_matrix(st->cr, &m);
        return JS_UNDEFINED;
    }
    if (argc < 6)
        return JS_ThrowTypeError(ctx,
            "Failed to execute 'setTransform': 6 arguments required, but only %d present.", argc);
    double v[6];
    NS_RETURN_UNLESS_FINITE(ctx, argv, 6, v);
    cairo_matrix_init(&m, v[0], v[1], v[2], v[3], v[4], v[5]);
    cairo_set_matrix(st->cr, &m);
    return JS_UNDEFINED;
}

JSValue
ns_ctx_transform(JSContext *ctx, JSValueConst this_val,
                 int argc, JSValueConst *argv)
{
    double v[6];
    if (argc < 6) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 6, v);
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    cairo_matrix_t m;
    cairo_matrix_init(&m, v[0], v[1], v[2], v[3], v[4], v[5]);
    cairo_transform(st->cr, &m);
    return JS_UNDEFINED;
}

JSValue
ns_ctx_resetTransform(JSContext *ctx, JSValueConst this_val,
                      int argc, JSValueConst *argv)
{
    (void)argc; (void)argv;
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (st) cairo_identity_matrix(st->cr);
    return JS_UNDEFINED;
}

JSValue
ns_ctx_setLineDash(JSContext *ctx, JSValueConst this_val,
                   int argc, JSValueConst *argv)
{
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    JSValue stored = JS_NewArray(ctx);
    if (argc >= 1 && JS_IsArray(argv[0])) {
        uint32_t n = ns_js_array_length(ctx, argv[0]);
        uint32_t out = 0;
        gboolean dup = (n % 2 == 1);
        for (uint32_t pass = 0; pass < (dup ? 2u : 1u); pass++) {
            for (uint32_t i = 0; i < n; i++) {
                JSValue e = JS_GetPropertyUint32(ctx, argv[0], i);
                double d = 0;
                JS_ToFloat64(ctx, &d, e);
                JS_FreeValue(ctx, e);
                if (!isfinite(d) || d < 0) d = 0;
                JS_SetPropertyUint32(ctx, stored, out++, JS_NewFloat64(ctx, d));
            }
        }
    }
    ns_hset(ctx, this_val, "_dashes", stored);
    return JS_UNDEFINED;
}

JSValue
ns_ctx_getLineDash(JSContext *ctx, JSValueConst this_val,
                   int argc, JSValueConst *argv)
{
    (void)argc; (void)argv;
    JSValue cur = ns_hget(ctx, this_val, "_dashes");
    if (!JS_IsArray(cur)) {
        JS_FreeValue(ctx, cur);
        return JS_NewArray(ctx);
    }
    uint32_t n = ns_js_array_length(ctx, cur);
    JSValue out = JS_NewArray(ctx);
    for (uint32_t i = 0; i < n; i++) {
        JSValue e = JS_GetPropertyUint32(ctx, cur, i);
        JS_SetPropertyUint32(ctx, out, i, e);
    }
    JS_FreeValue(ctx, cur);
    return out;
}

JSValue
ns_ctx_gradient_addColorStop(JSContext *ctx, JSValueConst this_val,
                             int argc, JSValueConst *argv)
{
    if (argc < 2) return JS_UNDEFINED;
    double pos = ns_arg_d(ctx, argv[0]);
    if (!(pos >= 0.0 && pos <= 1.0))
        return ns_canvas_throw_dom(ctx, "IndexSizeError",
            "addColorStop offset must be in the range [0, 1]");
    const char *col = JS_ToCString(ctx, argv[1]);
    if (!col)
        return ns_canvas_throw_dom(ctx, "SyntaxError",
            "addColorStop color could not be parsed");
    double r, g, b, a;
    gboolean ok = ns_canvas_parse_color(col, &r, &g, &b, &a);
    JS_FreeCString(ctx, col);
    if (!ok)
        return ns_canvas_throw_dom(ctx, "SyntaxError",
            "addColorStop color could not be parsed");
    JSValue stops = ns_hget(ctx, this_val, "_stops");
    if (!JS_IsArray(stops)) {
        JS_FreeValue(ctx, stops);
        stops = JS_NewArray(ctx);
        ns_hset(ctx, this_val, "_stops", JS_DupValue(ctx, stops));
    }
    JSValue lenv = JS_GetPropertyStr(ctx, stops, "length");
    uint32_t n = 0; JS_ToUint32(ctx, &n, lenv); JS_FreeValue(ctx, lenv);
    JSValue entry = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, entry, "pos", JS_NewFloat64(ctx, pos));
    JS_SetPropertyStr(ctx, entry, "r",   JS_NewFloat64(ctx, r));
    JS_SetPropertyStr(ctx, entry, "g",   JS_NewFloat64(ctx, g));
    JS_SetPropertyStr(ctx, entry, "b",   JS_NewFloat64(ctx, b));
    JS_SetPropertyStr(ctx, entry, "a",   JS_NewFloat64(ctx, a));
    JS_SetPropertyUint32(ctx, stops, n, entry);
    JS_FreeValue(ctx, stops);
    return JS_UNDEFINED;
}

static cairo_surface_t *
ns_ctx_drawimage_source(JSContext *ctx, JSValueConst src, int *out_w, int *out_h,
                        gboolean *origin_clean)
{
    *origin_clean = TRUE;
    if (!JS_IsObject(src)) return NULL;
    ns_image_bitmap *bm = JS_GetOpaque(src, ns_image_bitmap_class_id);
    if (bm && bm->surf) {
        *out_w = bm->w;
        *out_h = bm->h;
        *origin_clean = bm->origin_clean;
        return cairo_surface_reference(bm->surf);
    }
    const ns_node *n = ns_offscreen_node(src);
    if (!n) n = ns_unwrap_element(src);
    if (!n || !n->name) return NULL;
    ns_js *js = js_from_ctx(ctx);
    if (!js) return NULL;
    if (ns_node_is_tag(n, NS_TAG_CANVAS)) {
        ns_canvas_state *st = ns_canvas_state_for(js, n);
        if (st && st->surf) {
            *out_w = st->w;
            *out_h = st->h;
            *origin_clean = st->origin_clean &&
                !(st->link && ns_offscreen_link_is_tainted(st->link));
            return cairo_surface_reference(st->surf);
        }
        return NULL;
    }
    ns_texture *tex = NULL;
    const char *source_url = NULL;
    const char *cors_allow_origin = NULL;
    gboolean cors_allow_credentials = FALSE;
    const char *crossorigin = ns_element_get_attr(n, "crossorigin");
    gboolean cors_requested = crossorigin != NULL;
    gboolean credentials_sent = crossorigin &&
        g_ascii_strcasecmp(crossorigin, "use-credentials") == 0;
    if (js->layout_root) {
        const ns_box *b = ns_box_find_by_dom(js->layout_root, n);
        if (b && b->media) {
            if (ns_node_is_tag(n, NS_TAG_IMG) && b->media->image) {
                const ns_image *im = (const ns_image *)b->media->image;
                if (im->texture) {
                    tex = im->texture;
                    source_url = im->final_url ? im->final_url : im->url;
                    cors_allow_origin = im->cors_allow_origin;
                    cors_allow_credentials = im->cors_allow_credentials;
                    if (!im->anonymous_fetch) credentials_sent = TRUE;
                }
            } else if (ns_node_is_tag(n, NS_TAG_VIDEO) && b->media->video) {
                const ns_video *v = (const ns_video *)b->media->video;
                tex = v->poster_texture;
                source_url = v->poster_url;
                cors_allow_origin = v->poster_cors_allow_origin;
                cors_allow_credentials = v->poster_cors_allow_credentials;
                cors_requested = v->poster_cors_requested;
                if (!v->poster_anonymous_fetch) credentials_sent = TRUE;
            }
        }
    }
    if (ns_node_is_tag(n, NS_TAG_VIDEO) && js->media_frame_cb) {
        const char *frame_url = NULL;
        const char *frame_cors = NULL;
        gboolean frame_cors_creds = FALSE;
        gboolean frame_cors_req = FALSE;
        gboolean frame_anon = FALSE;
        ns_texture *frame = js->media_frame_cb(n, &frame_url, &frame_cors,
                                               &frame_cors_creds,
                                               &frame_cors_req, &frame_anon,
                                               js->media_frame_user_data);
        if (frame) {
            tex = frame;
            source_url = frame_url;
            cors_allow_origin = frame_cors;
            cors_allow_credentials = frame_cors_creds;
            cors_requested = frame_cors_req;
            credentials_sent = !frame_anon;
        }
    }
    ns_image *im_cache = NULL;
    if (!tex && ns_node_is_tag(n, NS_TAG_IMG)) {
        const ns_image *im = ns_js_image_for_node(js, n);
        if (im && im->texture) {
            tex = im->texture;
            source_url = im->final_url ? im->final_url : im->url;
            cors_allow_origin = im->cors_allow_origin;
            cors_allow_credentials = im->cors_allow_credentials;
            if (!im->anonymous_fetch) credentials_sent = TRUE;
            if (!im->anim_frames) im_cache = (ns_image *)im;
        }
    }
    if (!tex) return NULL;
    *origin_clean = ns_js_resource_origin_clean(
        js, ctx, source_url,
        cors_requested ? cors_allow_origin : NULL,
        cors_requested ? cors_allow_credentials : FALSE,
        credentials_sent);
    if (im_cache && im_cache->render_surface) {
        cairo_surface_t *cached = im_cache->render_surface;
        *out_w = cairo_image_surface_get_width(cached);
        *out_h = cairo_image_surface_get_height(cached);
        return cairo_surface_reference(cached);
    }
    int iw = ns_texture_get_width(tex);
    int ih = ns_texture_get_height(tex);
    if (iw <= 0 || ih <= 0) return NULL;
    cairo_surface_t *surf =
        cairo_image_surface_create(CAIRO_FORMAT_ARGB32, iw, ih);
    if (cairo_surface_status(surf) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(surf);
        return NULL;
    }
    guchar *dst = cairo_image_surface_get_data(surf);
    int dst_stride = cairo_image_surface_get_stride(surf);
    ns_texture_download(tex, dst, (gsize)dst_stride);
    cairo_surface_mark_dirty(surf);
    *out_w = iw;
    *out_h = ih;
    if (im_cache)
        im_cache->render_surface = cairo_surface_reference(surf);
    return surf;
}

cairo_surface_t *
ns_js_drawimage_source_surface(JSContext *ctx, JSValueConst src,
                               int *out_w, int *out_h, gboolean *threw)
{
    *out_w = 0;
    *out_h = 0;
    *threw = FALSE;
    gboolean origin_clean = TRUE;
    cairo_surface_t *surf = ns_ctx_drawimage_source(ctx, src, out_w, out_h,
                                                    &origin_clean);
    if (!surf || origin_clean) return surf;
    cairo_surface_destroy(surf);
    *out_w = 0;
    *out_h = 0;
    *threw = TRUE;
    ns_canvas_throw_dom(ctx, "SecurityError",
                        "The image source is not origin-clean.");
    return NULL;
}

typedef struct ns_draw_image_ud {
    JSContext *ctx;
    JSValueConst this_val;
    ns_canvas_state *st;
    cairo_surface_t *src;
    double sx, sy, sw, sh, dx, dy, dw, dh, ga;
    gboolean smooth;
} ns_draw_image_ud;

static void
ns_draw_image(cairo_t *cr, void *vud)
{
    ns_draw_image_ud *u = vud;
    cairo_path_t *current = cairo_copy_path(cr);
    cairo_save(cr);
    ns_ctx_apply_draw_operator(u->ctx, u->this_val, u->st, cr);
    cairo_new_path(cr);
    cairo_translate(cr, u->dx, u->dy);
    cairo_scale(cr, u->dw / u->sw, u->dh / u->sh);
    cairo_translate(cr, -u->sx, -u->sy);
    cairo_rectangle(cr, u->sx, u->sy, u->sw, u->sh);
    cairo_clip(cr);
    cairo_set_source_surface(cr, u->src, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr),
                             u->smooth ? CAIRO_FILTER_BILINEAR
                                       : CAIRO_FILTER_NEAREST);
    if (u->ga < 1.0 - 1e-6) cairo_paint_with_alpha(cr, u->ga);
    else                     cairo_paint(cr);
    cairo_restore(cr);
    cairo_new_path(cr);
    ns_cr_append_path(cr, current);
    cairo_path_destroy(current);
}

static gboolean
ns_canvas_attr_is_zero(const ns_node *el, const char *name)
{
    const char *v = ns_element_get_attr(el, name);
    return v && *v && ns_parse_int(v, -1, -1, 8192) == 0;
}

typedef enum {
    NS_IMAGE_SOURCE_OK,
    NS_IMAGE_SOURCE_BAD,
    NS_IMAGE_SOURCE_THREW,
} ns_image_source_check;

static const ns_node *
ns_canvas_source_node(JSValueConst src)
{
    if (!JS_IsObject(src)) return NULL;
    const ns_node *n = ns_offscreen_node(src);
    if (!n) n = ns_unwrap_element(src);
    if (!n || !n->name) return NULL;
    if (ns_node_is_html_tag(n, NS_TAG_CANVAS) ||
        ns_node_is_html_tag(n, NS_TAG_IMG) ||
        ns_node_is_html_tag(n, NS_TAG_VIDEO) ||
        (ns_node_is_tag(n, NS_TAG_IMAGE) && (n->flags & NS_NODE_SVG_NS)))
        return n;
    return NULL;
}

static gboolean
ns_canvas_image_source_type_ok(JSContext *ctx, JSValueConst src,
                               const char *method)
{
    if (JS_IsObject(src) && JS_GetOpaque(src, ns_image_bitmap_class_id))
        return TRUE;
    if (js_from_ctx(ctx) && ns_canvas_source_node(src)) return TRUE;
    JS_ThrowTypeError(ctx,
        "Failed to execute '%s' on 'CanvasRenderingContext2D': The "
        "provided value is not a valid image source.", method);
    return FALSE;
}

static ns_image_source_check
ns_canvas_check_image_source(JSContext *ctx, JSValueConst src,
                             const char *method)
{
    ns_js *js = js_from_ctx(ctx);
    if (!ns_canvas_image_source_type_ok(ctx, src, method))
        return NS_IMAGE_SOURCE_THREW;
    ns_image_bitmap *bm = JS_GetOpaque(src, ns_image_bitmap_class_id);
    if (bm) {
        if (bm->surf) return NS_IMAGE_SOURCE_OK;
        ns_canvas_throw_dom(ctx, "InvalidStateError",
                            "The ImageBitmap has been closed.");
        return NS_IMAGE_SOURCE_THREW;
    }
    const ns_node *n = ns_canvas_source_node(src);
    if (ns_node_is_tag(n, NS_TAG_IMAGE)) return NS_IMAGE_SOURCE_BAD;
    if (ns_node_is_html_tag(n, NS_TAG_CANVAS)) {
        if (ns_canvas_attr_is_zero(n, "width") ||
            ns_canvas_attr_is_zero(n, "height")) {
            ns_canvas_throw_dom(ctx, "InvalidStateError",
                                "The canvas has a width or height of zero.");
            return NS_IMAGE_SOURCE_THREW;
        }
    } else if (ns_node_is_html_tag(n, NS_TAG_IMG)) {
        const char *img_src = ns_element_get_attr(n, "src");
        if ((!img_src || !*img_src) && !ns_element_get_attr(n, "srcset") &&
            !ns_node_is_tag(n->parent, NS_TAG_PICTURE))
            return NS_IMAGE_SOURCE_BAD;
        const ns_image *im = ns_js_image_for_node(js, n);
        if (im && im->failed && !im->texture) {
            if (!(n->flags & NS_NODE_IMG_LOAD_FIRED)) return NS_IMAGE_SOURCE_BAD;
            ns_canvas_throw_dom(ctx, "InvalidStateError",
                                "The image could not be decoded.");
            return NS_IMAGE_SOURCE_THREW;
        }
    }
    return NS_IMAGE_SOURCE_OK;
}

JSValue
ns_ctx_drawImage(JSContext *ctx, JSValueConst this_val,
                 int argc, JSValueConst *argv)
{
    if (argc < 1)
        return JS_ThrowTypeError(ctx,
            "Failed to execute 'drawImage' on 'CanvasRenderingContext2D': "
            "1 argument required, but only 0 present.");
    ns_image_source_check check =
        ns_canvas_check_image_source(ctx, argv[0], "drawImage");
    if (check == NS_IMAGE_SOURCE_THREW) return JS_EXCEPTION;
    if (check == NS_IMAGE_SOURCE_BAD) return JS_UNDEFINED;
    if (ns_canvas_source_layer_open(ctx, argv[0]))
        return ns_canvas_throw_layer_open(ctx);
    if (argc < 3) return JS_UNDEFINED;
    int sw_total = 0, sh_total = 0;
    gboolean origin_clean = TRUE;
    cairo_surface_t *src = ns_ctx_drawimage_source(ctx, argv[0],
                                                   &sw_total, &sh_total,
                                                   &origin_clean);
    if (!src || sw_total <= 0 || sh_total <= 0) {
        if (src) cairo_surface_destroy(src);
        return JS_UNDEFINED;
    }
    double sx, sy, sw, sh, dx, dy, dw, dh;
    if (argc >= 9) {
        sx = ns_arg_d(ctx, argv[1]);
        sy = ns_arg_d(ctx, argv[2]);
        sw = ns_arg_d(ctx, argv[3]);
        sh = ns_arg_d(ctx, argv[4]);
        dx = ns_arg_d(ctx, argv[5]);
        dy = ns_arg_d(ctx, argv[6]);
        dw = ns_arg_d(ctx, argv[7]);
        dh = ns_arg_d(ctx, argv[8]);
    } else if (argc >= 5) {
        sx = 0; sy = 0; sw = sw_total; sh = sh_total;
        dx = ns_arg_d(ctx, argv[1]);
        dy = ns_arg_d(ctx, argv[2]);
        dw = ns_arg_d(ctx, argv[3]);
        dh = ns_arg_d(ctx, argv[4]);
    } else {
        sx = 0; sy = 0; sw = sw_total; sh = sh_total;
        dx = ns_arg_d(ctx, argv[1]);
        dy = ns_arg_d(ctx, argv[2]);
        dw = sw_total; dh = sh_total;
    }
    if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) {
        cairo_surface_destroy(src);
        return JS_UNDEFINED;
    }
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) {
        cairo_surface_destroy(src);
        return JS_UNDEFINED;
    }
    ns_ctx_sync_styles(ctx, this_val, st);
    ns_draw_image_ud u = {
        .ctx = ctx, .this_val = this_val, .st = st, .src = src,
        .sx = sx, .sy = sy, .sw = sw, .sh = sh,
        .dx = dx, .dy = dy, .dw = dw, .dh = dh,
        .ga = ns_ctx_global_alpha(ctx, this_val),
        .smooth = ns_ctx_image_smoothing(ctx, this_val),
    };
    ns_ctx_with_shadow(ctx, this_val, st, ns_draw_image, &u);
    cairo_surface_destroy(src);
    if (!origin_clean) st->origin_clean = FALSE;
    ns_js_request_repaint(js_from_ctx(ctx));
    return JS_UNDEFINED;
}

JSValue
ns_ctx_createPattern(JSContext *ctx, JSValueConst this_val,
                     int argc, JSValueConst *argv)
{
    if (argc < 2)
        return JS_ThrowTypeError(ctx,
            "Failed to execute 'createPattern' on 'CanvasRenderingContext2D': "
            "2 arguments required, but only %d present.", argc);
    if (!ns_canvas_image_source_type_ok(ctx, argv[0], "createPattern"))
        return JS_EXCEPTION;
    size_t rlen = 0;
    const char *r = JS_IsNull(argv[1]) ? "" : JS_ToCStringLen(ctx, &rlen, argv[1]);
    if (!r) return JS_EXCEPTION;
    gboolean own = !JS_IsNull(argv[1]);
    const char *rep = NULL;
    static const char *const known[] = { "repeat", "repeat-x", "repeat-y",
                                         "no-repeat" };
    if (rlen == 0) rep = "repeat";
    for (size_t k = 0; !rep && k < G_N_ELEMENTS(known); k++)
        if (ns_str_is(r, rlen, known[k])) rep = known[k];
    JSValue obj = JS_NULL;
    ns_image_source_check check =
        ns_canvas_check_image_source(ctx, argv[0], "createPattern");
    if (check == NS_IMAGE_SOURCE_THREW) {
        obj = JS_EXCEPTION;
    } else if (check == NS_IMAGE_SOURCE_OK &&
               ns_canvas_source_layer_open(ctx, argv[0])) {
        obj = ns_canvas_throw_layer_open(ctx);
    } else if (check == NS_IMAGE_SOURCE_OK) {
        int iw = 0, ih = 0;
        gboolean origin_clean = TRUE;
        cairo_surface_t *probe = ns_ctx_drawimage_source(ctx, argv[0], &iw,
                                                         &ih, &origin_clean);
        if (probe) {
            cairo_surface_destroy(probe);
            obj = rep ? ns_pattern_new(ctx, ns_ctx_realm(ctx, this_val),
                                       argv[0], rep)
                      : ns_canvas_throw_dom(ctx, "SyntaxError",
                            "The provided repetition is not valid.");
        }
    }
    if (own) JS_FreeCString(ctx, r);
    return obj;
}

JSValue
ns_ctx_createLinearGradient(JSContext *ctx, JSValueConst this_val,
                            int argc, JSValueConst *argv)
{
    double v[4];
    if (argc < 4) return JS_NULL;
    NS_THROW_UNLESS_FINITE(ctx, argv, 4, v);
    JSValue obj = ns_gradient_new(ctx, ns_ctx_realm(ctx, this_val), "linear");
    ns_hset(ctx, obj, "_x0", JS_NewFloat64(ctx, v[0]));
    ns_hset(ctx, obj, "_y0", JS_NewFloat64(ctx, v[1]));
    ns_hset(ctx, obj, "_x1", JS_NewFloat64(ctx, v[2]));
    ns_hset(ctx, obj, "_y1", JS_NewFloat64(ctx, v[3]));
    return obj;
}

JSValue
ns_ctx_createRadialGradient(JSContext *ctx, JSValueConst this_val,
                            int argc, JSValueConst *argv)
{
    double v[6];
    if (argc < 6) return JS_NULL;
    NS_THROW_UNLESS_FINITE(ctx, argv, 6, v);
    double r0 = v[2];
    double r1 = v[5];
    if (r0 < 0.0 || r1 < 0.0)
        return ns_canvas_throw_dom(ctx, "IndexSizeError",
            "createRadialGradient radius must not be negative");
    JSValue obj = ns_gradient_new(ctx, ns_ctx_realm(ctx, this_val), "radial");
    ns_hset(ctx, obj, "_x0", JS_NewFloat64(ctx, v[0]));
    ns_hset(ctx, obj, "_y0", JS_NewFloat64(ctx, v[1]));
    ns_hset(ctx, obj, "_r0", JS_NewFloat64(ctx, r0));
    ns_hset(ctx, obj, "_x1", JS_NewFloat64(ctx, v[3]));
    ns_hset(ctx, obj, "_y1", JS_NewFloat64(ctx, v[4]));
    ns_hset(ctx, obj, "_r1", JS_NewFloat64(ctx, r1));
    return obj;
}

JSValue
ns_ctx_createConicGradient(JSContext *ctx, JSValueConst this_val,
                           int argc, JSValueConst *argv)
{
    double v[3];
    if (argc < 3) return JS_NULL;
    NS_THROW_UNLESS_FINITE(ctx, argv, 3, v);
    JSValue obj = ns_gradient_new(ctx, ns_ctx_realm(ctx, this_val), "conic");
    ns_hset(ctx, obj, "_angle", JS_NewFloat64(ctx, v[0]));
    ns_hset(ctx, obj, "_x0", JS_NewFloat64(ctx, v[1]));
    ns_hset(ctx, obj, "_y0", JS_NewFloat64(ctx, v[2]));
    return obj;
}

JSValue
ns_ctx_createImageData(JSContext *ctx, JSValueConst this_val,
                       int argc, JSValueConst *argv)
{
    int32_t w = 0, h = 0;
    if (argc >= 2) {
        if (!ns_enforce_range_long(ctx, argv[0], &w) ||
            !ns_enforce_range_long(ctx, argv[1], &h))
            return JS_EXCEPTION;
    } else if (argc == 1 && ns_hidden_is(argv[0], NS_HK_IMAGEDATA)) {
        JSValue wv = JS_GetPropertyStr(ctx, argv[0], "width");
        JSValue hv = JS_GetPropertyStr(ctx, argv[0], "height");
        JS_ToInt32(ctx, &w, wv); JS_ToInt32(ctx, &h, hv);
        JS_FreeValue(ctx, wv); JS_FreeValue(ctx, hv);
    } else {
        return JS_ThrowTypeError(ctx,
            "Failed to execute 'createImageData' on 'CanvasRenderingContext2D': "
            "2 arguments required, but only %d present.", argc);
    }
    int64_t aw = w < 0 ? -(int64_t)w : (int64_t)w;
    int64_t ah = h < 0 ? -(int64_t)h : (int64_t)h;
    if (aw == 0 || ah == 0)
        return ns_canvas_throw_dom(ctx, "IndexSizeError", aw == 0
            ? "The source width is zero or not a number."
            : "The source height is zero or not a number.");
    if (aw > 32767 || ah > 32767) return JS_ThrowRangeError(ctx, "ImageData too large");
    return ns_imagedata_new(ctx, ns_ctx_realm(ctx, this_val), (int)aw, (int)ah, NULL);
}

JSValue
ns_ctx_getImageData(JSContext *ctx, JSValueConst this_val,
                    int argc, JSValueConst *argv)
{
    (void)argc;
    int32_t sx, sy, sw, sh;
    if (!ns_enforce_range_long(ctx, argv[0], &sx) ||
        !ns_enforce_range_long(ctx, argv[1], &sy) ||
        !ns_enforce_range_long(ctx, argv[2], &sw) ||
        !ns_enforce_range_long(ctx, argv[3], &sh))
        return JS_EXCEPTION;
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (ns_canvas_state_layer_open(st)) return ns_canvas_throw_layer_open(ctx);
    if (st && !st->origin_clean)
        return ns_canvas_throw_dom(ctx, "SecurityError",
            "The canvas has been tainted by cross-origin data.");
    int64_t ox = sx, oy = sy, rw = sw, rh = sh;
    if (rw < 0) { ox += rw; rw = -rw; }
    if (rh < 0) { oy += rh; rh = -rh; }
    if (rw == 0 || rh == 0)
        return ns_canvas_throw_dom(ctx, "IndexSizeError", rw == 0
            ? "The source width is 0." : "The source height is 0.");
    if (rw > 32767 || rh > 32767)
        return JS_ThrowRangeError(ctx, "getImageData region too large");
    int dw = (int)rw, dh = (int)rh;
    uint8_t *out = g_try_malloc0((size_t)dw * (size_t)dh * 4u);
    if (!out) return JS_ThrowRangeError(ctx, "getImageData allocation failed");
    cairo_surface_t *surf = (st && st->surf) ? st->surf : NULL;
    const uint8_t *cd = NULL;
    int cw = 0, ch = 0, cs = 0;
    if (surf) {
        cw = cairo_image_surface_get_width(surf);
        ch = cairo_image_surface_get_height(surf);
        cs = cairo_image_surface_get_stride(surf);
        cairo_surface_flush(surf);
        cd = cairo_image_surface_get_data(surf);
    }
    if (cd)
    for (int y = 0; y < dh; y++) {
        int64_t srcy = oy + y;
        for (int x = 0; x < dw; x++) {
            int64_t srcx = ox + x;
            uint8_t *dst = out + ((size_t)y * (size_t)dw + (size_t)x) * 4u;
            if (srcx < 0 || srcy < 0 || srcx >= cw || srcy >= ch) continue;
            const uint8_t *p = cd + (size_t)srcy * (size_t)cs + (size_t)srcx * 4u;
            uint8_t b = p[0], g = p[1], r = p[2], a = p[3];
            if (a == 0) {
                dst[0] = 0; dst[1] = 0; dst[2] = 0; dst[3] = 0;
            } else if (a == 255) {
                dst[0] = r; dst[1] = g; dst[2] = b; dst[3] = 255;
            } else {
                dst[0] = (uint8_t)((r * 255 + a / 2) / a);
                dst[1] = (uint8_t)((g * 255 + a / 2) / a);
                dst[2] = (uint8_t)((b * 255 + a / 2) / a);
                dst[3] = a;
            }
        }
    }
    JSValue result = ns_imagedata_new(ctx, ns_ctx_realm(ctx, this_val), dw, dh, out);
    g_free(out);
    return result;
}

JSValue
ns_ctx_putImageData(JSContext *ctx, JSValueConst this_val,
                    int argc, JSValueConst *argv)
{
    if (ns_canvas_state_layer_open(ns_ctx_state(ctx, this_val)))
        return ns_canvas_throw_layer_open(ctx);
    if (argc < 3)
        return JS_ThrowTypeError(ctx,
            "Failed to execute 'putImageData' on 'CanvasRenderingContext2D': "
            "3 arguments required, but only %d present.", argc);
    if (!ns_hidden_is(argv[0], NS_HK_IMAGEDATA))
        return JS_ThrowTypeError(ctx,
            "Failed to execute 'putImageData' on 'CanvasRenderingContext2D': "
            "parameter 1 is not of type 'ImageData'.");
    int32_t dx, dy;
    if (!ns_enforce_range_long(ctx, argv[1], &dx) ||
        !ns_enforce_range_long(ctx, argv[2], &dy))
        return JS_EXCEPTION;
    int64_t rx = 0, ry = 0;
    int32_t arw = 0, arh = 0;
    if (argc >= 7) {
        int32_t arx, ary;
        if (!ns_enforce_range_long(ctx, argv[3], &arx) ||
            !ns_enforce_range_long(ctx, argv[4], &ary) ||
            !ns_enforce_range_long(ctx, argv[5], &arw) ||
            !ns_enforce_range_long(ctx, argv[6], &arh))
            return JS_EXCEPTION;
        rx = arx; ry = ary;
    }
    JSValue wv = JS_GetPropertyStr(ctx, argv[0], "width");
    if (JS_IsException(wv)) return JS_EXCEPTION;
    JSValue hv = JS_GetPropertyStr(ctx, argv[0], "height");
    if (JS_IsException(hv)) { JS_FreeValue(ctx, wv); return JS_EXCEPTION; }
    JSValue dv = JS_GetPropertyStr(ctx, argv[0], "data");
    if (JS_IsException(dv)) {
        JS_FreeValue(ctx, wv); JS_FreeValue(ctx, hv);
        return JS_EXCEPTION;
    }
    int iw = 0, ih = 0;
    int w_err = JS_ToInt32(ctx, &iw, wv);
    int h_err = w_err ? -1 : JS_ToInt32(ctx, &ih, hv);
    JS_FreeValue(ctx, wv); JS_FreeValue(ctx, hv);
    if (w_err || h_err) { JS_FreeValue(ctx, dv); return JS_EXCEPTION; }
    if (iw <= 0 || ih <= 0) { JS_FreeValue(ctx, dv); return JS_UNDEFINED; }
    if (iw > 32767 || ih > 32767) { JS_FreeValue(ctx, dv); return JS_UNDEFINED; }
    int64_t rw = argc >= 7 ? arw : iw, rh = argc >= 7 ? arh : ih;
    if (rw < 0) { rx += rw; rw = -rw; }
    if (rh < 0) { ry += rh; rh = -rh; }
    if (rx < 0)        { rw += rx; rx = 0; }
    if (ry < 0)        { rh += ry; ry = 0; }
    if (rx + rw > iw)  { rw = iw - rx; }
    if (ry + rh > ih)  { rh = ih - ry; }
    if (rw <= 0 || rh <= 0) { JS_FreeValue(ctx, dv); return JS_UNDEFINED; }

    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st || !st->surf) { JS_FreeValue(ctx, dv); return JS_UNDEFINED; }
    int cw = cairo_image_surface_get_width(st->surf);
    int ch = cairo_image_surface_get_height(st->surf);
    int cs = cairo_image_surface_get_stride(st->surf);
    cairo_surface_flush(st->surf);
    uint8_t *cd = cairo_image_surface_get_data(st->surf);
    if (!cd) { JS_FreeValue(ctx, dv); return JS_UNDEFINED; }

    size_t byte_offset = 0, byte_len = 0, bpe = 0;
    JSValue ab = JS_GetTypedArrayBuffer(ctx, dv, &byte_offset, &byte_len, &bpe);
    if (JS_IsException(ab)) { JS_FreeValue(ctx, dv); return JS_EXCEPTION; }
    size_t ab_len = 0;
    uint8_t *src = JS_GetArrayBuffer(ctx, &ab_len, ab);
    if (!src) {
        JS_FreeValue(ctx, ab); JS_FreeValue(ctx, dv);
        return JS_HasException(ctx) ? JS_EXCEPTION : JS_UNDEFINED;
    }
    if (byte_len < (size_t)iw * (size_t)ih * 4u ||
        byte_offset + byte_len > ab_len) {
        JS_FreeValue(ctx, ab); JS_FreeValue(ctx, dv);
        return JS_UNDEFINED;
    }
    src += byte_offset;
    for (int y = 0; y < rh; y++) {
        int64_t dst_y = (int64_t)dy + y;
        if (dst_y < 0 || dst_y >= ch) continue;
        for (int x = 0; x < rw; x++) {
            int64_t dst_x = (int64_t)dx + x;
            if (dst_x < 0 || dst_x >= cw) continue;
            const uint8_t *s = src + ((size_t)(ry + y) * (size_t)iw +
                                      (size_t)(rx + x)) * 4u;
            uint8_t r = s[0], g = s[1], b = s[2], a = s[3];
            uint8_t pr, pg, pb;
            if (a == 0)        { pr = 0; pg = 0; pb = 0; }
            else if (a == 255) { pr = r; pg = g; pb = b; }
            else {
                pr = (uint8_t)((r * a + 127) / 255);
                pg = (uint8_t)((g * a + 127) / 255);
                pb = (uint8_t)((b * a + 127) / 255);
            }
            uint8_t *p = cd + (size_t)dst_y * (size_t)cs +
                              (size_t)dst_x * 4u;
            p[0] = pb; p[1] = pg; p[2] = pr; p[3] = a;
        }
    }
    cairo_surface_mark_dirty(st->surf);
    JS_FreeValue(ctx, ab);
    JS_FreeValue(ctx, dv);
    ns_js_request_repaint(js_from_ctx(ctx));
    return JS_UNDEFINED;
}

JSValue
ns_ctx_strokeText(JSContext *ctx, JSValueConst this_val,
                  int argc, JSValueConst *argv)
{
    if (argc < 3) return JS_UNDEFINED;
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    ns_ctx_sync_styles(ctx, this_val, st);
    const char *text = JS_ToCString(ctx, argv[0]);
    if (!text) return JS_UNDEFINED;
    double v[3];
    int n = argc >= 4 && !JS_IsUndefined(argv[3]) ? 3 : 2;
    int finite = ns_args_finite(ctx, argv + 1, n, v);
    if (finite <= 0) {
        JS_FreeCString(ctx, text);
        return finite < 0 ? JS_EXCEPTION : JS_UNDEFINED;
    }
    ns_ctx_paint_text(ctx, this_val, st, text, v[0], v[1], n == 3 ? v[2] : 0, TRUE);
    JS_FreeCString(ctx, text);
    ns_js_request_repaint(js_from_ctx(ctx));
    return JS_UNDEFINED;
}

typedef struct ns_corner_radius {
    double x, y;
} ns_corner_radius;

static int
ns_dom_point_init_member(JSContext *ctx, JSValueConst obj, const char *name,
                         double fallback, double *out)
{
    *out = fallback;
    if (!JS_IsObject(obj)) return 0;
    JSValue v = JS_GetPropertyStr(ctx, obj, name);
    if (JS_IsException(v)) return -1;
    int rc = JS_IsUndefined(v) ? 0 : JS_ToFloat64(ctx, out, v);
    JS_FreeValue(ctx, v);
    return rc;
}

static int
ns_corner_radius_from_value(JSContext *ctx, JSValueConst v,
                            ns_corner_radius *out)
{
    if (JS_IsObject(v) || JS_IsNull(v) || JS_IsUndefined(v)) {
        double w, z;
        if (ns_dom_point_init_member(ctx, v, "w", 1, &w) ||
            ns_dom_point_init_member(ctx, v, "x", 0, &out->x) ||
            ns_dom_point_init_member(ctx, v, "y", 0, &out->y) ||
            ns_dom_point_init_member(ctx, v, "z", 0, &z))
            return -1;
        return 0;
    }
    double d = 0;
    if (JS_ToFloat64(ctx, &d, v)) return -1;
    out->x = out->y = d;
    return 0;
}

static gboolean
ns_value_is_iterable(JSContext *ctx, JSValueConst v)
{
    if (!JS_IsObject(v)) return FALSE;
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue symbol = JS_GetPropertyStr(ctx, global, "Symbol");
    JSValue iterator = JS_GetPropertyStr(ctx, symbol, "iterator");
    JSAtom atom = JS_ValueToAtom(ctx, iterator);
    JSValue method = atom != JS_ATOM_NULL ? JS_GetProperty(ctx, v, atom)
                                          : JS_UNDEFINED;
    if (atom != JS_ATOM_NULL) JS_FreeAtom(ctx, atom);
    gboolean iterable = !JS_IsUndefined(method) && !JS_IsNull(method) &&
                        !JS_IsException(method);
    if (JS_IsException(method)) JS_FreeValue(ctx, JS_GetException(ctx));
    JS_FreeValue(ctx, method);
    JS_FreeValue(ctx, iterator);
    JS_FreeValue(ctx, symbol);
    JS_FreeValue(ctx, global);
    return iterable;
}

static int
ns_round_rect_read_radii(JSContext *ctx, int argc, JSValueConst *argv,
                         ns_corner_radius radii[4], int *count)
{
    *count = 1;
    radii[0].x = radii[0].y = 0;
    if (argc < 5 || JS_IsUndefined(argv[4])) return 0;
    if (!ns_value_is_iterable(ctx, argv[4]))
        return ns_corner_radius_from_value(ctx, argv[4], &radii[0]);
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue array_ctor = JS_GetPropertyStr(ctx, global, "Array");
    JSValue from = JS_GetPropertyStr(ctx, array_ctor, "from");
    JSValue list = JS_Call(ctx, from, array_ctor, 1, &argv[4]);
    JS_FreeValue(ctx, from);
    JS_FreeValue(ctx, array_ctor);
    JS_FreeValue(ctx, global);
    if (JS_IsException(list)) return -1;
    uint32_t n = ns_js_array_length(ctx, list);
    for (uint32_t i = 0; i < n; i++) {
        ns_corner_radius r = { 0, 0 };
        JSValue e = JS_GetPropertyUint32(ctx, list, i);
        int rc = JS_IsException(e) ? -1 : ns_corner_radius_from_value(ctx, e, &r);
        JS_FreeValue(ctx, e);
        if (rc) {
            JS_FreeValue(ctx, list);
            return -1;
        }
        if (i < 4) radii[i] = r;
    }
    JS_FreeValue(ctx, list);
    *count = n > 4 ? 5 : (int)n;
    return 0;
}

static void
ns_round_rect_corner(cairo_t *cr, double kx, double ky, double ex, double ey)
{
    const double kappa = 0.5522847498307936;
    double sx, sy;
    cairo_get_current_point(cr, &sx, &sy);
    ns_cr_curve_to(cr, sx + kappa * (kx - sx), sy + kappa * (ky - sy),
                   ex + kappa * (kx - ex), ey + kappa * (ky - ey), ex, ey);
}

typedef struct {
    double x, y, w, h, sx, sy;
    ns_corner_radius ul, ur, lr, ll;
    gboolean draw;
} ns_round_rect_geom;

static JSValue
ns_round_rect_parse(JSContext *ctx, int argc, JSValueConst *argv,
                    ns_round_rect_geom *geom)
{
    geom->draw = FALSE;
    if (argc < 4)
        return JS_ThrowTypeError(ctx, "roundRect: 4 arguments required");
    double x, y, w, h;
    if (JS_ToFloat64(ctx, &x, argv[0]) || JS_ToFloat64(ctx, &y, argv[1]) ||
        JS_ToFloat64(ctx, &w, argv[2]) || JS_ToFloat64(ctx, &h, argv[3]))
        return JS_EXCEPTION;
    ns_corner_radius radii[4];
    int count = 0;
    if (ns_round_rect_read_radii(ctx, argc, argv, radii, &count))
        return JS_EXCEPTION;
    if (!isfinite(x) || !isfinite(y) || !isfinite(w) || !isfinite(h))
        return JS_UNDEFINED;
    if (count < 1 || count > 4)
        return JS_ThrowRangeError(ctx,
            "roundRect: radii must contain one to four values");
    for (int i = 0; i < count; i++) {
        if (!isfinite(radii[i].x) || !isfinite(radii[i].y))
            return JS_UNDEFINED;
        if (radii[i].x < 0 || radii[i].y < 0)
            return JS_ThrowRangeError(ctx,
                "roundRect: radii must not be negative");
    }
    ns_corner_radius ul, ur, lr, ll;
    switch (count) {
    case 4: ul = radii[0]; ur = radii[1]; lr = radii[2]; ll = radii[3]; break;
    case 3: ul = radii[0]; ur = ll = radii[1]; lr = radii[2]; break;
    case 2: ul = lr = radii[0]; ur = ll = radii[1]; break;
    default: ul = ur = lr = ll = radii[0]; break;
    }
    double aw = fabs(w), ah = fabs(h);
    double scale = 1.0;
    if (ul.x + ur.x > aw) scale = MIN(scale, aw / (ul.x + ur.x));
    if (ll.x + lr.x > aw) scale = MIN(scale, aw / (ll.x + lr.x));
    if (ul.y + ll.y > ah) scale = MIN(scale, ah / (ul.y + ll.y));
    if (ur.y + lr.y > ah) scale = MIN(scale, ah / (ur.y + lr.y));
    if (scale < 1.0) {
        ns_corner_radius *all[4] = { &ul, &ur, &lr, &ll };
        for (int i = 0; i < 4; i++) {
            all[i]->x *= scale;
            all[i]->y *= scale;
        }
    }
    geom->x = x; geom->y = y; geom->w = w; geom->h = h;
    geom->sx = w < 0 ? -1.0 : 1.0;
    geom->sy = h < 0 ? -1.0 : 1.0;
    geom->ul = ul; geom->ur = ur; geom->lr = lr; geom->ll = ll;
    geom->draw = TRUE;
    return JS_UNDEFINED;
}

static void
ns_round_rect_draw(cairo_t *cr, const ns_round_rect_geom *g)
{
    double x = g->x, y = g->y, w = g->w, h = g->h, sx = g->sx, sy = g->sy;
    ns_corner_radius ul = g->ul, ur = g->ur, lr = g->lr, ll = g->ll;
    cairo_new_sub_path(cr);
    ns_cr_move_to(cr, x + sx * ul.x, y);
    ns_cr_line_to(cr, x + w - sx * ur.x, y);
    ns_round_rect_corner(cr, x + w, y, x + w, y + sy * ur.y);
    ns_cr_line_to(cr, x + w, y + h - sy * lr.y);
    ns_round_rect_corner(cr, x + w, y + h, x + w - sx * lr.x, y + h);
    ns_cr_line_to(cr, x + sx * ll.x, y + h);
    ns_round_rect_corner(cr, x, y + h, x, y + h - sy * ll.y);
    ns_cr_line_to(cr, x, y + sy * ul.y);
    ns_round_rect_corner(cr, x, y, x + sx * ul.x, y);
    cairo_close_path(cr);
    ns_cr_move_to(cr, x, y);
}

JSValue
ns_ctx_roundRect(JSContext *ctx, JSValueConst this_val,
                 int argc, JSValueConst *argv)
{
    ns_round_rect_geom geom;
    JSValue r = ns_round_rect_parse(ctx, argc, argv, &geom);
    if (JS_IsException(r)) return r;
    if (!geom.draw) return JS_UNDEFINED;
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (st) ns_round_rect_draw(st->cr, &geom);
    return JS_UNDEFINED;
}

JSValue
ns_ctx_reset(JSContext *ctx, JSValueConst this_val,
             int argc, JSValueConst *argv)
{
    (void)argc; (void)argv;
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_UNDEFINED;
    ns_ctx_unwind_states(ctx, this_val, st);
    cairo_save(st->cr);
    cairo_identity_matrix(st->cr);
    cairo_reset_clip(st->cr);
    cairo_set_operator(st->cr, CAIRO_OPERATOR_CLEAR);
    cairo_paint(st->cr);
    cairo_restore(st->cr);
    cairo_identity_matrix(st->cr);
    cairo_new_path(st->cr);
    cairo_reset_clip(st->cr);
    cairo_set_dash(st->cr, NULL, 0, 0);
    cairo_set_line_width(st->cr, 1);
    cairo_set_line_cap(st->cr, CAIRO_LINE_CAP_BUTT);
    cairo_set_line_join(st->cr, CAIRO_LINE_JOIN_MITER);
    cairo_set_miter_limit(st->cr, 10);
    ns_ctx2d_init_state(ctx, this_val);
    g_free(st->font);
    st->font = g_strdup("10px sans-serif");
    st->fill_r = st->fill_g = st->fill_b = 0; st->fill_a = 1;
    st->stroke_r = st->stroke_g = st->stroke_b = 0; st->stroke_a = 1;
    st->line_width = 1;
    if (st->fill_pattern)   { cairo_pattern_destroy(st->fill_pattern);   st->fill_pattern = NULL; }
    if (st->stroke_pattern) { cairo_pattern_destroy(st->stroke_pattern); st->stroke_pattern = NULL; }
    st->shadow_r = st->shadow_g = st->shadow_b = 0;
    st->shadow_a = 0; st->shadow_blur = 0;
    st->shadow_ox = st->shadow_oy = 0;
    ns_js_request_repaint(js_from_ctx(ctx));
    return JS_UNDEFINED;
}

JSValue
ns_ctx_getTransform(JSContext *ctx, JSValueConst this_val,
                    int argc, JSValueConst *argv)
{
    (void)argc; (void)argv;
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    cairo_matrix_t m = { 1, 0, 0, 1, 0, 0 };
    if (st) cairo_get_matrix(st->cr, &m);
    return ns_dommatrix_make(ctx, m.xx, m.yx, m.xy, m.yy, m.x0, m.y0);
}

JSValue
ns_ctx_isPointInPath(JSContext *ctx, JSValueConst this_val,
                     int argc, JSValueConst *argv)
{
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st || argc < 2) return JS_FALSE;
    gboolean has_path = ns_value_is_path2d(argv[0]);
    if (!has_path && argc >= 4)
        return JS_ThrowTypeError(ctx,
            "Failed to execute 'isPointInPath' on "
            "'CanvasRenderingContext2D': parameter 1 is not of type 'Path2D'.");
    if (has_path && argc < 3) return JS_FALSE;
    int i = has_path ? 1 : 0;
    double xy[2];
    int finite = ns_args_finite(ctx, argv + i, 2, xy);
    if (finite < 0) return JS_EXCEPTION;
    cairo_fill_rule_t rule;
    if (!ns_fill_rule_arg(ctx, argc > (has_path ? 3 : 2)
                                   ? argv[has_path ? 3 : 2] : JS_UNDEFINED,
                          &rule))
        return JS_EXCEPTION;
    if (finite == 0) return JS_FALSE;
    st = ns_ctx_state(ctx, this_val);
    if (!st) return JS_FALSE;
    cairo_path_t *saved = NULL;
    if (has_path) {
        saved = cairo_copy_path(st->cr);
        ns_replay_path2d(st->cr, argv[0]);
    }
    double x = xy[0], y = xy[1];
    cairo_fill_rule_t prev_rule = cairo_get_fill_rule(st->cr);
    cairo_set_fill_rule(st->cr, rule);
    cairo_bool_t in = cairo_in_fill(st->cr, x, y);
    cairo_set_fill_rule(st->cr, prev_rule);
    ns_ctx_restore_path(st->cr, saved);
    return in ? JS_TRUE : JS_FALSE;
}

JSValue
ns_ctx_isPointInStroke(JSContext *ctx, JSValueConst this_val,
                       int argc, JSValueConst *argv)
{
    ns_canvas_state *st = ns_ctx_state(ctx, this_val);
    if (!st || argc < 2) return JS_FALSE;
    ns_ctx_sync_styles(ctx, this_val, st);
    int i = 0;
    cairo_path_t *saved = NULL;
    if (ns_value_is_path2d(argv[0])) {
        if (argc < 3) return JS_FALSE;
        saved = cairo_copy_path(st->cr);
        ns_replay_path2d(st->cr, argv[0]);
        i = 1;
    }
    double xy[2];
    int finite = ns_args_finite(ctx, argv + i, 2, xy);
    if (finite <= 0) {
        ns_ctx_restore_path(st->cr, saved);
        return finite < 0 ? JS_EXCEPTION : JS_FALSE;
    }
    double x = xy[0], y = xy[1];
    cairo_set_line_width(st->cr, st->line_width);
    cairo_bool_t in = cairo_in_stroke(st->cr, x, y);
    ns_ctx_restore_path(st->cr, saved);
    return in ? JS_TRUE : JS_FALSE;
}

static JSValue
ns_path2d_get_cr(JSContext *ctx, JSValueConst this_val, cairo_t **out)
{
    ns_path2d *p = JS_GetOpaque(this_val, ns_path2d_class_id);
    if (!p) return JS_ThrowTypeError(ctx, "Path2D expected");
    *out = p->cr;
    return JS_UNDEFINED;
}

JSValue
ns_path2d_moveTo(JSContext *ctx, JSValueConst this_val,
                 int argc, JSValueConst *argv)
{
    cairo_t *cr = NULL;
    JSValue err = ns_path2d_get_cr(ctx, this_val, &cr);
    if (JS_IsException(err)) return err;
    double v[2];
    if (argc < 2) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 2, v);
    ns_cr_move_to(cr, v[0], v[1]);
    return JS_UNDEFINED;
}

JSValue
ns_path2d_lineTo(JSContext *ctx, JSValueConst this_val,
                 int argc, JSValueConst *argv)
{
    cairo_t *cr = NULL;
    JSValue err = ns_path2d_get_cr(ctx, this_val, &cr);
    if (JS_IsException(err)) return err;
    double v[2];
    if (argc < 2) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 2, v);
    if (!cairo_has_current_point(cr)) ns_cr_move_to(cr, v[0], v[1]);
    ns_cr_line_to(cr, v[0], v[1]);
    return JS_UNDEFINED;
}

JSValue
ns_path2d_closePath(JSContext *ctx, JSValueConst this_val,
                    int argc, JSValueConst *argv)
{
    (void)argc; (void)argv;
    cairo_t *cr = NULL;
    JSValue err = ns_path2d_get_cr(ctx, this_val, &cr);
    if (JS_IsException(err)) return err;
    cairo_close_path(cr);
    return JS_UNDEFINED;
}

JSValue
ns_path2d_bezierCurveTo(JSContext *ctx, JSValueConst this_val,
                        int argc, JSValueConst *argv)
{
    cairo_t *cr = NULL;
    JSValue err = ns_path2d_get_cr(ctx, this_val, &cr);
    if (JS_IsException(err)) return err;
    double v[6];
    if (argc < 6) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 6, v);
    ns_cr_curve_to(cr, v[0], v[1], v[2], v[3], v[4], v[5]);
    return JS_UNDEFINED;
}

JSValue
ns_path2d_quadraticCurveTo(JSContext *ctx, JSValueConst this_val,
                           int argc, JSValueConst *argv)
{
    cairo_t *cr = NULL;
    JSValue err = ns_path2d_get_cr(ctx, this_val, &cr);
    if (JS_IsException(err)) return err;
    double v[4];
    if (argc < 4) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 4, v);
    double cpx = v[0], cpy = v[1], x = v[2], y = v[3];
    double x0, y0;
    if (!cairo_has_current_point(cr)) ns_cr_move_to(cr, cpx, cpy);
    cairo_get_current_point(cr, &x0, &y0);
    ns_cr_curve_to(cr,
                   x0 + 2.0 / 3.0 * (cpx - x0), y0 + 2.0 / 3.0 * (cpy - y0),
                   x  + 2.0 / 3.0 * (cpx - x),  y  + 2.0 / 3.0 * (cpy - y),
                   x, y);
    return JS_UNDEFINED;
}

JSValue
ns_path2d_arc(JSContext *ctx, JSValueConst this_val,
              int argc, JSValueConst *argv)
{
    cairo_t *cr = NULL;
    JSValue err = ns_path2d_get_cr(ctx, this_val, &cr);
    if (JS_IsException(err)) return err;
    double v[5];
    if (argc < 5) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 5, v);
    double x = v[0], y = v[1], r = v[2], a0 = v[3], a1 = v[4];
    if (r < 0)
        return ns_canvas_throw_dom(ctx, "IndexSizeError",
                                   "arc radius must not be negative");
    gboolean ccw = argc >= 6 && JS_ToBool(ctx, argv[5]);
    if (ccw) cairo_arc_negative(cr, x, y, r, a0, a1);
    else     cairo_arc(cr, x, y, r, a0, a1);
    return JS_UNDEFINED;
}

JSValue
ns_path2d_arcTo(JSContext *ctx, JSValueConst this_val,
                int argc, JSValueConst *argv)
{
    cairo_t *cr = NULL;
    JSValue err = ns_path2d_get_cr(ctx, this_val, &cr);
    if (JS_IsException(err)) return err;
    double v[5];
    if (argc < 5) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 5, v);
    double x1 = v[0], y1 = v[1], x2 = v[2], y2 = v[3], r = v[4];
    if (r < 0)
        return ns_canvas_throw_dom(ctx, "IndexSizeError",
                                   "arcTo radius must not be negative");
    if (!cairo_has_current_point(cr)) ns_cr_move_to(cr, x1, y1);
    double x0, y0;
    cairo_get_current_point(cr, &x0, &y0);
    double a1x = x0 - x1, a1y = y0 - y1;
    double a2x = x2 - x1, a2y = y2 - y1;
    double l1 = hypot(a1x, a1y), l2 = hypot(a2x, a2y);
    if (l1 == 0 || l2 == 0 || r == 0) { ns_cr_line_to(cr, x1, y1); return JS_UNDEFINED; }
    double u1x = a1x / l1, u1y = a1y / l1;
    double u2x = a2x / l2, u2y = a2y / l2;
    double cos_t = u1x * u2x + u1y * u2y;
    if (cos_t >= 1.0 || cos_t <= -1.0) { ns_cr_line_to(cr, x1, y1); return JS_UNDEFINED; }
    double tan_half = sqrt((1 - cos_t) / (1 + cos_t));
    double dist = r / tan_half;
    double t1x = x1 + u1x * dist, t1y = y1 + u1y * dist;
    double t2x = x1 + u2x * dist, t2y = y1 + u2y * dist;
    double bisx = (u1x + u2x), bisy = (u1y + u2y);
    double blen = hypot(bisx, bisy);
    if (blen == 0) { ns_cr_line_to(cr, t1x, t1y); return JS_UNDEFINED; }
    bisx /= blen; bisy /= blen;
    double cdist = sqrt(r * r + dist * dist);
    double cx = x1 + bisx * cdist, cy = y1 + bisy * cdist;
    double ang1 = atan2(t1y - cy, t1x - cx);
    double ang2 = atan2(t2y - cy, t2x - cx);
    double cross = u1x * u2y - u1y * u2x;
    ns_cr_line_to(cr, t1x, t1y);
    if (cross < 0) cairo_arc_negative(cr, cx, cy, r, ang1, ang2);
    else           cairo_arc(cr, cx, cy, r, ang1, ang2);
    (void)t2x; (void)t2y;
    return JS_UNDEFINED;
}

JSValue
ns_path2d_ellipse(JSContext *ctx, JSValueConst this_val,
                  int argc, JSValueConst *argv)
{
    cairo_t *cr = NULL;
    JSValue err = ns_path2d_get_cr(ctx, this_val, &cr);
    if (JS_IsException(err)) return err;
    double v[7];
    if (argc < 7) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 7, v);
    double x = v[0], y = v[1], rx = v[2], ry = v[3], rot = v[4];
    double a0 = v[5], a1 = v[6];
    if (rx < 0 || ry < 0)
        return ns_canvas_throw_dom(ctx, "IndexSizeError",
                                   "ellipse radius must not be negative");
    gboolean ccw = argc >= 8 && JS_ToBool(ctx, argv[7]);
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_rotate(cr, rot);
    cairo_scale(cr, rx, ry);
    if (ccw) cairo_arc_negative(cr, 0, 0, 1.0, a0, a1);
    else     cairo_arc(cr, 0, 0, 1.0, a0, a1);
    cairo_restore(cr);
    return JS_UNDEFINED;
}

JSValue
ns_path2d_rect(JSContext *ctx, JSValueConst this_val,
               int argc, JSValueConst *argv)
{
    cairo_t *cr = NULL;
    JSValue err = ns_path2d_get_cr(ctx, this_val, &cr);
    if (JS_IsException(err)) return err;
    double v[4];
    if (argc < 4) return JS_UNDEFINED;
    NS_RETURN_UNLESS_FINITE(ctx, argv, 4, v);
    cairo_rectangle(cr, v[0], v[1], v[2], v[3]);
    return JS_UNDEFINED;
}

JSValue
ns_path2d_roundRect(JSContext *ctx, JSValueConst this_val,
                    int argc, JSValueConst *argv)
{
    ns_round_rect_geom geom;
    JSValue r = ns_round_rect_parse(ctx, argc, argv, &geom);
    if (JS_IsException(r)) return r;
    if (!geom.draw) return JS_UNDEFINED;
    cairo_t *cr = NULL;
    JSValue err = ns_path2d_get_cr(ctx, this_val, &cr);
    if (JS_IsException(err)) return err;
    ns_round_rect_draw(cr, &geom);
    return JS_UNDEFINED;
}

JSValue
ns_path2d_addPath(JSContext *ctx, JSValueConst this_val,
                  int argc, JSValueConst *argv)
{
    cairo_t *cr = NULL;
    JSValue err = ns_path2d_get_cr(ctx, this_val, &cr);
    if (JS_IsException(err)) return err;
    if (argc < 1 || !ns_value_is_path2d(argv[0])) return JS_UNDEFINED;
    ns_path2d *src = JS_GetOpaque(argv[0], ns_path2d_class_id);
    if (!src) return JS_UNDEFINED;
    cairo_matrix_t m;
    cairo_matrix_init_identity(&m);
    if (argc >= 2 && JS_IsObject(argv[1])) {
        int parsed = ns_matrix_from_obj(ctx, argv[1], &m);
        if (parsed < 0) return JS_EXCEPTION;
        if (!ns_matrix_is_finite(&m)) return JS_UNDEFINED;
    }
    cairo_path_t *cp = cairo_copy_path(src->cr);
    cairo_save(cr);
    cairo_transform(cr, &m);
    ns_cr_append_path(cr, cp);
    cairo_path_destroy(cp);
    cairo_restore(cr);
    return JS_UNDEFINED;
}

static const char *
ns_svg_skip_ws(const char *p)
{
    while (*p && (g_ascii_isspace(*p) || *p == ',')) p++;
    return p;
}

static gboolean
ns_svg_read_number(const char **pp, double *out)
{
    const char *p = ns_svg_skip_ws(*pp);
    char *end = NULL;
    double v = g_ascii_strtod(p, &end);
    if (end == p) return FALSE;
    *out = v;
    *pp = end;
    return TRUE;
}

static void
ns_path2d_arc_svg(cairo_t *cr, double x1, double y1,
                  double rx, double ry, double phi_deg,
                  gboolean large_arc, gboolean sweep,
                  double x2, double y2)
{
    if (rx == 0 || ry == 0) { ns_cr_line_to(cr, x2, y2); return; }
    rx = fabs(rx); ry = fabs(ry);
    double phi = phi_deg * G_PI / 180.0;
    double cos_phi = cos(phi), sin_phi = sin(phi);
    double dx = (x1 - x2) / 2.0, dy = (y1 - y2) / 2.0;
    double x1p =  cos_phi * dx + sin_phi * dy;
    double y1p = -sin_phi * dx + cos_phi * dy;
    double rx2 = rx * rx, ry2 = ry * ry;
    double x1p2 = x1p * x1p, y1p2 = y1p * y1p;
    double radii_check = x1p2 / rx2 + y1p2 / ry2;
    if (radii_check > 1) {
        double s = sqrt(radii_check);
        rx *= s; ry *= s; rx2 = rx * rx; ry2 = ry * ry;
    }
    double sign = (large_arc == sweep) ? -1.0 : 1.0;
    double denom = rx2 * y1p2 + ry2 * x1p2;
    double frac = (rx2 * ry2 - denom) / denom;
    if (frac < 0) frac = 0;
    double factor = sign * sqrt(frac);
    double cxp = factor * (rx * y1p) / ry;
    double cyp = factor * -(ry * x1p) / rx;
    double cx = cos_phi * cxp - sin_phi * cyp + (x1 + x2) / 2.0;
    double cy = sin_phi * cxp + cos_phi * cyp + (y1 + y2) / 2.0;
    double a1 = atan2((y1p - cyp) / ry, (x1p - cxp) / rx);
    double a2 = atan2((-y1p - cyp) / ry, (-x1p - cxp) / rx);
    cairo_save(cr);
    cairo_translate(cr, cx, cy);
    cairo_rotate(cr, phi);
    cairo_scale(cr, rx, ry);
    if (sweep) {
        if (a2 < a1) a2 += 2 * G_PI;
        cairo_arc(cr, 0, 0, 1.0, a1, a2);
    } else {
        if (a2 > a1) a2 -= 2 * G_PI;
        cairo_arc_negative(cr, 0, 0, 1.0, a1, a2);
    }
    cairo_restore(cr);
}

static void
ns_path2d_parse_svg(cairo_t *cr, const char *d)
{
    if (!d) return;
    const char *p = d;
    double cx = 0, cy = 0;
    double sx = 0, sy = 0;
    double last_cx = 0, last_cy = 0;
    double last_qx = 0, last_qy = 0;
    char prev_cmd = 0;
    char cmd = 0;
    while (*p) {
        p = ns_svg_skip_ws(p);
        if (!*p) break;
        if (g_ascii_isalpha(*p)) {
            cmd = *p++;
        } else if (cmd == 0) {
            break;
        } else if (cmd == 'M') {
            cmd = 'L';
        } else if (cmd == 'm') {
            cmd = 'l';
        } else if (cmd == 'Z' || cmd == 'z') {
            break;
        }
        double x, y, x1, y1, x2, y2, rx, ry, rot, large, sweep;
        gboolean rel = g_ascii_islower(cmd);
        switch (cmd) {
        case 'M': case 'm':
            if (!ns_svg_read_number(&p, &x) || !ns_svg_read_number(&p, &y)) return;
            if (rel) { x += cx; y += cy; }
            ns_cr_move_to(cr, x, y);
            cx = x; cy = y; sx = x; sy = y;
            break;
        case 'L': case 'l':
            if (!ns_svg_read_number(&p, &x) || !ns_svg_read_number(&p, &y)) return;
            if (rel) { x += cx; y += cy; }
            ns_cr_line_to(cr, x, y);
            cx = x; cy = y;
            break;
        case 'H': case 'h':
            if (!ns_svg_read_number(&p, &x)) return;
            if (rel) x += cx;
            ns_cr_line_to(cr, x, cy);
            cx = x;
            break;
        case 'V': case 'v':
            if (!ns_svg_read_number(&p, &y)) return;
            if (rel) y += cy;
            ns_cr_line_to(cr, cx, y);
            cy = y;
            break;
        case 'Z': case 'z':
            cairo_close_path(cr);
            cx = sx; cy = sy;
            break;
        case 'C': case 'c':
            if (!ns_svg_read_number(&p, &x1) || !ns_svg_read_number(&p, &y1) ||
                !ns_svg_read_number(&p, &x2) || !ns_svg_read_number(&p, &y2) ||
                !ns_svg_read_number(&p, &x)  || !ns_svg_read_number(&p, &y)) return;
            if (rel) { x1 += cx; y1 += cy; x2 += cx; y2 += cy; x += cx; y += cy; }
            ns_cr_curve_to(cr, x1, y1, x2, y2, x, y);
            last_cx = x2; last_cy = y2;
            cx = x; cy = y;
            break;
        case 'S': case 's':
            if (!ns_svg_read_number(&p, &x2) || !ns_svg_read_number(&p, &y2) ||
                !ns_svg_read_number(&p, &x)  || !ns_svg_read_number(&p, &y)) return;
            if (rel) { x2 += cx; y2 += cy; x += cx; y += cy; }
            if (prev_cmd == 'C' || prev_cmd == 'c' ||
                prev_cmd == 'S' || prev_cmd == 's') {
                x1 = 2 * cx - last_cx; y1 = 2 * cy - last_cy;
            } else { x1 = cx; y1 = cy; }
            ns_cr_curve_to(cr, x1, y1, x2, y2, x, y);
            last_cx = x2; last_cy = y2;
            cx = x; cy = y;
            break;
        case 'Q': case 'q':
            if (!ns_svg_read_number(&p, &x1) || !ns_svg_read_number(&p, &y1) ||
                !ns_svg_read_number(&p, &x)  || !ns_svg_read_number(&p, &y)) return;
            if (rel) { x1 += cx; y1 += cy; x += cx; y += cy; }
            ns_cr_curve_to(cr,
                cx + 2.0 / 3.0 * (x1 - cx), cy + 2.0 / 3.0 * (y1 - cy),
                x  + 2.0 / 3.0 * (x1 - x),  y  + 2.0 / 3.0 * (y1 - y),
                x, y);
            last_qx = x1; last_qy = y1;
            cx = x; cy = y;
            break;
        case 'T': case 't':
            if (!ns_svg_read_number(&p, &x)  || !ns_svg_read_number(&p, &y)) return;
            if (rel) { x += cx; y += cy; }
            if (prev_cmd == 'Q' || prev_cmd == 'q' ||
                prev_cmd == 'T' || prev_cmd == 't') {
                x1 = 2 * cx - last_qx; y1 = 2 * cy - last_qy;
            } else { x1 = cx; y1 = cy; }
            ns_cr_curve_to(cr,
                cx + 2.0 / 3.0 * (x1 - cx), cy + 2.0 / 3.0 * (y1 - cy),
                x  + 2.0 / 3.0 * (x1 - x),  y  + 2.0 / 3.0 * (y1 - y),
                x, y);
            last_qx = x1; last_qy = y1;
            cx = x; cy = y;
            break;
        case 'A': case 'a':
            if (!ns_svg_read_number(&p, &rx)    || !ns_svg_read_number(&p, &ry) ||
                !ns_svg_read_number(&p, &rot)   ||
                !ns_svg_read_number(&p, &large) || !ns_svg_read_number(&p, &sweep) ||
                !ns_svg_read_number(&p, &x)     || !ns_svg_read_number(&p, &y)) return;
            if (rel) { x += cx; y += cy; }
            ns_path2d_arc_svg(cr, cx, cy, rx, ry, rot,
                              large != 0, sweep != 0, x, y);
            cx = x; cy = y;
            break;
        default:
            return;
        }
        prev_cmd = cmd;
    }
}

JSValue
ns_path2d_ctor(JSContext *ctx, JSValueConst this_val,
               int argc, JSValueConst *argv)
{
    if (JS_IsUndefined(this_val)) return ns_api_throw_new_required(ctx, "Path2D");
    ns_path2d *p = g_new0(ns_path2d, 1);
    p->rs = cairo_recording_surface_create(CAIRO_CONTENT_COLOR_ALPHA, NULL);
    p->cr = cairo_create(p->rs);
    JSValue proto = ns_api_proto_of_ctor(ctx, this_val, "Path2D");
    JSValue obj = JS_IsObject(proto)
        ? JS_NewObjectProtoClass(ctx, proto, ns_path2d_class_id)
        : JS_NewObjectClass(ctx, ns_path2d_class_id);
    JS_FreeValue(ctx, proto);
    JS_SetOpaque(obj, p);
    if (argc >= 1 && ns_value_is_path2d(argv[0])) {
        ns_path2d *src = JS_GetOpaque(argv[0], ns_path2d_class_id);
        if (src) {
            cairo_path_t *cp = cairo_copy_path(src->cr);
            ns_cr_append_path(p->cr, cp);
            cairo_path_destroy(cp);
        }
    } else if (argc >= 1 && JS_IsString(argv[0])) {
        const char *d = JS_ToCString(ctx, argv[0]);
        if (d) { ns_path2d_parse_svg(p->cr, d); JS_FreeCString(ctx, d); }
    }
    return obj;
}

JSValue
ns_ctx_get_attrs(JSContext *ctx, JSValueConst this_val,
                 int argc, JSValueConst *argv)
{
    (void)argc; (void)argv;
    JSValue saved = ns_hget(ctx, this_val, "_attrs");
    JSValue out = JS_NewObject(ctx);
    static const char *const keys[] = { "alpha", "colorSpace", "colorType",
                                        "desynchronized" };
    for (gsize i = 0; i < G_N_ELEMENTS(keys); i++)
        JS_SetPropertyStr(ctx, out, keys[i], JS_GetPropertyStr(ctx, saved, keys[i]));
    JSValue tone = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, tone, "mode", JS_NewString(ctx, "standard"));
    JS_SetPropertyStr(ctx, out, "toneMapping", tone);
    JS_SetPropertyStr(ctx, out, "willReadFrequently",
                      JS_GetPropertyStr(ctx, saved, "willReadFrequently"));
    JS_FreeValue(ctx, saved);
    return out;
}

JSValue
ns_ctx_is_context_lost(JSContext *ctx, JSValueConst this_val,
                       int argc, JSValueConst *argv)
{
    (void)ctx; (void)this_val; (void)argc; (void)argv;
    return JS_FALSE;
}

JSValue
ns_ctx_draw_focus_if_needed(JSContext *ctx, JSValueConst this_val,
                            int argc, JSValueConst *argv)
{
    (void)ctx; (void)this_val; (void)argc; (void)argv;
    return JS_UNDEFINED;
}

typedef enum {
    NS_CTX_UNKNOWN,
    NS_CTX_2D,
    NS_CTX_WEBGL,
    NS_CTX_WEBGL2,
    NS_CTX_WEBGPU,
    NS_CTX_BITMAP,
} ns_canvas_ctx_type;

static ns_canvas_ctx_type
ns_canvas_ctx_type_of(JSContext *ctx, JSValueConst v, gboolean *threw)
{
    *threw = FALSE;
    size_t len = 0;
    const char *t = JS_ToCStringLen(ctx, &len, v);
    if (!t) {
        *threw = TRUE;
        return NS_CTX_UNKNOWN;
    }
    ns_canvas_ctx_type type = NS_CTX_UNKNOWN;
    if (ns_str_is(t, len, "2d")) type = NS_CTX_2D;
    else if (ns_str_is(t, len, "webgl") ||
             ns_str_is(t, len, "experimental-webgl"))
        type = NS_CTX_WEBGL;
#ifndef NS_HAVE_CGL
    else if (ns_str_is(t, len, "webgl2")) type = NS_CTX_WEBGL2;
#endif
    else if (ns_str_is(t, len, "webgpu")) type = NS_CTX_WEBGPU;
    else if (ns_str_is(t, len, "bitmaprenderer")) type = NS_CTX_BITMAP;
    JS_FreeCString(ctx, t);
    return type;
}

static JSValue
ns_canvas_2d_attrs(JSContext *ctx, JSValueConst options, gboolean *opaque)
{
    JSValue attrs = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, attrs, "alpha", JS_TRUE);
    JS_SetPropertyStr(ctx, attrs, "colorSpace", JS_NewString(ctx, "srgb"));
    JS_SetPropertyStr(ctx, attrs, "colorType", JS_NewString(ctx, "unorm8"));
    JS_SetPropertyStr(ctx, attrs, "desynchronized", JS_FALSE);
    JS_SetPropertyStr(ctx, attrs, "willReadFrequently", JS_FALSE);
    *opaque = FALSE;
    if (!JS_IsObject(options)) return attrs;
    JSValue av = JS_GetPropertyStr(ctx, options, "alpha");
    if (!JS_IsUndefined(av)) {
        gboolean alpha = JS_ToBool(ctx, av) ? TRUE : FALSE;
        *opaque = !alpha;
        JS_SetPropertyStr(ctx, attrs, "alpha", alpha ? JS_TRUE : JS_FALSE);
    }
    JS_FreeValue(ctx, av);
    JSValue wv = JS_GetPropertyStr(ctx, options, "willReadFrequently");
    if (JS_ToBool(ctx, wv))
        JS_SetPropertyStr(ctx, attrs, "willReadFrequently", JS_TRUE);
    JS_FreeValue(ctx, wv);
    JSValue cv = JS_GetPropertyStr(ctx, options, "colorSpace");
    if (JS_IsString(cv))
        JS_SetPropertyStr(ctx, attrs, "colorSpace", JS_DupValue(ctx, cv));
    JS_FreeValue(ctx, cv);
    return attrs;
}

static void
ns_canvas_keep_context(JSContext *ctx, JSValueConst canvas_obj, JSValueConst context)
{
    if (!JS_IsObject(canvas_obj) || !JS_IsObject(context)) return;
    JS_DefinePropertyValueStr(ctx, canvas_obj, "__nd_context",
                              JS_DupValue(ctx, context), JS_PROP_CONFIGURABLE);
}

static JSValue
ns_canvas_get_2d(JSContext *ctx, ns_js *js, ns_canvas_state *st, const ns_node *el,
                 JSValueConst canvas_obj, gboolean offscreen, JSValueConst options)
{
    if (JS_IsObject(st->ctx2d)) return JS_DupValue(ctx, st->ctx2d);
    if (st->context_kind && st->context_kind != 1) return JS_NULL;
    gboolean opaque = FALSE;
    JSValue attrs = ns_canvas_2d_attrs(ctx, options, &opaque);
    if (opaque && st->surf) {
        cairo_t *cr = cairo_create(st->surf);
        cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
        cairo_set_source_rgba(cr, 0, 0, 0, 1);
        cairo_paint(cr);
        cairo_destroy(cr);
    }
    JSValue obj = ns_ctx2d_new(ctx, el, canvas_obj, offscreen, attrs);
    if (JS_IsException(obj)) return obj;
    st->ctx2d = obj;
    ns_canvas_keep_context(ctx, canvas_obj, obj);
    st->jsctx = js->main_realm_ctx ? js->main_realm_ctx : js->ctx;
    st->context_kind = 1;
    return obj;
}

static JSValue
ns_canvas_get_webgl(JSContext *ctx, ns_js *js, ns_canvas_state *st, const ns_node *el,
                    JSValueConst canvas_obj, int version, JSValueConst options)
{
    if (st->context_kind == 1 || st->context_kind == 3)
        return JS_NULL;
    JSValue gl = ns_webgl_get_context(ctx, js, canvas_obj, el, version, options);
    if (!JS_IsNull(gl)) {
        st->context_kind = 2;
        ns_canvas_keep_context(ctx, canvas_obj, gl);
    }
    return gl;
}

static JSValue
ns_canvas_get_webgpu(JSContext *ctx, ns_js *js, ns_canvas_state *st, const ns_node *el,
                     JSValueConst canvas_obj)
{
#ifdef ND_HAVE_WEBGPU
    if (!js->worker_host && (!st->context_kind || st->context_kind == 3)) {
        JSValue gpu = ns_webgpu_get_context(ctx, js, canvas_obj, el);
        if (JS_IsObject(gpu)) {
            st->context_kind = 3;
            ns_canvas_keep_context(ctx, canvas_obj, gpu);
        }
        return gpu;
    }
#else
    (void)ctx; (void)js; (void)st; (void)el; (void)canvas_obj;
#endif
    return JS_NULL;
}

static JSValue
ns_canvas_get_unknown(JSContext *ctx, gboolean offscreen, ns_canvas_ctx_type type)
{
    if (!offscreen || type == NS_CTX_BITMAP) return JS_NULL;
    return JS_ThrowTypeError(ctx,
        "Failed to execute 'getContext' on 'OffscreenCanvas': The provided "
        "value is not a valid enum value of type OffscreenRenderingContextId.");
}

static JSValue
ns_canvas_get_by_type(JSContext *ctx, ns_js *js, ns_canvas_state *st, const ns_node *el,
                      JSValueConst canvas_obj, gboolean offscreen,
                      ns_canvas_ctx_type type, JSValueConst options)
{
    switch (type) {
    case NS_CTX_2D:
        return ns_canvas_get_2d(ctx, js, st, el, canvas_obj, offscreen, options);
    case NS_CTX_WEBGL:
        return ns_canvas_get_webgl(ctx, js, st, el, canvas_obj, 1, options);
    case NS_CTX_WEBGL2:
        return ns_canvas_get_webgl(ctx, js, st, el, canvas_obj, 2, options);
    case NS_CTX_WEBGPU:
        return ns_canvas_get_webgpu(ctx, js, st, el, canvas_obj);
    default:
        return ns_canvas_get_unknown(ctx, offscreen, type);
    }
}

static JSValue
ns_canvas_get_context(JSContext *ctx, const ns_node *el, JSValueConst canvas_obj,
                      gboolean offscreen, int argc, JSValueConst *argv)
{
    ns_js *js = js_from_ctx(ctx);
    ns_canvas_state *st = js && el ? ns_canvas_state_for(js, el) : NULL;
    if (!st) return JS_NULL;
    if (st->detached || (st->link && !st->link_source))
        return ns_canvas_throw_dom(ctx, "InvalidStateError", offscreen
            ? "Failed to execute 'getContext' on 'OffscreenCanvas': "
              "OffscreenCanvas object is detached"
            : "Failed to execute 'getContext' on 'HTMLCanvasElement': "
              "Cannot get context from a canvas that has transferred its control "
              "to offscreen.");
    gboolean threw = FALSE;
    ns_canvas_ctx_type type = ns_canvas_ctx_type_of(ctx, argv[0], &threw);
    if (threw) return JS_EXCEPTION;
    JSValueConst options = argc >= 2 ? argv[1] : JS_UNDEFINED;
    return ns_canvas_get_by_type(ctx, js, st, el, canvas_obj, offscreen, type, options);
}

JSValue
ns_element_getContext(JSContext *ctx, JSValueConst this_val,
                      int argc, JSValueConst *argv)
{
    const ns_node *el = ns_unwrap_element(this_val);
    if (!el || !js_from_ctx(ctx)) return JS_NULL;
    if (argc < 1)
        return JS_ThrowTypeError(ctx,
            "Failed to execute 'getContext' on 'HTMLCanvasElement': "
            "1 argument required, but only 0 present.");
    return ns_canvas_get_context(ctx, el, this_val, FALSE, argc, argv);
}

JSValue
ns_offscreen_getContext(JSContext *ctx, JSValueConst this_val,
                        int argc, JSValueConst *argv)
{
    return ns_canvas_get_context(ctx, ns_offscreen_node(this_val), this_val, TRUE,
                                 argc, argv);
}

cairo_status_t
ns_canvas_png_write(void *closure, const unsigned char *data, unsigned int length)
{
    g_byte_array_append((GByteArray *)closure, data, length);
    return CAIRO_STATUS_SUCCESS;
}

static JSValue
ns_canvas_make_blob(JSContext *ctx, const guint8 *data, gsize len, const char *type)
{
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue blob_ctor = JS_GetPropertyStr(ctx, global, "Blob");
    JSValue u8_ctor = JS_GetPropertyStr(ctx, global, "Uint8Array");
    JS_FreeValue(ctx, global);
    JSValue ab = JS_NewArrayBufferCopy(ctx, data, len);
    JSValueConst u8_args[1] = { ab };
    JSValue u8 = JS_CallConstructor(ctx, u8_ctor, 1, u8_args);
    JSValue parts = JS_NewArray(ctx);
    JS_SetPropertyUint32(ctx, parts, 0, u8);
    JSValue opts = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, opts, "type", JS_NewString(ctx, type));
    JSValueConst args[2] = { parts, opts };
    JSValue blob = JS_CallConstructor(ctx, blob_ctor, 2, args);
    JS_FreeValue(ctx, opts);
    JS_FreeValue(ctx, parts);
    JS_FreeValue(ctx, ab);
    JS_FreeValue(ctx, u8_ctor);
    JS_FreeValue(ctx, blob_ctor);
    return blob;
}

static JSValue
ns_canvas_png_blob(JSContext *ctx, ns_canvas_state *st)
{
    GByteArray *buf = g_byte_array_new();
    JSValue blob = JS_NULL;
    if (cairo_surface_write_to_png_stream(st->surf, ns_canvas_png_write, buf)
            == CAIRO_STATUS_SUCCESS)
        blob = ns_canvas_make_blob(ctx, buf->data, buf->len, "image/png");
    g_byte_array_free(buf, TRUE);
    return blob;
}

JSValue
ns_offscreen_convertToBlob(JSContext *ctx, JSValueConst this_val,
                           int argc, JSValueConst *argv)
{
    (void)argc; (void)argv;
    JSValue resolvers[2];
    JSValue promise = JS_NewPromiseCapability(ctx, resolvers);
    if (JS_IsException(promise)) return promise;
    const ns_node *el = ns_offscreen_node(this_val);
    JSValue result = JS_NULL;
    gboolean rejected = FALSE;
    if (el && js_from_ctx(ctx)) {
        ns_canvas_state *st = ns_canvas_state_for(js_from_ctx(ctx), el);
        if (ns_canvas_state_layer_open(st)) {
            ns_canvas_throw_layer_open(ctx);
            result = JS_GetException(ctx);
            rejected = TRUE;
        } else if (st && !st->origin_clean) {
            ns_canvas_throw_dom(ctx, "SecurityError",
                                "Tainted canvases may not be exported.");
            result = JS_GetException(ctx);
            rejected = TRUE;
        } else if (st && st->surf) {
            result = ns_canvas_png_blob(ctx, st);
        }
    }
    JS_FreeValue(ctx, JS_Call(ctx, resolvers[rejected ? 1 : 0], JS_UNDEFINED, 1, &result));
    JS_FreeValue(ctx, result);
    JS_FreeValue(ctx, resolvers[0]);
    JS_FreeValue(ctx, resolvers[1]);
    return promise;
}

void ns_canvas_register_image_bitmap_class(JSRuntime *rt)
{
    ns_new_class_id(&ns_image_bitmap_class_id);
    JS_NewClass(rt, ns_image_bitmap_class_id, &ns_image_bitmap_class);
}

void ns_canvas_register_path2d_class(JSRuntime *rt)
{
    ns_new_class_id(&ns_path2d_class_id);
    JS_NewClass(rt, ns_path2d_class_id, &ns_path2d_class);
}
