/* Nordstjernen: the transform a CSS offset-path gives a box. */

#include "motion_path.h"

#include <cairo.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "css_shape.h"
#include "paint.h"
#include "svg.h"

typedef struct {
    double x, y, w, h;
} motion_rect;

typedef struct {
    double x, y;
} motion_point;

static const char *
motion_keyword(const ns_style *s, ns_css_prop prop)
{
    const char *kw = s ? ns_style_keyword(s, prop) : NULL;
    return kw && *kw ? kw : NULL;
}

static gboolean
box_has_offset_path(const ns_box *b)
{
    const char *path = motion_keyword(b->style, NS_CSS_OFFSET_PATH);
    if (!path || strcmp(path, "none") == 0) return FALSE;
    return b->kind != NS_BOX_INLINE;
}

static motion_rect
box_border_box(const ns_box *b)
{
    return (motion_rect){
        b->x + b->margin.left, b->y + b->margin.top,
        b->content_width + b->padding.left + b->padding.right +
            b->border.left + b->border.right,
        b->content_height + b->padding.top + b->padding.bottom +
            b->border.top + b->border.bottom,
    };
}

static const ns_box *
motion_containing_box(const ns_box *b)
{
    const char *position = motion_keyword(b->style, NS_CSS_POSITION);
    gboolean out_of_flow = position && (strcmp(position, "absolute") == 0 ||
                                        strcmp(position, "fixed") == 0);
    const ns_box *p = b->parent;
    while (p && p->parent) {
        const char *pp = motion_keyword(p->style, NS_CSS_POSITION);
        if (p->kind != NS_BOX_INLINE && p->style &&
            (!out_of_flow || (pp && strcmp(pp, "static") != 0) ||
             ns_box_has_transform_values(p)))
            return p;
        p = p->parent;
    }
    return p ? p : b;
}

static int
motion_box_named(const char *text)
{
    if (strstr(text, "padding-box")) return NS_CLIP_BOX_PADDING;
    if (strstr(text, "content-box")) return NS_CLIP_BOX_CONTENT;
    return NS_CLIP_BOX_BORDER;
}

static motion_rect
motion_reference_box(const ns_box *container, int box)
{
    if (!container->parent)
        return (motion_rect){ 0, 0, ns_css_viewport_w(), ns_css_viewport_h() };
    motion_rect r = box_border_box(container);
    const ns_edges *insets[2] = { NULL, NULL };
    if (box == NS_CLIP_BOX_PADDING || box == NS_CLIP_BOX_CONTENT)
        insets[0] = &container->border;
    if (box == NS_CLIP_BOX_CONTENT) insets[1] = &container->padding;
    for (guint i = 0; i < G_N_ELEMENTS(insets); i++) {
        if (!insets[i]) continue;
        r.x += insets[i]->left;
        r.y += insets[i]->top;
        r.w = MAX(r.w - insets[i]->left - insets[i]->right, 0);
        r.h = MAX(r.h - insets[i]->top - insets[i]->bottom, 0);
    }
    return r;
}

static gboolean
motion_position(const char *text, motion_rect box, motion_point *out)
{
    char *circle = g_strdup_printf("circle(0px at %s)", text);
    double boxes[NS_CLIP_BOX_COUNT][4];
    for (int i = 0; i < NS_CLIP_BOX_COUNT; i++) {
        boxes[i][0] = box.x;
        boxes[i][1] = box.y;
        boxes[i][2] = box.w;
        boxes[i][3] = box.h;
    }
    ns_clip_shape shape;
    gboolean ok = ns_css_clip_shape_resolve(circle, boxes, &shape);
    if (ok) *out = (motion_point){ shape.cx, shape.cy };
    ns_clip_shape_clear(&shape);
    g_free(circle);
    return ok;
}

