/* Nordstjernen: the area a shape-outside float keeps lines out of. */

#include "float_shape.h"

#include <cairo.h>
#include <math.h>

#include "svg.h"

typedef enum {
    FLOAT_SHAPE_ELLIPSE,
    FLOAT_SHAPE_RECT,
    FLOAT_SHAPE_EDGES,
    FLOAT_SHAPE_ROWS,
} float_shape_kind;

typedef struct {
    double x0, y0, x1, y1;
} shape_edge;

typedef struct {
    int left, right;
} shape_row;

struct ns_float_shape {
    int refs;
    float_shape_kind kind;
    double margin;
    double x, y, w, h;
    double rh[4], rv[4];
    GArray *edges;
    GArray *rows;
};

typedef struct {
    double left, right;
} shape_extent;

static void
extent_add(shape_extent *e, double left, double right)
{
    e->left = MIN(e->left, left);
    e->right = MAX(e->right, right);
}

static void
shape_add_edge(GArray *edges, double x0, double y0, double x1, double y1)
{
    shape_edge e = { x0, y0, x1, y1 };
    if (isfinite(x0) && isfinite(y0) && isfinite(x1) && isfinite(y1))
        g_array_append_val(edges, e);
}

static GArray *
polygon_edges(const GArray *points)
{
    GArray *edges = g_array_new(FALSE, FALSE, sizeof(shape_edge));
    if (!points) return edges;
    guint n = points->len / 2;
    const double *p = (const double *)(gpointer)points->data;
    for (guint i = 0; n > 2 && i < n; i++) {
        guint j = (i + 1) % n;
        shape_add_edge(edges, p[2 * i], p[2 * i + 1], p[2 * j], p[2 * j + 1]);
    }
    return edges;
}

static GArray *
path_edges(const ns_clip_shape *shape)
{
    GArray *edges = g_array_new(FALSE, FALSE, sizeof(shape_edge));
    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
    cairo_t *cr = cairo_create(surf);
    cairo_translate(cr, shape->x, shape->y);
    ns_svg_path_append(cr, shape->path_d);
    cairo_identity_matrix(cr);
    cairo_path_t *path = cairo_copy_path_flat(cr);
    double sx = 0, sy = 0, x = 0, y = 0;
    for (int i = 0; path->status == CAIRO_STATUS_SUCCESS && i < path->num_data;) {
        const cairo_path_data_t *d = &path->data[i];
        int step = d->header.length;
        if (step <= 0 || step > path->num_data - i) break;
        gboolean moves = d->header.type == CAIRO_PATH_MOVE_TO;
        if (moves || d->header.type == CAIRO_PATH_CLOSE_PATH) {
            if (x != sx || y != sy) shape_add_edge(edges, x, y, sx, sy);
            x = sx;
            y = sy;
        }
        if (moves && step >= 2) {
            sx = x = d[1].point.x;
            sy = y = d[1].point.y;
        } else if (d->header.type == CAIRO_PATH_LINE_TO && step >= 2) {
            shape_add_edge(edges, x, y, d[1].point.x, d[1].point.y);
            x = d[1].point.x;
            y = d[1].point.y;
        }
        i += step;
    }
    if (x != sx || y != sy) shape_add_edge(edges, x, y, sx, sy);
    cairo_path_destroy(path);
    cairo_destroy(cr);
    cairo_surface_destroy(surf);
    return edges;
}

