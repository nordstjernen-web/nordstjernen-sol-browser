/* Nordstjernen: what the agent shows on the page it drives: the edge, its pointer and the bar with Stop. */

#include "agentmarks.h"

#include <math.h>

#include "agentfx.h"
#include "i18n.h"
#include "icons.h"
#include "procwindow.h"
#include "uiscale.h"

#define AGENT_POINTER_MOVE_US 420000
#define AGENT_RIPPLE_SIZE     46
#define AGENT_RIPPLE_MS       600

struct NsAgentMarks {
    void              (*stop)(gboolean taken_over, gpointer user_data);
    gpointer            user_data;
    NsProcView         *view;
    GtkWidget          *edge;
    GtkWidget          *bar;
    GtkWidget          *bar_label;
    GtkWidget          *pointer;
    double              pointer_x, pointer_y;
    double              from_x, from_y;
    double              to_x, to_y;
    gint64              move_started_us;
    guint               tick;
    GtkEventController *click;
    GtkEventController *keys;
};

static void
weak_clear(gpointer *slot)
{
    if (*slot)
        g_object_remove_weak_pointer(G_OBJECT(*slot), slot);
    *slot = NULL;
}

static void
weak_set(gpointer *slot, gpointer object)
{
    *slot = object;
    g_object_add_weak_pointer(G_OBJECT(object), slot);
}

NsAgentMarks *
ns_agent_marks_new(void (*stop)(gboolean, gpointer), gpointer user_data)
{
    NsAgentMarks *p = g_new0(NsAgentMarks, 1);
    p->stop = stop;
    p->user_data = user_data;
    return p;
}

void
ns_agent_marks_free(NsAgentMarks *p)
{
    if (!p)
        return;
    ns_agent_marks_detach(p);
    g_free(p);
}

void
ns_agent_marks_say(NsAgentMarks *p, const char *text)
{
    if (p->bar_label)
        gtk_label_set_text(GTK_LABEL(p->bar_label), text);
}

void
ns_agent_marks_detach(NsAgentMarks *p)
{
    if (!p)
        return;
    if (p->tick && p->pointer)
        gtk_widget_remove_tick_callback(p->pointer, p->tick);
    p->tick = 0;
    GtkWidget *marks[] = { p->edge, p->bar, p->pointer };
    for (gsize i = 0; i < G_N_ELEMENTS(marks); i++) {
        GtkWidget *parent = marks[i] ? gtk_widget_get_parent(marks[i]) : NULL;
        if (GTK_IS_OVERLAY(parent))
            gtk_overlay_remove_overlay(GTK_OVERLAY(parent), marks[i]);
    }
    GtkEventController *ctrls[] = { p->click, p->keys };
    for (gsize i = 0; i < G_N_ELEMENTS(ctrls); i++) {
        GtkWidget *w = ctrls[i] ? gtk_event_controller_get_widget(ctrls[i])
                                : NULL;
        if (w)
            gtk_widget_remove_controller(w, ctrls[i]);
    }
    weak_clear((gpointer *)&p->edge);
    weak_clear((gpointer *)&p->bar);
    weak_clear((gpointer *)&p->bar_label);
    weak_clear((gpointer *)&p->pointer);
    weak_clear((gpointer *)&p->click);
    weak_clear((gpointer *)&p->keys);
    p->tick = 0;
    p->view = NULL;
}

static void
on_mark_pressed(GtkGestureClick *gesture, int n_press, double x, double y,
                gpointer data)
{
    (void)n_press;
    NsAgentMarks *p = data;
    GtkWidget *overlay = gtk_event_controller_get_widget(
        GTK_EVENT_CONTROLLER(gesture));
    GtkWidget *hit = gtk_widget_pick(overlay, x, y, GTK_PICK_DEFAULT);
    if (hit && p->bar && (hit == p->bar || gtk_widget_is_ancestor(hit, p->bar)))
        return;
    p->stop(TRUE, p->user_data);
}

