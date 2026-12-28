/* Nordstjernen: the moving parts of the agent panel: a shimmering status label and a drawn activity mark. */

#include "agentfx.h"

#include <math.h>

#define SHIMMER_PERIOD_US   1700000
#define SHIMMER_REST_ALPHA  0.46
#define RING_PERIOD_US      850000
#define STAR_PERIOD_US      1500000

gboolean
ns_agent_motion_enabled(void)
{
    GtkSettings *settings = gtk_settings_get_default();
    gboolean animations = TRUE;
    if (settings)
        g_object_get(settings, "gtk-enable-animations", &animations, NULL);
    return animations;
}

static gboolean
redraw_on_tick(GtkWidget *widget, GdkFrameClock *clock, gpointer data)
{
    (void)clock; (void)data;
    gtk_widget_queue_draw(widget);
    return G_SOURCE_CONTINUE;
}

static guint
motion_start(GtkWidget *widget)
{
    return ns_agent_motion_enabled()
        ? gtk_widget_add_tick_callback(widget, redraw_on_tick, NULL, NULL) : 0;
}

static void
motion_stop(GtkWidget *widget, guint *tick)
{
    if (*tick)
        gtk_widget_remove_tick_callback(widget, *tick);
    *tick = 0;
}

static double
cycle_phase(GtkWidget *widget, gint64 period_us)
{
    GdkFrameClock *clock = gtk_widget_get_frame_clock(widget);
    gint64 now = clock ? gdk_frame_clock_get_frame_time(clock)
                       : g_get_monotonic_time();
    double phase = (double)(now % period_us) / (double)period_us;
    return phase < 0.0 ? phase + 1.0 : phase;
}

#define NS_TYPE_AGENT_SHIMMER (ns_agent_shimmer_get_type())
G_DECLARE_FINAL_TYPE(NsAgentShimmer, ns_agent_shimmer, NS, AGENT_SHIMMER,
                     GtkWidget)

struct _NsAgentShimmer {
    GtkWidget    parent_instance;
    char        *text;
    PangoLayout *layout;
    guint        tick;
};

G_DEFINE_FINAL_TYPE(NsAgentShimmer, ns_agent_shimmer, GTK_TYPE_WIDGET)

static PangoLayout *
shimmer_layout(NsAgentShimmer *self)
{
    if (!self->layout) {
        self->layout = gtk_widget_create_pango_layout(GTK_WIDGET(self),
                                                      self->text);
        pango_layout_set_ellipsize(self->layout, PANGO_ELLIPSIZE_END);
    }
    return self->layout;
}

static void
shimmer_measure(GtkWidget *widget, GtkOrientation orientation, int for_size,
                int *minimum, int *natural, int *minimum_baseline,
                int *natural_baseline)
{
    (void)for_size; (void)minimum_baseline; (void)natural_baseline;
    PangoLayout *layout = shimmer_layout(NS_AGENT_SHIMMER(widget));
    int width, height;
    pango_layout_set_width(layout, -1);
    pango_layout_get_pixel_size(layout, &width, &height);
    if (orientation == GTK_ORIENTATION_HORIZONTAL) {
        *minimum = 0;
        *natural = width;
    } else {
        *minimum = *natural = height;
    }
}

static void
shimmer_snapshot(GtkWidget *widget, GtkSnapshot *snapshot)
{
    NsAgentShimmer *self = NS_AGENT_SHIMMER(widget);
    PangoLayout *layout = shimmer_layout(self);
    int width = gtk_widget_get_width(widget);
    int height = gtk_widget_get_height(widget);
    if (width <= 0 || height <= 0)
        return;
    GdkRGBA color;
    gtk_widget_get_color(widget, &color);
    int pango_w = width > G_MAXINT / PANGO_SCALE ? G_MAXINT
                                                 : width * PANGO_SCALE;
    pango_layout_set_width(layout, pango_w);
    if (!self->tick) {
        gtk_snapshot_append_layout(snapshot, layout, &color);
        return;
    }
    int text_width;
    pango_layout_get_pixel_size(layout, &text_width, NULL);
    float band = MAX(text_width * 0.55f, 48.0f);
    float centre = -band + (float)cycle_phase(widget, SHIMMER_PERIOD_US) *
                           (text_width + 2 * band);
    GdkRGBA rest = color;
    rest.alpha *= SHIMMER_REST_ALPHA;
    const GskColorStop stops[] = {
        { 0.0f, rest }, { 0.5f, color }, { 1.0f, rest },
    };
    gtk_snapshot_push_mask(snapshot, GSK_MASK_MODE_ALPHA);
    gtk_snapshot_append_layout(snapshot, layout, &(GdkRGBA){ 0, 0, 0, 1 });
    gtk_snapshot_pop(snapshot);
    gtk_snapshot_append_linear_gradient(
        snapshot, &GRAPHENE_RECT_INIT(0, 0, width, height),
        &GRAPHENE_POINT_INIT(centre - band, 0),
        &GRAPHENE_POINT_INIT(centre + band, 0), stops, G_N_ELEMENTS(stops));
    gtk_snapshot_pop(snapshot);
}