ns_float_shape *
ns_float_shape_new(const ns_clip_shape *shape, double margin)
{
    ns_float_shape *s = g_new0(ns_float_shape, 1);
    s->refs = 1;
    s->margin = margin;
    switch (shape->kind) {
    case NS_CLIP_SHAPE_ELLIPSE:
        s->kind = FLOAT_SHAPE_ELLIPSE;
        s->x = shape->cx;
        s->y = shape->cy;
        s->w = shape->rx > 0 ? shape->rx + margin : 0;
        s->h = shape->ry > 0 ? shape->ry + margin : 0;
        break;
    case NS_CLIP_SHAPE_BOX:
    case NS_CLIP_SHAPE_INSET:
        s->kind = FLOAT_SHAPE_RECT;
        if (shape->w <= 0 || shape->h <= 0) break;
        s->x = shape->x - margin;
        s->y = shape->y - margin;
        s->w = shape->w + 2 * margin;
        s->h = shape->h + 2 * margin;
        for (int i = 0; i < 4; i++) {
            s->rh[i] = shape->rh[i] + margin;
            s->rv[i] = shape->rv[i] + margin;
        }
        break;
    case NS_CLIP_SHAPE_POLYGON:
        s->kind = FLOAT_SHAPE_EDGES;
        s->edges = polygon_edges(shape->points);
        break;
    case NS_CLIP_SHAPE_PATH:
        s->kind = FLOAT_SHAPE_EDGES;
        s->edges = path_edges(shape);
        break;
    }
    return s;
}

ns_float_shape *
ns_float_shape_new_alpha(const guint8 *alpha, int stride, int width, int height,
                         double threshold, double margin)
{
    ns_float_shape *s = g_new0(ns_float_shape, 1);
    s->refs = 1;
    s->kind = FLOAT_SHAPE_ROWS;
    s->margin = margin;
    if (!alpha || width <= 0 || height <= 0 || stride < width) {
        s->rows = g_array_new(FALSE, FALSE, sizeof(shape_row));
        return s;
    }
    s->rows = g_array_sized_new(FALSE, FALSE, sizeof(shape_row), (guint)height);
    double least = threshold * 255.0;
    for (int y = 0; y < height; y++) {
        const guint8 *line = alpha + (gsize)y * (gsize)stride;
        shape_row row = { 0, width };
        while (row.left < width && line[row.left] <= least) row.left++;
        while (row.right > row.left && line[row.right - 1] <= least) row.right--;
        g_array_append_val(s->rows, row);
    }
    return s;
}

ns_float_shape *
ns_float_shape_ref(ns_float_shape *s)
{
    if (s) s->refs++;
    return s;
}

void
ns_float_shape_unref(ns_float_shape *s)
{
    if (!s || --s->refs > 0) return;
    if (s->edges) g_array_free(s->edges, TRUE);
    if (s->rows) g_array_free(s->rows, TRUE);
    g_free(s);
}

static double
arc_reach(double r_along, double r_across, double distance)
{
    if (r_across <= 0) return 0;
    double t = CLAMP(distance / r_across, -1.0, 1.0);
    return r_along * sqrt(1 - t * t);
}

static void
ellipse_extent(const ns_float_shape *s, double top, double bottom,
               shape_extent *e)
{
    if (s->w <= 0 || s->h <= 0 || top >= s->y + s->h || bottom <= s->y - s->h)
        return;
    double reach = arc_reach(s->w, s->h, CLAMP(s->y, top, bottom) - s->y);
    extent_add(e, s->x - reach, s->x + reach);
}

static double
corner_inset(double rh_top, double rv_top, double rh_bottom, double rv_bottom,
             double y0, double y1, double top, double bottom)
{
    if (bottom < y0 + rv_top)
        return rh_top - arc_reach(rh_top, rv_top, y0 + rv_top - bottom);
    if (top > y1 - rv_bottom)
        return rh_bottom - arc_reach(rh_bottom, rv_bottom, top - (y1 - rv_bottom));
    return 0;
}

static void
rect_extent(const ns_float_shape *s, double top, double bottom,
            shape_extent *e)
{
    double y1 = s->y + s->h;
    if (s->w <= 0 || s->h <= 0 || top >= y1 || bottom <= s->y) return;
    extent_add(e,
               s->x + corner_inset(s->rh[0], s->rv[0], s->rh[3], s->rv[3],
                                   s->y, y1, top, bottom),
               s->x + s->w - corner_inset(s->rh[1], s->rv[1], s->rh[2],
                                          s->rv[2], s->y, y1, top, bottom));
}