static gboolean
on_mark_key(GtkEventControllerKey *controller, guint keyval, guint keycode,
            GdkModifierType state, gpointer data)
{
    (void)controller; (void)keycode; (void)state;
    NsAgentMarks *p = data;
    if (keyval < GDK_KEY_Shift_L || keyval > GDK_KEY_Hyper_R)
        p->stop(TRUE, p->user_data);
    return FALSE;
}

static void
on_bar_stop(GtkButton *b, gpointer data)
{
    (void)b;
    NsAgentMarks *p = data;
    p->stop(FALSE, p->user_data);
}

void
ns_agent_marks_attach(NsAgentMarks *p, int tab)
{
    NsProcView *v = ns_procapp_tab_view(tab);
    GtkWidget *overlay = v ? ns_proc_view_overlay(v) : NULL;
    if (!overlay || (p->view == v && p->edge))
        return;
    ns_agent_marks_detach(p);
    p->view = v;

    GtkWidget *edge = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(edge, "ns-agent-edge");
    gtk_widget_set_can_target(edge, FALSE);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), edge);
    weak_set((gpointer *)&p->edge, edge);

    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(bar, "ns-agent-bar");
    gtk_widget_set_halign(bar, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(bar, GTK_ALIGN_END);
    GtkWidget *label = gtk_label_new(ns_i18n("Thinking"));
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(label), 40);
    GtkWidget *hint = gtk_label_new(ns_i18n("Click the page to take over"));
    gtk_widget_add_css_class(hint, "ns-agent-bar-hint");
    GtkWidget *stop = gtk_button_new_with_label(ns_i18n("Stop"));
    gtk_widget_set_tooltip_text(
        stop, ns_i18n("Stop the agent. Clicking or typing in the page also "
                      "stops it."));
    g_signal_connect(stop, "clicked", G_CALLBACK(on_bar_stop), p);
    gtk_box_append(GTK_BOX(bar),
                   ns_agent_mark_new(NS_AGENT_MARK_RING, ns_ui_px(14)));
    gtk_box_append(GTK_BOX(bar), label);
    gtk_box_append(GTK_BOX(bar), hint);
    gtk_box_append(GTK_BOX(bar), stop);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), bar);
    weak_set((gpointer *)&p->bar, bar);
    weak_set((gpointer *)&p->bar_label, label);

    GtkWidget *pointer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(pointer, "ns-agent-pointer");
    gtk_widget_set_halign(pointer, GTK_ALIGN_START);
    gtk_widget_set_valign(pointer, GTK_ALIGN_START);
    gtk_widget_set_can_target(pointer, FALSE);
    GtkWidget *arrow = ns_icon_image_new("nordstjernen-pointer");
    gtk_image_set_pixel_size(GTK_IMAGE(arrow), ns_ui_px(24));
    gtk_widget_set_valign(arrow, GTK_ALIGN_START);
    GtkWidget *tag = gtk_label_new(ns_i18n("Agent"));
    gtk_widget_add_css_class(tag, "ns-agent-pointer-tag");
    gtk_widget_set_valign(tag, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(pointer), arrow);
    gtk_box_append(GTK_BOX(pointer), tag);
    gtk_widget_set_visible(pointer, FALSE);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), pointer);
    weak_set((gpointer *)&p->pointer, pointer);

    GtkGesture *click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), 0);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(click),
                                               GTK_PHASE_CAPTURE);
    g_signal_connect(click, "pressed", G_CALLBACK(on_mark_pressed), p);
    gtk_widget_add_controller(overlay, GTK_EVENT_CONTROLLER(click));
    weak_set((gpointer *)&p->click, click);

    GtkEventController *keys = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(keys, GTK_PHASE_CAPTURE);
    g_signal_connect(keys, "key-pressed", G_CALLBACK(on_mark_key), p);
    gtk_widget_add_controller(overlay, keys);
    weak_set((gpointer *)&p->keys, keys);
}