static motion_point
motion_start(const ns_box *b, motion_rect reference)
{
    motion_point at = { reference.x + reference.w / 2, reference.y + reference.h / 2 };
    char *text = ns_css_shape_computed_serialize(b->style, NULL,
                                                 NS_CSS_OFFSET_POSITION);
    if (text && strcmp(text, "auto") == 0) {
        motion_rect own = box_border_box(b);
        at = (motion_point){ own.x, own.y };
    } else if (text && strcmp(text, "normal") != 0) {
        motion_position(text, reference, &at);
    }
    g_free(text);
    return at;
}

static double
motion_distance(const ns_style *s, double length)
{
    const ns_css_value *v = s->values[NS_CSS_OFFSET_DISTANCE];
    if (v && v->kind == NS_CSS_V_CALC)
        return v->u.calc.px + v->u.calc.pct * length / 100;
    if (!v || v->kind != NS_CSS_V_LENGTH) return 0;
    return v->u.length.unit == NS_CSS_UNIT_PERCENT ? v->u.length.v * length / 100
                                                   : ns_css_dimension_px(v, 16, 0);
}

static double
motion_angle(const char *text)
{
    if (!text) return 0;
    char *unit = NULL;
    double v = g_ascii_strtod(text, &unit);
    if (!isfinite(v)) return 0;
    if (!unit) return v * G_PI / 180;
    if (g_ascii_strncasecmp(unit, "rad", 3) == 0) return v;
    if (g_ascii_strncasecmp(unit, "grad", 4) == 0) return v * G_PI / 200;
    if (g_ascii_strncasecmp(unit, "turn", 4) == 0) return v * 2 * G_PI;
    return v * G_PI / 180;
}

static double
motion_rotation(const ns_style *s, double along)
{
    const char *text = motion_keyword(s, NS_CSS_OFFSET_ROTATE);
    if (!text) return along;
    double turned = 0;
    char **words = g_strsplit(text, " ", 4);
    for (char **w = words; *w; w++) {
        if (g_ascii_strcasecmp(*w, "auto") == 0) turned += along;
        else if (g_ascii_strcasecmp(*w, "reverse") == 0) turned += along + G_PI;
        else turned += motion_angle(*w);
    }
    g_strfreev(words);
    return turned;
}

static double
ray_length(const char *text, motion_rect box, motion_point from, double angle)
{
    double l = fabs(from.x - box.x), r = fabs(box.x + box.w - from.x);
    double t = fabs(from.y - box.y), b = fabs(box.y + box.h - from.y);
    if (strstr(text, "farthest-corner")) return hypot(MAX(l, r), MAX(t, b));
    if (strstr(text, "closest-corner")) return hypot(MIN(l, r), MIN(t, b));
    if (strstr(text, "farthest-side")) return MAX(MAX(l, r), MAX(t, b));
    if (!strstr(text, "sides")) return MIN(MIN(l, r), MIN(t, b));
    if (from.x < box.x || from.x > box.x + box.w ||
        from.y < box.y || from.y > box.y + box.h)
        return 0;
    double dx = sin(angle), dy = -cos(angle);
    double across = fabs(dx) > 1e-9 ? (dx > 0 ? r : l) / fabs(dx) : G_MAXDOUBLE;
    double down = fabs(dy) > 1e-9 ? (dy > 0 ? b : t) / fabs(dy) : G_MAXDOUBLE;
    return MIN(across, down);
}

static gboolean
ray_place(const ns_box *b, const char *text, motion_rect reference,
          motion_point *point, double *along)
{
    const char *inner = text + strlen("ray(");
    motion_point from = motion_start(b, reference);
    const char *at = strstr(inner, " at ");
    const char *close = strrchr(inner, ')');
    const char *end = at && close > at ? close : NULL;
    if (end) {
        char *position = g_strndup(at + 4, (gsize)(end - at - 4));
        motion_position(position, reference, &from);
        g_free(position);
    }
    double angle = motion_angle(inner);
    double length = ray_length(inner, reference, from, angle);
    if (strstr(inner, "contain")) {
        motion_rect own = box_border_box(b);
        length = MAX(length - MAX(own.w, own.h) / 2, 0);
    }
    double distance = motion_distance(b->style, length);
    *point = (motion_point){ from.x + sin(angle) * distance,
                             from.y - cos(angle) * distance };
    *along = angle - G_PI / 2;
    return TRUE;
}