static void
shimmer_css_changed(GtkWidget *widget, GtkCssStyleChange *change)
{
    NsAgentShimmer *self = NS_AGENT_SHIMMER(widget);
    GTK_WIDGET_CLASS(ns_agent_shimmer_parent_class)->css_changed(widget,
                                                                 change);
    g_clear_object(&self->layout);
    gtk_widget_queue_resize(widget);
}

static void
shimmer_map(GtkWidget *widget)
{
    NsAgentShimmer *self = NS_AGENT_SHIMMER(widget);
    GTK_WIDGET_CLASS(ns_agent_shimmer_parent_class)->map(widget);
    if (!self->tick)
        self->tick = motion_start(widget);
}

static void
shimmer_unmap(GtkWidget *widget)
{
    motion_stop(widget, &NS_AGENT_SHIMMER(widget)->tick);
    GTK_WIDGET_CLASS(ns_agent_shimmer_parent_class)->unmap(widget);
}

static void
shimmer_finalize(GObject *object)
{
    NsAgentShimmer *self = NS_AGENT_SHIMMER(object);
    g_clear_object(&self->layout);
    g_free(self->text);
    G_OBJECT_CLASS(ns_agent_shimmer_parent_class)->finalize(object);
}

static void
ns_agent_shimmer_class_init(NsAgentShimmerClass *klass)
{
    GtkWidgetClass *widget_class = GTK_WIDGET_CLASS(klass);
    G_OBJECT_CLASS(klass)->finalize = shimmer_finalize;
    widget_class->measure = shimmer_measure;
    widget_class->snapshot = shimmer_snapshot;
    widget_class->css_changed = shimmer_css_changed;
    widget_class->map = shimmer_map;
    widget_class->unmap = shimmer_unmap;
    gtk_widget_class_set_css_name(widget_class, "label");
    gtk_widget_class_set_accessible_role(widget_class,
                                         GTK_ACCESSIBLE_ROLE_STATUS);
}

static void
ns_agent_shimmer_init(NsAgentShimmer *self)
{
    self->text = g_strdup("");
}

GtkWidget *
ns_agent_shimmer_new(const char *text)
{
    GtkWidget *shimmer = g_object_new(NS_TYPE_AGENT_SHIMMER, NULL);
    ns_agent_shimmer_set_text(shimmer, text);
    return shimmer;
}

void
ns_agent_shimmer_set_text(GtkWidget *shimmer, const char *text)
{
    NsAgentShimmer *self = NS_AGENT_SHIMMER(shimmer);
    if (g_strcmp0(self->text, text) == 0)
        return;
    g_free(self->text);
    self->text = g_strdup(text ? text : "");
    g_clear_object(&self->layout);
    gtk_accessible_update_property(GTK_ACCESSIBLE(shimmer),
                                   GTK_ACCESSIBLE_PROPERTY_LABEL, self->text,
                                   -1);
    gtk_widget_queue_resize(shimmer);
}

#define NS_TYPE_AGENT_MARK (ns_agent_mark_get_type())
G_DECLARE_FINAL_TYPE(NsAgentMark, ns_agent_mark, NS, AGENT_MARK, GtkWidget)

struct _NsAgentMark {
    GtkWidget       parent_instance;
    NsAgentMarkKind kind;
    int             size;
    guint           tick;
};

G_DEFINE_FINAL_TYPE(NsAgentMark, ns_agent_mark, GTK_TYPE_WIDGET)

static void
mark_measure(GtkWidget *widget, GtkOrientation orientation, int for_size,
             int *minimum, int *natural, int *minimum_baseline,
             int *natural_baseline)
{
    (void)orientation; (void)for_size;
    (void)minimum_baseline; (void)natural_baseline;
    *minimum = *natural = NS_AGENT_MARK(widget)->size;
}