static void
segment_extent(double x0, double y0, double x1, double y1,
               double top, double bottom, shape_extent *e)
{
    double lo = MIN(y0, y1), hi = MAX(y0, y1);
    if (hi <= top || lo >= bottom) return;
    double slope = hi > lo ? (x1 - x0) / (y1 - y0) : 0;
    double from = MAX(lo, top), to = MIN(hi, bottom);
    double xa = hi > lo ? x0 + (from - y0) * slope : x0;
    double xb = hi > lo ? x0 + (to - y0) * slope : x1;
    extent_add(e, MIN(xa, xb), MAX(xa, xb));
}

static void
disc_extent(double x, double y, double r, double top, double bottom,
            shape_extent *e)
{
    if (top >= y + r || bottom <= y - r) return;
    double reach = arc_reach(r, r, CLAMP(y, top, bottom) - y);
    extent_add(e, x - reach, x + reach);
}

static void
edges_extent(const ns_float_shape *s, double top, double bottom,
             shape_extent *e)
{
    double m = s->margin;
    for (guint i = 0; i < s->edges->len; i++) {
        const shape_edge *g = &g_array_index(s->edges, shape_edge, i);
        segment_extent(g->x0, g->y0, g->x1, g->y1, top, bottom, e);
        if (m <= 0 || MIN(g->y0, g->y1) - m >= bottom ||
            MAX(g->y0, g->y1) + m <= top)
            continue;
        disc_extent(g->x0, g->y0, m, top, bottom, e);
        disc_extent(g->x1, g->y1, m, top, bottom, e);
        double len = hypot(g->x1 - g->x0, g->y1 - g->y0);
        if (len <= 0) continue;
        double nx = (g->y1 - g->y0) / len * m, ny = (g->x0 - g->x1) / len * m;
        segment_extent(g->x0 + nx, g->y0 + ny, g->x1 + nx, g->y1 + ny,
                       top, bottom, e);
        segment_extent(g->x0 - nx, g->y0 - ny, g->x1 - nx, g->y1 - ny,
                       top, bottom, e);
    }
}

static void
rows_extent(const ns_float_shape *s, double top, double bottom,
            shape_extent *e)
{
    if (!s->rows || s->rows->len == 0) return;
    double m = isfinite(s->margin) ? s->margin : 0.0;
    double lo = floor(top - m);
    double hi = ceil(bottom + m);
    if (!isfinite(lo) || !isfinite(hi)) return;
    double last = (double)s->rows->len;
    int from = lo <= 0.0 ? 0 : lo >= last ? (int)s->rows->len : (int)lo;
    int to = hi <= 0.0 ? 0 : hi >= last ? (int)s->rows->len : (int)hi;
    for (int i = from; i < to; i++) {
        const shape_row *row = &g_array_index(s->rows, shape_row, i);
        if (row->left >= row->right) continue;
        double away = i + 1 <= top ? top - i : i >= bottom ? i + 1 - bottom : 0;
        if (away > 0 && away >= m) continue;
        double reach = arc_reach(m, m, away);
        extent_add(e, row->left - reach, row->right + reach);
    }
}

gboolean
ns_float_shape_extent(const ns_float_shape *s, double top, double bottom,
                      double *left, double *right)
{
    shape_extent e = { G_MAXDOUBLE, -G_MAXDOUBLE };
    if (bottom <= top) bottom = top + 1e-3;
    switch (s->kind) {
    case FLOAT_SHAPE_ELLIPSE:
        ellipse_extent(s, top, bottom, &e);
        break;
    case FLOAT_SHAPE_RECT:
        rect_extent(s, top, bottom, &e);
        break;
    case FLOAT_SHAPE_EDGES:
        edges_extent(s, top, bottom, &e);
        break;
    case FLOAT_SHAPE_ROWS:
        rows_extent(s, top, bottom, &e);
        break;
    }
    if (e.right < e.left) return FALSE;
    *left = e.left;
    *right = e.right;
    return TRUE;
}