static void
inset_corner(cairo_t *cr, double cx, double cy, double rx, double ry, double from)
{
    if (rx <= 0 || ry <= 0) return;
    cairo_save(cr);
    cairo_translate(cr, cx, cy);
    cairo_scale(cr, rx, ry);
    cairo_arc(cr, 0, 0, 1, from, from + G_PI / 2);
    cairo_restore(cr);
}

static void
inset_path(cairo_t *cr, const ns_clip_shape *s)
{
    double x1 = s->x + s->w, y1 = s->y + s->h;
    cairo_move_to(cr, s->x + s->rh[0], s->y);
    cairo_line_to(cr, x1 - s->rh[1], s->y);
    inset_corner(cr, x1 - s->rh[1], s->y + s->rv[1], s->rh[1], s->rv[1], -G_PI / 2);
    cairo_line_to(cr, x1, y1 - s->rv[2]);
    inset_corner(cr, x1 - s->rh[2], y1 - s->rv[2], s->rh[2], s->rv[2], 0);
    cairo_line_to(cr, s->x + s->rh[3], y1);
    inset_corner(cr, s->x + s->rh[3], y1 - s->rv[3], s->rh[3], s->rv[3], G_PI / 2);
    cairo_line_to(cr, s->x, s->y + s->rv[0]);
    inset_corner(cr, s->x + s->rh[0], s->y + s->rv[0], s->rh[0], s->rv[0], G_PI);
    cairo_close_path(cr);
}

static gboolean
shape_path(cairo_t *cr, const ns_clip_shape *s)
{
    switch (s->kind) {
    case NS_CLIP_SHAPE_BOX:
    case NS_CLIP_SHAPE_INSET:
        inset_path(cr, s);
        return TRUE;
    case NS_CLIP_SHAPE_ELLIPSE:
        if (s->rx <= 0 || s->ry <= 0) {
            cairo_move_to(cr, s->cx, s->cy);
            return FALSE;
        }
        cairo_save(cr);
        cairo_translate(cr, s->cx, s->cy);
        cairo_scale(cr, s->rx, s->ry);
        cairo_arc(cr, 0, 0, 1, 0, 2 * G_PI);
        cairo_restore(cr);
        cairo_close_path(cr);
        return TRUE;
    case NS_CLIP_SHAPE_POLYGON:
        if (!s->points) return FALSE;
        for (guint i = 0; i + 1 < s->points->len; i += 2) {
            double x = g_array_index(s->points, double, i);
            double y = g_array_index(s->points, double, i + 1);
            if (i == 0) cairo_move_to(cr, x, y);
            else cairo_line_to(cr, x, y);
        }
        cairo_close_path(cr);
        return TRUE;
    case NS_CLIP_SHAPE_PATH: {
        if (!s->path_d) return FALSE;
        gsize n = strlen(s->path_d);
        cairo_translate(cr, s->x, s->y);
        ns_svg_path_append(cr, s->path_d);
        cairo_identity_matrix(cr);
        return n > 0 && g_ascii_toupper(s->path_d[n - 1]) == 'Z';
    }
    }
    return FALSE;
}

#define MOTION_CURVE_STEPS 64

typedef struct {
    motion_point p[4];
    gboolean curve;
} motion_segment;

