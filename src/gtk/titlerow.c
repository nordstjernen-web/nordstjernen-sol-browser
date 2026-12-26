/* Nordstjernen: title bar row: the tabs or the toolbar, then the quiet browser name. */

#include "titlerow.h"

#define NS_TITLE_ROW_CONTROLS_GAP 6
#define NS_TITLE_ROW_NAME_GAP 24
#define NS_TITLE_ROW_TRAILING_GAP 10
#define NS_TITLE_ROW_ROOMY_TABS 0.6
#define NS_TITLE_ROW_FULL_NAME "Nordstjernen Web Browser " NS_VERSION
#define NS_TITLE_ROW_SHORT_NAME "Sol Explorer"

#ifdef __APPLE__
#define NS_TITLE_ROW_SHOWS_NAME FALSE
#else
#define NS_TITLE_ROW_SHOWS_NAME TRUE
#endif

typedef struct {
    GtkWidget *start_controls;
    GtkWidget *content;
    GtkWidget *full_name;
    GtkWidget *short_name;
    GtkWidget *end_controls;
} NsTitleRow;

static NsTitleRow *
title_row_parts(GtkWidget *row)
{
    return g_object_get_data(G_OBJECT(row), "ns-title-row");
}

static void
measure_width(GtkWidget *w, int *minimum, int *natural)
{
    gtk_widget_measure(w, GTK_ORIENTATION_HORIZONTAL, -1, minimum, natural,
                       NULL, NULL);
}

static int
natural_width(GtkWidget *w)
{
    int natural = 0;
    measure_width(w, NULL, &natural);
    return natural;
}

static int
controls_width(GtkWidget *controls)
{
    if (!gtk_widget_get_visible(controls))
        return 0;
    return natural_width(controls) + NS_TITLE_ROW_CONTROLS_GAP;
}

static gboolean
title_row_shows_name(const NsTitleRow *r)
{
    return NS_TITLE_ROW_SHOWS_NAME && !gtk_widget_get_hexpand(r->content);
}

static void
title_row_measure(GtkWidget *row, GtkOrientation orientation, int for_size,
                  int *minimum, int *natural, int *minimum_baseline,
                  int *natural_baseline)
{
    (void)for_size;
    (void)minimum_baseline;
    (void)natural_baseline;
    NsTitleRow *r = title_row_parts(row);
    *minimum = *natural = 0;
    if (orientation == GTK_ORIENTATION_VERTICAL) {
        GtkWidget *children[] = { r->start_controls, r->content,
                                  r->full_name, r->short_name,
                                  r->end_controls };
        for (guint i = 0; i < G_N_ELEMENTS(children); i++) {
            int min = 0, nat = 0;
            gtk_widget_measure(children[i], GTK_ORIENTATION_VERTICAL, -1,
                               &min, &nat, NULL, NULL);
            *minimum = MAX(*minimum, min);
            *natural = MAX(*natural, nat);
        }
        return;
    }
    measure_width(r->content, minimum, natural);
    int edges = controls_width(r->start_controls) +
                controls_width(r->end_controls);
    *minimum += edges;
    *natural += edges;
    if (title_row_shows_name(r))
        *natural += NS_TITLE_ROW_NAME_GAP + natural_width(r->full_name) +
                    NS_TITLE_ROW_TRAILING_GAP;
}

static void
title_row_place(GtkWidget *row, GtkWidget *child, int x, int width,
                int height)
{
    if (gtk_widget_get_direction(row) == GTK_TEXT_DIR_RTL)
        x = gtk_widget_get_width(row) - x - width;
    gtk_widget_size_allocate(child, &(GtkAllocation){ x, 0, width, height },
                             -1);
}

static GtkWidget *
title_row_name_for(const NsTitleRow *r, int room, int content_width)
{
    if (!title_row_shows_name(r))
        return NULL;
    room -= NS_TITLE_ROW_NAME_GAP + NS_TITLE_ROW_TRAILING_GAP;
    if (content_width + natural_width(r->full_name) <= room)
        return r->full_name;
    int left_for_tabs = room - natural_width(r->short_name);
    return left_for_tabs >= content_width * NS_TITLE_ROW_ROOMY_TABS
        ? r->short_name : NULL;
}

static void
title_row_allocate(GtkWidget *row, int width, int height, int baseline)
{
    (void)baseline;
    NsTitleRow *r = title_row_parts(row);
    int left = 0, right = width;
    if (gtk_widget_get_visible(r->start_controls)) {
        int w = natural_width(r->start_controls);
        title_row_place(row, r->start_controls, left, w, height);
        left += w + NS_TITLE_ROW_CONTROLS_GAP;
    }
    if (gtk_widget_get_visible(r->end_controls)) {
        int w = natural_width(r->end_controls);
        title_row_place(row, r->end_controls, right - w, w, height);
        right -= w + NS_TITLE_ROW_CONTROLS_GAP;
    }

    int content_min = 0, content_nat = 0;
    measure_width(r->content, &content_min, &content_nat);
    GtkWidget *name = title_row_name_for(r, right - left, content_nat);
    gtk_widget_set_child_visible(r->full_name, name == r->full_name);
    gtk_widget_set_child_visible(r->short_name, name == r->short_name);
    if (name) {
        int w = natural_width(name);
        right -= NS_TITLE_ROW_TRAILING_GAP + w;
        title_row_place(row, name, right, w, height);
        right -= NS_TITLE_ROW_NAME_GAP;
    }
    int room = MAX(right - left, content_min);
    int content_width = gtk_widget_get_hexpand(r->content)
        ? room : CLAMP(content_nat, content_min, room);
    title_row_place(row, r->content, left, content_width, height);
}

static GtkWidget *
title_row_controls(GtkWidget *row, GtkPackType side)
{
    GtkWidget *controls = gtk_window_controls_new(side);
    g_object_bind_property(controls, "empty", controls, "visible",
                           G_BINDING_SYNC_CREATE |
                               G_BINDING_INVERT_BOOLEAN);
    gtk_widget_set_parent(controls, row);
    return controls;
}

static GtkWidget *
title_row_name(GtkWidget *row, const char *text)
{
    GtkWidget *label = gtk_label_new(text);
    gtk_widget_add_css_class(label, "ns-brand-title");
    gtk_widget_set_can_target(label, FALSE);
    gtk_widget_set_parent(label, row);
    return label;
}

GtkWidget *
ns_title_row_new(GtkWidget *content)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_layout_manager(
        row, gtk_custom_layout_new(NULL, title_row_measure,
                                   title_row_allocate));
    gtk_widget_set_hexpand(row, TRUE);
    NsTitleRow *r = g_new0(NsTitleRow, 1);
    r->start_controls = title_row_controls(row, GTK_PACK_START);
    r->content = content;
    gtk_widget_set_parent(content, row);
    r->full_name = title_row_name(row, NS_TITLE_ROW_FULL_NAME);
    r->short_name = title_row_name(row, NS_TITLE_ROW_SHORT_NAME);
    r->end_controls = title_row_controls(row, GTK_PACK_END);
    g_object_set_data_full(G_OBJECT(row), "ns-title-row", r, g_free);
    return row;
}

void
ns_title_row_set_content(GtkWidget *row, GtkWidget *content)
{
    NsTitleRow *r = title_row_parts(row);
    gtk_widget_unparent(r->content);
    r->content = content;
    gtk_widget_insert_after(content, row, r->start_controls);
}