static void
pointer_place(NsAgentMarks *p, double x, double y)
{
    p->pointer_x = x;
    p->pointer_y = y;
    gtk_widget_set_margin_start(p->pointer, MAX(0, (int)x - ns_ui_px(5)));
    gtk_widget_set_margin_top(p->pointer, MAX(0, (int)y - ns_ui_px(2)));
}

static gboolean
ripple_remove(gpointer data)
{
    GtkWidget *ripple = data;
    GtkWidget *parent = gtk_widget_get_parent(ripple);
    if (GTK_IS_OVERLAY(parent))
        gtk_overlay_remove_overlay(GTK_OVERLAY(parent), ripple);
    g_object_unref(ripple);
    return G_SOURCE_REMOVE;
}

static void
pointer_ripple(NsAgentMarks *p)
{
    GtkWidget *overlay = gtk_widget_get_parent(p->pointer);
    if (!GTK_IS_OVERLAY(overlay) || !ns_agent_motion_enabled())
        return;
    int half = ns_ui_px(AGENT_RIPPLE_SIZE) / 2;
    GtkWidget *ripple = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(ripple, "ns-agent-ripple");
    gtk_widget_set_size_request(ripple, 2 * half, 2 * half);
    gtk_widget_set_halign(ripple, GTK_ALIGN_START);
    gtk_widget_set_valign(ripple, GTK_ALIGN_START);
    gtk_widget_set_can_target(ripple, FALSE);
    gtk_widget_set_margin_start(ripple, MAX(0, (int)p->pointer_x - half));
    gtk_widget_set_margin_top(ripple, MAX(0, (int)p->pointer_y - half));
    gtk_widget_insert_before(ripple, overlay, p->pointer);
    g_timeout_add(AGENT_RIPPLE_MS, ripple_remove, g_object_ref(ripple));
}

static gboolean
pointer_step(GtkWidget *widget, GdkFrameClock *clock, gpointer data)
{
    (void)widget;
    NsAgentMarks *p = data;
    double t = (double)(gdk_frame_clock_get_frame_time(clock) -
                        p->move_started_us) / AGENT_POINTER_MOVE_US;
    if (t >= 1.0) {
        pointer_place(p, p->to_x, p->to_y);
        p->tick = 0;
        pointer_ripple(p);
        return G_SOURCE_REMOVE;
    }
    double eased = 1.0 - pow(1.0 - MAX(t, 0.0), 3);
    pointer_place(p,
                  p->from_x + (p->to_x - p->from_x) * eased,
                  p->from_y + (p->to_y - p->from_y) * eased);
    return G_SOURCE_CONTINUE;
}

static void
pointer_move(NsAgentMarks *p, double x, double y)
{
    if (!isfinite(x) || !isfinite(y))
        return;
    x = CLAMP(x, 0.0, 1e6);
    y = CLAMP(y, 0.0, 1e6);
    gboolean shown = gtk_widget_get_visible(p->pointer);
    if (shown && fabs(x - p->to_x) < 1 && fabs(y - p->to_y) < 1)
        return;
    p->to_x = x;
    p->to_y = y;
    if (!shown || !ns_agent_motion_enabled()) {
        if (p->tick)
            gtk_widget_remove_tick_callback(p->pointer, p->tick);
        p->tick = 0;
        pointer_place(p, x, y);
        gtk_widget_set_visible(p->pointer, TRUE);
        pointer_ripple(p);
        return;
    }
    p->from_x = p->pointer_x;
    p->from_y = p->pointer_y;
    p->move_started_us = g_get_monotonic_time();
    if (!p->tick)
        p->tick = gtk_widget_add_tick_callback(p->pointer, pointer_step,
                                                       p, NULL);
}


void
ns_agent_marks_point(NsAgentMarks *p)
{
    if (!p->view || !p->pointer)
        return;
    double x = 0, y = 0;
    ns_proc_view_remote_pointer(p->view, &x, &y);
    pointer_move(p, x, y);
}