static motion_point
segment_point(const motion_segment *g, double t)
{
    double u = 1 - t;
    if (!g->curve)
        return (motion_point){ g->p[0].x * u + g->p[3].x * t,
                               g->p[0].y * u + g->p[3].y * t };
    double b0 = u * u * u, b1 = 3 * u * u * t, b2 = 3 * u * t * t, b3 = t * t * t;
    return (motion_point){
        b0 * g->p[0].x + b1 * g->p[1].x + b2 * g->p[2].x + b3 * g->p[3].x,
        b0 * g->p[0].y + b1 * g->p[1].y + b2 * g->p[2].y + b3 * g->p[3].y,
    };
}

static double
segment_angle(const motion_segment *g, double t, motion_point from, motion_point to)
{
    if (g->curve) {
        double u = 1 - t, dx = 0, dy = 0;
        const double w[3] = { u * u, 2 * u * t, t * t };
        for (int i = 0; i < 3; i++) {
            dx += w[i] * (g->p[i + 1].x - g->p[i].x);
            dy += w[i] * (g->p[i + 1].y - g->p[i].y);
        }
        if (hypot(dx, dy) > 1e-6) return atan2(dy, dx);
    }
    return atan2(to.y - from.y, to.x - from.x);
}

static double
path_walk(const cairo_path_t *path, double target, motion_point *point,
          double *along)
{
    if (!path || !path->data || path->num_data <= 0) return 0;
    motion_point at = { 0, 0 }, begin = at;
    double walked = 0;
    gboolean placed = FALSE;
    for (int i = 0; i < path->num_data; ) {
        const cairo_path_data_t *d = &path->data[i];
        int dlen = d->header.length;
        if (dlen <= 0 || dlen > path->num_data - i) break;
        i += dlen;
        if (d->header.type == CAIRO_PATH_MOVE_TO) {
            if (dlen < 2) continue;
            at = begin = (motion_point){ d[1].point.x, d[1].point.y };
            if (!placed) *point = at;
            placed = TRUE;
            continue;
        }
        motion_segment g = { .p = { at }, .curve = d->header.type == CAIRO_PATH_CURVE_TO };
        if (g.curve && dlen < 4) continue;
        if (!g.curve && d->header.type != CAIRO_PATH_CLOSE_PATH && dlen < 2) continue;
        for (int k = 1; g.curve && k < 3; k++)
            g.p[k] = (motion_point){ d[k].point.x, d[k].point.y };
        g.p[3] = d->header.type == CAIRO_PATH_CLOSE_PATH ? begin
            : (motion_point){ d[g.curve ? 3 : 1].point.x, d[g.curve ? 3 : 1].point.y };
        int steps = g.curve ? MOTION_CURVE_STEPS : 1;
        motion_point from = at;
        for (int k = 0; k < steps; k++) {
            motion_point to = segment_point(&g, (double)(k + 1) / steps);
            double step = hypot(to.x - from.x, to.y - from.y);
            if (step > 0 && (target >= walked || walked == 0)) {
                double t = (k + CLAMP((target - walked) / step, 0, 1)) / steps;
                *point = segment_point(&g, t);
                *along = segment_angle(&g, t, from, to);
            }
            walked += step;
            from = to;
        }
        at = g.p[3];
    }
    return walked;
}

static char *
shape_text_centered(const char *text, const ns_box *b, motion_rect reference)
{
    const char *end = strrchr(text, ')');
    if (!end || strstr(text, " at ") || strstr(text, "(at ") || (!g_str_has_prefix(text, "circle(") &&
                                         !g_str_has_prefix(text, "ellipse(")))
        return g_strdup(text);
    motion_point center = motion_start(b, reference);
    char x[G_ASCII_DTOSTR_BUF_SIZE], y[G_ASCII_DTOSTR_BUF_SIZE];
    g_ascii_formatd(x, sizeof x, "%.6f", center.x - reference.x);
    g_ascii_formatd(y, sizeof y, "%.6f", center.y - reference.y);
    return g_strdup_printf("%.*s at %spx %spx%s", (int)(end - text), text, x, y, end);
}

typedef struct {
    char *text;
    cairo_path_t *path;
    gboolean closed;
    double length;
} parsed_path;