static void
ring_draw(cairo_t *cr, double size, double phase, gboolean moving)
{
    double width = MAX(1.5, size / 8.0);
    double radius = (size - width) / 2.0;
    cairo_set_line_width(cr, width);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_push_group(cr);
    cairo_arc(cr, 0, 0, radius, 0, 2 * G_PI);
    cairo_stroke(cr);
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, moving ? 0.22 : 0.5);
    if (!moving)
        return;
    double start = phase * 2 * G_PI - G_PI / 2;
    cairo_arc(cr, 0, 0, radius, start, start + G_PI * 0.62);
    cairo_stroke(cr);
}

static void
star_draw(cairo_t *cr, double size, double phase, gboolean moving)
{
    static const double points[][2] = {
        { 8.00, 0.50 }, { 8.67, 6.38 }, { 10.62, 5.38 }, { 9.62, 7.33 },
        { 15.50, 8.00 }, { 9.62, 8.67 }, { 10.62, 10.62 }, { 8.67, 9.62 },
        { 8.00, 15.50 }, { 7.33, 9.62 }, { 5.38, 10.62 }, { 6.38, 8.67 },
        { 0.50, 8.00 }, { 6.38, 7.33 }, { 5.38, 5.38 }, { 7.33, 6.38 },
    };
    double beat = moving ? 0.5 - 0.5 * cos(phase * 2 * G_PI) : 1.0;
    double turn = moving ? phase * phase * (3 - 2 * phase) * G_PI / 2 : 0.0;
    double scale = size / 16.0 * (0.72 + 0.28 * beat);
    cairo_rotate(cr, turn);
    cairo_scale(cr, scale, scale);
    cairo_translate(cr, -8, -8);
    for (gsize i = 0; i < G_N_ELEMENTS(points); i++)
        cairo_line_to(cr, points[i][0], points[i][1]);
    cairo_close_path(cr);
    cairo_push_group(cr);
    cairo_fill(cr);
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, 0.55 + 0.45 * beat);
}

static void
mark_snapshot(GtkWidget *widget, GtkSnapshot *snapshot)
{
    NsAgentMark *self = NS_AGENT_MARK(widget);
    int width = gtk_widget_get_width(widget);
    int height = gtk_widget_get_height(widget);
    if (width <= 0 || height <= 0)
        return;
    GdkRGBA color;
    gtk_widget_get_color(widget, &color);
    cairo_t *cr = gtk_snapshot_append_cairo(
        snapshot, &GRAPHENE_RECT_INIT(0, 0, width, height));
    gdk_cairo_set_source_rgba(cr, &color);
    cairo_translate(cr, width / 2.0, height / 2.0);
    gboolean moving = self->tick != 0;
    if (self->kind == NS_AGENT_MARK_STAR)
        star_draw(cr, self->size, cycle_phase(widget, STAR_PERIOD_US), moving);
    else
        ring_draw(cr, self->size, cycle_phase(widget, RING_PERIOD_US), moving);
    cairo_destroy(cr);
}

static void
mark_map(GtkWidget *widget)
{
    NsAgentMark *self = NS_AGENT_MARK(widget);
    GTK_WIDGET_CLASS(ns_agent_mark_parent_class)->map(widget);
    if (!self->tick)
        self->tick = motion_start(widget);
}

static void
mark_unmap(GtkWidget *widget)
{
    motion_stop(widget, &NS_AGENT_MARK(widget)->tick);
    GTK_WIDGET_CLASS(ns_agent_mark_parent_class)->unmap(widget);
}

static void
ns_agent_mark_class_init(NsAgentMarkClass *klass)
{
    GtkWidgetClass *widget_class = GTK_WIDGET_CLASS(klass);
    widget_class->measure = mark_measure;
    widget_class->snapshot = mark_snapshot;
    widget_class->map = mark_map;
    widget_class->unmap = mark_unmap;
    gtk_widget_class_set_css_name(widget_class, "image");
    gtk_widget_class_set_accessible_role(widget_class,
                                         GTK_ACCESSIBLE_ROLE_PRESENTATION);
}

static void
ns_agent_mark_init(NsAgentMark *self)
{
    self->size = 16;
}

GtkWidget *
ns_agent_mark_new(NsAgentMarkKind kind, int size)
{
    NsAgentMark *mark = g_object_new(NS_TYPE_AGENT_MARK, NULL);
    mark->kind = kind;
    mark->size = MAX(1, size);
    gtk_widget_set_valign(GTK_WIDGET(mark), GTK_ALIGN_CENTER);
    return GTK_WIDGET(mark);
}