#define PARSED_PATH_KEPT_FROM 1024

static __thread parsed_path g_kept_path;

static void
parsed_path_clear(parsed_path *p)
{
    g_free(p->text);
    if (p->path) cairo_path_destroy(p->path);
    memset(p, 0, sizeof *p);
}

static gboolean
shape_parse(const char *text, const double boxes[NS_CLIP_BOX_COUNT][4],
            const ns_box *rounded, parsed_path *out)
{
    ns_clip_shape shape;
    gboolean ok = ns_css_clip_shape_resolve(text, boxes, &shape);
    if (ok) {
        if (shape.kind == NS_CLIP_SHAPE_BOX && rounded)
            ns_paint_reference_box_radii(rounded, shape.box, shape.rh, shape.rv);
        cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
        cairo_t *cr = cairo_create(surf);
        out->closed = shape_path(cr, &shape);
        out->path = cairo_copy_path(cr);
        ok = out->path->status == CAIRO_STATUS_SUCCESS && out->path->num_data > 0;
        cairo_destroy(cr);
        cairo_surface_destroy(surf);
    }
    ns_clip_shape_clear(&shape);
    if (ok) {
        motion_point point;
        double along;
        out->length = path_walk(out->path, 0, &point, &along);
    }
    return ok;
}

static void
parsed_path_place(const parsed_path *p, const ns_style *s, motion_point *point,
                  double *along)
{
    double distance = motion_distance(s, p->length);
    if (!isfinite(distance)) distance = 0;
    if (p->closed && p->length > 0) {
        distance = fmod(distance, p->length);
        if (distance < 0) distance += p->length;
    }
    path_walk(p->path, CLAMP(distance, 0, p->length), point, along);
}

static gboolean
path_function_place(const ns_box *b, const char *text, motion_point *point,
                    double *along)
{
    static const double local[NS_CLIP_BOX_COUNT][4] = { { 0 } };
    motion_rect own = box_border_box(b);
    gboolean ok = g_kept_path.text && strcmp(g_kept_path.text, text) == 0;
    parsed_path fresh = { 0 };
    const parsed_path *use = &g_kept_path;
    if (!ok) {
        ok = shape_parse(text, local, NULL, &fresh);
        use = &fresh;
    }
    if (ok) {
        parsed_path_place(use, b->style, point, along);
        point->x += own.x;
        point->y += own.y;
    }
    if (use == &fresh && ok && strlen(text) >= PARSED_PATH_KEPT_FROM) {
        parsed_path_clear(&g_kept_path);
        g_kept_path = fresh;
        g_kept_path.text = g_strdup(text);
    } else {
        parsed_path_clear(&fresh);
    }
    return ok;
}

static gboolean
shape_place(const ns_box *b, const char *text, const ns_box *container,
            motion_point *point, double *along)
{
    double boxes[NS_CLIP_BOX_COUNT][4];
    for (int i = 0; i < NS_CLIP_BOX_COUNT; i++) {
        motion_rect r = motion_reference_box(container, i);
        const double rect[4] = { r.x, r.y, r.w, r.h };
        memcpy(boxes[i], rect, sizeof rect);
    }
    char *centered = shape_text_centered(
        text, b, motion_reference_box(container, motion_box_named(text)));
    parsed_path parsed = { 0 };
    gboolean ok = shape_parse(centered, boxes, container->parent ? container : NULL,
                              &parsed);
    if (ok) parsed_path_place(&parsed, b->style, point, along);
    parsed_path_clear(&parsed);
    g_free(centered);
    return ok;
}

static motion_point
box_transform_origin_point(const ns_box *b, motion_rect own)
{
    motion_point o = { own.x + own.w / 2, own.y + own.h / 2 };
    const ns_css_value *v = b->style->values[NS_CSS_TRANSFORM_ORIGIN];
    if (v && v->kind == NS_CSS_V_TRANSFORM && v->u.transform->n_ops > 0) {
        const ns_css_transform_op *op = &v->u.transform->ops[0];
        o.x = own.x + (op->a_is_percent ? op->a / 100 * own.w : op->a);
        o.y = own.y + (op->b_is_percent ? op->b / 100 * own.h : op->b);
    }
    return o;
}

static gboolean
box_offset_op(const ns_box *b, ns_css_transform_op *op)
{
    motion_point point = { 0, 0 };
    double along = 0;
    gboolean ok = FALSE;
    const char *specified = motion_keyword(b->style, NS_CSS_OFFSET_PATH);
    gboolean is_path = g_str_has_prefix(specified, "path(");
    char *text = is_path ? NULL
        : ns_css_shape_computed_serialize(b->style, NULL, NS_CSS_OFFSET_PATH);
    if (!is_path && !text) return FALSE;
    const ns_box *container = motion_containing_box(b);
    if (is_path) ok = path_function_place(b, specified, &point, &along);
    else ok = g_str_has_prefix(text, "ray(")
        ? ray_place(b, text, motion_reference_box(container, motion_box_named(text)),
                    &point, &along)
        : shape_place(b, text, container, &point, &along);
    g_free(text);
    if (!ok) return FALSE;
    motion_rect own = box_border_box(b);
    motion_point origin = box_transform_origin_point(b, own), anchor = origin;
    char *anchored = ns_css_shape_computed_serialize(b->style, NULL,
                                                     NS_CSS_OFFSET_ANCHOR);
    if (anchored && strcmp(anchored, "auto") != 0)
        motion_position(anchored, own, &anchor);
    g_free(anchored);
    double angle = motion_rotation(b->style, along);
    double cs = cos(angle), sn = sin(angle);
    double ax = origin.x - anchor.x, ay = origin.y - anchor.y;
    memset(op, 0, sizeof *op);
    op->kind = NS_CSS_TFN_MATRIX;
    op->a = cs;
    op->b = sn;
    op->c = -sn;
    op->d = cs;
    op->e = point.x - origin.x + cs * ax - sn * ay;
    op->f = point.y - origin.y + sn * ax + cs * ay;
    return isfinite(op->a) && isfinite(op->b) && isfinite(op->e) && isfinite(op->f);
}

gboolean
ns_box_has_transform_values(const ns_box *b)
{
    const ns_style *s = b->style;
    return s && (s->values[NS_CSS_TRANSFORM] || s->values[NS_CSS_TRANSLATE] ||
                 s->values[NS_CSS_ROTATE] || s->values[NS_CSS_SCALE] ||
                 (s->values[NS_CSS_OFFSET_PATH] && box_has_offset_path(b)));
}

void
ns_box_effective_transform(const ns_box *b,
                           const ns_css_transform *transform_override,
                           ns_css_transform *out)
{
    const ns_style *s = b->style;
    ns_css_style_effective_transform(s, transform_override, out);
    ns_css_transform_op offset;
    if (!s || !s->values[NS_CSS_OFFSET_PATH] || !box_has_offset_path(b) ||
        out->n_ops >= NS_CSS_TRANSFORM_OPS_MAX || !box_offset_op(b, &offset))
        return;
    static const ns_css_prop before[] = {
        NS_CSS_TRANSLATE, NS_CSS_ROTATE, NS_CSS_SCALE,
    };
    int at = 0;
    for (guint i = 0; i < G_N_ELEMENTS(before); i++) {
        const ns_css_value *v = s->values[before[i]];
        if (v && v->kind == NS_CSS_V_TRANSFORM && v->u.transform->n_ops > 0) at++;
    }
    at = MIN(at, out->n_ops);
    memmove(&out->ops[at + 1], &out->ops[at],
            (gsize)(out->n_ops - at) * sizeof out->ops[0]);
    out->ops[at] = offset;
    out->n_ops++;
}
