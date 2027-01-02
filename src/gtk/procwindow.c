/* Nordstjernen — GTK tabbed process-per-tab browser shell (IPC renderer). */

#include "procwindow.h"
#include "agentpanel.h"
#include <glib/gstdio.h>
#include "icons.h"
#include "procview.h"
#include "uiscale.h"
#include "permissions.h"
#include "plugins.h"
#include "crashmark.h"
#include "remotectl.h"
#include "titlerow.h"
#include "i18n.h"
#include "rproc_http.h"
#include "threaddump.h"
#include "bookmarks.h"
#include "config.h"
#include "history.h"
#include "netutil.h"
#include "rjson.h"
#include "security.h"
#include "version.h"
#ifdef __APPLE__
#include "macos_dock.h"
#endif

#include <errno.h>
#include <fcntl.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#define NS_PROC_APP_ID "org.nordstjernen.WebBrowser"
#define NS_FULLSCREEN_NOTICE_SECONDS 5
#define NS_CRASH_NOTE_SECONDS 15
#define NS_ADDRESS_DIM 0.66
#define NS_BOOKMARKS_WIDTH 340
#define NS_BOOKMARKS_MAX_HEIGHT 400

static int g_initial_win_w;
static int g_initial_win_h;
static GtkApplication *g_procapp;
static int g_next_tab_id;
static char *g_remote_status;

void
ns_procapp_set_window_size(int width, int height)
{
    g_initial_win_w = width;
    g_initial_win_h = height;
}

static gboolean g_chromeless;

void
ns_procapp_set_chromeless(gboolean chromeless)
{
    g_chromeless = chromeless;
}

typedef struct {
    GtkApplication *app;
    GtkWidget      *window;
    GtkWidget      *header;
    GtkWidget      *title_row;
    GtkWidget      *body;
    GtkWidget      *sidebar;
    GtkWidget      *sidebar_tabs;
    gboolean        side_tabs;
    GtkWidget      *toolbar;
    GtkWidget      *notebook;
    GtkWidget      *tabstrip;
    GtkWidget      *tabbox;
    GtkWidget      *tabscroll;
    guint           tab_reveal_idle;
    GtkWidget      *newtab_btn;
    GtkWidget      *newtab_label;
    GtkWidget      *address;
    GtkWidget      *address_box;
    GtkWidget      *security_chip;
    GtkWidget      *security_chip_icon;
    GtkWidget      *security_chip_label;
    gboolean        address_click_focuses;
    gboolean        address_composing;
    GtkWidget      *zoom_button;
    GtkWidget      *remote_badge;
    GtkWidget      *private_badge;
    GtkWidget      *back;
    GtkWidget      *forward;
    GtkWidget      *reload;
    gboolean        loading;
    GtkWidget      *status;
    char           *status_base;
    guint           status_timer;
    gulong          theme_watch[3];
    gboolean        element_fullscreen;
    NsProcView     *fullscreen_view;
    GtkWidget      *page_notice;
    guint           page_notice_timer;
    guint           address_select_idle;
    guint           address_click_select_idle;
    GtkWidget      *bookmarks_button;
    GtkWidget      *plugins_button;
    ns_bookmarks   *bookmarks;
    GtkWidget      *task_mgr_win;
    GtkWidget      *downloads_win;
    GtkWidget      *downloads_list;
    GtkWidget      *agent_button;
    GtkWidget      *agent_chip;
    GtkWidget      *agent_chip_label;
    GtkWidget      *agent_revealer;
    NsAgentPanel   *agent;
    NsAgentState    agent_state;
    int             agent_tab;
} ProcWindow;

static void pw_agent_sync(ProcWindow *pw);
static void pw_agent_set_open(ProcWindow *pw, gboolean open, gboolean by_user);
static void pw_agent_show(gpointer data);
static void pw_agent_close(gpointer data);
static void pw_agent_open_url(gpointer data, const char *url);

static const char *
ns_brand_versioned(void)
{
    static char brand[128];
    if (!brand[0])
        g_snprintf(brand, sizeof brand, "%s %s",
                   ns_i18n("Nordstjernen Web Browser"), NS_VERSION);
    return brand;
}

static void
procwindow_free(gpointer data)
{
    ProcWindow *pw = data;
    if (pw->status_timer)
        g_source_remove(pw->status_timer);
    if (pw->page_notice_timer)
        g_source_remove(pw->page_notice_timer);
    if (pw->address_select_idle)
        g_source_remove(pw->address_select_idle);
    if (pw->address_click_select_idle)
        g_source_remove(pw->address_click_select_idle);
    if (pw->tab_reveal_idle)
        g_source_remove(pw->tab_reveal_idle);
    GtkSettings *settings = gtk_settings_get_default();
    for (gsize i = 0; settings && i < G_N_ELEMENTS(pw->theme_watch); i++)
        if (pw->theme_watch[i])
            g_signal_handler_disconnect(settings, pw->theme_watch[i]);
    g_free(pw->status_base);
    if (pw->bookmarks)
        ns_bookmarks_free(pw->bookmarks);
    ns_agent_panel_free(pw->agent);
    g_free(pw);
}

static void
install_icon_search_paths(void)
{
    GdkDisplay *display = gdk_display_get_default();
    if (!display)
        return;
    GtkIconTheme *theme = gtk_icon_theme_get_for_display(display);
    if (!theme)
        return;
    gtk_icon_theme_add_resource_path(theme, "/org/nordstjernen/WebBrowser/icons");
    const char *exe = ns_app_self_exe();
    if (!exe)
        return;
    char *dir = g_path_get_dirname(exe);
    const char *rel[] = { "share/icons",      "../share/icons",
                          "data/icons",       "../data/icons",
                          "../../data/icons", "../../../data/icons",
                          "../../../../data/icons", NULL };
    for (int i = 0; rel[i]; i++) {
        char *p = g_build_filename(dir, rel[i], NULL);
        gtk_icon_theme_add_search_path(theme, p);
        g_free(p);
    }
    g_free(dir);
}

#ifdef __APPLE__
static void
install_macos_window_controls(GdkDisplay *display)
{
    GtkSettings *settings = gtk_settings_get_for_display(display);
    if (settings)
        g_object_set(settings, "gtk-decoration-layout",
                     "close,minimize,maximize:", NULL);
    GtkCssProvider *p = gtk_css_provider_new();
    gtk_css_provider_load_from_string(
        p,
        "headerbar > windowhandle > box { padding: 0 8px; }"
        "headerbar windowcontrols.start { margin-left: 0; border-spacing: 0; }"
        "headerbar windowcontrols.start button,"
        "headerbar windowcontrols.start button:hover {"
        "  min-width: 12px;"
        "  min-height: 12px;"
        "  margin: 14px 6px 12px 5px;"
        "  padding: 0;"
        "  border: 1px solid alpha(black, 0.12);"
        "  border-radius: 999px;"
        "  box-shadow: none;"
        "  -gtk-icon-size: 8px;"
        "  color: alpha(black, 0.55);"
        "}"
        "headerbar windowcontrols.start button > image,"
        "headerbar windowcontrols.start button:hover > image {"
        "  min-width: 0;"
        "  min-height: 0;"
        "  margin: 0;"
        "  padding: 0;"
        "  background: none;"
        "  box-shadow: none;"
        "  -gtk-icon-size: 8px;"
        "  opacity: 0;"
        "}"
        "headerbar windowcontrols.start:hover button > image { opacity: 1; }"
        "headerbar windowcontrols.start button.close {"
        "  background-color: #ff5f57;"
        "}"
        "headerbar windowcontrols.start button.minimize {"
        "  background-color: #febc2e;"
        "}"
        "headerbar windowcontrols.start button.maximize {"
        "  background-color: #28c840;"
        "}"
        "scrollbar.ns-overlay-scrollbar {"
        "  background: none;"
        "  border: none;"
        "  transition: opacity 200ms ease-out;"
        "}"
        "scrollbar.ns-overlay-scrollbar.ns-idle { opacity: 0; }"
        "scrollbar.ns-overlay-scrollbar slider {"
        "  min-width: 7px;"
        "  min-height: 7px;"
        "  margin: 3px;"
        "  border: 1px solid alpha(white, 0.35);"
        "  border-radius: 999px;"
        "  background-color: alpha(black, 0.42);"
        "}"
        "headerbar:backdrop windowcontrols.start button {"
        "  background-color: alpha(currentColor, 0.18);"
        "  border-color: transparent;"
        "}"
        "window.ns-dark headerbar:backdrop windowcontrols.start button {"
        "  background-color: #3a3d44;"
        "  border-color: #4c5059;"
        "}");
    gtk_style_context_add_provider_for_display(
        display, GTK_STYLE_PROVIDER(p),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
    g_object_unref(p);
}
#endif

#define NS_ACTIVE_TAB_SHAPE(color) \
        "background-color: transparent;" \
        "background-repeat: no-repeat;" \
        "background-image:" \
        "  radial-gradient(circle at left top, alpha(" color ", 0) 8px, " color " 9px)," \
        "  radial-gradient(circle at right top, alpha(" color ", 0) 8px, " color " 9px)," \
        "  radial-gradient(circle at right bottom, " color " 9px, alpha(" color ", 0) 10px)," \
        "  radial-gradient(circle at left bottom, " color " 9px, alpha(" color ", 0) 10px)," \
        "  linear-gradient(" color ", " color ")," \
        "  linear-gradient(" color ", " color ");" \
        "background-size: 9px 9px, 9px 9px, 10px 10px, 10px 10px," \
        "  calc(100% - 38px) 100%, calc(100% - 18px) calc(100% - 10px);" \
        "background-position: left bottom, right bottom," \
        "  9px 0, calc(100% - 9px) 0, center top, center bottom;"

#define NS_PRIVATE_PALETTE \
          "@define-color ns_private_strip #232a38;" \
          "@define-color ns_private_surface #343e52;" \
          "@define-color ns_private_side_active #56637f;" \
          "@define-color ns_private_text #eef1f7;" \
          "@define-color ns_private_accent #a9c2ff;"

static void
apply_chrome_palette(gboolean dark)
{
    static GtkCssProvider *palette;
    static int applied = -1;
    if (applied == dark)
        return;
    applied = dark;
    if (!palette) {
        palette = gtk_css_provider_new();
        gtk_style_context_add_provider_for_display(
            gdk_display_get_default(), GTK_STYLE_PROVIDER(palette),
            GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }
    gtk_css_provider_load_from_string(palette, dark
        ? "@define-color ns_strip #0b0e13;"
          "@define-color ns_surface #1d222c;"
          "@define-color ns_side_active #38425a;"
          "@define-color ns_float #232936;"
          "@define-color ns_page #0f1218;"
          "@define-color ns_text #e8eaf0;"
          "@define-color ns_line alpha(white, 0.1);"
          "@define-color ns_field #0f1218;"
          "@define-color ns_field_hover #151922;"
          "@define-color ns_field_focus #0f1218;"
          "@define-color ns_accent #6c9cff;"
          "@define-color ns_accent_ink #0b1020;"
          "@define-color ns_accent_soft alpha(#6c9cff, 0.2);"
          "@define-color ns_danger #ff5a5a;"
          "@define-color ns_danger_text #ff9b9b;"
          NS_PRIVATE_PALETTE
        : "@define-color ns_strip #dde2ea;"
          "@define-color ns_surface #fcfdfe;"
          "@define-color ns_side_active #ffffff;"
          "@define-color ns_float #ffffff;"
          "@define-color ns_page #f5f7fb;"
          "@define-color ns_text #14171f;"
          "@define-color ns_line alpha(#111827, 0.12);"
          "@define-color ns_field #edf0f5;"
          "@define-color ns_field_hover #e5e9f0;"
          "@define-color ns_field_focus #ffffff;"
          "@define-color ns_accent #2563eb;"
          "@define-color ns_accent_ink #ffffff;"
          "@define-color ns_accent_soft alpha(#2563eb, 0.12);"
          "@define-color ns_danger #e5484d;"
          "@define-color ns_danger_text #b42318;"
          NS_PRIVATE_PALETTE);
}

static void
install_chrome_css(void)
{
    GdkDisplay *display = gdk_display_get_default();
    if (!display)
        return;
    apply_chrome_palette(FALSE);
    GtkCssProvider *p = gtk_css_provider_new();
    char *css = ns_ui_scale_css(
        "headerbar, headerbar:backdrop {"
        "  min-height: 0;"
        "  padding: 0;"
        "  border: none;"
        "  box-shadow: none;"
        "  background: @ns_strip;"
        "  color: @ns_text;"
        "}"
        "headerbar > windowhandle { min-height: 40px; }"
        "headerbar > windowhandle > box { padding: 0 4px; border-spacing: 0; }"
        "headerbar > windowhandle > box > box.start,"
        "headerbar > windowhandle > box > box.end { margin: 0; }"
        ".ns-brand-title {"
        "  font-size: 12px;"
        "  color: alpha(currentColor, 0.68);"
        "}"
        "headerbar windowcontrols > button {"
        "  min-width: 30px;"
        "  min-height: 30px;"
        "  margin: 2px 1px 0;"
        "  padding: 0;"
        "  border: none;"
        "  border-radius: 999px;"
        "  background: none;"
        "  box-shadow: none;"
        "  color: alpha(currentColor, 0.8);"
        "  transition: background-color 120ms ease-out;"
        "}"
        "headerbar windowcontrols > button > image {"
        "  padding: 0;"
        "  background: none;"
        "  box-shadow: none;"
        "}"
        "headerbar windowcontrols > button:hover {"
        "  background-color: alpha(currentColor, 0.1);"
        "  color: currentColor;"
        "}"
        "headerbar windowcontrols > button.close:hover {"
        "  background-color: #c62f3a;"
        "  color: white;"
        "}"
        "headerbar:backdrop .ns-tabstrip,"
        "headerbar:backdrop windowcontrols.end { opacity: 0.85; }"
        ".ns-tabstrip { padding: 0; }"
        ".ns-tab {"
        "  margin: 6px 9px 4px;"
        "  padding: 0 4px 0 10px;"
        "  border-radius: 8px;"
        "  color: alpha(currentColor, 0.78);"
        "  transition: background-color 120ms ease-out;"
        "}"
        ".ns-tab:hover {"
        "  background-color: alpha(currentColor, 0.09);"
        "  color: currentColor;"
        "}"
        ".ns-tab.ns-tab-divided:not(:hover) {"
        "  background-image: linear-gradient(alpha(currentColor, 0.3),"
        "                                    alpha(currentColor, 0.3));"
        "  background-size: 1px 16px;"
        "  background-repeat: no-repeat;"
        "  background-position: left center;"
        "}"
        ".ns-tab.ns-tab-active {"
        "  margin: 6px 0 0;"
        "  padding: 0 13px 4px 19px;"
        "  border-radius: 0;"
        "  color: currentColor;"
        NS_ACTIVE_TAB_SHAPE("@ns_surface")
        "}"
        ".ns-tab > button.ns-tab-label {"
        "  min-height: 30px;"
        "  margin: 0;"
        "  padding: 0 4px 0 0;"
        "  border: none;"
        "  border-radius: 6px;"
        "  background: none;"
        "  box-shadow: none;"
        "  color: inherit;"
        "  font-size: 13px;"
        "  font-weight: normal;"
        "}"
        ".ns-tab > button.ns-tab-close {"
        "  min-width: 22px;"
        "  min-height: 22px;"
        "  margin: 0;"
        "  padding: 0;"
        "  border: none;"
        "  border-radius: 999px;"
        "  background: none;"
        "  box-shadow: none;"
        "  -gtk-icon-size: 16px;"
        "  color: inherit;"
        "  transition: background-color 120ms ease-out;"
        "}"
        ".ns-tab > button.ns-tab-close:hover {"
        "  background-color: alpha(currentColor, 0.14);"
        "}"
        ".ns-tab > button.ns-tab-close:active {"
        "  background-color: alpha(currentColor, 0.24);"
        "}"
        ".ns-tabstrip > button.ns-newtab {"
        "  min-width: 30px;"
        "  min-height: 30px;"
        "  margin: 6px 0 4px;"
        "  padding: 0;"
        "  border: none;"
        "  border-radius: 999px;"
        "  background: none;"
        "  box-shadow: none;"
        "  color: alpha(currentColor, 0.8);"
        "  font-size: 13px;"
        "  font-weight: normal;"
        "  -gtk-icon-size: 16px;"
        "  transition: background-color 120ms ease-out;"
        "}"
        ".ns-tabstrip > button.ns-newtab:hover {"
        "  background-color: alpha(currentColor, 0.1);"
        "  color: currentColor;"
        "}"
        ".ns-tabstrip > button.ns-newtab:active {"
        "  background-color: alpha(currentColor, 0.18);"
        "}"
        ".ns-sidebar {"
        "  padding: 6px 0;"
        "  background-color: @ns_strip;"
        "  color: @ns_text;"
        "}"
        ".ns-sidebar .ns-tab {"
        "  margin: 1px 8px;"
        "  padding: 2px 6px 2px 10px;"
        "}"
        ".ns-sidebar .ns-tab:hover {"
        "  background-color: alpha(currentColor, 0.07);"
        "}"
        ".ns-sidebar .ns-tab.ns-tab-active {"
        "  border-radius: 8px;"
        "  background-image: none;"
        "  background-color: @ns_side_active;"
        "  box-shadow: 0 1px 2px alpha(black, 0.12);"
        "}"
        ".ns-sidebar .ns-tab.ns-tab-divided:not(:hover) {"
        "  background-image: none;"
        "}"
        ".ns-sidebar button.ns-newtab {"
        "  min-height: 34px;"
        "  margin: 1px 8px;"
        "  padding: 0 10px;"
        "  border-radius: 8px;"
        "}"
        ".ns-sidebar .ns-brand-title { margin: 6px 18px 2px; }"
        ".ns-toolbar {"
        "  background-color: @ns_surface;"
        "  color: @ns_text;"
        "  border-bottom: 1px solid @ns_line;"
        "  padding: 5px 8px;"
        "}"
        "headerbar .ns-toolbar {"
        "  padding: 4px 4px;"
        "  border-bottom: none;"
        "}"
        "window.ns-side-tabs headerbar,"
        "window.ns-side-tabs headerbar:backdrop {"
        "  background: @ns_surface;"
        "  border-bottom: 1px solid @ns_line;"
        "}"
        ".ns-toolbar button.ns-nav-button,"
        ".ns-toolbar menubutton.ns-nav-button > button {"
        "  min-width: 34px;"
        "  min-height: 34px;"
        "  margin: 0;"
        "  padding: 0;"
        "  border: none;"
        "  border-radius: 999px;"
        "  background: none;"
        "  box-shadow: none;"
        "  color: alpha(currentColor, 0.82);"
        "  -gtk-icon-size: 16px;"
        "  transition: background-color 120ms ease-out;"
        "}"
        ".ns-toolbar button.ns-nav-button:hover,"
        ".ns-toolbar menubutton.ns-nav-button > button:hover {"
        "  background-color: alpha(currentColor, 0.09);"
        "  color: currentColor;"
        "}"
        ".ns-toolbar button.ns-nav-button:active,"
        ".ns-toolbar menubutton.ns-nav-button > button:active,"
        ".ns-toolbar menubutton.ns-nav-button > button:checked {"
        "  background-color: alpha(currentColor, 0.16);"
        "}"
        ".ns-toolbar button.ns-nav-button.ns-logo {"
        "  -gtk-icon-size: 22px;"
        "}"
        ".ns-toolbar button.ns-nav-button:disabled {"
        "  background: none;"
        "  color: alpha(currentColor, 0.38);"
        "}"
        ".ns-toolbar box.ns-address-box {"
        "  min-height: 34px;"
        "  margin: 0 6px;"
        "  border: 1px solid transparent;"
        "  border-radius: 999px;"
        "  background-color: @ns_field;"
        "  transition: background-color 120ms ease-out;"
        "}"
        ".ns-toolbar box.ns-address-box:hover {"
        "  background-color: @ns_field_hover;"
        "}"
        ".ns-toolbar box.ns-address-box:focus-within {"
        "  background-color: @ns_field_focus;"
        "  border-color: @ns_accent;"
        "  box-shadow: 0 0 0 1px @ns_accent;"
        "}"
        ".ns-toolbar entry.ns-address,"
        ".ns-toolbar entry.ns-address:hover,"
        ".ns-toolbar entry.ns-address:focus-within {"
        "  min-height: 34px;"
        "  margin: 0;"
        "  padding: 0 6px 0 12px;"
        "  border: none;"
        "  border-radius: 999px;"
        "  background: none;"
        "  box-shadow: none;"
        "  outline: none;"
        "  color: inherit;"
        "  font-size: 14px;"
        "}"
        ".ns-toolbar box.ns-has-chip entry.ns-address {"
        "  padding-left: 10px;"
        "}"
        ".ns-toolbar button.ns-security-chip {"
        "  min-height: 26px;"
        "  margin: 0 0 0 4px;"
        "  padding: 0 10px 0 9px;"
        "  border: none;"
        "  border-radius: 999px;"
        "  background-color: alpha(currentColor, 0.08);"
        "  box-shadow: none;"
        "  color: alpha(currentColor, 0.8);"
        "  font-size: 12px;"
        "  font-weight: 600;"
        "}"
        ".ns-toolbar button.ns-security-chip:hover {"
        "  background-color: alpha(currentColor, 0.14);"
        "}"
        "@keyframes ns-agent-pulse {"
        "  from { opacity: 1; }"
        "  to { opacity: 0.3; }"
        "}"
        ".ns-toolbar button.ns-agent-chip {"
        "  min-height: 26px;"
        "  margin: 0 0 0 4px;"
        "  padding: 0 11px 0 9px;"
        "  border: none;"
        "  border-radius: 999px;"
        "  background-image: none;"
        "  background-color: alpha(#f5a524, 0.22);"
        "  box-shadow: none;"
        "  font-size: 12.5px;"
        "  font-weight: 600;"
        "  transition: background-color 120ms ease-out;"
        "}"
        ".ns-toolbar button.ns-agent-chip:hover {"
        "  background-color: alpha(#f5a524, 0.32);"
        "}"
        ".ns-agent-chip-dot {"
        "  min-width: 7px;"
        "  min-height: 7px;"
        "  margin-right: 7px;"
        "  border-radius: 999px;"
        "  background-color: #f5a524;"
        "}"
        ".ns-agent-chip.ns-agent-busy .ns-agent-chip-dot {"
        "  animation: ns-agent-pulse 900ms ease-in-out infinite alternate;"
        "}"
        ".ns-toolbar button.ns-nav-button.ns-agent-open {"
        "  background-color: alpha(currentColor, 0.12);"
        "}"
        ".ns-toolbar button.ns-nav-button.ns-agent-busy { color: #f5a524; }"
        ".ns-tab.ns-tab-agent { box-shadow: inset 0 2px 0 #f5a524; }"
        ".ns-toolbar button.ns-security-chip.ns-danger {"
        "  background-color: alpha(@ns_danger, 0.13);"
        "  color: @ns_danger_text;"
        "}"
        ".ns-toolbar entry.ns-address > text > placeholder {"
        "  opacity: 1;"
        "  color: alpha(currentColor, 0.72);"
        "}"
        ".ns-toolbar entry.ns-address > text {"
        "  min-height: 0;"
        "  padding: 0;"
        "}"
        ".ns-toolbar entry.ns-address > image {"
        "  -gtk-icon-size: 16px;"
        "  color: alpha(currentColor, 0.75);"
        "}"
        ".ns-toolbar entry.ns-address > image.left {"
        "  margin-right: 10px;"
        "}"
        ".ns-toolbar box.ns-has-chip entry.ns-address > image.left {"
        "  min-width: 0;"
        "  margin: 0;"
        "  -gtk-icon-size: 0;"
        "}"
        ".ns-toolbar entry.ns-address > image.right {"
        "  padding: 5px;"
        "  margin-left: 6px;"
        "  border-radius: 999px;"
        "}"
        ".ns-toolbar entry.ns-address > image.right:hover {"
        "  color: currentColor;"
        "  background-color: alpha(currentColor, 0.1);"
        "}"
        ".ns-toolbar entry.ns-address.ns-bookmarked > image.right {"
        "  color: @ns_accent;"
        "}"
        ".ns-toolbar button.ns-zoom,"
        ".ns-toolbar button.ns-remote-badge,"
        ".ns-private-badge {"
        "  min-height: 26px;"
        "  min-width: 0;"
        "  padding: 0 11px;"
        "  margin: 0 4px 0 0;"
        "  border: none;"
        "  border-radius: 999px;"
        "  background: alpha(currentColor, 0.1);"
        "  box-shadow: none;"
        "  color: inherit;"
        "  font-size: 12px;"
        "  font-weight: 600;"
        "}"
        ".ns-toolbar button.ns-zoom:hover {"
        "  background-color: alpha(currentColor, 0.17);"
        "}"
        ".ns-toolbar button.ns-remote-badge {"
        "  background-color: #b45309;"
        "  color: white;"
        "}"
        ".ns-toolbar button.ns-remote-badge:hover {"
        "  background-color: #92400e;"
        "}"
        "window.ns-private headerbar,"
        "window.ns-private headerbar:backdrop,"
        "window.ns-private .ns-sidebar {"
        "  background: @ns_private_strip;"
        "  color: @ns_private_text;"
        "}"
        "window.ns-private.ns-side-tabs headerbar,"
        "window.ns-private.ns-side-tabs headerbar:backdrop,"
        "window.ns-private .ns-toolbar {"
        "  background: @ns_private_surface;"
        "  color: @ns_private_text;"
        "}"
        "window.ns-private headerbar .ns-tab.ns-tab-active {"
        NS_ACTIVE_TAB_SHAPE("@ns_private_surface")
        "}"
        "window.ns-private .ns-sidebar .ns-tab.ns-tab-active {"
        "  background-color: @ns_private_side_active;"
        "}"
        "window.ns-private .ns-toolbar box.ns-address-box {"
        "  background-color: @ns_private_strip;"
        "}"
        "window.ns-private .ns-toolbar box.ns-address-box:focus-within {"
        "  border-color: @ns_private_accent;"
        "  box-shadow: 0 0 0 1px @ns_private_accent;"
        "}"
        "window.ns-private .ns-toolbar entry.ns-bookmarked > image.right {"
        "  color: @ns_private_accent;"
        "}"
        ".ns-procstatus {"
        "  margin: 0 0 8px 8px;"
        "  padding: 5px 10px;"
        "  border-radius: 8px;"
        "  border: 1px solid @ns_line;"
        "  background-color: @ns_float;"
        "  color: @ns_text;"
        "  box-shadow: 0 2px 8px alpha(black, 0.12);"
        "  font-size: 12px;"
        "}"
        ".ns-page-notice {"
        "  margin-top: 24px;"
        "  padding: 10px 20px;"
        "  border-radius: 12px;"
        "  background: #1d222c;"
        "  color: white;"
        "  border: 1px solid alpha(white, 0.2);"
        "  box-shadow: 0 6px 20px alpha(black, 0.24);"
        "}"
        "popover > contents, frame.ns-findbar {"
        "  padding: 6px;"
        "  border: 1px solid @ns_line;"
        "  border-radius: 12px;"
        "  background-color: @ns_float;"
        "  color: @ns_text;"
        "  box-shadow: 0 2px 6px alpha(black, 0.2);"
        "  font-size: 13px;"
        "}"
        "popover.menu modelbutton,"
        "popover listview > row {"
        "  min-height: 30px;"
        "  padding: 0 10px;"
        "  border-radius: 8px;"
        "}"
        "popover.menu modelbutton:hover,"
        "popover.menu modelbutton:selected,"
        "popover listview > row:hover,"
        "popover listview > row:selected {"
        "  background-color: alpha(currentColor, 0.08);"
        "  color: @ns_text;"
        "}"
        "popover.menu accelerator {"
        "  margin-left: 24px;"
        "  color: alpha(currentColor, 0.68);"
        "}"
        "popover.menu separator { margin: 6px 4px; background: @ns_line; }"
        ".ns-panel { color: @ns_text; font-size: 13px; }"
        "window.ns-panel { background-color: @ns_page; }"
        ".ns-panel .heading { font-size: 15px; font-weight: 600; }"
        ".ns-panel .dim-label, .ns-findbar label {"
        "  opacity: 1;"
        "  color: alpha(currentColor, 0.72);"
        "  font-size: 12px;"
        "}"
        ".ns-panel list {"
        "  border: 1px solid @ns_line;"
        "  border-radius: 12px;"
        "  background-color: @ns_float;"
        "  color: @ns_text;"
        "}"
        ".ns-panel list > row { padding: 4px; border-radius: 0; }"
        ".ns-panel list > row:not(:first-child) {"
        "  border-top: 1px solid @ns_line;"
        "}"
        ".ns-panel list > row:first-child { border-radius: 11px 11px 0 0; }"
        ".ns-panel list > row:last-child { border-radius: 0 0 11px 11px; }"
        ".ns-panel list > row:only-child { border-radius: 11px; }"
        ".ns-panel list > row:selected {"
        "  background-color: @ns_accent_soft;"
        "  color: @ns_text;"
        "}"
        ".ns-panel progressbar > trough,"
        ".ns-panel progressbar > trough > progress {"
        "  min-height: 4px;"
        "  border: none;"
        "  border-radius: 999px;"
        "}"
        ".ns-panel progressbar > trough {"
        "  background: alpha(currentColor, 0.12);"
        "}"
        ".ns-panel progressbar > trough > progress {"
        "  background: @ns_accent;"
        "}"
        "window.message { background-color: @ns_float; color: @ns_text; }"
        "window.message .title { margin-top: 12px; font-size: 17px; }"
        "window.message .dialog-action-area { margin: 4px 16px 16px; }"
        "window.message .dialog-action-area > button { margin: 0 4px; }"
        ".ns-panel button.text-button,"
        ".ns-panel dropdown > button,"
        "window.message button.text-button {"
        "  min-height: 30px;"
        "  padding: 0 14px;"
        "  border: none;"
        "  border-radius: 999px;"
        "  background: alpha(currentColor, 0.08);"
        "  box-shadow: none;"
        "  color: @ns_text;"
        "  font-size: 13px;"
        "  font-weight: 600;"
        "  transition: background-color 120ms ease-out;"
        "}"
        ".ns-panel button.text-button:hover,"
        ".ns-panel dropdown > button:hover,"
        "window.message button.text-button:hover {"
        "  background: alpha(currentColor, 0.14);"
        "}"
        ".ns-panel button.text-button:active,"
        "window.message button.text-button:active {"
        "  background: alpha(currentColor, 0.2);"
        "}"
        ".ns-panel button.text-button:disabled {"
        "  color: alpha(currentColor, 0.5);"
        "}"
        ".ns-panel button.text-button.suggested-action {"
        "  background: @ns_accent;"
        "  color: @ns_accent_ink;"
        "}"
        ".ns-panel button.text-button.suggested-action:hover {"
        "  background: mix(@ns_accent, black, 0.12);"
        "}"
        ".ns-panel button.text-button.destructive-action {"
        "  background: alpha(@ns_danger, 0.13);"
        "  color: @ns_danger_text;"
        "}"
        ".ns-panel button.text-button.destructive-action:hover {"
        "  background: alpha(@ns_danger, 0.22);"
        "}"
        ".ns-panel button.ns-row {"
        "  min-height: 30px;"
        "  padding: 4px 10px;"
        "  border: none;"
        "  border-radius: 8px;"
        "  background: none;"
        "  box-shadow: none;"
        "  font-weight: normal;"
        "}"
        ".ns-panel button.ns-row:hover {"
        "  background: alpha(currentColor, 0.08);"
        "}"
        ".ns-panel button.ns-icon-button,"
        ".ns-findbar button {"
        "  min-width: 30px;"
        "  min-height: 30px;"
        "  padding: 0;"
        "  border: none;"
        "  border-radius: 999px;"
        "  background: none;"
        "  box-shadow: none;"
        "  color: alpha(currentColor, 0.8);"
        "  -gtk-icon-size: 16px;"
        "}"
        ".ns-panel button.ns-icon-button:hover,"
        ".ns-findbar button:hover {"
        "  background-color: alpha(currentColor, 0.1);"
        "  color: currentColor;"
        "}"
        "frame.ns-findbar > .toolbar { padding: 0; background: none; }"
        "frame.ns-findbar entry {"
        "  min-height: 30px;"
        "  border: none;"
        "  border-radius: 999px;"
        "  background: @ns_field;"
        "  color: inherit;"
        "  box-shadow: none;"
        "}"
        "frame.ns-findbar entry:focus-within {"
        "  outline: 2px solid @ns_accent;"
        "  outline-offset: -2px;"
        "}"
        "frame.ns-permbar {"
        "  padding: 8px 8px 8px 16px;"
        "  border: none;"
        "  border-bottom: 1px solid @ns_line;"
        "  border-radius: 0;"
        "  background-color: @ns_surface;"
        "}"
        "scrollbar.ns-page-scrollbar {"
        "  border: none;"
        "  background: @ns_surface;"
        "  color: @ns_text;"
        "}"
        "scrollbar.ns-page-scrollbar slider {"
        "  min-width: 8px;"
        "  min-height: 8px;"
        "  margin: 3px;"
        "  border: none;"
        "  border-radius: 999px;"
        "  background-color: alpha(currentColor, 0.34);"
        "}"
        "scrollbar.ns-page-scrollbar slider:hover,"
        "scrollbar.ns-page-scrollbar slider:active {"
        "  background-color: alpha(currentColor, 0.55);"
        "}"
        ".ns-toolbar button:focus-visible,"
        ".ns-tabstrip button:focus-visible,"
        ".ns-panel button:focus-visible,"
        ".ns-findbar button:focus-visible,"
        "popover.menu modelbutton:focus-visible,"
        "window.message button:focus-visible,"
        "headerbar windowcontrols > button:focus-visible {"
        "  outline: 2px solid @ns_accent;"
        "  outline-offset: -2px;"
        "}"
        "window.ns-private .ns-toolbar button:focus-visible,"
        "window.ns-private .ns-tabstrip button:focus-visible {"
        "  outline-color: @ns_private_accent;"
        "}");
    if (ns_ui_scale() > 1.0) {
        char *scaled = g_strdup_printf(
            "%s headerbar windowcontrols > button > image {"
            " -gtk-icon-size: %dpx; }", css, ns_ui_px(16));
        g_free(css);
        css = scaled;
    }
    if (!gdk_display_is_composited(display)) {
        char *square = g_strconcat(
            css, "popover > contents { border-radius: 0; box-shadow: none; }",
            NULL);
        g_free(css);
        css = square;
    }
    gtk_css_provider_load_from_string(p, css);
    g_free(css);
    gtk_style_context_add_provider_for_display(
        display, GTK_STYLE_PROVIDER(p),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(p);
#ifdef __APPLE__
    install_macos_window_controls(display);
#endif
}

static void
set_accessible_label(GtkWidget *w, const char *label)
{
    gtk_accessible_update_property(GTK_ACCESSIBLE(w),
                                   GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
}

static void
toggle_css_class(GtkWidget *w, const char *css_class, gboolean on)
{
    if (on)
        gtk_widget_add_css_class(w, css_class);
    else
        gtk_widget_remove_css_class(w, css_class);
}

static GtkWidget *
panel_box_new(int margin)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_add_css_class(box, "ns-panel");
    gtk_widget_set_margin_top(box, margin);
    gtk_widget_set_margin_bottom(box, margin);
    gtk_widget_set_margin_start(box, margin);
    gtk_widget_set_margin_end(box, margin);
    return box;
}

static GtkWidget *
panel_label_new(const char *text, const char *css_class)
{
    GtkWidget *label = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    if (css_class)
        gtk_widget_add_css_class(label, css_class);
    return label;
}

static GtkWidget *
toolbar_button(const char *icon, const char *tooltip, GCallback cb,
               gpointer data)
{
    GtkWidget *b = ns_icon_button_new(icon);
    gtk_button_set_has_frame(GTK_BUTTON(b), FALSE);
    gtk_widget_add_css_class(b, "ns-nav-button");
    gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(b, tooltip);
    set_accessible_label(b, tooltip);
    g_signal_connect(b, "clicked", cb, data);
    return b;
}

static NsProcView *
view_for_page(GtkWidget *page)
{
    return page ? g_object_get_data(G_OBJECT(page), "ns-proc-view") : NULL;
}

static NsProcView *
current_view(ProcWindow *pw)
{
    int idx = gtk_notebook_get_current_page(GTK_NOTEBOOK(pw->notebook));
    if (idx < 0)
        return NULL;
    return view_for_page(
        gtk_notebook_get_nth_page(GTK_NOTEBOOK(pw->notebook), idx));
}

static char *
normalize_url(const char *input)
{
    char *trimmed = g_strstrip(g_strdup(input ? input : ""));
    if (!*trimmed)
        return trimmed;
    if (g_str_has_prefix(trimmed, "about:") ||
        g_str_has_prefix(trimmed, "file:") ||
        g_str_has_prefix(trimmed, "data:") ||
        g_str_has_prefix(trimmed, "view-source:") || strstr(trimmed, "://"))
        return trimmed;
    char *local = ns_url_from_local_path(trimmed);
    if (local) {
        g_free(trimmed);
        return local;
    }
    if (ns_address_is_search(trimmed)) {
        char *out = ns_search_url_for(trimmed);
        g_free(trimmed);
        return out;
    }
    char *out = g_strconcat("https://", trimmed, NULL);
    g_free(trimmed);
    return out;
}

static void
set_loading_ui(ProcWindow *pw, gboolean loading)
{
    pw->loading = loading;
    const char *tip = loading ? ns_i18n("Stop")
                              : ns_i18n("Reload");
    ns_icon_button_set(GTK_BUTTON(pw->reload),
                       loading ? "nordstjernen-stop-symbolic"
                               : "nordstjernen-reload-symbolic");
    gtk_widget_set_tooltip_text(pw->reload, tip);
    set_accessible_label(pw->reload, tip);
}

static char *
url_without_userinfo(const char *url)
{
    if (!url) return NULL;
    const char *sep = strstr(url, "://");
    if (!sep || memchr(url, '/', (gsize)(sep - url)) ||
        memchr(url, '?', (gsize)(sep - url)))
        return g_strdup(url);
    const char *authority = sep + 3;
    const char *end = authority + strcspn(authority, "/?#\\");
    const char *at = NULL;
    for (const char *p = authority; p < end; p++)
        if (*p == '@') at = p;
    if (!at) return g_strdup(url);
    return g_strdup_printf("%.*s%s", (int)(authority - url), url, at + 1);
}

static gboolean
address_char_is_displayable(gunichar c)
{
    static const gunichar confusable[] = {
        0x2044, 0x2215, 0x29f8, 0xff0f, 0xfe68, 0xff3c, 0x2216, 0xff20,
        0xfe6b, 0xff1a, 0xfe55, 0x2236, 0xff1f, 0xfe56, 0xff03, 0xfe5f,
        0xff0e, 0x3002, 0xff61, 0xfe52, 0x2024, 0xff05, 0xfe6a,
    };
    if (c < 0x80 || !g_unichar_isprint(c) || g_unichar_isspace(c) ||
        g_unichar_iszerowidth(c))
        return FALSE;
    GUnicodeType type = g_unichar_type(c);
    if (type == G_UNICODE_FORMAT || type == G_UNICODE_CONTROL ||
        type == G_UNICODE_PRIVATE_USE || type == G_UNICODE_SURROGATE ||
        type == G_UNICODE_UNASSIGNED || type == G_UNICODE_SPACE_SEPARATOR ||
        type == G_UNICODE_LINE_SEPARATOR ||
        type == G_UNICODE_PARAGRAPH_SEPARATOR)
        return FALSE;
    for (gsize i = 0; i < G_N_ELEMENTS(confusable); i++)
        if (c == confusable[i]) return FALSE;
    return TRUE;
}

static gsize
address_escaped_run_length(const char *p)
{
    gsize n = 0;
    while (p[n] == '%' && g_ascii_isxdigit(p[n + 1]) &&
           g_ascii_isxdigit(p[n + 2]) && g_ascii_xdigit_value(p[n + 1]) >= 8)
        n += 3;
    return n;
}

static gboolean
address_append_decoded_run(GString *out, const char *run, gsize run_len)
{
    g_autofree char *bytes = g_malloc(run_len / 3 + 1);
    gsize n = 0;
    for (gsize i = 0; i < run_len; i += 3)
        bytes[n++] = (char)(g_ascii_xdigit_value(run[i + 1]) * 16 +
                            g_ascii_xdigit_value(run[i + 2]));
    bytes[n] = '\0';
    if (!g_utf8_validate(bytes, (gssize)n, NULL)) return FALSE;
    for (const char *p = bytes; *p; p = g_utf8_next_char(p))
        if (!address_char_is_displayable(g_utf8_get_char(p))) return FALSE;
    g_string_append_len(out, bytes, (gssize)n);
    return TRUE;
}

static char *
address_display_url(const char *url)
{
    if (!url || !*url) return g_strdup("");
    g_autofree char *bare = url_without_userinfo(url);
    const char *sep = strstr(bare, "://");
    const char *tail = sep ? sep + 3 + strcspn(sep + 3, "/?#") : bare;
    if (!sep || !strchr(tail, '%')) return g_steal_pointer(&bare);
    GString *out = g_string_new_len(bare, (gssize)(tail - bare));
    for (const char *p = tail; *p;) {
        gsize run = address_escaped_run_length(p);
        if (!run) {
            g_string_append_c(out, *p++);
            continue;
        }
        if (!address_append_decoded_run(out, p, run))
            g_string_append_len(out, p, (gssize)run);
        p += run;
    }
    return g_string_free(out, FALSE);
}

static void
update_address_placeholder(ProcWindow *pw)
{
    char *engine = ns_search_engine_name();
    const char *tmpl = ns_i18n("Search with %s or enter an address");
    const char *slot = engine ? strstr(tmpl, "%s") : NULL;
    char *text = slot
        ? g_strdup_printf("%.*s%s%s", (int)(slot - tmpl), tmpl, engine,
                          slot + 2)
        : g_strdup(ns_i18n("Search or enter an address"));
    gtk_entry_set_placeholder_text(GTK_ENTRY(pw->address), text);
    g_free(text);
    g_free(engine);
}

static void
dim_address_range(PangoAttrList *attrs, gsize start, gsize end)
{
    if (end <= start)
        return;
    PangoAttribute *dim =
        pango_attr_foreground_alpha_new((guint16)(NS_ADDRESS_DIM * 65535));
    dim->start_index = (guint)start;
    dim->end_index = (guint)end;
    pango_attr_list_insert(attrs, dim);
}

static void
update_address_emphasis(ProcWindow *pw, gboolean editing)
{
    const char *text = gtk_editable_get_text(GTK_EDITABLE(pw->address));
    gsize scheme_len = strspn(text, "abcdefghijklmnopqrstuvwxyz0123456789+-.");
    PangoAttrList *attrs = pango_attr_list_new();
    if (!editing && g_str_has_prefix(text + scheme_len, "://")) {
        gsize host = scheme_len + strlen("://");
        gsize end = host + strcspn(text + host, "/?#\\");
        const char *at = g_strrstr_len(text + host, (gssize)(end - host), "@");
        if (at)
            host = (gsize)(at - text) + 1;
        dim_address_range(attrs, 0, host);
        dim_address_range(attrs, end, strlen(text));
    }
    gtk_entry_set_attributes(GTK_ENTRY(pw->address), attrs);
    pango_attr_list_unref(attrs);
}

static gboolean
address_is_focused(ProcWindow *pw)
{
    return (gtk_widget_get_state_flags(pw->address) &
            GTK_STATE_FLAG_FOCUS_WITHIN) != 0;
}

static void
set_address_text(ProcWindow *pw, const char *url)
{
    char *shown = address_display_url(
        url && g_str_equal(url, "about:start") ? "" : url);
    gtk_editable_set_text(GTK_EDITABLE(pw->address), shown);
    gtk_editable_set_position(GTK_EDITABLE(pw->address), 0);
    update_address_emphasis(pw, address_is_focused(pw));
    g_free(shown);
}

static gboolean
url_is_loopback(const char *url)
{
    char *host = url ? ns_proc_url_host(url) : NULL;
    gboolean loopback = ns_host_is_loopback(host);
    g_free(host);
    return loopback;
}

static void
set_security_chip(ProcWindow *pw, const char *icon, const char *text,
                  gboolean danger, const char *tooltip)
{
    if (!pw->security_chip)
        return;
    gtk_widget_set_visible(pw->security_chip, text != NULL);
    toggle_css_class(pw->address_box, "ns-has-chip", text != NULL);
    if (!text)
        return;
    ns_icon_image_set(GTK_IMAGE(pw->security_chip_icon), icon);
    gtk_label_set_text(GTK_LABEL(pw->security_chip_label), text);
    toggle_css_class(pw->security_chip, "ns-danger", danger);
    gtk_widget_set_tooltip_text(pw->security_chip, tooltip);
}

static void
update_security_indicator(ProcWindow *pw, NsProcView *v)
{
    GtkEntry *entry = pw->address ? GTK_ENTRY(pw->address) : NULL;
    if (!entry)
        return;

    const char *url = v ? ns_proc_view_url(v) : NULL;
    int sec = v ? ns_proc_view_security(v) : NS_SEC_NONE;
    const char *icon_name = NULL, *label = NULL, *chip = NULL;
    switch (sec) {
    case NS_SEC_SECURE:
        icon_name = "nordstjernen-lock-symbolic";
        label = ns_i18n("Secure: the certificate is valid");
        break;
    case NS_SEC_INVALID:
        icon_name = "nordstjernen-warning-symbolic";
        label = ns_i18n("Not secure: the certificate is not trusted");
        chip = ns_i18n("Not secure");
        break;
    case NS_SEC_PLAIN:
        icon_name = "nordstjernen-warning-symbolic";
        label = ns_i18n("Not secure: the connection is not encrypted");
        if (url_is_loopback(url))
            icon_name = NULL;
        else
            chip = ns_i18n("Not secure");
        break;
    case NS_SEC_DANGEROUS:
        icon_name = "nordstjernen-shield-symbolic";
        label = ns_i18n("Dangerous: this site is on the blocklist");
        chip = ns_i18n("Dangerous");
        break;
    default:
        break;
    }
    toggle_css_class(pw->address, "ns-insecure",
                     url && *url && sec == NS_SEC_INVALID);
    if (!icon_name || !url || !*url) {
        gboolean internal = url && g_str_has_prefix(url, "about:") &&
                            !g_str_equal(url, "about:blank");
        gboolean start = url && g_str_equal(url, "about:start");
        if (internal && !start) {
            set_security_chip(pw, "nordstjernen-badge", "Nordstjernen",
                              FALSE, ns_i18n("A page built into Nordstjernen"));
            gtk_entry_set_icon_from_paintable(entry, GTK_ENTRY_ICON_PRIMARY,
                                              NULL);
            return;
        }
        gboolean local = url && g_str_has_prefix(url, "file:");
        if (local) {
            set_security_chip(pw, "nordstjernen-page-symbolic",
                              ns_i18n("File"), FALSE,
                              ns_i18n("A file on this computer"));
            gtk_entry_set_icon_from_paintable(entry, GTK_ENTRY_ICON_PRIMARY,
                                              NULL);
            return;
        }
        set_security_chip(pw, NULL, NULL, FALSE, NULL);
        const char *page_icon = internal ? "nordstjernen-badge"
                              : local ? "nordstjernen-page-symbolic"
                                      : "nordstjernen-globe-symbolic";
        ns_icon_entry_set(entry, GTK_ENTRY_ICON_PRIMARY, page_icon);
        gtk_entry_set_icon_activatable(entry, GTK_ENTRY_ICON_PRIMARY, FALSE);
        gtk_entry_set_icon_tooltip_text(entry, GTK_ENTRY_ICON_PRIMARY,
                                        ns_i18n("Search or enter an address"));
        return;
    }
    if (chip) {
        set_security_chip(pw, icon_name, chip,
                          sec != NS_SEC_PLAIN, label);
        gtk_entry_set_icon_from_paintable(entry, GTK_ENTRY_ICON_PRIMARY,
                                          NULL);
        return;
    }
    set_security_chip(pw, NULL, NULL, FALSE, NULL);
    ns_icon_entry_set(entry, GTK_ENTRY_ICON_PRIMARY, icon_name);
    gtk_entry_set_icon_activatable(entry, GTK_ENTRY_ICON_PRIMARY, TRUE);

    GString *tip = g_string_new(label);
    g_string_append_printf(tip, "\n%s", ns_i18n("Site permissions"));
    char *host = ns_proc_url_host(url);
    if (host && *host)
        g_string_append_printf(tip, "\n%s", host);
    const char *ip = ns_proc_view_remote_ip(v);
    if (ip && *ip)
        g_string_append_printf(tip, "\nServer: %s", ip);
    gtk_entry_set_icon_tooltip_text(entry, GTK_ENTRY_ICON_PRIMARY, tip->str);
    g_string_free(tip, TRUE);
    g_free(host);
}

static gboolean
desktop_prefers_dark(GtkWidget *styled)
{
    GdkRGBA fg;
    gtk_widget_get_color(styled, &fg);
    double luma = 0.2126 * fg.red + 0.7152 * fg.green + 0.0722 * fg.blue;
    return luma > 0.5;
}

static void
sync_gtk_dark_preference(ns_color_scheme_pref pref)
{
    static int desktop_value = -1;
    GtkSettings *settings = gtk_settings_get_default();
    if (!settings)
        return;
    gboolean have = FALSE;
    g_object_get(settings, "gtk-application-prefer-dark-theme", &have, NULL);
    if (desktop_value < 0)
        desktop_value = have;
    gboolean want = pref == NS_COLOR_SCHEME_PREF_DARK ? TRUE
                  : pref == NS_COLOR_SCHEME_PREF_LIGHT ? FALSE
                  : (gboolean)desktop_value;
    if (want != have)
        g_object_set(settings, "gtk-application-prefer-dark-theme", want,
                     NULL);
}

static gboolean
desktop_reduces_motion(void)
{
    GtkSettings *settings = gtk_settings_get_default();
    gboolean animations = TRUE;
    if (settings)
        g_object_get(settings, "gtk-enable-animations", &animations, NULL);
    return !animations;
}

static gboolean
env_changed(const char *name, const char *want)
{
    const char *have = g_getenv(name);
    if (have && g_str_equal(have, want))
        return FALSE;
    g_setenv(name, want, TRUE);
    return TRUE;
}

static GdkMonitor *
window_monitor(GtkWidget *window)
{
    GdkDisplay *display = gtk_widget_get_display(window);
    GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(window));
    if (surface)
        return g_object_ref(gdk_display_get_monitor_at_surface(display, surface));
    return g_list_model_get_item(gdk_display_get_monitors(display), 0);
}

static void
publish_screen_size(ProcWindow *pw)
{
    g_autoptr(GdkMonitor) monitor = window_monitor(pw->window);
    if (!monitor) return;
    GdkRectangle geometry;
    gdk_monitor_get_geometry(monitor, &geometry);
    if (geometry.width <= 0 || geometry.height <= 0) return;
    g_autofree char *size = g_strdup_printf("%dx%d", geometry.width,
                                            geometry.height);
    env_changed("NS_SCREEN_SIZE", size);
}

static void
publish_touch_points(ProcWindow *pw)
{
    GdkSeat *seat = gdk_display_get_default_seat(
        gtk_widget_get_display(pw->window));
    gboolean touch = seat && (gdk_seat_get_capabilities(seat) &
                              GDK_SEAT_CAPABILITY_TOUCH);
    env_changed("NS_TOUCH_POINTS", touch ? "10" : "0");
}

static void
apply_media_preferences(ProcWindow *pw)
{
    const ns_config *cfg = ns_config_get();
    sync_gtk_dark_preference(cfg ? cfg->color_scheme
                                 : NS_COLOR_SCHEME_PREF_AUTO);
    gboolean dark;
    switch (cfg ? cfg->color_scheme : NS_COLOR_SCHEME_PREF_AUTO) {
    case NS_COLOR_SCHEME_PREF_LIGHT: dark = FALSE; break;
    case NS_COLOR_SCHEME_PREF_DARK:  dark = TRUE;  break;
    default: dark = desktop_prefers_dark(pw->window); break;
    }
    toggle_css_class(pw->window, "ns-dark", dark);
    apply_chrome_palette(dark);
    gboolean reduce_motion = desktop_reduces_motion();
    gboolean scheme_changed = env_changed("NS_COLOR_SCHEME",
                                          dark ? "dark" : "light");
    gboolean motion_changed = env_changed("NS_REDUCED_MOTION",
                                          reduce_motion ? "1" : "0");
    if (!scheme_changed && !motion_changed)
        return;
    int pages = gtk_notebook_get_n_pages(GTK_NOTEBOOK(pw->notebook));
    for (int i = 0; i < pages; i++) {
        NsProcView *v = view_for_page(
            gtk_notebook_get_nth_page(GTK_NOTEBOOK(pw->notebook), i));
        if (!v) continue;
        ns_proc_view_set_media_preferences(v, dark, reduce_motion);
        const char *url = ns_proc_view_url(v);
        if (url && *url)
            ns_proc_view_reload(v);
    }
}

static void
on_theme_changed(GObject *settings, GParamSpec *pspec, gpointer ud)
{
    (void)settings; (void)pspec;
    apply_media_preferences(ud);
}

static void
update_zoom_indicator(ProcWindow *pw, NsProcView *v)
{
    if (!pw->zoom_button)
        return;
    int percent = v ? ns_proc_view_zoom_percent(v) : 100;
    if (percent == 100) {
        gtk_widget_set_visible(pw->zoom_button, FALSE);
        return;
    }
    char label[16];
    g_snprintf(label, sizeof label, "%d%%", percent);
    gtk_button_set_label(GTK_BUTTON(pw->zoom_button), label);
    gtk_widget_set_visible(pw->zoom_button, TRUE);
}

static void
on_zoom_indicator_clicked(GtkButton *b, gpointer ud)
{
    (void)b;
    NsProcView *v = current_view(ud);
    if (v)
        ns_proc_view_zoom_reset(v);
}

static gboolean
current_page_bookmarked(ProcWindow *pw)
{
    NsProcView *v = current_view(pw);
    const char *url = v ? ns_proc_view_url(v) : NULL;
    return url && *url && pw->bookmarks &&
           ns_bookmarks_contains(pw->bookmarks, url);
}

static void
update_bookmark_indicator(ProcWindow *pw)
{
    GtkEntry *entry = GTK_ENTRY(pw->address);
    NsProcView *v = current_view(pw);
    const char *url = v ? ns_proc_view_url(v) : NULL;
    gboolean saved = current_page_bookmarked(pw);
    toggle_css_class(pw->address, "ns-bookmarked", saved);
    if (!url || !*url) {
        gtk_entry_set_icon_from_icon_name(entry, GTK_ENTRY_ICON_SECONDARY,
                                          NULL);
        return;
    }
    const char *star = saved ? "nordstjernen-star-filled-symbolic"
                             : "nordstjernen-star-symbolic";
    ns_icon_entry_set(entry, GTK_ENTRY_ICON_SECONDARY, star);
    gtk_entry_set_icon_tooltip_text(entry, GTK_ENTRY_ICON_SECONDARY,
                                    saved ? ns_i18n("Remove bookmark")
                                          : ns_i18n("Bookmark This Page"));
}

static void
update_chrome(ProcWindow *pw)
{
    NsProcView *v = current_view(pw);
    if (!v) {
        gtk_editable_set_text(GTK_EDITABLE(pw->address), "");
        gtk_window_set_title(GTK_WINDOW(pw->window), ns_brand_versioned());
        gtk_widget_set_sensitive(pw->back, FALSE);
        gtk_widget_set_sensitive(pw->forward, FALSE);
        update_security_indicator(pw, NULL);
        set_loading_ui(pw, FALSE);
        return;
    }
    set_loading_ui(pw, ns_proc_view_is_loading(v));
    update_address_placeholder(pw);
    gboolean private_tab = ns_proc_view_is_private(v);
    toggle_css_class(pw->window, "ns-private", private_tab);
    gtk_widget_set_visible(pw->private_badge, private_tab);
    const char *title = ns_proc_view_title(v);
    set_address_text(pw, ns_proc_view_display_url(v));
    const char *brand = ns_brand_versioned();
    char *wt = title && *title ? g_strdup_printf("%s - %s", title, brand)
                               : g_strdup(brand);
    gtk_window_set_title(GTK_WINDOW(pw->window), wt);
    g_free(wt);
    gtk_widget_set_sensitive(pw->back, ns_proc_view_can_back(v));
    gtk_widget_set_sensitive(pw->forward, ns_proc_view_can_forward(v));
    gtk_widget_set_visible(pw->plugins_button, ns_plugins_any_enabled());
    update_security_indicator(pw, v);
    update_zoom_indicator(pw, v);
    update_bookmark_indicator(pw);
    pw_agent_sync(pw);
}

static void proc_window_add_tab(ProcWindow *pw, const char *url,
                                gboolean foreground);
static void proc_window_add_tab_full(ProcWindow *pw, const char *url,
                                     gboolean foreground,
                                     gboolean private_mode);
static NsProcView *proc_window_add_tab_opener(ProcWindow *pw, const char *url,
                                              gboolean foreground,
                                              gboolean private_mode,
                                              const char *opener_token,
                                              const char *opener_origin);
static gboolean find_tab(int id, ProcWindow **out_pw, GtkWidget **out_page);
static int page_tab_id(GtkWidget *page);
static void pw_popup_handle(ProcWindow *pw, NsProcView *v, const char *json);
static void pw_popup_tab_gone(int tab_id);
static void place_tabs_in_every_window(void);

typedef struct {
    NsProcView *view;
    char       *url;
    char       *path;
    char       *name;
    char       *staged;
    char       *final_url;
    long        id;
    gboolean    page_named;
    GtkWidget  *title;
    GtkWidget  *progress;
    GtkWidget  *status;
    GtkWidget  *open;
    guint       pulse;
    guint       poll;
    gboolean    ok;
    gint64      size;
} NsDownload;

static GPtrArray *active_downloads;

static gboolean
view_is_downloading(const NsProcView *v)
{
    for (guint i = 0; active_downloads && i < active_downloads->len; i++) {
        const NsDownload *d = g_ptr_array_index(active_downloads, i);
        if (d->view == v)
            return TRUE;
    }
    return FALSE;
}

#define NS_DOWNLOAD_POLL_MS 250
#define NS_DOWNLOADS_SCANNED 2000
#define NS_DOWNLOADS_SHOWN 25

static void show_downloads_window(ProcWindow *pw);
static void pw_start_download(ProcWindow *pw, NsProcView *view,
                              const char *url, const char *suggested);

static const char *
downloads_dir(void)
{
    const char *d = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD);
    if (d && *d)
        return d;
    static char *fallback;
    if (!fallback)
        fallback = g_build_filename(g_get_home_dir(), "Downloads", NULL);
    return fallback;
}

static GAppLaunchContext *
host_launch_context(void)
{
    GdkDisplay *display = gdk_display_get_default();
    GAppLaunchContext *ctx = display
        ? G_APP_LAUNCH_CONTEXT(gdk_display_get_app_launch_context(display))
        : g_app_launch_context_new();
    const char *names = g_getenv("NS_HOST_ENV");
    if (!names)
        return ctx;
    char **list = g_strsplit(names, " ", -1);
    for (char **name = list; *name; name++) {
        if (!**name)
            continue;
        char *saved_name = g_strconcat("NS_HOST_ENV_", *name, NULL);
        const char *saved = g_getenv(saved_name);
        if (saved)
            g_app_launch_context_setenv(ctx, *name, saved);
        else
            g_app_launch_context_unsetenv(ctx, *name);
        g_app_launch_context_unsetenv(ctx, saved_name);
        g_free(saved_name);
    }
    g_strfreev(list);
    g_app_launch_context_unsetenv(ctx, "NS_HOST_ENV");
    return ctx;
}

static void
download_open_path(const char *path)
{
    char *uri = g_filename_to_uri(path, NULL, NULL);
    if (uri) {
        GAppLaunchContext *ctx = host_launch_context();
        g_app_info_launch_default_for_uri(uri, ctx, NULL);
        g_object_unref(ctx);
        g_free(uri);
    }
}

static void
on_download_open(GtkButton *b, gpointer ud)
{
    (void)b;
    download_open_path((const char *)ud);
}

static void
download_free_str(gpointer data, GClosure *closure)
{
    (void)closure;
    g_free(data);
}

static void
on_open_downloads_folder(GtkButton *b, gpointer ud)
{
    (void)b; (void)ud;
    download_open_path(downloads_dir());
}

static gboolean
download_pulse(gpointer ud)
{
    NsDownload *d = ud;
    gtk_progress_bar_pulse(GTK_PROGRESS_BAR(d->progress));
    return G_SOURCE_CONTINUE;
}

static void
download_finish(NsDownload *d, const char *why)
{
    if (active_downloads)
        g_ptr_array_remove_fast(active_downloads, d);
    if (d->pulse) { g_source_remove(d->pulse); d->pulse = 0; }
    if (d->poll) { g_source_remove(d->poll); d->poll = 0; }
    gtk_widget_set_visible(d->progress, FALSE);
    if (d->ok) {
        char *sz = g_format_size((guint64)d->size);
        gtk_label_set_text(GTK_LABEL(d->status), sz);
        g_signal_connect_data(d->open, "clicked",
                              G_CALLBACK(on_download_open), g_strdup(d->path),
                              download_free_str, 0);
        gtk_widget_set_sensitive(d->open, TRUE);
        g_free(sz);
    } else {
        gtk_label_set_text(GTK_LABEL(d->status),
                           why && *why ? why : ns_i18n("Failed"));
    }
    ns_proc_view_unref(d->view);
    g_free(d->url);
    g_free(d->path);
    g_free(d->name);
    g_free(d->staged);
    g_free(d->final_url);
    g_free(d);
}

static gboolean
download_staging_path_ok(const char *tmp_path)
{
    if (!tmp_path || !*tmp_path || !g_path_is_absolute(tmp_path))
        return FALSE;
    g_autofree char *staging = g_build_filename(g_get_user_cache_dir(),
                                                "nordstjernen", "downloads",
                                                NULL);
    g_autofree char *staging_canon = g_canonicalize_filename(staging, NULL);
    g_autofree char *path_canon = g_canonicalize_filename(tmp_path, NULL);
    g_autofree char *parent = g_path_get_dirname(path_canon);
    if (g_strcmp0(parent, staging_canon) != 0)
        return FALSE;
    GFile *f = g_file_new_for_path(path_canon);
    GFileType type = g_file_query_file_type(
        f, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, NULL);
    g_object_unref(f);
    return type == G_FILE_TYPE_REGULAR;
}

#ifndef _WIN32
#define NS_DOWNLOAD_COPY_CHUNK (1024 * 1024)

static gboolean
download_write_all(int fd, const char *data, size_t len)
{
    while (len > 0) {
        ssize_t n = write(fd, data, len);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return FALSE;
        data += n;
        len -= (size_t)n;
    }
    return TRUE;
}

static gboolean
download_copy_across_filesystems(int from, const char *path)
{
    int to = open(path, O_WRONLY | O_TRUNC | O_NOFOLLOW | O_CLOEXEC);
    if (to < 0) return FALSE;
    g_autofree char *chunk = g_malloc(NS_DOWNLOAD_COPY_CHUNK);
    gboolean ok = TRUE;
    for (;;) {
        ssize_t n = read(from, chunk, NS_DOWNLOAD_COPY_CHUNK);
        if (n < 0 && errno == EINTR) continue;
        if (n == 0) break;
        ok = n > 0 && download_write_all(to, chunk, (size_t)n);
        if (!ok) break;
    }
    return close(to) == 0 && ok;
}

static gboolean
download_move_posix(NsDownload *d, const char *tmp_path, const char *final_url)
{
    g_autofree char *staging = g_build_filename(g_get_user_cache_dir(),
                                                "nordstjernen", "downloads",
                                                NULL);
    g_autofree char *leaf = g_path_get_basename(tmp_path);
    g_autofree char *parent = g_path_get_dirname(tmp_path);
    g_autofree char *staging_canon = g_canonicalize_filename(staging, NULL);
    g_autofree char *parent_canon = g_canonicalize_filename(parent, NULL);
    if (g_strcmp0(parent_canon, staging_canon) != 0 ||
        strchr(leaf, '/') || !strcmp(leaf, ".") || !strcmp(leaf, ".."))
        return FALSE;
    int dfd = open(staging, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (dfd < 0)
        return FALSE;
    struct stat st, moved;
    int fd = openat(dfd, leaf, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    gboolean regular = fd >= 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode);
    gboolean ok = regular && renameat(dfd, leaf, AT_FDCWD, d->path) == 0;
    if (!ok) {
        ok = regular && errno == EXDEV &&
             download_copy_across_filesystems(fd, d->path);
        unlinkat(dfd, leaf, 0);
    } else if (g_lstat(d->path, &moved) != 0 || moved.st_dev != st.st_dev ||
               moved.st_ino != st.st_ino) {
        if (renameat(AT_FDCWD, d->path, dfd, leaf) != 0)
            g_unlink(d->path);
        ok = FALSE;
    }
    if (fd >= 0) close(fd);
    close(dfd);
    if (ok)
        ns_security_mark_download_origin(
            d->path, final_url && *final_url ? final_url : d->url);
    return ok;
}
#endif

static gboolean
download_move_into_place(NsDownload *d, const char *tmp_path,
                         const char *final_url)
{
    if (!download_staging_path_ok(tmp_path)) {
        g_warning("download: renderer reported a path outside the staging "
                  "directory, refusing to move it");
        return FALSE;
    }
#ifndef _WIN32
    if (!download_move_posix(d, tmp_path, final_url)) {
        g_warning("download: cannot move %s to %s", tmp_path, d->path);
        return FALSE;
    }
    return TRUE;
#else
    GFile *src = g_file_new_for_path(tmp_path);
    GFile *dst = g_file_new_for_path(d->path);
    GError *err = NULL;
    gboolean ok = g_file_move(src, dst, G_FILE_COPY_NOFOLLOW_SYMLINKS |
                              G_FILE_COPY_OVERWRITE, NULL, NULL, NULL, &err);
    if (!ok) {
        g_warning("download: cannot move %s to %s: %s", tmp_path, d->path,
                  err ? err->message : "?");
        g_clear_error(&err);
        g_file_delete(src, NULL, NULL);
    } else {
        ns_security_mark_download_origin(
            d->path, final_url && *final_url ? final_url : d->url);
    }
    g_object_unref(src);
    g_object_unref(dst);
    return ok;
#endif
}

static char *download_name_for(const char *url, const char *suggested);
static gboolean download_name_is_executable(const char *name);
static void download_ask_program(NsDownload *d, GtkWindow *parent,
                                 const char *url, GAsyncReadyCallback answered);
static gboolean download_poll_tick(gpointer ud);

static char *
download_reserve_file(const char *name)
{
    for (int n = 0; n < 1000; n++) {
        g_autofree char *alt = n ? g_strdup_printf("%s.%d", name, n)
                                 : g_strdup(name);
        g_autofree char *path = g_build_filename(downloads_dir(), alt, NULL);
        int fd = g_open(path, O_CREAT | O_EXCL | O_WRONLY, 0600);
        if (fd >= 0) {
            g_close(fd, NULL);
            return g_steal_pointer(&path);
        }
        if (errno != EEXIST) return NULL;
    }
    return NULL;
}

static void
download_move_thread(GTask *task, gpointer src, gpointer data,
                     GCancellable *cancel)
{
    (void)src; (void)cancel;
    NsDownload *d = data;
    g_task_return_boolean(task,
                          download_move_into_place(d, d->staged, d->final_url));
}

static void
on_download_moved(GObject *src, GAsyncResult *res, gpointer ud)
{
    (void)src;
    NsDownload *d = ud;
    d->ok = g_task_propagate_boolean(G_TASK(res), NULL);
    if (!d->ok) g_unlink(d->path);
    download_finish(d, NULL);
    g_application_release(G_APPLICATION(g_procapp));
}

static void
download_save_staged(NsDownload *d)
{
    d->path = download_reserve_file(d->name);
    if (!d->path) {
        download_finish(d, NULL);
        return;
    }
    g_application_hold(G_APPLICATION(g_procapp));
    GTask *task = g_task_new(NULL, NULL, on_download_moved, d);
    g_task_set_task_data(task, d, NULL);
    g_task_run_in_thread(task, download_move_thread);
    g_object_unref(task);
}

static void
download_discard_staged(NsDownload *d)
{
    if (download_staging_path_ok(d->staged)) g_unlink(d->staged);
    download_finish(d, ns_i18n("Cancelled"));
}

static void
download_save_confirmed(GObject *src, GAsyncResult *res, gpointer ud)
{
    if (gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(src), res, NULL) == 1)
        download_save_staged(ud);
    else
        download_discard_staged(ud);
}

static void
download_fetched(NsDownload *d, const char *path, const char *final_url)
{
    d->staged = g_strdup(path);
    d->final_url = g_strdup(final_url);
    g_autofree char *asked = ns_proc_url_origin(d->url);
    g_autofree char *landed = ns_proc_url_origin(final_url);
    if (d->page_named && landed && *landed && g_strcmp0(asked, landed) != 0) {
        gboolean was_program = download_name_is_executable(d->name);
        g_free(d->name);
        d->name = download_name_for(final_url, NULL);
        gtk_label_set_text(GTK_LABEL(d->title), d->name);
        if (!was_program && download_name_is_executable(d->name)) {
            GtkRoot *root = gtk_widget_get_root(d->progress);
            download_ask_program(d, GTK_IS_WINDOW(root) ? GTK_WINDOW(root)
                                                        : NULL,
                                 final_url, download_save_confirmed);
            return;
        }
    }
    download_save_staged(d);
}

static void
on_download_polled(const char *text, gpointer ud)
{
    NsDownload *d = ud;
    RjValue *info = text ? rj_parse(text, strlen(text)) : NULL;
    if (!info) {
        download_finish(d, ns_i18n("Cancelled"));
        return;
    }
    double state = 2, bytes = 0, total = 0;
    rj_get_num(info, "state", &state);
    rj_get_num(info, "bytes", &bytes);
    rj_get_num(info, "total", &total);
    const char *path = rj_get_str(info, "path");
    const char *final_url = rj_get_str(info, "final_url");
    const char *error = rj_get_str(info, "error");
    if (state == 0) {
        if (total > 0) {
            if (d->pulse) { g_source_remove(d->pulse); d->pulse = 0; }
            gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(d->progress),
                                          CLAMP(bytes / total, 0.0, 1.0));
            char *got = g_format_size((guint64)bytes);
            char *all = g_format_size((guint64)total);
            char *msg = g_strdup_printf("%s / %s", got, all);
            gtk_label_set_text(GTK_LABEL(d->status), msg);
            g_free(got);
            g_free(all);
            g_free(msg);
        }
        d->poll = g_timeout_add(NS_DOWNLOAD_POLL_MS, download_poll_tick, d);
    } else if (state == 1 && path && *path) {
        d->size = (gint64)bytes;
        download_fetched(d, path, final_url);
    } else {
        download_finish(d, error);
    }
    rj_free(info);
}

static gboolean
download_poll_tick(gpointer ud)
{
    NsDownload *d = ud;
    d->poll = 0;
    ns_proc_view_download_poll(d->view, d->id, on_download_polled, d);
    return G_SOURCE_REMOVE;
}

static void
on_download_started(const char *text, gpointer ud)
{
    NsDownload *d = ud;
    d->id = text ? strtol(text, NULL, 10) : 0;
    if (d->id <= 0) {
        download_finish(d, NULL);
        return;
    }
    d->poll = g_timeout_add(NS_DOWNLOAD_POLL_MS, download_poll_tick, d);
}

static void
download_begin(NsDownload *d)
{
    if (!active_downloads)
        active_downloads = g_ptr_array_new();
    g_ptr_array_add(active_downloads, d);
    ns_proc_view_download_start(d->view, d->url, on_download_started, d);
}

static void
download_confirmed(GObject *src, GAsyncResult *res, gpointer ud)
{
    NsDownload *d = ud;
    int choice = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(src), res,
                                                NULL);
    if (choice == 1)
        download_begin(d);
    else
        download_finish(d, ns_i18n("Cancelled"));
}

static gboolean
download_name_char_dropped(gunichar c)
{
    if (c < 0x20 || c == 0x7f || (c >= 0x80 && c < 0xa0)) return TRUE;
    if (c == 0x200e || c == 0x200f) return TRUE;
    if (c >= 0x202a && c <= 0x202e) return TRUE;
    if (c >= 0x2066 && c <= 0x2069) return TRUE;
    return FALSE;
}

static gboolean
download_name_is_reserved_device(const char *name)
{
    static const char *const devices[] = {
        "con", "prn", "aux", "nul",
        "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8", "com9",
        "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9",
    };
    gsize stem = strcspn(name, ".");
    for (gsize i = 0; i < G_N_ELEMENTS(devices); i++)
        if (strlen(devices[i]) == stem &&
            g_ascii_strncasecmp(name, devices[i], stem) == 0)
            return TRUE;
    return FALSE;
}

static char *
download_sanitize_name(const char *raw)
{
    if (!raw || !*raw) return NULL;
    const char *leaf = raw;
    for (const char *p = raw; *p; p++)
        if (*p == '/' || *p == '\\') leaf = p + 1;
    g_autofree char *valid = g_utf8_make_valid(leaf, -1);
    GString *out = g_string_new(NULL);
    for (const char *p = valid; *p; p = g_utf8_next_char(p)) {
        gunichar c = g_utf8_get_char(p);
        if (download_name_char_dropped(c)) continue;
        if (c == '<' || c == '>' || c == ':' || c == '"' || c == '|' ||
            c == '?' || c == '*')
            c = '_';
        g_string_append_unichar(out, c);
    }
    if (out->len > 200) {
        const char *end = out->str + 200;
        while (end > out->str && (*end & 0xc0) == 0x80) end--;
        g_string_truncate(out, (gsize)(end - out->str));
    }
    while (out->len && (out->str[out->len - 1] == '.' ||
                        out->str[out->len - 1] == ' '))
        g_string_truncate(out, out->len - 1);
    gsize lead = 0;
    while (out->str[lead] == ' ') lead++;
    if (lead) g_string_erase(out, 0, (gssize)lead);
    for (gsize i = 0; out->str[i] == '.'; i++) out->str[i] = '_';
    if (!out->len || strcmp(out->str, ".") == 0 || strcmp(out->str, "..") == 0) {
        g_string_free(out, TRUE);
        return NULL;
    }
    if (download_name_is_reserved_device(out->str))
        g_string_prepend_c(out, '_');
    return g_string_free(out, FALSE);
}

static gboolean
download_name_is_executable(const char *name)
{
    static const char *const exts[] = {
        ".exe", ".msi", ".msix", ".bat", ".cmd", ".com", ".scr", ".pif",
        ".ps1", ".vbs", ".vbe", ".js", ".jse", ".wsf", ".wsh", ".hta",
        ".lnk", ".url", ".dll", ".sys", ".reg", ".inf", ".cpl", ".msc",
        ".desktop", ".sh", ".bash", ".zsh", ".run", ".bin", ".appimage",
        ".deb", ".rpm", ".flatpakref", ".dmg", ".pkg", ".app", ".command",
        ".jar", ".py", ".pl", ".rb", ".php", ".apk", ".xpi", ".crx",
        ".scf", ".jnlp", ".application", ".appref-ms", ".gadget", ".msp",
        ".mst", ".psm1", ".psd1", ".vb", ".chm", ".hlp", ".iso", ".img",
        ".vhd", ".vhdx", ".docm", ".dotm", ".xlsm", ".xltm", ".xlam",
        ".pptm", ".potm", ".ppam", ".library-ms", ".search-ms",
        ".settingcontent-ms", ".website", ".diagcab", ".appx", ".appxbundle",
        ".msixbundle", ".service", ".csh", ".ksh", ".fish", ".terminal",
        ".workflow", ".action", ".scpt", ".mobileconfig", ".snap",
        ".flatpak", ".xll", ".wsc", ".sct", ".cab", ".msu", ".pyw", ".pyz",
        ".iqy", ".slk", ".inetloc", ".fileloc", ".webloc", ".so", ".dylib",
    };
    const char *dot = strrchr(name, '.');
    if (!dot) return FALSE;
    for (gsize i = 0; i < G_N_ELEMENTS(exts); i++)
        if (g_ascii_strcasecmp(dot, exts[i]) == 0) return TRUE;
    return FALSE;
}

static gboolean
pw_download_scheme_allowed(const char *url)
{
    static const char *const schemes[] = {
        "http:", "https:", "ftp:", "data:", "blob:",
    };
    for (gsize i = 0; i < G_N_ELEMENTS(schemes); i++)
        if (g_ascii_strncasecmp(url, schemes[i], strlen(schemes[i])) == 0)
            return TRUE;
    return FALSE;
}

static GtkWidget *
download_row_new(const char *name, const char *status, const char *open_path,
                 NsDownload *d)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_margin_start(row, 10);
    gtk_widget_set_margin_end(row, 6);
    gtk_widget_set_margin_top(row, 6);
    gtk_widget_set_margin_bottom(row, 6);
    GtkWidget *text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_hexpand(text, TRUE);
    gtk_widget_set_valign(text, GTK_ALIGN_CENTER);
    GtkWidget *title = panel_label_new(name, NULL);
    gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_MIDDLE);
    GtkWidget *note = panel_label_new(status, "dim-label");
    gtk_box_append(GTK_BOX(text), title);
    gtk_box_append(GTK_BOX(text), note);
    GtkWidget *open = gtk_button_new_with_label(ns_i18n("Open"));
    gtk_widget_set_valign(open, GTK_ALIGN_CENTER);
    gtk_widget_set_sensitive(open, d == NULL);
    if (open_path)
        g_signal_connect_data(open, "clicked", G_CALLBACK(on_download_open),
                              g_strdup(open_path), download_free_str, 0);
    if (d) {
        d->title = title;
        d->progress = gtk_progress_bar_new();
        gtk_widget_set_margin_top(d->progress, 4);
        gtk_box_append(GTK_BOX(text), d->progress);
        d->status = note;
        d->open = open;
    }
    gtk_box_append(GTK_BOX(row),
                   ns_icon_image_new("nordstjernen-page-symbolic"));
    gtk_box_append(GTK_BOX(row), text);
    gtk_box_append(GTK_BOX(row), open);
    return row;
}

typedef struct {
    char   *path;
    gint64  size;
    gint64  modified;
} NsRecentFile;

static void
recent_file_free(gpointer data)
{
    NsRecentFile *f = data;
    g_free(f->path);
    g_free(f);
}

static int
recent_file_newest_first(gconstpointer ap, gconstpointer bp)
{
    const NsRecentFile *a = *(NsRecentFile *const *)ap;
    const NsRecentFile *b = *(NsRecentFile *const *)bp;
    return a->modified < b->modified ? 1 : a->modified > b->modified ? -1 : 0;
}

static GPtrArray *
downloads_recent_files(void)
{
    GPtrArray *files = g_ptr_array_new_with_free_func(recent_file_free);
    const char *dir = downloads_dir();
    GDir *gd = g_dir_open(dir, 0, NULL);
    const char *name;
    while (gd && files->len < NS_DOWNLOADS_SCANNED &&
           (name = g_dir_read_name(gd))) {
        char *path = g_build_filename(dir, name, NULL);
        GStatBuf st;
        if (name[0] == '.' || g_stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
            g_free(path);
            continue;
        }
        NsRecentFile *f = g_new0(NsRecentFile, 1);
        f->path = path;
        f->size = (gint64)st.st_size;
        f->modified = (gint64)st.st_mtime;
        g_ptr_array_add(files, f);
    }
    if (gd)
        g_dir_close(gd);
    g_ptr_array_sort(files, recent_file_newest_first);
    return files;
}

static void
downloads_populate_recent(ProcWindow *pw)
{
    GPtrArray *files = downloads_recent_files();
    for (guint i = 0; i < files->len && i < NS_DOWNLOADS_SHOWN; i++) {
        const NsRecentFile *f = g_ptr_array_index(files, i);
        g_autoptr(GDateTime) when =
            g_date_time_new_from_unix_local(f->modified);
        g_autofree char *day = when ? g_date_time_format(when, "%x") : NULL;
        g_autofree char *size = g_format_size((guint64)f->size);
        g_autofree char *status = g_strdup_printf("%s \u00b7 %s", size,
                                                  day ? day : "");
        g_autofree char *name = g_path_get_basename(f->path);
        gtk_list_box_append(GTK_LIST_BOX(pw->downloads_list),
                            download_row_new(name, status, f->path, NULL));
    }
    if (files->len == 0) {
        GtkWidget *empty = gtk_label_new(ns_i18n("Nothing downloaded yet"));
        gtk_widget_add_css_class(empty, "dim-label");
        gtk_widget_set_margin_top(empty, 24);
        gtk_widget_set_margin_bottom(empty, 24);
        gtk_list_box_append(GTK_LIST_BOX(pw->downloads_list), empty);
    }
    g_ptr_array_free(files, TRUE);
}

static gboolean
downloads_win_close(GtkWindow *win, gpointer ud)
{
    (void)ud;
    gtk_widget_set_visible(GTK_WIDGET(win), FALSE);
    return TRUE;
}

static void
show_downloads_window(ProcWindow *pw)
{
    if (pw->downloads_win) {
        gtk_window_present(GTK_WINDOW(pw->downloads_win));
        return;
    }
    GtkWidget *win = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(win), ns_i18n("Downloads"));
    gtk_window_set_default_size(GTK_WINDOW(win), ns_ui_px(460), ns_ui_px(420));
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(pw->window));
    g_signal_connect(win, "close-request",
                     G_CALLBACK(downloads_win_close), NULL);

    GtkWidget *box = panel_box_new(12);
    gtk_widget_add_css_class(win, "ns-panel");
    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_margin_bottom(header, 8);
    GtkWidget *where = panel_label_new(downloads_dir(), "dim-label");
    gtk_label_set_ellipsize(GTK_LABEL(where), PANGO_ELLIPSIZE_START);
    gtk_widget_set_hexpand(where, TRUE);
    GtkWidget *folder = gtk_button_new_with_label(ns_i18n("Open folder"));
    g_signal_connect(folder, "clicked",
                     G_CALLBACK(on_open_downloads_folder), NULL);
    gtk_box_append(GTK_BOX(header), where);
    gtk_box_append(GTK_BOX(header), folder);

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    GtkWidget *list = gtk_list_box_new();
    gtk_widget_set_valign(list, GTK_ALIGN_START);
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(list), GTK_SELECTION_NONE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), list);
    gtk_box_append(GTK_BOX(box), header);
    gtk_box_append(GTK_BOX(box), scroll);
    gtk_window_set_child(GTK_WINDOW(win), box);

    pw->downloads_win = win;
    pw->downloads_list = list;
    downloads_populate_recent(pw);
    gtk_window_present(GTK_WINDOW(win));
}

static char *
download_name_for(const char *url, const char *suggested)
{
    char *name = download_sanitize_name(suggested);
    if (!name) {
        g_autofree char *base = g_strdup(url);
        char *q = strchr(base, '?');
        if (q) *q = '\0';
        char *frag = strchr(base, '#');
        if (frag) *frag = '\0';
        name = download_sanitize_name(base);
    }
    return name ? name : g_strdup("download");
}

static void
download_ask_program(NsDownload *d, GtkWindow *parent, const char *url,
                     GAsyncReadyCallback answered)
{
    g_autofree char *host = ns_proc_url_host(url);
    GtkAlertDialog *dialog = gtk_alert_dialog_new(
        "%s", ns_i18n("Save this program file?"));
    g_autofree char *detail = g_strdup_printf(
        "\u201c%s\u201d \u2014 %s\n%s", d->name, host && *host ? host : url,
        ns_i18n("This file can run programs on this computer when opened. "
                "Only save it if you trust the site."));
    gtk_alert_dialog_set_detail(dialog, detail);
    const char *buttons[] = { ns_i18n("Cancel"), ns_i18n("Save"), NULL };
    gtk_alert_dialog_set_buttons(dialog, buttons);
    gtk_alert_dialog_set_cancel_button(dialog, 0);
    gtk_alert_dialog_set_default_button(dialog, 0);
    gtk_alert_dialog_set_modal(dialog, TRUE);
    gtk_alert_dialog_choose(dialog, parent, NULL, answered, d);
    g_object_unref(dialog);
}

static void
pw_start_download(ProcWindow *pw, NsProcView *view, const char *url,
                  const char *suggested)
{
    if (!url || !*url || !view) return;
    show_downloads_window(pw);

    NsDownload *d = g_new0(NsDownload, 1);
    d->view = ns_proc_view_ref(view);
    d->url = g_strdup(url);
    d->name = download_name_for(url, suggested);
    d->page_named = suggested && *suggested;
    GtkWidget *row = download_row_new(d->name, "", NULL, d);
    gtk_list_box_prepend(GTK_LIST_BOX(pw->downloads_list), row);
    d->pulse = g_timeout_add(120, download_pulse, d);
    if (!download_name_is_executable(d->name))
        download_begin(d);
    else
        download_ask_program(d, GTK_WINDOW(pw->window), url,
                             download_confirmed);
}

static void
pw_render_status(ProcWindow *pw)
{
    const char *base = pw->status_base ? pw->status_base : "";
    gtk_label_set_text(GTK_LABEL(pw->status), base);
    gtk_widget_set_visible(pw->status,
                           !g_chromeless && !pw->element_fullscreen &&
                           *base != '\0');
}

static void
pw_set_status_persistent(ProcWindow *pw, const char *text)
{
    if (pw->status_timer) {
        g_source_remove(pw->status_timer);
        pw->status_timer = 0;
    }
    g_free(pw->status_base);
    pw->status_base = g_strdup(text ? text : "");
    pw_render_status(pw);
}

static gboolean
pw_status_expire(gpointer data)
{
    ProcWindow *pw = data;
    pw->status_timer = 0;
    g_clear_pointer(&pw->status_base, g_free);
    pw_render_status(pw);
    return G_SOURCE_REMOVE;
}

static void
pw_set_status(ProcWindow *pw, const char *text)
{
    if (pw->status_timer)
        g_source_remove(pw->status_timer);
    g_free(pw->status_base);
    pw->status_base = g_strdup(text ? text : "");
    pw_render_status(pw);
    pw->status_timer = *pw->status_base
        ? g_timeout_add_seconds(5, pw_status_expire, pw) : 0;
}

static gboolean
pw_page_notice_expire(gpointer data)
{
    ProcWindow *pw = data;
    pw->page_notice_timer = 0;
    gtk_widget_set_visible(pw->page_notice, FALSE);
    return G_SOURCE_REMOVE;
}

static void
pw_hide_page_notice(ProcWindow *pw)
{
    if (pw->page_notice_timer) {
        g_source_remove(pw->page_notice_timer);
        pw->page_notice_timer = 0;
    }
    gtk_widget_set_visible(pw->page_notice, FALSE);
}

static void
pw_show_page_notice(ProcWindow *pw, const char *markup, guint seconds)
{
    gtk_label_set_markup(GTK_LABEL(pw->page_notice), markup);
    gtk_widget_set_visible(pw->page_notice, TRUE);
    if (pw->page_notice_timer)
        g_source_remove(pw->page_notice_timer);
    pw->page_notice_timer =
        g_timeout_add_seconds(seconds, pw_page_notice_expire, pw);
}

static void
pw_show_fullscreen_notice(ProcWindow *pw, NsProcView *v)
{
    const char *url = v ? ns_proc_view_url(v) : NULL;
    char *host = url ? ns_proc_url_host(url) : NULL;
    const char *site = host && *host ? host : ns_i18n("This page");
    char *site_markup = g_markup_escape_text(site, -1);
    char *hint = g_markup_escape_text(
        ns_i18n("is now full screen — press Esc to exit"), -1);
    char *markup = g_strdup_printf("<b>%s</b> %s", site_markup, hint);
    pw_show_page_notice(pw, markup, NS_FULLSCREEN_NOTICE_SECONDS);
    g_free(markup);
    g_free(hint);
    g_free(site_markup);
    g_free(host);
}

static void
pw_set_element_fullscreen(ProcWindow *pw, gboolean active)
{
    if (!pw || pw->element_fullscreen == active) return;
    pw->element_fullscreen = active;
    pw->fullscreen_view = active ? current_view(pw) : NULL;
    gtk_widget_set_visible(pw->header, !active && !g_chromeless);
    gtk_widget_set_visible(pw->toolbar, !active && !g_chromeless);
    pw_render_status(pw);
    if (active) {
        gtk_window_fullscreen(GTK_WINDOW(pw->window));
        pw_show_fullscreen_notice(pw, pw->fullscreen_view);
    } else {
        pw_hide_page_notice(pw);
        gtk_window_unfullscreen(GTK_WINDOW(pw->window));
    }
}

static void
pw_leave_element_fullscreen(ProcWindow *pw)
{
    if (!pw->element_fullscreen) return;
    NsProcView *v = pw->fullscreen_view;
    pw_set_element_fullscreen(pw, FALSE);
    if (v) ns_proc_view_exit_fullscreen(v);
}

enum {
    NS_TAB_MAX_WIDTH = 220,
    NS_TAB_FOOT = 8,
    NS_TAB_ICON_SIZE = 16,
    NS_TAB_ICON_ROOM = 18,
    NS_TAB_LABEL_PAD = 4,
    NS_TAB_PAD_SKEW = 6,
    NS_TAB_ROOM_FOR_TITLE = 56,
    NS_TAB_ROOM_FOR_CLOSE = 80,
    NS_TAB_SCROLL_STEP = 48,
    NS_SIDEBAR_WIDTH = 220,
};

static gboolean
tab_is_active(GtkWidget *tab)
{
    return gtk_widget_has_css_class(tab, "ns-tab-active");
}

static void
tab_measure(GtkWidget *tab, GtkOrientation orientation, int for_size,
            int *minimum, int *natural, int *minimum_baseline,
            int *natural_baseline)
{
    (void)for_size;
    (void)minimum_baseline;
    (void)natural_baseline;
    GtkWidget *label = gtk_widget_get_first_child(tab);
    GtkWidget *close = gtk_widget_get_last_child(tab);
    int close_min = 0, close_nat = 0;
    gtk_widget_measure(label, orientation, -1, minimum, natural, NULL, NULL);
    gtk_widget_measure(close, orientation, -1, &close_min, &close_nat, NULL,
                       NULL);
    if (orientation == GTK_ORIENTATION_VERTICAL) {
        *minimum = MAX(*minimum, close_min);
        *natural = MAX(*natural, close_nat);
        return;
    }
    *minimum = MIN(*minimum, ns_ui_px(NS_TAB_ICON_ROOM));
    if (tab_is_active(tab))
        *minimum = MAX(*minimum, close_min);
    *natural += close_nat;
}

static int
tab_centred_x(int width, int item_width)
{
    return (width - ns_ui_px(NS_TAB_PAD_SKEW) - item_width) / 2;
}

static void
tab_allocate_close(GtkWidget *tab, GtkWidget *close, int width, int height,
                   int close_width, gboolean alone)
{
    gboolean rtl = gtk_widget_get_direction(tab) == GTK_TEXT_DIR_RTL;
    int x = alone ? tab_centred_x(width, close_width)
                  : rtl ? 0 : width - close_width;
    gtk_widget_size_allocate(
        close, &(GtkAllocation){ x, 0, close_width, height }, -1);
}

static void
tab_allocate_label(GtkWidget *tab, GtkWidget *label, int width, int height,
                   int room, gboolean centred)
{
    gboolean rtl = gtk_widget_get_direction(tab) == GTK_TEXT_DIR_RTL;
    int icon = ns_ui_px(NS_TAB_ICON_SIZE);
    int label_min = 0;
    gtk_widget_measure(label, GTK_ORIENTATION_HORIZONTAL, -1, &label_min, NULL,
                       NULL, NULL);
    int label_width = MAX(room, label_min);
    int start = centred ? tab_centred_x(width, icon) : rtl ? width : 0;
    if (rtl && centred)
        start += icon + ns_ui_px(NS_TAB_LABEL_PAD);
    gtk_widget_size_allocate(
        label, &(GtkAllocation){ rtl ? start - label_width : start, 0,
                                 label_width, height }, -1);
}

static void
tab_allocate(GtkWidget *tab, int width, int height, int baseline)
{
    (void)baseline;
    GtkWidget *label = gtk_widget_get_first_child(tab);
    GtkWidget *close = gtk_widget_get_last_child(tab);
    gboolean active = tab_is_active(tab);
    gboolean closable = active || width >= ns_ui_px(NS_TAB_ROOM_FOR_CLOSE);
    int close_width = 0;
    if (closable)
        gtk_widget_measure(close, GTK_ORIENTATION_HORIZONTAL, -1, NULL,
                           &close_width, NULL, NULL);
    int room = width - close_width;
    gboolean close_alone = active && room < ns_ui_px(NS_TAB_ICON_ROOM);
    gboolean titled = room >= ns_ui_px(NS_TAB_ROOM_FOR_TITLE);
    gtk_widget_set_child_visible(close, closable);
    gtk_widget_set_child_visible(label, !close_alone);
    gtk_widget_set_child_visible(
        g_object_get_data(G_OBJECT(tab), "ns-tab-text"), titled);
    if (!close_alone)
        tab_allocate_label(tab, label, width, height, room,
                           !titled && !closable);
    if (closable)
        tab_allocate_close(tab, close, width, height, close_width,
                           close_alone);
}

static int
strip_tab_min_width(GtkWidget *tab)
{
    int minimum = 0;
    gtk_widget_measure(tab, GTK_ORIENTATION_HORIZONTAL, -1, &minimum, NULL,
                       NULL, NULL);
    return minimum - 2 * ns_ui_px(NS_TAB_FOOT);
}

static void
tabbox_measure(GtkWidget *box, GtkOrientation orientation, int for_size,
               int *minimum, int *natural, int *minimum_baseline,
               int *natural_baseline)
{
    (void)for_size;
    (void)minimum_baseline;
    (void)natural_baseline;
    int feet = 2 * ns_ui_px(NS_TAB_FOOT);
    *minimum = *natural = 0;
    for (GtkWidget *c = gtk_widget_get_first_child(box); c;
         c = gtk_widget_get_next_sibling(c)) {
        if (orientation == GTK_ORIENTATION_VERTICAL) {
            int min = 0, nat = 0;
            gtk_widget_measure(c, orientation, -1, &min, &nat, NULL, NULL);
            *minimum = MAX(*minimum, min);
            *natural = MAX(*natural, nat);
            continue;
        }
        int min = strip_tab_min_width(c);
        *minimum += min;
        *natural += MAX(min, ns_ui_px(NS_TAB_MAX_WIDTH));
    }
    if (orientation == GTK_ORIENTATION_HORIZONTAL) {
        *minimum += feet;
        *natural += feet;
    }
}

static int
strip_tab_width(GtkWidget *box, int width)
{
    int count = 0, active_min = 0;
    for (GtkWidget *c = gtk_widget_get_first_child(box); c;
         c = gtk_widget_get_next_sibling(c)) {
        count++;
        if (tab_is_active(c))
            active_min = strip_tab_min_width(c);
    }
    if (count == 0)
        return 0;
    int each = MIN(width / count, ns_ui_px(NS_TAB_MAX_WIDTH));
    return each < active_min && count > 1
        ? (width - active_min) / (count - 1) : each;
}

static void
tabbox_allocate(GtkWidget *box, int width, int height, int baseline)
{
    (void)baseline;
    int foot = ns_ui_px(NS_TAB_FOOT);
    int each = strip_tab_width(box, width - 2 * foot);
    gboolean rtl = gtk_widget_get_direction(box) == GTK_TEXT_DIR_RTL;
    int x = 0;
    for (GtkWidget *c = gtk_widget_get_first_child(box); c;
         c = gtk_widget_get_next_sibling(c)) {
        int own = MAX(each, strip_tab_min_width(c));
        int outer = own + 2 * foot;
        gtk_widget_size_allocate(
            c, &(GtkAllocation){ rtl ? width - x - outer : x, 0, outer,
                                 height }, -1);
        x += own;
    }
}

static GtkLayoutManager *
tabbox_layout_new(void)
{
    return gtk_custom_layout_new(NULL, tabbox_measure, tabbox_allocate);
}

static gboolean
reveal_active_tab(gpointer user_data)
{
    ProcWindow *pw = user_data;
    pw->tab_reveal_idle = 0;
    if (pw->side_tabs)
        return G_SOURCE_REMOVE;
    GtkWidget *tab = gtk_widget_get_first_child(pw->tabbox);
    while (tab && !tab_is_active(tab))
        tab = gtk_widget_get_next_sibling(tab);
    graphene_rect_t at;
    if (!tab || !gtk_widget_compute_bounds(tab, pw->tabbox, &at))
        return G_SOURCE_REMOVE;
    int foot = ns_ui_px(NS_TAB_FOOT);
    GtkAdjustment *adj = gtk_scrolled_window_get_hadjustment(
        GTK_SCROLLED_WINDOW(pw->tabscroll));
    gtk_adjustment_clamp_page(adj, at.origin.x - foot,
                              at.origin.x + at.size.width + foot);
    return G_SOURCE_REMOVE;
}

static void
queue_reveal_active_tab(ProcWindow *pw)
{
    if (!pw->tab_reveal_idle)
        pw->tab_reveal_idle = g_idle_add_full(
            GDK_PRIORITY_REDRAW + 10, reveal_active_tab, pw, NULL);
}

static void
on_tab_room_changed(GtkAdjustment *adj, gpointer user_data)
{
    (void)adj;
    queue_reveal_active_tab(user_data);
}

static gboolean
on_tabs_scrolled(GtkEventControllerScroll *scroll, double dx, double dy,
                 gpointer user_data)
{
    ProcWindow *pw = user_data;
    GtkAdjustment *adj = gtk_scrolled_window_get_hadjustment(
        GTK_SCROLLED_WINDOW(pw->tabscroll));
    if (pw->side_tabs ||
        gtk_adjustment_get_upper(adj) <= gtk_adjustment_get_page_size(adj))
        return GDK_EVENT_PROPAGATE;
    gboolean in_pixels =
        gtk_event_controller_scroll_get_unit(scroll) == GDK_SCROLL_UNIT_SURFACE;
    double step = in_pixels ? 1 : ns_ui_px(NS_TAB_SCROLL_STEP);
    gtk_adjustment_set_value(
        adj, gtk_adjustment_get_value(adj) + (dx + dy) * step);
    return GDK_EVENT_STOP;
}

static GtkWidget *
tabscroll_new(ProcWindow *pw)
{
    GtkWidget *scroller = gtk_scrolled_window_new();
    GtkScrolledWindow *sw = GTK_SCROLLED_WINDOW(scroller);
    gtk_scrolled_window_set_policy(sw, GTK_POLICY_EXTERNAL, GTK_POLICY_NEVER);
    gtk_scrolled_window_set_propagate_natural_width(sw, TRUE);
    gtk_scrolled_window_set_kinetic_scrolling(sw, FALSE);
    gtk_scrolled_window_set_child(sw, pw->tabbox);
    g_signal_connect(gtk_scrolled_window_get_hadjustment(sw), "changed",
                     G_CALLBACK(on_tab_room_changed), pw);
    GtkEventController *wheel = gtk_event_controller_scroll_new(
        GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES);
    gtk_event_controller_set_propagation_phase(wheel, GTK_PHASE_CAPTURE);
    g_signal_connect(wheel, "scroll", G_CALLBACK(on_tabs_scrolled), pw);
    gtk_widget_add_controller(scroller, wheel);
    return scroller;
}

static void
refresh_tab_icon(GtkWidget *page, NsProcView *v)
{
    GtkWidget *icon = g_object_get_data(G_OBJECT(page), "ns-tab-icon");
    if (!icon || ns_proc_view_is_private(v))
        return;
    const char *url = ns_proc_view_url(v);
    GdkPaintable *fav = ns_proc_view_favicon(v);
    gboolean internal = url && g_str_has_prefix(url, "about:") &&
                        !g_str_equal(url, "about:blank");
    if (fav)
        gtk_image_set_from_paintable(GTK_IMAGE(icon), fav);
    else if (internal)
        ns_icon_image_set(GTK_IMAGE(icon), "nordstjernen-badge");
    else
        ns_icon_image_set(GTK_IMAGE(icon), "nordstjernen-page-symbolic");
    gtk_image_set_pixel_size(GTK_IMAGE(icon), ns_ui_px(16));
}

static void
set_tab_loading(GtkWidget *page, gboolean loading)
{
    GtkWidget *icon = g_object_get_data(G_OBJECT(page), "ns-tab-icon");
    GtkWidget *spinner = g_object_get_data(G_OBJECT(page), "ns-tab-spinner");
    if (!icon || !spinner)
        return;
    gtk_spinner_set_spinning(GTK_SPINNER(spinner), loading);
    gtk_widget_set_visible(spinner, loading);
    gtk_widget_set_visible(icon, !loading);
}

static void
pw_history_clear_confirmed(GObject *src, GAsyncResult *res, gpointer data)
{
    (void)data;
    if (gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(src), res, NULL) == 1)
        ns_history_clear();
}

static void
pw_confirm_history_clear(ProcWindow *pw)
{
    GtkAlertDialog *dialog = gtk_alert_dialog_new(
        "%s", ns_i18n("Clear the browsing history?"));
    gtk_alert_dialog_set_detail(
        dialog, ns_i18n("The list of pages you have visited will be erased."));
    const char *buttons[] = { ns_i18n("Cancel"), ns_i18n("Clear"), NULL };
    gtk_alert_dialog_set_buttons(dialog, buttons);
    gtk_alert_dialog_set_cancel_button(dialog, 0);
    gtk_alert_dialog_set_default_button(dialog, 0);
    gtk_alert_dialog_set_modal(dialog, TRUE);
    gtk_alert_dialog_choose(dialog, GTK_WINDOW(pw->window), NULL,
                            pw_history_clear_confirmed, NULL);
    g_object_unref(dialog);
}

typedef struct {
    NsProcView *view;
    char       *text;
} PendingConfig;

static void
pw_agent_sync_all(void)
{
    for (GList *l = g_procapp ? gtk_application_get_windows(g_procapp) : NULL;
         l; l = l->next) {
        ProcWindow *pw = g_object_get_data(G_OBJECT(l->data), "ns-procwindow");
        if (pw)
            pw_agent_sync(pw);
    }
}

static void
pw_config_confirmed(GObject *src, GAsyncResult *res, gpointer data)
{
    PendingConfig *pending = data;
    int choice = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(src), res, NULL);
    if (choice != 1 || !ns_config_apply_text(pending->text, NULL))
        ns_proc_view_reload_settings(pending->view);
    else
        pw_agent_sync_all();
    ns_proc_view_unref(pending->view);
    g_free(pending->text);
    g_free(pending);
}

static void
pw_handle_renderer_config(ProcWindow *pw, NsProcView *view,
                          const char *encoded)
{
    gsize len = 0;
    guchar *raw = g_base64_decode(encoded, &len);
    if (!raw) return;
    char *requested = g_strndup((const char *)raw, len);
    g_free(raw);
    char *text = ns_config_renderer_text(requested);
    g_free(requested);
    char *changes = ns_config_sensitive_changes(text);
    if (!changes) {
        if (!ns_config_apply_text(text, NULL))
            ns_proc_view_reload_settings(view);
        else
            pw_agent_sync_all();
        g_free(text);
        return;
    }
    GtkAlertDialog *dialog = gtk_alert_dialog_new(
        "%s", ns_i18n("Apply these security-related settings?"));
    gtk_alert_dialog_set_detail(dialog, changes);
    const char *buttons[] = { ns_i18n("Cancel"), ns_i18n("Apply"), NULL };
    gtk_alert_dialog_set_buttons(dialog, buttons);
    gtk_alert_dialog_set_cancel_button(dialog, 0);
    gtk_alert_dialog_set_default_button(dialog, 0);
    gtk_alert_dialog_set_modal(dialog, TRUE);
    PendingConfig *pending = g_new0(PendingConfig, 1);
    pending->view = ns_proc_view_ref(view);
    pending->text = text;
    gtk_alert_dialog_choose(dialog, GTK_WINDOW(pw->window), NULL,
                            pw_config_confirmed, pending);
    g_object_unref(dialog);
    g_free(changes);
}

static void
on_view_notify(NsProcView *v, NsProcEvent evt, const char *text,
               gpointer user_data)
{
    ProcWindow *pw = user_data;
    GtkWidget *page = ns_proc_view_widget(v);
    int idx = page ? gtk_notebook_page_num(GTK_NOTEBOOK(pw->notebook), page)
                   : -1;
    gboolean is_current = (v == current_view(pw));

    switch (evt) {
    case NS_PROC_EVT_TITLE: {
        if (!ns_proc_view_is_private(v)) {
            g_autofree char *recorded =
                url_without_userinfo(ns_proc_view_url(v));
            ns_history_record(recorded, text);
        }
        if (idx >= 0) {
            GtkWidget *p =
                gtk_notebook_get_nth_page(GTK_NOTEBOOK(pw->notebook), idx);
            GtkWidget *label = g_object_get_data(G_OBJECT(p), "ns-tab-label");
            const char *t = text && *text ? text : ns_i18n("Untitled");
            if (label) {
                gtk_label_set_text(GTK_LABEL(label), t);
                gtk_widget_set_tooltip_text(
                    g_object_get_data(G_OBJECT(p), "ns-strip-tab"), t);
            }
        }
        if (is_current)
            update_chrome(pw);
        break;
    }
    case NS_PROC_EVT_URL:
        if (pw->agent)
            ns_agent_panel_tab_moved(pw->agent, ns_procapp_tab_id(v));
        if (pw->element_fullscreen && v == pw->fullscreen_view)
            pw_set_element_fullscreen(pw, FALSE);
        if (idx >= 0)
            refresh_tab_icon(
                gtk_notebook_get_nth_page(GTK_NOTEBOOK(pw->notebook), idx), v);
        if (is_current) {
            set_address_text(pw, text);
            pw_set_status_persistent(pw, NULL);
        }
        break;
    case NS_PROC_EVT_STATUS:
        if (is_current)
            pw_set_status_persistent(pw, text);
        break;
    case NS_PROC_EVT_WEBGL:
        break;
    case NS_PROC_EVT_FULLSCREEN:
        if (is_current)
            pw_set_element_fullscreen(
                pw, text && strcmp(text, "fullscreen-enter") == 0);
        break;
    case NS_PROC_EVT_HISTORY:
        if (is_current) {
            gtk_widget_set_sensitive(pw->back, ns_proc_view_can_back(v));
            gtk_widget_set_sensitive(pw->forward, ns_proc_view_can_forward(v));
        }
        break;
    case NS_PROC_EVT_HISTORY_CLEAR:
        pw_confirm_history_clear(pw);
        break;
    case NS_PROC_EVT_PLUGIN:
        ns_plugins_handle_request(GTK_WINDOW(pw->window), v, text);
        break;
    case NS_PROC_EVT_NEWTAB:
        if (text && *text)
            proc_window_add_tab_opener(pw, text, FALSE,
                                       ns_proc_view_is_private(v), NULL,
                                       ns_proc_view_newtab_initiator(v));
        break;
    case NS_PROC_EVT_POPUP:
        if (text && *text)
            pw_popup_handle(pw, v, text);
        break;
    case NS_PROC_EVT_LOADING: {
        gboolean loading = text && *text == '1';
        if (idx >= 0)
            set_tab_loading(
                gtk_notebook_get_nth_page(GTK_NOTEBOOK(pw->notebook), idx),
                loading);
        if (is_current) {
            gboolean was_loading = pw->loading;
            set_loading_ui(pw, loading);
            if (was_loading && !loading)
                pw_set_status(pw, NULL);
        }
        break;
    }
    case NS_PROC_EVT_ZOOM:
        if (is_current)
            update_zoom_indicator(pw, v);
        break;
    case NS_PROC_EVT_CONFIG:
        if (text && *text)
            pw_handle_renderer_config(pw, v, text);
        place_tabs_in_every_window();
        break;
    case NS_PROC_EVT_DOWNLOAD:
        if (text && *text) {
            const char *page_url = ns_proc_view_url(v);
            g_autofree char *origin = ns_proc_url_origin(page_url);
            ns_perm_state allowed = origin && *origin
                ? ns_perm_get(origin, NS_CAP_DOWNLOADS) : NS_PERM_ALLOW;
            if (allowed == NS_PERM_DENY) break;
            NsProcDownloadGate gate = allowed == NS_PERM_ASK
                ? NS_PROC_DOWNLOAD_ASK : ns_proc_view_download_gate(v);
            if (gate == NS_PROC_DOWNLOAD_DROP ||
                (gate == NS_PROC_DOWNLOAD_ASK && !(origin && *origin)))
                break;
            if (gate == NS_PROC_DOWNLOAD_ASK) {
                ns_proc_view_hold_event(v, NS_CAP_DOWNLOADS,
                                        NS_PROC_EVT_DOWNLOAD, text, origin);
                break;
            }
            char **parts = g_strsplit(text, "\t", 2);
            gboolean local_target =
                g_ascii_strncasecmp(parts[0], "file:", 5) == 0;
            gboolean local_page =
                page_url && g_ascii_strncasecmp(page_url, "file:", 5) == 0;
            if (local_target ? local_page : pw_download_scheme_allowed(parts[0]))
                pw_start_download(pw, v, parts[0],
                                  parts[1] && *parts[1] ? parts[1] : NULL);
            g_strfreev(parts);
        }
        break;
    case NS_PROC_EVT_FAVICON:
        if (idx >= 0)
            refresh_tab_icon(
                gtk_notebook_get_nth_page(GTK_NOTEBOOK(pw->notebook), idx), v);
        break;
    }
}

static void
update_active_tab(ProcWindow *pw)
{
    GtkWidget *current = NULL;
    int idx = gtk_notebook_get_current_page(GTK_NOTEBOOK(pw->notebook));
    if (idx >= 0)
        current = gtk_notebook_get_nth_page(GTK_NOTEBOOK(pw->notebook), idx);
    gboolean after_active = TRUE;
    for (GtkWidget *w = gtk_widget_get_first_child(pw->tabbox);
         w; w = gtk_widget_get_next_sibling(w)) {
        GtkWidget *page = g_object_get_data(G_OBJECT(w), "ns-page");
        if (!page)
            continue;
        if (tab_is_active(w) != (page == current)) {
            toggle_css_class(w, "ns-tab-active", page == current);
            gtk_widget_queue_resize(w);
        }
        toggle_css_class(w, "ns-tab-divided", !after_active && page != current);
        after_active = page == current;
    }
    queue_reveal_active_tab(pw);
}

static void
show_page(ProcWindow *pw, GtkWidget *page)
{
    int idx = gtk_notebook_page_num(GTK_NOTEBOOK(pw->notebook), page);
    if (idx >= 0)
        gtk_notebook_set_current_page(GTK_NOTEBOOK(pw->notebook), idx);
}

static void
on_tab_clicked(GtkButton *button, gpointer user_data)
{
    show_page(g_object_get_data(G_OBJECT(button), "ns-pw"), user_data);
}

static void
on_tab_edge_pressed(GtkGestureClick *click, int n_press, double x, double y,
                    gpointer user_data)
{
    (void)n_press;
    GtkWidget *tab =
        gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(click));
    if (gtk_widget_pick(tab, x, y, GTK_PICK_DEFAULT) != tab)
        return;
    gtk_gesture_set_state(GTK_GESTURE(click), GTK_EVENT_SEQUENCE_CLAIMED);
    show_page(user_data, g_object_get_data(G_OBJECT(tab), "ns-page"));
}

static void
proc_window_close_page(ProcWindow *pw, GtkWidget *page)
{
    pw_popup_tab_gone(page_tab_id(page));
    if (pw->agent)
        ns_agent_panel_tab_closed(pw->agent, page_tab_id(page));
    GtkWidget *wrapper = g_object_get_data(G_OBJECT(page), "ns-strip-tab");
    int idx = gtk_notebook_page_num(GTK_NOTEBOOK(pw->notebook), page);
    if (pw->element_fullscreen && view_for_page(page) == pw->fullscreen_view)
        pw_set_element_fullscreen(pw, FALSE);
    if (idx >= 0)
        gtk_notebook_remove_page(GTK_NOTEBOOK(pw->notebook), idx);
    if (wrapper)
        gtk_box_remove(GTK_BOX(pw->tabbox), wrapper);
    if (gtk_notebook_get_n_pages(GTK_NOTEBOOK(pw->notebook)) == 0)
        gtk_window_close(GTK_WINDOW(pw->window));
    else
        update_active_tab(pw);
}

static void
on_tab_close(GtkButton *button, gpointer user_data)
{
    ProcWindow *pw = g_object_get_data(G_OBJECT(button), "ns-pw");
    proc_window_close_page(pw, user_data);
}

static void
proc_window_add_tab_full(ProcWindow *pw, const char *url, gboolean foreground,
                         gboolean private_mode)
{
    proc_window_add_tab_opener(pw, url, foreground, private_mode, NULL, NULL);
}

static NsProcView *
proc_window_add_tab_opener(ProcWindow *pw, const char *url,
                           gboolean foreground, gboolean private_mode,
                           const char *opener_token, const char *opener_origin)
{
    if (!private_mode && ns_proc_single_tab() &&
        gtk_notebook_get_n_pages(GTK_NOTEBOOK(pw->notebook)) > 0) {
        NsProcView *cur = current_view(pw);
        if (cur) {
            char *r = normalize_url(url);
            gtk_editable_set_text(GTK_EDITABLE(pw->address), r);
            if (opener_origin)
                ns_proc_view_set_initiator(cur, opener_origin);
            ns_proc_view_load(cur, r);
            g_free(r);
            return NULL;
        }
    }

    NsProcView *v = ns_proc_view_new();
    ns_proc_view_set_opener(v, opener_token,
                            opener_token ? opener_origin : NULL);
    if (opener_origin)
        ns_proc_view_set_initiator(v, opener_origin);
    if (private_mode)
        ns_proc_view_set_private(v, TRUE);
    ns_proc_view_set_notify(v, on_view_notify, pw);
    GtkWidget *page = ns_proc_view_widget(v);
    g_object_set_data(G_OBJECT(page), "ns-proc-view", v);
    g_object_set_data(G_OBJECT(page), "ns-tab-id",
                      GINT_TO_POINTER(++g_next_tab_id));

    GtkWidget *wrapper = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_layout_manager(
        wrapper, gtk_custom_layout_new(NULL, tab_measure, tab_allocate));
    gtk_widget_set_overflow(wrapper, GTK_OVERFLOW_HIDDEN);
    gtk_widget_add_css_class(wrapper, "ns-tab");
    if (private_mode)
        gtk_widget_add_css_class(wrapper, "ns-tab-private");

    GtkWidget *tabbtn = gtk_button_new();
    gtk_button_set_has_frame(GTK_BUTTON(tabbtn), FALSE);
    gtk_widget_add_css_class(tabbtn, "ns-tab-label");
    GtkWidget *tabcontent = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *icon = ns_icon_image_new(
        private_mode ? "nordstjernen-private-symbolic"
                     : "nordstjernen-page-symbolic");
    gtk_image_set_pixel_size(GTK_IMAGE(icon), ns_ui_px(16));
    GtkWidget *spinner = gtk_spinner_new();
    gtk_widget_set_size_request(spinner, ns_ui_px(16), ns_ui_px(16));
    gtk_widget_set_visible(spinner, FALSE);
    if (private_mode)
        gtk_widget_set_tooltip_text(tabbtn, ns_i18n("Private tab"));
    GtkWidget *label = gtk_label_new(
        private_mode ? ns_i18n("Private tab") : ns_i18n("New Tab"));
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    gtk_label_set_width_chars(GTK_LABEL(label), 0);
    gtk_widget_set_hexpand(label, TRUE);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0);
    gtk_box_append(GTK_BOX(tabcontent), spinner);
    gtk_box_append(GTK_BOX(tabcontent), icon);
    gtk_box_append(GTK_BOX(tabcontent), label);
    gtk_button_set_child(GTK_BUTTON(tabbtn), tabcontent);
    gtk_widget_set_hexpand(tabbtn, TRUE);
    g_object_set_data(G_OBJECT(tabbtn), "ns-pw", pw);
    g_signal_connect(tabbtn, "clicked", G_CALLBACK(on_tab_clicked), page);
    gtk_box_append(GTK_BOX(wrapper), tabbtn);

    GtkWidget *close = ns_icon_button_new("nordstjernen-close-symbolic");
    gtk_button_set_has_frame(GTK_BUTTON(close), FALSE);
    gtk_widget_add_css_class(close, "ns-tab-close");
    gtk_widget_set_valign(close, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(close, ns_i18n("Close tab"));
    set_accessible_label(close, ns_i18n("Close tab"));
    g_object_set_data(G_OBJECT(close), "ns-pw", pw);
    g_signal_connect(close, "clicked", G_CALLBACK(on_tab_close), page);
    gtk_box_append(GTK_BOX(wrapper), close);

    GtkGesture *edge_click = gtk_gesture_click_new();
    g_signal_connect(edge_click, "pressed", G_CALLBACK(on_tab_edge_pressed),
                     pw);
    gtk_widget_add_controller(wrapper, GTK_EVENT_CONTROLLER(edge_click));

    g_object_set_data(G_OBJECT(wrapper), "ns-page", page);
    g_object_set_data(G_OBJECT(wrapper), "ns-tab-text", label);
    g_object_set_data(G_OBJECT(page), "ns-tab-label", label);
    g_object_set_data(G_OBJECT(page), "ns-tab-icon", icon);
    g_object_set_data(G_OBJECT(page), "ns-tab-spinner", spinner);
    g_object_set_data(G_OBJECT(page), "ns-strip-tab", wrapper);

    GtkWidget *blank = gtk_label_new(NULL);
    int idx = gtk_notebook_append_page(GTK_NOTEBOOK(pw->notebook), page, blank);

    gtk_box_append(GTK_BOX(pw->tabbox), wrapper);

    if (foreground)
        gtk_notebook_set_current_page(GTK_NOTEBOOK(pw->notebook), idx);
    update_active_tab(pw);
    if (foreground && url && g_str_equal(url, "about:start"))
        gtk_widget_grab_focus(pw->address);

    char *resolved = normalize_url(url);
    ns_proc_view_load(v, resolved);
    g_free(resolved);
    return v;
}

typedef struct {
    char *token;
    char *opener_origin;
    int   opener_tab;
    int   popup_tab;
    gboolean keeps_opener_visible;
} PwPopupLink;

enum { PW_POPUP_CALL_DEPTH_MAX = 16 };

static GPtrArray *g_popup_links;

static void
pw_popup_link_free(gpointer data)
{
    PwPopupLink *l = data;
    g_free(l->token);
    g_free(l->opener_origin);
    g_free(l);
}

static PwPopupLink *
pw_popup_link_find(const char *token)
{
    for (guint i = 0; token && g_popup_links && i < g_popup_links->len; i++) {
        PwPopupLink *l = g_ptr_array_index(g_popup_links, i);
        if (strcmp(l->token, token) == 0) return l;
    }
    return NULL;
}

static NsProcView *
pw_view_for_tab(int tab_id)
{
    ProcWindow *pw = NULL;
    GtkWidget *page = NULL;
    if (tab_id <= 0 || !find_tab(tab_id, &pw, &page)) return NULL;
    return view_for_page(page);
}

static gboolean
pw_popup_origin_opaque(const char *origin)
{
    return !origin || !*origin || strcmp(origin, "null") == 0;
}

static gboolean
pw_popup_origin_of_url(const char *origin, const char *url)
{
    if (pw_popup_origin_opaque(origin) || !url) return FALSE;
    if (g_ascii_strncasecmp(url, "blob:", 5) == 0) url += 5;
    g_autofree char *claimed = ns_proc_url_origin(origin);
    g_autofree char *actual = ns_proc_url_origin(url);
    return claimed && actual && strcmp(claimed, actual) == 0;
}

static gboolean
pw_popup_sender_may_claim(const PwPopupLink *l, int sender, const char *origin)
{
    if (pw_popup_origin_opaque(origin)) return TRUE;
    NsProcView *view = pw_view_for_tab(sender);
    if (view && pw_popup_origin_of_url(origin, ns_proc_view_url(view)))
        return TRUE;
    return sender == l->opener_tab && l->opener_origin &&
           strcmp(origin, l->opener_origin) == 0;
}

static gboolean
pw_popup_call_allowed(const PwPopupLink *l, const RjValue *op)
{
    NsProcView *popup = pw_view_for_tab(l->popup_tab);
    if (!popup || !ns_proc_view_site_verified(popup) ||
        !pw_popup_origin_of_url(l->opener_origin, ns_proc_view_url(popup)))
        return FALSE;
    const char *path = rj_get_str(op, "path");
    RjValue *keys = path ? rj_parse(path, strlen(path)) : NULL;
    gboolean ok = keys && keys->type == RJ_ARR && keys->items->len > 0 &&
                  keys->items->len <= PW_POPUP_CALL_DEPTH_MAX;
    for (guint i = 0; ok && i < keys->items->len; i++) {
        const RjValue *key = g_ptr_array_index(keys->items, i);
        ok = key && key->type == RJ_STR;
    }
    rj_free(keys);
    return ok;
}

static void
pw_popup_send(int tab_id, const RjValue *op, const char *kind,
              const char *origin)
{
    NsProcView *target = pw_view_for_tab(tab_id);
    if (!target) return;
    GString *out = g_string_new("[{\"op\":");
    rj_append_str(out, kind);
    static const char *const fields[] = { "token", "to", "data", "origin",
                                          "target", "path", "ports", "id" };
    for (gsize i = 0; i < G_N_ELEMENTS(fields); i++) {
        const char *val = origin && strcmp(fields[i], "origin") == 0
            ? origin : rj_get_str(op, fields[i]);
        if (!val) continue;
        g_string_append_c(out, ',');
        rj_append_str(out, fields[i]);
        g_string_append_c(out, ':');
        rj_append_str(out, val);
    }
    g_string_append(out, "}]");
    ns_proc_view_popup_deliver(target, out->str);
    g_string_free(out, TRUE);
}

static void
pw_popup_notify_closed(PwPopupLink *l)
{
    NsProcView *opener = pw_view_for_tab(l->opener_tab);
    if (!opener) return;
    if (l->keeps_opener_visible) ns_proc_view_popup_window_closed(opener);
    GString *out = g_string_new("[{\"op\":\"closed\",\"token\":");
    rj_append_str(out, l->token);
    g_string_append(out, "}]");
    ns_proc_view_popup_deliver(opener, out->str);
    g_string_free(out, TRUE);
}

static void
pw_popup_tab_gone(int tab_id)
{
    for (guint i = 0; tab_id > 0 && g_popup_links && i < g_popup_links->len;) {
        PwPopupLink *l = g_ptr_array_index(g_popup_links, i);
        if (l->popup_tab == tab_id) {
            pw_popup_notify_closed(l);
            g_ptr_array_remove_index(g_popup_links, i);
            continue;
        }
        if (l->opener_tab == tab_id) l->opener_tab = 0;
        i++;
    }
}

static gboolean
pw_popup_url_allowed(const char *url, const char *opener_url)
{
    if (g_ascii_strncasecmp(url, "http://", 7) == 0 ||
        g_ascii_strncasecmp(url, "https://", 8) == 0 ||
        g_ascii_strncasecmp(url, "data:", 5) == 0 ||
        g_ascii_strncasecmp(url, "blob:", 5) == 0 ||
        g_ascii_strcasecmp(url, "about:blank") == 0)
        return TRUE;
    if (g_ascii_strncasecmp(url, "file:", 5) == 0)
        return opener_url && g_ascii_strncasecmp(opener_url, "file:", 5) == 0;
    return FALSE;
}

static void
pw_popup_open(ProcWindow *pw, NsProcView *v, const RjValue *op)
{
    const char *url = rj_get_str(op, "url");
    const char *token = rj_get_str(op, "token");
    if (!url || !*url) return;
    if (!pw_popup_url_allowed(url, ns_proc_view_url(v))) return;
    g_autofree char *page_origin = ns_proc_url_origin(ns_proc_view_url(v));
    ns_perm_state allowed = page_origin && *page_origin
        ? ns_perm_get(page_origin, NS_CAP_POPUPS) : NS_PERM_ALLOW;
    if (allowed == NS_PERM_DENY) return;
    if (allowed == NS_PERM_ASK) {
        GString *held = g_string_new("[");
        rj_write(held, op);
        g_string_append_c(held, ']');
        ns_proc_view_hold_event(v, NS_CAP_POPUPS, NS_PROC_EVT_POPUP, held->str,
                                page_origin);
        g_string_free(held, TRUE);
        return;
    }
    gboolean linked = token && *token && !pw_popup_link_find(token);
    const char *window = rj_get_str(op, "window");
    gboolean keeps_opener_visible = linked && window && *window;
    if (keeps_opener_visible) ns_proc_view_popup_window_opened(v);
    const char *origin = rj_get_str(op, "origin");
    NsProcView *popup = proc_window_add_tab_opener(
        pw, url, TRUE, ns_proc_view_is_private(v), linked ? token : NULL,
        origin ? origin : "null");
    if (!popup && keeps_opener_visible) ns_proc_view_popup_window_closed(v);
    if (!popup || !linked) return;
    PwPopupLink *l = g_new0(PwPopupLink, 1);
    l->token = g_strdup(token);
    l->opener_origin = g_strdup(rj_get_str(op, "origin"));
    l->opener_tab = page_tab_id(ns_proc_view_widget(v));
    l->popup_tab = page_tab_id(ns_proc_view_widget(popup));
    l->keeps_opener_visible = keeps_opener_visible;
    if (!g_popup_links)
        g_popup_links = g_ptr_array_new_with_free_func(pw_popup_link_free);
    g_ptr_array_add(g_popup_links, l);
}

static void
pw_popup_handle(ProcWindow *pw, NsProcView *v, const char *json)
{
    RjValue *ops = rj_parse(json, strlen(json));
    if (!ops || ops->type != RJ_ARR) {
        rj_free(ops);
        return;
    }
    int sender = page_tab_id(ns_proc_view_widget(v));
    for (guint i = 0; i < ops->items->len; i++) {
        const RjValue *op = g_ptr_array_index(ops->items, i);
        const char *kind = rj_get_str(op, "op");
        if (!kind) continue;
        if (strcmp(kind, "open") == 0) {
            pw_popup_open(pw, v, op);
            continue;
        }
        PwPopupLink *l = pw_popup_link_find(rj_get_str(op, "token"));
        if (!l || (sender != l->opener_tab && sender != l->popup_tab))
            continue;
        if (strcmp(kind, "post") == 0) {
            const char *to = rj_get_str(op, "to");
            gboolean to_popup = to && strcmp(to, "popup") == 0;
            if (!pw_popup_sender_may_claim(l, sender, rj_get_str(op, "origin")))
                continue;
            if (to_popup && sender == l->opener_tab)
                pw_popup_send(l->popup_tab, op, "message", NULL);
            else if (!to_popup && sender == l->popup_tab)
                pw_popup_send(l->opener_tab, op, "message", NULL);
        } else if (strcmp(kind, "call") == 0) {
            if (sender == l->popup_tab && pw_popup_call_allowed(l, op))
                pw_popup_send(l->opener_tab, op, "call", l->opener_origin);
        } else if (strcmp(kind, "port") == 0) {
            pw_popup_send(sender == l->popup_tab ? l->opener_tab : l->popup_tab,
                          op, "port", NULL);
        } else if (strcmp(kind, "close") == 0) {
            int popup_tab = l->popup_tab;
            ProcWindow *ppw = NULL;
            GtkWidget *page = NULL;
            if (find_tab(popup_tab, &ppw, &page))
                proc_window_close_page(ppw, page);
            else
                pw_popup_tab_gone(popup_tab);
        }
    }
    rj_free(ops);
}

static void
proc_window_add_tab(ProcWindow *pw, const char *url, gboolean foreground)
{
    proc_window_add_tab_full(pw, url, foreground, FALSE);
}

static gboolean
address_select_all_idle(gpointer user_data)
{
    ProcWindow *pw = user_data;
    pw->address_select_idle = 0;
    if (pw->address && GTK_IS_EDITABLE(pw->address))
        gtk_editable_select_region(GTK_EDITABLE(pw->address), 0, -1);
    return G_SOURCE_REMOVE;
}

static void
on_address_focus_enter(GtkEventControllerFocus *ctrl, gpointer user_data)
{
    (void)ctrl;
    ProcWindow *pw = user_data;
    if (pw->address_select_idle)
        g_source_remove(pw->address_select_idle);
    pw->address_select_idle = g_idle_add(address_select_all_idle, pw);
    update_address_emphasis(pw, TRUE);
}

static void
on_address_focus_leave(GtkEventControllerFocus *ctrl, gpointer user_data)
{
    (void)ctrl;
    update_address_emphasis(user_data, FALSE);
}

static gboolean
address_click_select_all_idle(gpointer user_data)
{
    ProcWindow *pw = user_data;
    pw->address_click_select_idle = 0;
    if (pw->address && GTK_IS_EDITABLE(pw->address) &&
        !gtk_editable_get_selection_bounds(GTK_EDITABLE(pw->address), NULL,
                                           NULL))
        gtk_editable_select_region(GTK_EDITABLE(pw->address), 0, -1);
    return G_SOURCE_REMOVE;
}

static void
on_address_click_pressed(GtkGestureClick *gesture, int n_press, double x,
                         double y, gpointer user_data)
{
    (void)gesture;
    (void)x;
    (void)y;
    ProcWindow *pw = user_data;
    pw->address_click_focuses =
        n_press == 1 && !(gtk_widget_get_state_flags(pw->address) &
                          GTK_STATE_FLAG_FOCUS_WITHIN);
}

static void
on_address_click_released(GtkGestureClick *gesture, int n_press, double x,
                          double y, gpointer user_data)
{
    (void)gesture;
    (void)n_press;
    (void)x;
    (void)y;
    ProcWindow *pw = user_data;
    if (!pw->address_click_focuses)
        return;
    pw->address_click_focuses = FALSE;
    if (pw->address_click_select_idle)
        g_source_remove(pw->address_click_select_idle);
    pw->address_click_select_idle =
        g_idle_add(address_click_select_all_idle, pw);
}

static void
on_address_activate(GtkEntry *entry, gpointer user_data)
{
    ProcWindow *pw = user_data;
    NsProcView *v = current_view(pw);
    char *resolved = normalize_url(gtk_editable_get_text(GTK_EDITABLE(entry)));
    if (!*resolved) {
        g_free(resolved);
        return;
    }
    if (!v) {
        proc_window_add_tab(pw, resolved, TRUE);
        v = current_view(pw);
    } else {
        gtk_editable_set_text(GTK_EDITABLE(pw->address), resolved);
        ns_proc_view_load(v, resolved);
    }
    if (v)
        ns_proc_view_focus(v);
    g_free(resolved);
}

static void
on_address_preedit_changed(GtkText *text, const char *preedit,
                           gpointer user_data)
{
    (void)text;
    ProcWindow *pw = user_data;
    pw->address_composing = preedit && *preedit;
}

static gboolean
key_replaces_selection(guint keyval, GdkModifierType state)
{
    if (state & (GDK_CONTROL_MASK | GDK_ALT_MASK | GDK_SUPER_MASK |
                 GDK_META_MASK))
        return FALSE;
    gunichar c = gdk_keyval_to_unicode(keyval);
    return c && g_unichar_isprint(c);
}

static gboolean
on_address_key_pressed(GtkEventControllerKey *controller, guint keyval,
                       guint keycode, GdkModifierType state, gpointer ud)
{
    (void)controller;
    (void)keycode;
    ProcWindow *pw = ud;
    if (pw->address_composing)
        return FALSE;
    if (key_replaces_selection(keyval, state))
        gtk_editable_delete_selection(GTK_EDITABLE(pw->address));
    if (keyval == GDK_KEY_Escape) {
        NsProcView *v = current_view(pw);
        set_address_text(pw, v ? ns_proc_view_display_url(v) : "");
        if (v)
            ns_proc_view_focus(v);
        return TRUE;
    }
    if (keyval != GDK_KEY_Return && keyval != GDK_KEY_KP_Enter)
        return FALSE;
    gboolean ctrl  = (state & GDK_CONTROL_MASK) != 0;
    gboolean shift = (state & GDK_SHIFT_MASK) != 0;
    if (!ctrl && !shift)
        return FALSE;
    char *text =
        g_strstrip(g_strdup(gtk_editable_get_text(GTK_EDITABLE(pw->address))));
    if (ctrl && !shift && strchr(text, ' ') && !strstr(text, "://") &&
        ns_agent_enabled()) {
        NsProcView *v = current_view(pw);
        set_address_text(pw, v ? ns_proc_view_display_url(v) : "");
        pw_agent_set_open(pw, TRUE, TRUE);
        ns_agent_panel_prompt(pw->agent, text);
        g_free(text);
        return TRUE;
    }
    if (!*text || strstr(text, "://") || strchr(text, ' ') ||
        g_str_has_prefix(text, "about:") ||
        g_str_has_prefix(text, "file:") ||
        g_str_has_prefix(text, "data:") ||
        g_str_has_prefix(text, "view-source:")) {
        g_free(text);
        return FALSE;
    }
    const char *suffix = ctrl && shift ? ".org" : shift ? ".net" : ".com";
    const char *prefix = g_str_has_prefix(text, "www.") ? "" : "www.";
    char *host = g_str_has_suffix(text, suffix)
        ? g_strconcat(prefix, text, NULL)
        : g_strconcat(prefix, text, suffix, NULL);
    g_free(text);
    gtk_editable_set_text(GTK_EDITABLE(pw->address), host);
    g_free(host);
    on_address_activate(GTK_ENTRY(pw->address), pw);
    return TRUE;
}

static int
pw_agent_current_tab(gpointer data)
{
    ProcWindow *pw = data;
    return ns_procapp_tab_id(current_view(pw));
}

static void
pw_agent_sync(ProcWindow *pw)
{
    gboolean enabled = ns_agent_enabled();
    gboolean open = gtk_revealer_get_reveal_child(
        GTK_REVEALER(pw->agent_revealer));
    gtk_widget_set_visible(pw->agent_button, enabled || open);
    toggle_css_class(pw->agent_button, "ns-agent-open", open);
    gboolean here = pw->agent_state != NS_AGENT_IDLE &&
                    pw->agent_tab == pw_agent_current_tab(pw);
    gboolean working = pw->agent_state == NS_AGENT_WORKING;
    gtk_widget_set_visible(pw->agent_chip, here);
    gtk_label_set_text(GTK_LABEL(pw->agent_chip_label),
                       working ? ns_i18n("Agent working")
                               : ns_i18n("Your turn"));
    toggle_css_class(pw->agent_chip, "ns-agent-busy", working);
    toggle_css_class(pw->agent_button, "ns-agent-busy", working);
    if (pw->agent)
        ns_agent_panel_page_changed(pw->agent);
    for (GtkWidget *w = gtk_widget_get_first_child(pw->tabbox); w;
         w = gtk_widget_get_next_sibling(w)) {
        GtkWidget *page = g_object_get_data(G_OBJECT(w), "ns-page");
        toggle_css_class(w, "ns-tab-agent",
                         page && pw->agent_state == NS_AGENT_WORKING &&
                         page_tab_id(page) == pw->agent_tab);
    }
}

static void
pw_agent_state_changed(gpointer data, NsAgentState state, int tab)
{
    ProcWindow *pw = data;
    pw->agent_state = state;
    pw->agent_tab = tab;
    pw_agent_sync(pw);
}

static void
pw_agent_set_open(ProcWindow *pw, gboolean open, gboolean by_user)
{
    static const NsAgentHost host = {
        .current_tab = pw_agent_current_tab,
        .state_changed = pw_agent_state_changed,
        .show = pw_agent_show,
        .close = pw_agent_close,
        .open_url = pw_agent_open_url,
    };
    if (open && !pw->agent) {
        pw->agent = ns_agent_panel_new(&host, pw);
        gtk_revealer_set_child(GTK_REVEALER(pw->agent_revealer),
                               ns_agent_panel_widget(pw->agent));
    }
    gtk_revealer_set_reveal_child(GTK_REVEALER(pw->agent_revealer), open);
    if (open)
        ns_agent_panel_opened(pw->agent, by_user);
    else if (current_view(pw))
        ns_proc_view_focus(current_view(pw));
    pw_agent_sync(pw);
}

static void
pw_agent_show(gpointer data)
{
    ProcWindow *pw = data;
    if (!gtk_revealer_get_reveal_child(GTK_REVEALER(pw->agent_revealer)))
        pw_agent_set_open(pw, TRUE, FALSE);
}

static void
pw_agent_close(gpointer data)
{
    pw_agent_set_open(data, FALSE, TRUE);
}

static void
pw_agent_open_url(gpointer data, const char *url)
{
    proc_window_add_tab(data, url, TRUE);
}

static void
on_agent_clicked(GtkButton *b, gpointer ud)
{
    (void)b;
    ProcWindow *pw = ud;
    pw_agent_set_open(pw, !gtk_revealer_get_reveal_child(
                              GTK_REVEALER(pw->agent_revealer)), TRUE);
}

static void
on_agent_chip_clicked(GtkButton *b, gpointer ud)
{
    (void)b;
    pw_agent_set_open(ud, TRUE, TRUE);
}

static void
act_agent(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a; (void)p;
    on_agent_clicked(NULL, ud);
}

static void
on_back_clicked(GtkButton *b, gpointer ud)
{
    (void)b;
    NsProcView *v = current_view(ud);
    if (v)
        ns_proc_view_back(v);
}

static void
on_forward_clicked(GtkButton *b, gpointer ud)
{
    (void)b;
    NsProcView *v = current_view(ud);
    if (v)
        ns_proc_view_forward(v);
}

static void
on_reload_clicked(GtkButton *b, gpointer ud)
{
    (void)b;
    ProcWindow *pw = ud;
    NsProcView *v = current_view(pw);
    if (!v)
        return;
    if (pw->loading)
        ns_proc_view_stop(v);
    else
        ns_proc_view_reload(v);
}

static void
load_home_page(NsProcView *v)
{
    ns_config_lock();
    ns_config_reload();
    const ns_config *cfg = ns_config_get();
    char *home = normalize_url(cfg && cfg->home_url && *cfg->home_url
                               ? cfg->home_url : "about:start");
    ns_config_unlock();
    ns_proc_view_load(v, home);
    g_free(home);
}

static void
on_home_clicked(GtkButton *b, gpointer ud)
{
    (void)b;
    NsProcView *v = current_view(ud);
    if (v)
        load_home_page(v);
}

static void
visit_website(ProcWindow *pw)
{
    NsProcView *v = current_view(pw);
    if (v)
        ns_proc_view_load(v, "https://nordstjernen.org");
}

static void
act_website(GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
    (void)action; (void)parameter;
    visit_website(user_data);
}

static void
on_logo_clicked(GtkButton *b, gpointer ud)
{
    (void)b;
    visit_website(ud);
}

static void
on_site_permission_selected(GObject *dropdown, GParamSpec *pspec, gpointer ud)
{
    (void)pspec; (void)ud;
    const char *origin = g_object_get_data(dropdown, "ns-perm-origin");
    ns_perm_kind kind =
        GPOINTER_TO_INT(g_object_get_data(dropdown, "ns-perm-kind"));
    guint sel = gtk_drop_down_get_selected(GTK_DROP_DOWN(dropdown));
    ns_perm_state state = sel == 1 ? NS_PERM_ALLOW
                        : sel == 2 ? NS_PERM_DENY : NS_PERM_ASK;
    if (g_object_get_data(dropdown, "ns-perm-private"))
        ns_perm_set_for_session(origin, kind, state);
    else
        ns_perm_set(origin, kind, state);
}

static void
site_permission_row(GtkWidget *grid, int row, const char *origin,
                    gboolean private_tab, ns_perm_kind kind,
                    const char *label)
{
    GtkWidget *name = gtk_label_new(label);
    gtk_widget_set_halign(name, GTK_ALIGN_START);
    gtk_widget_set_hexpand(name, TRUE);
    const char *choices[] = {
        ns_i18n("Ask"), ns_i18n("Allow"), ns_i18n("Block"), NULL
    };
    GtkWidget *dd = gtk_drop_down_new_from_strings(choices);
    ns_perm_state st = ns_perm_get(origin, kind);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(dd),
                               st == NS_PERM_ALLOW ? 1
                               : st == NS_PERM_DENY ? 2 : 0);
    g_object_set_data_full(G_OBJECT(dd), "ns-perm-origin", g_strdup(origin),
                           g_free);
    g_object_set_data(G_OBJECT(dd), "ns-perm-kind", GINT_TO_POINTER(kind));
    g_object_set_data(G_OBJECT(dd), "ns-perm-private",
                      GINT_TO_POINTER(private_tab));
    g_signal_connect(dd, "notify::selected",
                     G_CALLBACK(on_site_permission_selected), NULL);
    set_accessible_label(dd, label);
    gtk_grid_attach(GTK_GRID(grid), name, 0, row, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), dd, 1, row, 1, 1);
}

static void on_popover_closed_unparent(GtkPopover *pop, gpointer user_data);

static void
show_site_permissions(ProcWindow *pw)
{
    NsProcView *v = current_view(pw);
    const char *url = v ? ns_proc_view_url(v) : NULL;
    char *origin = url ? ns_proc_url_origin(url) : NULL;
    if (!origin || !strstr(origin, "://")) {
        g_free(origin);
        return;
    }
    GtkWidget *box = panel_box_new(10);
    GtkWidget *title = gtk_label_new(ns_i18n("Site permissions"));
    gtk_widget_add_css_class(title, "heading");
    gtk_widget_set_halign(title, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(box), title);
    GtkWidget *who = gtk_label_new(origin);
    gtk_widget_add_css_class(who, "dim-label");
    gtk_widget_set_halign(who, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(box), who);
    GtkWidget *grid = gtk_grid_new();
    gtk_widget_set_margin_top(grid, 8);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 6);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 24);
    for (int k = 0; k < NS_CAP_COUNT; k++)
        site_permission_row(grid, k, origin, ns_proc_view_is_private(v),
                            (ns_perm_kind)k,
                            ns_i18n(ns_capability_info_get((ns_perm_kind)k)->label));
    gtk_box_append(GTK_BOX(box), grid);
    g_free(origin);

    GtkWidget *pop = gtk_popover_new();
    gtk_popover_set_child(GTK_POPOVER(pop), box);
    gtk_popover_set_has_arrow(GTK_POPOVER(pop), FALSE);
    gtk_widget_set_parent(pop, pw->address);
    gtk_popover_set_position(GTK_POPOVER(pop), GTK_POS_BOTTOM);
    graphene_rect_t r;
    GdkRectangle at = { 0, 0, 24, 24 };
    if (gtk_widget_compute_bounds(pw->address, pw->address, &r))
        at.height = (int)r.size.height;
    gtk_popover_set_pointing_to(GTK_POPOVER(pop), &at);
    g_signal_connect(pop, "closed", G_CALLBACK(on_popover_closed_unparent), NULL);
    gtk_popover_popup(GTK_POPOVER(pop));
}

static void
on_address_icon_press(GtkEntry *entry, GtkEntryIconPosition pos, gpointer ud)
{
    (void)entry;
    ProcWindow *pw = ud;
    if (pos == GTK_ENTRY_ICON_SECONDARY)
        g_action_group_activate_action(G_ACTION_GROUP(pw->window),
                                       "bookmark-page", NULL);
    else if (pos == GTK_ENTRY_ICON_PRIMARY)
        show_site_permissions(pw);
}

static void
on_downloads_clicked(GtkButton *b, gpointer ud)
{
    (void)b;
    show_downloads_window(ud);
}

static void
on_plugins_clicked(GtkButton *b, gpointer ud)
{
    (void)b;
    NsProcView *v = current_view(ud);
    if (v) ns_proc_view_extension_action(v, "");
}

static void
on_newtab_clicked(GtkButton *b, gpointer ud)
{
    (void)b;
    proc_window_add_tab(ud, "about:start", TRUE);
}

static void
on_switch_page(GtkNotebook *nb, GtkWidget *page, guint num, gpointer ud)
{
    (void)nb;
    (void)num;
    ProcWindow *pw = ud;
    if (pw->element_fullscreen && view_for_page(page) != pw->fullscreen_view)
        pw_leave_element_fullscreen(pw);
    update_active_tab(pw);
    update_chrome(pw);
}

static void
act_back(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a;
    (void)p;
    NsProcView *v = current_view(ud);
    if (v)
        ns_proc_view_back(v);
}

static void
act_forward(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a;
    (void)p;
    NsProcView *v = current_view(ud);
    if (v)
        ns_proc_view_forward(v);
}

static void
act_reload(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a;
    (void)p;
    NsProcView *v = current_view(ud);
    if (v)
        ns_proc_view_reload(v);
}

static void
act_hard_reload(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a;
    (void)p;
    NsProcView *v = current_view(ud);
    if (!v) return;
    ns_proc_view_clear_cache(v);
    ns_proc_view_reload(v);
}

static void
act_find(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a;
    (void)p;
    NsProcView *v = current_view(ud);
    if (v)
        ns_proc_view_find_open(v);
}

static void
act_console(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a;
    (void)p;
    NsProcView *v = current_view(ud);
    if (v)
        ns_proc_view_toggle_console(v);
}

static gboolean
pw_toggle_bookmark(ProcWindow *pw)
{
    NsProcView *v = current_view(pw);
    if (!v || !pw->bookmarks)
        return FALSE;
    const char *url = ns_proc_view_url(v);
    if (!url || !*url)
        return FALSE;
    if (ns_bookmarks_contains(pw->bookmarks, url)) {
        ns_bookmarks_remove(pw->bookmarks, url);
        pw_set_status(pw, ns_i18n("Bookmark removed"));
    } else {
        ns_bookmarks_add(pw->bookmarks, url, ns_proc_view_title(v));
        pw_set_status(pw, ns_i18n("Bookmark added"));
    }
    update_bookmark_indicator(pw);
    return TRUE;
}

static void
act_bookmark_page(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a;
    (void)p;
    pw_toggle_bookmark(ud);
}

static void
act_view_source(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a;
    (void)p;
    NsProcView *v = current_view(ud);
    if (!v) return;
    const char *url = ns_proc_view_url(v);
    if (!url || !*url || g_str_has_prefix(url, "view-source:"))
        return;
    char *src_url = g_strconcat("view-source:", url, NULL);
    ns_proc_view_load(v, src_url);
    g_free(src_url);
}

static void
act_home(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a;
    (void)p;
    NsProcView *v = current_view(ud);
    if (v)
        load_home_page(v);
}

static void
act_new_tab(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a;
    (void)p;
    proc_window_add_tab(ud, "about:start", TRUE);
}

static void
act_new_private_tab(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a;
    (void)p;
    proc_window_add_tab_full(ud, "about:start", TRUE, TRUE);
}

static void
act_close_tab(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a;
    (void)p;
    ProcWindow *pw = ud;
    int idx = gtk_notebook_get_current_page(GTK_NOTEBOOK(pw->notebook));
    if (idx < 0)
        return;
    GtkWidget *page = gtk_notebook_get_nth_page(GTK_NOTEBOOK(pw->notebook), idx);
    proc_window_close_page(pw, page);
}

static void
act_focus_address(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a;
    (void)p;
    ProcWindow *pw = ud;
    gtk_widget_grab_focus(pw->address);
    gtk_editable_select_region(GTK_EDITABLE(pw->address), 0, -1);
}

static void
act_zoom_in(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a;
    (void)p;
    NsProcView *v = current_view(ud);
    if (v)
        ns_proc_view_zoom_in(v);
}

static void
act_zoom_out(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a;
    (void)p;
    NsProcView *v = current_view(ud);
    if (v)
        ns_proc_view_zoom_out(v);
}

static void
act_zoom_reset(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a;
    (void)p;
    NsProcView *v = current_view(ud);
    if (v)
        ns_proc_view_zoom_reset(v);
}

static void
act_step_tab(ProcWindow *pw, int delta)
{
    GtkNotebook *nb = GTK_NOTEBOOK(pw->notebook);
    int n = gtk_notebook_get_n_pages(nb);
    if (n <= 1)
        return;
    int idx = gtk_notebook_get_current_page(nb);
    idx = ((idx + delta) % n + n) % n;
    gtk_notebook_set_current_page(nb, idx);
}

static void
act_next_tab(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a;
    (void)p;
    act_step_tab(ud, 1);
}

static void
act_prev_tab(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a;
    (void)p;
    act_step_tab(ud, -1);
}

static void
act_quit(GSimpleAction *a, GVariant *p, gpointer ud)
{
    (void)a;
    (void)p;
    ProcWindow *pw = ud;
    gtk_window_close(GTK_WINDOW(pw->window));
}

static void act_about(GSimpleAction *action, GVariant *parameter,
                      gpointer user_data);
static void act_settings(GSimpleAction *action, GVariant *parameter,
                         gpointer user_data);
static void act_plugins(GSimpleAction *action, GVariant *parameter,
                        gpointer user_data);
static void act_history(GSimpleAction *action, GVariant *parameter,
                        gpointer user_data);
static void act_print(GSimpleAction *action, GVariant *parameter,
                      gpointer user_data);
static void act_save_pdf(GSimpleAction *action, GVariant *parameter,
                         gpointer user_data);
static void act_save_image(GSimpleAction *action, GVariant *parameter,
                           gpointer user_data);
static void act_fullscreen(GSimpleAction *action, GVariant *parameter,
                           gpointer user_data);
static void on_bookmarks_clicked(GtkButton *button, gpointer user_data);

typedef struct {
    ProcWindow *pw;
    GtkWidget  *list;
    GtkWidget  *dump_win;
    GtkWidget  *dump_view;
    guint       timer;
    GHashTable *cpu_hist;
    gint64      now_us;
    guint       tick;
    int         ncpu;
} NsTaskMgr;

typedef struct {
    double base_cpu;
    gint64 base_us;
    double pct;
    guint  tick;
} NsCpuHist;

static double
task_mgr_cpu_pct(NsTaskMgr *tm, int pid, double cpu_now)
{
    if (pid <= 0 || cpu_now < 0) return -1.0;
    NsCpuHist *h = g_hash_table_lookup(tm->cpu_hist, GINT_TO_POINTER(pid));
    if (!h) {
        h = g_new0(NsCpuHist, 1);
        h->base_cpu = cpu_now;
        h->base_us = tm->now_us;
        h->pct = -1.0;
        h->tick = tm->tick;
        g_hash_table_insert(tm->cpu_hist, GINT_TO_POINTER(pid), h);
        return -1.0;
    }
    if (h->tick == tm->tick) return h->pct;
    double dt = (double)(tm->now_us - h->base_us) / 1e6;
    double pct = -1.0;
    if (dt >= 0.1 && cpu_now >= h->base_cpu) {
        pct = (cpu_now - h->base_cpu) / dt * 100.0;
        double cap = tm->ncpu > 0 ? tm->ncpu * 100.0 : 100.0;
        if (pct > cap) pct = cap;
        if (pct < 0.0) pct = 0.0;
    }
    h->base_cpu = cpu_now;
    h->base_us = tm->now_us;
    h->pct = pct;
    h->tick = tm->tick;
    return pct;
}

static gboolean
task_mgr_hist_stale(gpointer key, gpointer val, gpointer data)
{
    (void)key;
    return ((NsCpuHist *)val)->tick != ((NsTaskMgr *)data)->tick;
}

static GtkWidget *
task_mgr_header_label(const char *text, int width, gfloat xalign, gboolean expand)
{
    GtkWidget *l = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(l), xalign);
    if (width > 0) gtk_label_set_width_chars(GTK_LABEL(l), width);
    if (expand) gtk_widget_set_hexpand(l, TRUE);
    gtk_widget_add_css_class(l, "dim-label");
    return l;
}

static void
task_mgr_add_row(NsTaskMgr *tm, const char *icon_name, const char *name,
                 int pid, const char *state, long rss, NsProcView *v)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_margin_start(box, 10);
    gtk_widget_set_margin_end(box, 10);
    gtk_widget_set_margin_top(box, 5);
    gtk_widget_set_margin_bottom(box, 5);

    GtkWidget *l_title = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_hexpand(l_title, TRUE);
    if (icon_name) {
        GtkWidget *icon = gtk_image_new_from_icon_name(icon_name);
        gtk_box_append(GTK_BOX(l_title), icon);
    }
    GtkWidget *l_name = gtk_label_new(name);
    gtk_label_set_xalign(GTK_LABEL(l_name), 0);
    gtk_label_set_ellipsize(GTK_LABEL(l_name), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(l_name, TRUE);
    gtk_box_append(GTK_BOX(l_title), l_name);

    char pidbuf[24];
    if (pid > 0) g_snprintf(pidbuf, sizeof pidbuf, "%d", pid);
    else         g_strlcpy(pidbuf, "—", sizeof pidbuf);
    GtkWidget *l_pid = gtk_label_new(pidbuf);
    gtk_label_set_width_chars(GTK_LABEL(l_pid), 8);
    gtk_label_set_xalign(GTK_LABEL(l_pid), 1);

    char thrbuf[24];
    int threads = pid > 0 ? ns_rproc_http_proc_threads(pid) : -1;
    if (threads >= 0) g_snprintf(thrbuf, sizeof thrbuf, "%d", threads);
    else              g_strlcpy(thrbuf, "—", sizeof thrbuf);
    GtkWidget *l_thr = gtk_label_new(thrbuf);
    gtk_label_set_width_chars(GTK_LABEL(l_thr), 8);
    gtk_label_set_xalign(GTK_LABEL(l_thr), 1);

    GtkWidget *l_state = gtk_label_new(state);
    gtk_label_set_width_chars(GTK_LABEL(l_state), 11);
    gtk_label_set_xalign(GTK_LABEL(l_state), 0);

    char membuf[24];
    if (rss >= 0) g_snprintf(membuf, sizeof membuf, "%.1f MB", rss / 1024.0);
    else          g_strlcpy(membuf, "—", sizeof membuf);
    GtkWidget *l_mem = gtk_label_new(membuf);
    gtk_label_set_width_chars(GTK_LABEL(l_mem), 10);
    gtk_label_set_xalign(GTK_LABEL(l_mem), 1);

    char timebuf[24];
    double cpu = pid > 0 ? ns_rproc_http_proc_cpu(pid) : -1.0;
    if (cpu < 0)        g_strlcpy(timebuf, "—", sizeof timebuf);
    else if (cpu >= 60) g_snprintf(timebuf, sizeof timebuf, "%d:%04.1f",
                                   (int)cpu / 60, cpu - (int)(cpu / 60) * 60);
    else                g_snprintf(timebuf, sizeof timebuf, "%.1f s", cpu);
    GtkWidget *l_time = gtk_label_new(timebuf);
    gtk_label_set_width_chars(GTK_LABEL(l_time), 9);
    gtk_label_set_xalign(GTK_LABEL(l_time), 1);

    char pctbuf[24];
    double pct = task_mgr_cpu_pct(tm, pid, cpu);
    if (pct < 0) g_strlcpy(pctbuf, "—", sizeof pctbuf);
    else         g_snprintf(pctbuf, sizeof pctbuf, "%.1f %%", pct);
    GtkWidget *l_pct = gtk_label_new(pctbuf);
    gtk_label_set_width_chars(GTK_LABEL(l_pct), 7);
    gtk_label_set_xalign(GTK_LABEL(l_pct), 1);

    gtk_box_append(GTK_BOX(box), l_title);
    gtk_box_append(GTK_BOX(box), l_pid);
    gtk_box_append(GTK_BOX(box), l_thr);
    gtk_box_append(GTK_BOX(box), l_state);
    gtk_box_append(GTK_BOX(box), l_mem);
    gtk_box_append(GTK_BOX(box), l_pct);
    gtk_box_append(GTK_BOX(box), l_time);

    GtkWidget *row = gtk_list_box_row_new();
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    if (v) g_object_set_data(G_OBJECT(row), "ns-view", v);
    g_object_set_data(G_OBJECT(row), "ns-pid", GINT_TO_POINTER(pid));
    g_object_set_data_full(G_OBJECT(row), "ns-name", g_strdup(name), g_free);
    gtk_list_box_append(GTK_LIST_BOX(tm->list), row);
}

static void
task_mgr_refresh(NsTaskMgr *tm)
{
    tm->tick++;
    tm->now_us = g_get_monotonic_time();

    GtkListBoxRow *sel = gtk_list_box_get_selected_row(GTK_LIST_BOX(tm->list));
    int selected_pid = sel
        ? GPOINTER_TO_INT(g_object_get_data(G_OBJECT(sel), "ns-pid")) : 0;

    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(tm->list)))
        gtk_list_box_remove(GTK_LIST_BOX(tm->list), child);

    {
        int gpid = ns_rproc_self_pid();
        char gstate[32] = "";
        long grss = -1;
        ns_rproc_http_proc_info(gpid, gstate, sizeof gstate, &grss);
        char *gname = g_strdup_printf("%s (GTK frontend)",
                                      ns_i18n("Nordstjernen Web Browser"));
        task_mgr_add_row(tm, "web-browser-symbolic", gname, gpid, gstate,
                         grss, NULL);
        g_free(gname);
    }

    int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(tm->pw->notebook));
    for (int i = 0; i < n; i++) {
        NsProcView *v = view_for_page(
            gtk_notebook_get_nth_page(GTK_NOTEBOOK(tm->pw->notebook), i));
        if (!v) continue;

        int pid = ns_proc_view_renderer_pid(v);
        char state[32] = "starting";
        long rss = -1;
        if (pid > 0)
            ns_rproc_http_proc_info(pid, state, sizeof state, &rss);

        const char *title = ns_proc_view_title(v);
        const char *url = ns_proc_view_url(v);
        const char *tab = (title && *title) ? title
                        : (url && *url)     ? url : ns_i18n("New Tab");
        char *name = g_strdup_printf("HTML renderer  —  %s", tab);

        task_mgr_add_row(tm, "text-x-generic-symbolic", name, pid, state,
                         rss, v);
        g_free(name);

        int apid = ns_proc_view_audio_pid(v);
        if (apid > 0) {
            char astate[32] = "";
            long arss = -1;
            ns_rproc_http_proc_info(apid, astate, sizeof astate, &arss);
            char *aname = g_strdup("   ⤷ Audio playback");
            task_mgr_add_row(tm, "audio-volume-high-symbolic", aname, apid,
                             astate, arss, v);
            g_free(aname);
        }

        int ppid = ns_proc_view_parked_pid(v);
        char *psite = ppid > 0 ? ns_proc_view_parked_site(v) : NULL;
        if (psite) {
            char pstate[32] = "";
            long prss = -1;
            ns_rproc_http_proc_info(ppid, pstate, sizeof pstate, &prss);
            char *pname = g_strdup_printf("   ⤷ Previous site  —  %s",
                                          psite);
            task_mgr_add_row(tm, "text-x-generic-symbolic", pname, ppid,
                             pstate, prss, v);
            g_free(pname);
            g_free(psite);
        }
    }

    if (selected_pid > 0) {
        for (GtkWidget *r = gtk_widget_get_first_child(tm->list);
             r; r = gtk_widget_get_next_sibling(r)) {
            if (GPOINTER_TO_INT(g_object_get_data(G_OBJECT(r), "ns-pid"))
                    == selected_pid) {
                gtk_list_box_select_row(GTK_LIST_BOX(tm->list),
                                        GTK_LIST_BOX_ROW(r));
                break;
            }
        }
    }

    g_hash_table_foreach_remove(tm->cpu_hist, task_mgr_hist_stale, tm);
}

static gboolean
task_mgr_tick(gpointer data)
{
    task_mgr_refresh(data);
    return G_SOURCE_CONTINUE;
}

static gboolean
task_mgr_view_open(NsTaskMgr *tm, NsProcView *v)
{
    GtkNotebook *nb = GTK_NOTEBOOK(tm->pw->notebook);
    int n = gtk_notebook_get_n_pages(nb);
    for (int i = 0; i < n; i++)
        if (view_for_page(gtk_notebook_get_nth_page(nb, i)) == v)
            return TRUE;
    return FALSE;
}

static void
task_mgr_end_task(GtkButton *button, gpointer data)
{
    (void)button;
    NsTaskMgr *tm = data;
    GtkListBoxRow *row = gtk_list_box_get_selected_row(GTK_LIST_BOX(tm->list));
    NsProcView *v = row ? g_object_get_data(G_OBJECT(row), "ns-view") : NULL;
    int pid = row ? GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "ns-pid"))
                  : 0;
    if (v && task_mgr_view_open(tm, v)) {
        if (pid > 0 && pid == ns_proc_view_audio_pid(v))
            ns_proc_view_stop_audio(v);
        else if (pid > 0 && pid == ns_proc_view_parked_pid(v))
            ns_proc_view_drop_parked(v);
        else
            ns_proc_view_end_task(v);
    }
    task_mgr_refresh(tm);
}

static void
task_mgr_refresh_clicked(GtkButton *button, gpointer data)
{
    (void)button;
    task_mgr_refresh(data);
}

static void
task_mgr_dump_win_destroyed(GtkWidget *win, gpointer data)
{
    (void)win;
    NsTaskMgr *tm = data;
    tm->dump_win = NULL;
    tm->dump_view = NULL;
}

static void
task_mgr_show_dump(NsTaskMgr *tm, const char *text)
{
    if (!tm->dump_win) {
        GtkWidget *win = gtk_window_new();
        gtk_window_set_title(GTK_WINDOW(win), "Thread dump");
        gtk_window_set_transient_for(GTK_WINDOW(win),
                                     GTK_WINDOW(tm->pw->window));
        gtk_window_set_default_size(GTK_WINDOW(win), ns_ui_px(680), ns_ui_px(480));

        GtkWidget *scroll = gtk_scrolled_window_new();
        gtk_widget_set_vexpand(scroll, TRUE);
        GtkWidget *view = gtk_text_view_new();
        gtk_text_view_set_editable(GTK_TEXT_VIEW(view), FALSE);
        gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(view), FALSE);
        gtk_text_view_set_monospace(GTK_TEXT_VIEW(view), TRUE);
        gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view), GTK_WRAP_NONE);
        gtk_widget_set_margin_start(view, 8);
        gtk_widget_set_margin_end(view, 8);
        gtk_widget_set_margin_top(view, 8);
        gtk_widget_set_margin_bottom(view, 8);
        gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), view);
        gtk_window_set_child(GTK_WINDOW(win), scroll);

        tm->dump_win = win;
        tm->dump_view = view;
        g_signal_connect(win, "destroy",
                         G_CALLBACK(task_mgr_dump_win_destroyed), tm);
    }

    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(tm->dump_view));
    char *valid = g_utf8_make_valid(text, -1);
    gtk_text_buffer_set_text(buf, valid, -1);
    g_free(valid);
    gtk_window_present(GTK_WINDOW(tm->dump_win));
}

static void
task_mgr_thread_dump(GtkButton *button, gpointer data)
{
    (void)button;
    NsTaskMgr *tm = data;
    GString *out = g_string_new(NULL);
    int dumped = 0;
    for (GtkWidget *r = gtk_widget_get_first_child(tm->list);
         r; r = gtk_widget_get_next_sibling(r)) {
        int pid = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(r), "ns-pid"));
        if (pid <= 0) continue;
        const char *nm = g_object_get_data(G_OBJECT(r), "ns-name");
        char *text = ns_thread_dump_text(pid, nm ? nm : "process");
        if (!text) continue;
        fputs(text, stderr);
        if (dumped) g_string_append_c(out, '\n');
        g_string_append(out, text);
        free(text);
        dumped++;
    }
    fflush(stderr);
    if (!dumped)
        g_string_append(out, "No processes to dump.");
    task_mgr_show_dump(tm, out->str);
    g_string_free(out, TRUE);
}

static void
task_mgr_destroyed(GtkWidget *win, gpointer data)
{
    (void)win;
    NsTaskMgr *tm = data;
    if (tm->timer) g_source_remove(tm->timer);
    if (tm->cpu_hist) g_hash_table_destroy(tm->cpu_hist);
    if (tm->dump_win) gtk_window_destroy(GTK_WINDOW(tm->dump_win));
    if (tm->pw->task_mgr_win) tm->pw->task_mgr_win = NULL;
    g_free(tm);
}

static void
act_downloads(GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
    (void)action; (void)parameter;
    show_downloads_window((ProcWindow *)user_data);
}

static void
act_task_manager(GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
    (void)action; (void)parameter;
    ProcWindow *pw = user_data;
    if (pw->task_mgr_win) {
        gtk_window_present(GTK_WINDOW(pw->task_mgr_win));
        return;
    }

    GtkWidget *win = gtk_window_new();
    char *tm_title = g_strdup_printf("%s — %s", ns_i18n("Task Manager"),
                                     ns_i18n("Nordstjernen Web Browser"));
    gtk_window_set_title(GTK_WINDOW(win), tm_title);
    g_free(tm_title);
    gtk_window_set_transient_for(GTK_WINDOW(win), GTK_WINDOW(pw->window));
    gtk_window_set_destroy_with_parent(GTK_WINDOW(win), TRUE);
    gtk_window_set_default_size(GTK_WINDOW(win), ns_ui_px(720), ns_ui_px(380));

    NsTaskMgr *tm = g_new0(NsTaskMgr, 1);
    tm->pw = pw;
    tm->cpu_hist = g_hash_table_new_full(g_direct_hash, g_direct_equal,
                                         NULL, g_free);
    tm->ncpu = (int)g_get_num_processors();

    GtkWidget *vbox = panel_box_new(12);
    gtk_widget_add_css_class(win, "ns-panel");

    GtkWidget *hdr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_margin_start(hdr, 15);
    gtk_widget_set_margin_end(hdr, 15);
    gtk_widget_set_margin_bottom(hdr, 4);
    gtk_box_append(GTK_BOX(hdr), task_mgr_header_label("Task", 0, 0, TRUE));
    gtk_box_append(GTK_BOX(hdr), task_mgr_header_label("Process ID", 8, 1, FALSE));
    gtk_box_append(GTK_BOX(hdr), task_mgr_header_label("Threads", 8, 1, FALSE));
    gtk_box_append(GTK_BOX(hdr), task_mgr_header_label("State", 11, 0, FALSE));
    gtk_box_append(GTK_BOX(hdr), task_mgr_header_label("Memory", 10, 1, FALSE));
    gtk_box_append(GTK_BOX(hdr), task_mgr_header_label("CPU %", 7, 1, FALSE));
    gtk_box_append(GTK_BOX(hdr), task_mgr_header_label("CPU time", 9, 1, FALSE));

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    tm->list = gtk_list_box_new();
    gtk_widget_set_valign(tm->list, GTK_ALIGN_START);
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(tm->list), GTK_SELECTION_SINGLE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), tm->list);

    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_top(bar, 10);
    GtkWidget *spacer = gtk_label_new("");
    gtk_widget_set_hexpand(spacer, TRUE);
    GtkWidget *dump_btn = gtk_button_new_with_label("Thread dump");
    g_signal_connect(dump_btn, "clicked",
                     G_CALLBACK(task_mgr_thread_dump), tm);
    GtkWidget *refresh_btn = gtk_button_new_with_label("Refresh");
    g_signal_connect(refresh_btn, "clicked",
                     G_CALLBACK(task_mgr_refresh_clicked), tm);
    GtkWidget *end_btn = gtk_button_new_with_label("End task");
    gtk_widget_add_css_class(end_btn, "destructive-action");
    g_signal_connect(end_btn, "clicked", G_CALLBACK(task_mgr_end_task), tm);
    gtk_box_append(GTK_BOX(bar), spacer);
    gtk_box_append(GTK_BOX(bar), dump_btn);
    gtk_box_append(GTK_BOX(bar), refresh_btn);
    gtk_box_append(GTK_BOX(bar), end_btn);

    gtk_box_append(GTK_BOX(vbox), hdr);
    gtk_box_append(GTK_BOX(vbox), scroll);
    gtk_box_append(GTK_BOX(vbox), bar);
    gtk_window_set_child(GTK_WINDOW(win), vbox);

    pw->task_mgr_win = win;
    g_signal_connect(win, "destroy", G_CALLBACK(task_mgr_destroyed), tm);

    task_mgr_refresh(tm);
    tm->timer = g_timeout_add(1500, task_mgr_tick, tm);
    gtk_window_present(GTK_WINDOW(win));
}

static void
install_action(ProcWindow *pw, const char *name, GCallback cb,
               const char *const *accels)
{
    GSimpleAction *act = g_simple_action_new(name, NULL);
    g_signal_connect(act, "activate", cb, pw);
    g_action_map_add_action(G_ACTION_MAP(pw->window), G_ACTION(act));
    g_object_unref(act);
    if (accels) {
        char *full = g_strconcat("win.", name, NULL);
        gtk_application_set_accels_for_action(pw->app, full, accels);
        g_free(full);
    }
}

static void
install_shortcuts(ProcWindow *pw)
{
    install_action(pw, "back", G_CALLBACK(act_back),
                   (const char *[]){ "<Alt>Left", NULL });
    install_action(pw, "forward", G_CALLBACK(act_forward),
                   (const char *[]){ "<Alt>Right", NULL });
    install_action(pw, "reload", G_CALLBACK(act_reload),
                   (const char *[]){ "<Ctrl>r", "F5", NULL });
    install_action(pw, "hard-reload", G_CALLBACK(act_hard_reload),
                   (const char *[]){ "<Ctrl><Shift>r", "<Ctrl>F5", NULL });
    install_action(pw, "find", G_CALLBACK(act_find),
                   (const char *[]){ "<Ctrl>f", NULL });
    install_action(pw, "console", G_CALLBACK(act_console),
                   (const char *[]){ "<Ctrl><Shift>j", "F12", NULL });
    install_action(pw, "view-source", G_CALLBACK(act_view_source),
                   (const char *[]){ "<Ctrl>u", NULL });
    install_action(pw, "bookmark-page", G_CALLBACK(act_bookmark_page),
                   (const char *[]){ "<Ctrl>d", NULL });
    install_action(pw, "home", G_CALLBACK(act_home),
                   (const char *[]){ "<Alt>Home", NULL });
    install_action(pw, "new-tab", G_CALLBACK(act_new_tab),
                   (const char *[]){ "<Ctrl>t", NULL });
    install_action(pw, "new-private-tab", G_CALLBACK(act_new_private_tab),
                   (const char *[]){ "<Ctrl><Alt>p", NULL });
    install_action(pw, "close-tab", G_CALLBACK(act_close_tab),
                   (const char *[]){ "<Ctrl>w", NULL });
    install_action(pw, "focus-address", G_CALLBACK(act_focus_address),
                   (const char *[]){ "<Ctrl>l", NULL });
    install_action(pw, "zoom-in", G_CALLBACK(act_zoom_in),
                   (const char *[]){ "<Ctrl>plus", "<Ctrl>equal",
                                     "<Ctrl>KP_Add", NULL });
    install_action(pw, "zoom-out", G_CALLBACK(act_zoom_out),
                   (const char *[]){ "<Ctrl>minus", "<Ctrl>KP_Subtract",
                                     NULL });
    install_action(pw, "zoom-reset", G_CALLBACK(act_zoom_reset),
                   (const char *[]){ "<Ctrl>0", "<Ctrl>KP_0", NULL });
    install_action(pw, "next-tab", G_CALLBACK(act_next_tab),
                   (const char *[]){ "<Ctrl>Page_Down", "<Ctrl>Tab", NULL });
    install_action(pw, "prev-tab", G_CALLBACK(act_prev_tab),
                   (const char *[]){ "<Ctrl>Page_Up", "<Ctrl><Shift>Tab",
                                     NULL });
    install_action(pw, "task-manager", G_CALLBACK(act_task_manager),
                   (const char *[]){ "<Shift>Escape", NULL });
    install_action(pw, "downloads", G_CALLBACK(act_downloads),
                   (const char *[]){ "<Ctrl>j", NULL });
    install_action(pw, "about", G_CALLBACK(act_about), NULL);
    install_action(pw, "website", G_CALLBACK(act_website), NULL);
    install_action(pw, "history", G_CALLBACK(act_history),
                   (const char *[]){ "<Ctrl>h", NULL });
    install_action(pw, "print", G_CALLBACK(act_print),
                   (const char *[]){ "<Ctrl>p", NULL });
    install_action(pw, "save-pdf", G_CALLBACK(act_save_pdf), NULL);
    install_action(pw, "save-image", G_CALLBACK(act_save_image), NULL);
    install_action(pw, "fullscreen", G_CALLBACK(act_fullscreen), NULL);
    install_action(pw, "settings", G_CALLBACK(act_settings),
                   (const char *[]){ "<Ctrl>comma", NULL });
    if (ns_agent_enabled())
        install_action(pw, "agent", G_CALLBACK(act_agent),
                       (const char *[]){ "<Ctrl><Shift>a", NULL });
    install_action(pw, "plugins", G_CALLBACK(act_plugins), NULL);
    install_action(pw, "quit", G_CALLBACK(act_quit),
                   (const char *[]){ "<Ctrl>q", NULL });

    if (ns_proc_single_tab()) {
        GAction *nt = g_action_map_lookup_action(G_ACTION_MAP(pw->window),
                                                 "new-tab");
        if (nt) g_simple_action_set_enabled(G_SIMPLE_ACTION(nt), FALSE);
        GAction *npt = g_action_map_lookup_action(G_ACTION_MAP(pw->window),
                                                  "new-private-tab");
        if (npt) g_simple_action_set_enabled(G_SIMPLE_ACTION(npt), FALSE);
    }
}

static gboolean
on_window_key_pressed(GtkEventControllerKey *controller, guint keyval,
                      guint keycode, GdkModifierType state, gpointer user_data)
{
    (void)controller;
    (void)keycode;
    (void)state;
    ProcWindow *pw = user_data;
    GtkWindow *win = GTK_WINDOW(pw->window);
    if (pw->element_fullscreen &&
        (keyval == GDK_KEY_F11 || keyval == GDK_KEY_Escape)) {
        pw_leave_element_fullscreen(pw);
        return TRUE;
    }
    if (keyval == GDK_KEY_F11) {
        if (gtk_window_is_fullscreen(win)) {
            gtk_window_unfullscreen(win);
            gtk_window_maximize(win);
        } else {
            gtk_window_fullscreen(win);
        }
        return TRUE;
    }
    if (keyval == GDK_KEY_Escape && gtk_window_is_fullscreen(win)) {
        gtk_window_unfullscreen(win);
        gtk_window_maximize(win);
        return TRUE;
    }
    return FALSE;
}

static void
menu_append_accel(GMenu *menu, const char *label, const char *action,
                  const char *accel)
{
    GMenuItem *item = g_menu_item_new(label, action);
    if (accel)
        g_menu_item_set_attribute(item, "accel", "s", accel);
    g_menu_append_item(menu, item);
    g_object_unref(item);
}

static GtkWidget *
sidebar_new(ProcWindow *pw)
{
    GtkWidget *sidebar = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(sidebar, "ns-sidebar");
    gtk_widget_set_size_request(sidebar, ns_ui_px(NS_SIDEBAR_WIDTH), -1);
    gtk_widget_set_hexpand(sidebar, FALSE);
    gtk_widget_set_visible(sidebar, FALSE);
    pw->sidebar_tabs = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(pw->sidebar_tabs),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(pw->sidebar_tabs, TRUE);
    gtk_box_append(GTK_BOX(sidebar), pw->sidebar_tabs);
    GtkWidget *brand = gtk_label_new(ns_brand_versioned());
    gtk_label_set_ellipsize(GTK_LABEL(brand), PANGO_ELLIPSIZE_END);
    gtk_label_set_xalign(GTK_LABEL(brand), 0.0);
    gtk_widget_add_css_class(brand, "ns-brand-title");
    gtk_box_append(GTK_BOX(sidebar), brand);
    return sidebar;
}

static void
pw_place_tabs(ProcWindow *pw)
{
    const ns_config *cfg = ns_config_get();
    gboolean side = cfg && cfg->vertical_tabs && !g_chromeless &&
                    !gtk_window_is_fullscreen(GTK_WINDOW(pw->window));
    if (pw->side_tabs == side)
        return;
    pw->side_tabs = side;
    GtkScrolledWindow *sidebar_tabs = GTK_SCROLLED_WINDOW(pw->sidebar_tabs);
    g_object_ref(pw->tabstrip);
    g_object_ref(pw->toolbar);
    if (side) {
        gtk_box_remove(GTK_BOX(pw->body), pw->toolbar);
        ns_title_row_set_content(pw->title_row, pw->toolbar);
        gtk_scrolled_window_set_child(sidebar_tabs, pw->tabstrip);
    } else {
        gtk_scrolled_window_set_child(sidebar_tabs, NULL);
        ns_title_row_set_content(pw->title_row, pw->tabstrip);
        gtk_box_prepend(GTK_BOX(pw->body), pw->toolbar);
    }
    g_object_unref(pw->toolbar);
    g_object_unref(pw->tabstrip);
    gtk_orientable_set_orientation(GTK_ORIENTABLE(pw->body),
                                   side ? GTK_ORIENTATION_HORIZONTAL
                                        : GTK_ORIENTATION_VERTICAL);
    gtk_orientable_set_orientation(GTK_ORIENTABLE(pw->tabstrip),
                                   side ? GTK_ORIENTATION_VERTICAL
                                        : GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_layout_manager(
        pw->tabbox, side ? gtk_box_layout_new(GTK_ORIENTATION_VERTICAL)
                         : tabbox_layout_new());
    gtk_scrolled_window_set_policy(
        GTK_SCROLLED_WINDOW(pw->tabscroll),
        side ? GTK_POLICY_NEVER : GTK_POLICY_EXTERNAL, GTK_POLICY_NEVER);
    toggle_css_class(pw->window, "ns-side-tabs", side);
    gtk_widget_set_visible(pw->newtab_label, side);
    gtk_widget_set_hexpand(gtk_widget_get_prev_sibling(pw->newtab_label),
                           !side);
    gtk_widget_set_visible(pw->sidebar, side);
}

static void
place_tabs_in_every_window(void)
{
    for (GList *l = g_procapp ? gtk_application_get_windows(g_procapp) : NULL;
         l; l = l->next) {
        ProcWindow *pw = g_object_get_data(G_OBJECT(l->data), "ns-procwindow");
        if (pw)
            pw_place_tabs(pw);
    }
}

static void
pw_apply_remote_status(ProcWindow *pw)
{
    if (!pw->remote_badge)
        return;
    if (!g_remote_status) {
        gtk_widget_set_visible(pw->remote_badge, FALSE);
        return;
    }
    char *text = *g_remote_status
        ? g_strdup_printf("%s %s", ns_i18n("Controlled by"), g_remote_status)
        : g_strdup(ns_i18n("Remote control"));
    gtk_button_set_label(GTK_BUTTON(pw->remote_badge), text);
    set_accessible_label(pw->remote_badge, text);
    g_free(text);
    gtk_widget_set_visible(pw->remote_badge, TRUE);
}

static void
on_remote_badge_clicked(GtkButton *b, gpointer ud)
{
    (void)b;
    ProcWindow *pw = ud;
    ns_remote_control_stop();
    pw_set_status(pw, ns_i18n("Remote control stopped"));
}

static ProcWindow *
proc_window_new(GtkApplication *app)
{
    ProcWindow *pw = g_new0(ProcWindow, 1);
    pw->app = app;
    pw->bookmarks = ns_bookmarks_load();
    ns_plugins_ensure_root();
    pw->window = gtk_application_window_new(app);
    g_object_set_data_full(G_OBJECT(pw->window), "ns-procwindow", pw,
                           (GDestroyNotify)procwindow_free);
    gtk_window_set_title(GTK_WINDOW(pw->window), ns_brand_versioned());
    if (g_initial_win_w > 0 && g_initial_win_h > 0) {
        gtk_window_set_default_size(GTK_WINDOW(pw->window),
                                    g_initial_win_w, g_initial_win_h);
    } else {
        gtk_window_set_default_size(GTK_WINDOW(pw->window),
                                    ns_ui_px(1024), ns_ui_px(768));
        gtk_window_maximize(GTK_WINDOW(pw->window));
    }

    GtkEventController *winkeys = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(winkeys, GTK_PHASE_CAPTURE);
    g_signal_connect(winkeys, "key-pressed",
                     G_CALLBACK(on_window_key_pressed), pw);
    gtk_widget_add_controller(pw->window, winkeys);

    pw->header = gtk_header_bar_new();
    gtk_header_bar_set_show_title_buttons(GTK_HEADER_BAR(pw->header), FALSE);
    pw->tabstrip = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_add_css_class(pw->tabstrip, "ns-tabstrip");
    pw->tabbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_layout_manager(pw->tabbox, tabbox_layout_new());
    pw->tabscroll = tabscroll_new(pw);
    gtk_box_append(GTK_BOX(pw->tabstrip), pw->tabscroll);
    pw->newtab_btn = gtk_button_new();
    gtk_button_set_has_frame(GTK_BUTTON(pw->newtab_btn), FALSE);
    GtkWidget *newtab_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *newtab_icon = ns_icon_image_new("nordstjernen-new-tab-symbolic");
    gtk_widget_set_hexpand(newtab_icon, TRUE);
    pw->newtab_label = gtk_label_new(ns_i18n("New Tab"));
    gtk_label_set_ellipsize(GTK_LABEL(pw->newtab_label), PANGO_ELLIPSIZE_END);
    gtk_label_set_xalign(GTK_LABEL(pw->newtab_label), 0.0);
    gtk_widget_set_hexpand(pw->newtab_label, TRUE);
    gtk_widget_set_visible(pw->newtab_label, FALSE);
    gtk_box_append(GTK_BOX(newtab_box), newtab_icon);
    gtk_box_append(GTK_BOX(newtab_box), pw->newtab_label);
    gtk_button_set_child(GTK_BUTTON(pw->newtab_btn), newtab_box);
    gtk_widget_add_css_class(pw->newtab_btn, "ns-newtab");
    gtk_widget_set_tooltip_text(pw->newtab_btn, ns_i18n("New Tab"));
    set_accessible_label(pw->newtab_btn, ns_i18n("New Tab"));
    g_signal_connect(pw->newtab_btn, "clicked",
                     G_CALLBACK(on_newtab_clicked), pw);
    gtk_box_append(GTK_BOX(pw->tabstrip), pw->newtab_btn);
    if (ns_proc_single_tab())
        gtk_widget_set_visible(pw->newtab_btn, FALSE);
    pw->title_row = ns_title_row_new(pw->tabstrip);
    gtk_header_bar_set_title_widget(GTK_HEADER_BAR(pw->header),
                                    pw->title_row);
    gtk_window_set_titlebar(GTK_WINDOW(pw->window), pw->header);

    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    pw->body = vbox;
    pw->sidebar = sidebar_new(pw);

    pw->toolbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_add_css_class(pw->toolbar, "ns-toolbar");
    gtk_widget_set_hexpand(pw->toolbar, TRUE);

    pw->back = toolbar_button("nordstjernen-back-symbolic",
                              ns_i18n("Back"),
                              G_CALLBACK(on_back_clicked), pw);
    pw->forward = toolbar_button("nordstjernen-forward-symbolic",
                                 ns_i18n("Forward"),
                                 G_CALLBACK(on_forward_clicked), pw);
    pw->reload = toolbar_button("nordstjernen-reload-symbolic",
                                ns_i18n("Reload"),
                                G_CALLBACK(on_reload_clicked), pw);
    GtkWidget *home = toolbar_button("nordstjernen-home-symbolic",
                                     ns_i18n("Home"),
                                     G_CALLBACK(on_home_clicked), pw);
    GtkWidget *downloads = toolbar_button("nordstjernen-downloads-symbolic",
                                          ns_i18n("Downloads"),
                                          G_CALLBACK(on_downloads_clicked), pw);
    pw->plugins_button = toolbar_button("nordstjernen-plugin-symbolic",
                                        ns_i18n("Plug-ins"),
                                        G_CALLBACK(on_plugins_clicked), pw);
    gtk_widget_set_visible(pw->plugins_button, ns_plugins_any_enabled());

    pw->address = gtk_entry_new();
    gtk_widget_set_hexpand(pw->address, TRUE);
    gtk_widget_set_valign(pw->address, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(pw->address, "ns-address");
    ns_icon_entry_set(GTK_ENTRY(pw->address), GTK_ENTRY_ICON_PRIMARY,
                      "nordstjernen-globe-symbolic");
    gtk_entry_set_icon_tooltip_text(GTK_ENTRY(pw->address),
                                    GTK_ENTRY_ICON_PRIMARY,
                                    ns_i18n("Search or enter an address"));
    update_address_placeholder(pw);
    set_accessible_label(pw->address, ns_i18n("Search or enter an address"));
    g_signal_connect(pw->address, "activate",
                     G_CALLBACK(on_address_activate), pw);
    g_signal_connect(pw->address, "icon-press",
                     G_CALLBACK(on_address_icon_press), pw);
    pw->address_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(pw->address_box, "ns-address-box");
    gtk_widget_set_hexpand(pw->address_box, TRUE);
    gtk_widget_set_valign(pw->address_box, GTK_ALIGN_CENTER);
    pw->security_chip = gtk_button_new();
    gtk_button_set_has_frame(GTK_BUTTON(pw->security_chip), FALSE);
    gtk_widget_add_css_class(pw->security_chip, "ns-security-chip");
    gtk_widget_set_valign(pw->security_chip, GTK_ALIGN_CENTER);
    GtkWidget *chip_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    pw->security_chip_icon = ns_icon_image_new("nordstjernen-warning-symbolic");
    gtk_image_set_pixel_size(GTK_IMAGE(pw->security_chip_icon), ns_ui_px(14));
    pw->security_chip_label = gtk_label_new(NULL);
    gtk_box_append(GTK_BOX(chip_box), pw->security_chip_icon);
    gtk_box_append(GTK_BOX(chip_box), pw->security_chip_label);
    gtk_button_set_child(GTK_BUTTON(pw->security_chip), chip_box);
    gtk_widget_set_visible(pw->security_chip, FALSE);
    g_signal_connect_swapped(pw->security_chip, "clicked",
                             G_CALLBACK(show_site_permissions), pw);
    pw->agent_chip = gtk_button_new();
    GtkWidget *chip_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    GtkWidget *chip_dot = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(chip_dot, "ns-agent-chip-dot");
    gtk_widget_set_valign(chip_dot, GTK_ALIGN_CENTER);
    pw->agent_chip_label = gtk_label_new("");
    gtk_box_append(GTK_BOX(chip_row), chip_dot);
    gtk_box_append(GTK_BOX(chip_row), pw->agent_chip_label);
    gtk_button_set_child(GTK_BUTTON(pw->agent_chip), chip_row);
    gtk_button_set_has_frame(GTK_BUTTON(pw->agent_chip), FALSE);
    gtk_widget_add_css_class(pw->agent_chip, "ns-agent-chip");
    gtk_widget_set_valign(pw->agent_chip, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(pw->agent_chip, ns_i18n("Show the agent"));
    gtk_widget_set_visible(pw->agent_chip, FALSE);
    g_signal_connect(pw->agent_chip, "clicked",
                     G_CALLBACK(on_agent_chip_clicked), pw);
    gtk_box_append(GTK_BOX(pw->address_box), pw->agent_chip);
    gtk_box_append(GTK_BOX(pw->address_box), pw->security_chip);
    gtk_box_append(GTK_BOX(pw->address_box), pw->address);
    GtkEventController *addr_focus = gtk_event_controller_focus_new();
    g_signal_connect(addr_focus, "enter",
                     G_CALLBACK(on_address_focus_enter), pw);
    g_signal_connect(addr_focus, "leave",
                     G_CALLBACK(on_address_focus_leave), pw);
    gtk_widget_add_controller(pw->address, addr_focus);
    GtkGesture *addr_click = gtk_gesture_click_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(addr_click),
                                               GTK_PHASE_CAPTURE);
    g_signal_connect(addr_click, "pressed",
                     G_CALLBACK(on_address_click_pressed), pw);
    g_signal_connect(addr_click, "released",
                     G_CALLBACK(on_address_click_released), pw);
    gtk_widget_add_controller(pw->address, GTK_EVENT_CONTROLLER(addr_click));
    GtkEventController *addr_keys = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(addr_keys, GTK_PHASE_CAPTURE);
    g_signal_connect(addr_keys, "key-pressed",
                     G_CALLBACK(on_address_key_pressed), pw);
    gtk_widget_add_controller(pw->address, addr_keys);
    g_signal_connect(gtk_editable_get_delegate(GTK_EDITABLE(pw->address)),
                     "preedit-changed",
                     G_CALLBACK(on_address_preedit_changed), pw);

    pw->zoom_button = gtk_button_new_with_label("100%");
    gtk_button_set_has_frame(GTK_BUTTON(pw->zoom_button), FALSE);
    gtk_widget_add_css_class(pw->zoom_button, "ns-zoom");
    gtk_widget_set_valign(pw->zoom_button, GTK_ALIGN_CENTER);
    g_autofree char *zoom_tooltip =
        g_strdup_printf("%s (Ctrl+0)", ns_i18n("Reset Zoom"));
    gtk_widget_set_tooltip_text(pw->zoom_button, zoom_tooltip);
    set_accessible_label(pw->zoom_button, ns_i18n("Reset Zoom"));
    gtk_widget_set_visible(pw->zoom_button, FALSE);
    g_signal_connect(pw->zoom_button, "clicked",
                     G_CALLBACK(on_zoom_indicator_clicked), pw);

    pw->private_badge = gtk_label_new(ns_i18n("Private tab"));
    gtk_widget_add_css_class(pw->private_badge, "ns-private-badge");
    gtk_widget_set_valign(pw->private_badge, GTK_ALIGN_CENTER);
    gtk_widget_set_visible(pw->private_badge, FALSE);

    pw->remote_badge = gtk_button_new_with_label("");
    gtk_button_set_has_frame(GTK_BUTTON(pw->remote_badge), FALSE);
    gtk_widget_add_css_class(pw->remote_badge, "ns-remote-badge");
    gtk_widget_set_valign(pw->remote_badge, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(pw->remote_badge,
                                ns_i18n("Stop remote control"));
    g_signal_connect(pw->remote_badge, "clicked",
                     G_CALLBACK(on_remote_badge_clicked), pw);
    pw_apply_remote_status(pw);

    pw->agent_button = toolbar_button("nordstjernen-agent-symbolic",
                                      ns_i18n("Agent (Ctrl+Shift+A)"),
                                      G_CALLBACK(on_agent_clicked), pw);
    pw->agent_revealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(pw->agent_revealer),
                                     GTK_REVEALER_TRANSITION_TYPE_SLIDE_LEFT);
    gtk_revealer_set_transition_duration(GTK_REVEALER(pw->agent_revealer), 220);
    gtk_widget_set_hexpand(pw->agent_revealer, FALSE);

    pw->bookmarks_button = toolbar_button("nordstjernen-bookmarks-symbolic",
                                          ns_i18n("Bookmarks"),
                                          G_CALLBACK(on_bookmarks_clicked), pw);
    GMenu *appmenu = g_menu_new();
    GMenu *sec_tabs = g_menu_new();
    menu_append_accel(sec_tabs, ns_i18n("New Tab"), "win.new-tab", NULL);
    menu_append_accel(sec_tabs, ns_i18n("New Private Tab"),
                      "win.new-private-tab", NULL);
    g_menu_append_section(appmenu, NULL, G_MENU_MODEL(sec_tabs));
    g_object_unref(sec_tabs);
    GMenu *sec_view = g_menu_new();
    menu_append_accel(sec_view, ns_i18n("Zoom In"), "win.zoom-in",
                      "<Ctrl>plus");
    menu_append_accel(sec_view, ns_i18n("Zoom Out"), "win.zoom-out",
                      "<Ctrl>minus");
    menu_append_accel(sec_view, ns_i18n("Reset Zoom"), "win.zoom-reset",
                      "<Ctrl>0");
    menu_append_accel(sec_view, ns_i18n("Full Screen"), "win.fullscreen", NULL);
    menu_append_accel(sec_view, ns_i18n("Find in Page"), "win.find", NULL);
    g_menu_append_section(appmenu, NULL, G_MENU_MODEL(sec_view));
    g_object_unref(sec_view);
    GMenu *sec_page = g_menu_new();
    menu_append_accel(sec_page, ns_i18n("Bookmark This Page"),
                      "win.bookmark-page", "<Ctrl>d");
    menu_append_accel(sec_page, ns_i18n("History"), "win.history", NULL);
    menu_append_accel(sec_page, ns_i18n("Downloads"), "win.downloads", NULL);
    menu_append_accel(sec_page, ns_i18n("Print…"), "win.print", "<Ctrl>P");
    menu_append_accel(sec_page, ns_i18n("Save Page as PDF…"), "win.save-pdf",
                      NULL);
    menu_append_accel(sec_page, ns_i18n("Save Page as Image…"),
                      "win.save-image", NULL);
    g_menu_append_section(appmenu, NULL, G_MENU_MODEL(sec_page));
    g_object_unref(sec_page);
    GMenu *sec_tools = g_menu_new();
    menu_append_accel(sec_tools, ns_i18n("Page Source"), "win.view-source",
                      "<Ctrl>u");
    menu_append_accel(sec_tools, ns_i18n("JavaScript Console"), "win.console",
                      "<Ctrl><Shift>j");
    if (ns_agent_enabled())
        menu_append_accel(sec_tools, ns_i18n("Agent"), "win.agent",
                          "<Ctrl><Shift>a");
    menu_append_accel(sec_tools, ns_i18n("Task Manager"), "win.task-manager",
                      NULL);
    menu_append_accel(sec_tools, ns_i18n("Plug-ins"), "win.plugins", NULL);
    menu_append_accel(sec_tools, ns_i18n("Settings"), "win.settings", NULL);
    g_menu_append_section(appmenu, NULL, G_MENU_MODEL(sec_tools));
    g_object_unref(sec_tools);
    GMenu *appmenu_about = g_menu_new();
    g_menu_append(appmenu_about, ns_i18n("About Nordstjernen"), "win.about");
    g_menu_append(appmenu_about, ns_i18n("Visit nordstjernen.org"), "win.website");
    g_menu_append_section(appmenu, NULL, G_MENU_MODEL(appmenu_about));
    g_object_unref(appmenu_about);
    GtkWidget *menu_button = gtk_menu_button_new();
    ns_icon_menu_button_set(GTK_MENU_BUTTON(menu_button),
                            "nordstjernen-menu-symbolic");
    gtk_widget_add_css_class(menu_button, "ns-nav-button");
    gtk_widget_set_valign(menu_button, GTK_ALIGN_CENTER);
    gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(menu_button),
                                   G_MENU_MODEL(appmenu));
    GtkPopover *menu_popover =
        gtk_menu_button_get_popover(GTK_MENU_BUTTON(menu_button));
    gtk_popover_set_has_arrow(menu_popover, FALSE);
    ns_popover_menu_fit(GTK_WIDGET(menu_popover));
    gtk_widget_set_tooltip_text(menu_button, ns_i18n("Menu"));
    set_accessible_label(menu_button, ns_i18n("Menu"));
    g_object_unref(appmenu);

    GtkWidget *logo = toolbar_button("nordstjernen",
                                     ns_i18n("Visit nordstjernen.org"),
                                     G_CALLBACK(on_logo_clicked), pw);
    gtk_widget_add_css_class(logo, "ns-logo");

    gtk_box_append(GTK_BOX(pw->toolbar), pw->back);
    gtk_box_append(GTK_BOX(pw->toolbar), pw->forward);
    gtk_box_append(GTK_BOX(pw->toolbar), pw->reload);
    gtk_box_append(GTK_BOX(pw->toolbar), home);
    gtk_box_append(GTK_BOX(pw->toolbar), pw->address_box);
    gtk_box_append(GTK_BOX(pw->toolbar), pw->agent_button);
    gtk_box_append(GTK_BOX(pw->toolbar), pw->remote_badge);
    gtk_box_append(GTK_BOX(pw->toolbar), pw->zoom_button);
    gtk_box_append(GTK_BOX(pw->toolbar), pw->private_badge);
    gtk_box_append(GTK_BOX(pw->toolbar), pw->bookmarks_button);
    gtk_box_append(GTK_BOX(pw->toolbar), downloads);
    gtk_box_append(GTK_BOX(pw->toolbar), pw->plugins_button);
    gtk_box_append(GTK_BOX(pw->toolbar), menu_button);
    gtk_box_append(GTK_BOX(pw->toolbar), logo);
    gtk_box_append(GTK_BOX(vbox), pw->toolbar);
    gtk_box_append(GTK_BOX(vbox), pw->sidebar);

    pw->notebook = gtk_notebook_new();
    gtk_notebook_set_show_tabs(GTK_NOTEBOOK(pw->notebook), FALSE);
    gtk_notebook_set_show_border(GTK_NOTEBOOK(pw->notebook), FALSE);
    gtk_notebook_set_scrollable(GTK_NOTEBOOK(pw->notebook), TRUE);
    gtk_widget_set_hexpand(pw->notebook, TRUE);
    gtk_widget_set_vexpand(pw->notebook, TRUE);
    g_signal_connect_after(pw->notebook, "switch-page",
                           G_CALLBACK(on_switch_page), pw);

    pw->status = gtk_label_new("");
    gtk_label_set_ellipsize(GTK_LABEL(pw->status), PANGO_ELLIPSIZE_MIDDLE);
    gtk_label_set_max_width_chars(GTK_LABEL(pw->status), 90);
    gtk_widget_add_css_class(pw->status, "ns-procstatus");
    gtk_widget_set_halign(pw->status, GTK_ALIGN_START);
    gtk_widget_set_valign(pw->status, GTK_ALIGN_END);
    gtk_widget_set_can_target(pw->status, FALSE);
    gtk_widget_set_visible(pw->status, FALSE);

    pw->page_notice = gtk_label_new("");
    gtk_label_set_ellipsize(GTK_LABEL(pw->page_notice),
                            PANGO_ELLIPSIZE_MIDDLE);
    gtk_label_set_max_width_chars(GTK_LABEL(pw->page_notice), 90);
    gtk_widget_add_css_class(pw->page_notice, "ns-page-notice");
    gtk_widget_set_halign(pw->page_notice, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(pw->page_notice, GTK_ALIGN_START);
    gtk_widget_set_can_target(pw->page_notice, FALSE);
    gtk_widget_set_visible(pw->page_notice, FALSE);

    GtkWidget *page_overlay = gtk_overlay_new();
    gtk_overlay_set_child(GTK_OVERLAY(page_overlay), pw->notebook);
    gtk_overlay_add_overlay(GTK_OVERLAY(page_overlay), pw->status);
    gtk_overlay_add_overlay(GTK_OVERLAY(page_overlay), pw->page_notice);
    gtk_widget_set_hexpand(page_overlay, TRUE);
    gtk_widget_set_vexpand(page_overlay, TRUE);
    GtkWidget *content = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_append(GTK_BOX(content), page_overlay);
    gtk_box_append(GTK_BOX(content), pw->agent_revealer);
    gtk_widget_set_vexpand(content, TRUE);
    gtk_box_append(GTK_BOX(vbox), content);
    pw_agent_sync(pw);
    gtk_window_set_child(GTK_WINDOW(pw->window), vbox);
    install_shortcuts(pw);
    if (g_chromeless) {
        gtk_widget_set_visible(pw->header, FALSE);
        gtk_widget_set_visible(pw->toolbar, FALSE);
        gtk_window_set_decorated(GTK_WINDOW(pw->window), FALSE);
    }
    pw_place_tabs(pw);
    g_signal_connect_swapped(pw->window, "notify::fullscreened",
                             G_CALLBACK(pw_place_tabs), pw);

    GtkSettings *settings = gtk_settings_get_default();
    if (settings) {
        pw->theme_watch[0] = g_signal_connect(
            settings, "notify::gtk-theme-name",
            G_CALLBACK(on_theme_changed), pw);
        pw->theme_watch[1] = g_signal_connect(
            settings, "notify::gtk-application-prefer-dark-theme",
            G_CALLBACK(on_theme_changed), pw);
        pw->theme_watch[2] = g_signal_connect(
            settings, "notify::gtk-enable-animations",
            G_CALLBACK(on_theme_changed), pw);
    }

    return pw;
}

static void
act_about(GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
    (void)action; (void)parameter;
    ProcWindow *pw = user_data;
    NsProcView *v = current_view(pw);
    if (v)
        ns_proc_view_load(v, "about:nordstjernen");
}

static void
open_settings(ProcWindow *pw, const char *url)
{
    NsProcView *v = current_view(pw);
    if (!v)
        return;
    if (view_is_downloading(v))
        proc_window_add_tab(pw, url, TRUE);
    else
        ns_proc_view_load(v, url);
}

static void
act_plugins(GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
    (void)action; (void)parameter;
    open_settings(user_data, "about:settings#plugins");
}

static void
act_settings(GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
    (void)action; (void)parameter;
    open_settings(user_data, "about:settings");
}

static void
act_history(GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
    (void)action; (void)parameter;
    ProcWindow *pw = user_data;
    NsProcView *v = current_view(pw);
    if (v)
        ns_proc_view_load(v, "about:history");
}

static void
act_print(GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
    (void)action; (void)parameter;
    ns_proc_view_print(current_view(user_data));
}

static void
act_save_pdf(GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
    (void)action; (void)parameter;
    ns_proc_view_save_pdf(current_view(user_data));
}

static void
act_save_image(GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
    (void)action; (void)parameter;
    ns_proc_view_save_image(current_view(user_data));
}

static void
act_fullscreen(GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
    (void)action; (void)parameter;
    ProcWindow *pw = user_data;
    GtkWindow *win = GTK_WINDOW(pw->window);
    if (gtk_window_is_fullscreen(win)) {
        gtk_window_unfullscreen(win);
        gtk_window_maximize(win);
    } else {
        gtk_window_fullscreen(win);
    }
}

static void
on_bookmark_activate(GtkButton *button, gpointer user_data)
{
    ProcWindow *pw = user_data;
    const char *url = g_object_get_data(G_OBJECT(button), "ns-bm-url");
    NsProcView *v = current_view(pw);
    if (url && v)
        ns_proc_view_load(v, url);
    GtkWidget *pop = gtk_widget_get_ancestor(GTK_WIDGET(button),
                                             GTK_TYPE_POPOVER);
    if (pop)
        gtk_popover_popdown(GTK_POPOVER(pop));
}

static void
on_bookmark_remove(GtkButton *button, gpointer user_data)
{
    ProcWindow *pw = user_data;
    const char *url = g_object_get_data(G_OBJECT(button), "ns-bm-url");
    if (url && pw->bookmarks) {
        ns_bookmarks_remove(pw->bookmarks, url);
        GtkWidget *row = gtk_widget_get_parent(GTK_WIDGET(button));
        GtkWidget *list = row ? gtk_widget_get_parent(row) : NULL;
        if (list && row)
            gtk_box_remove(GTK_BOX(list), row);
        update_bookmark_indicator(pw);
    }
}

static void
on_add_bookmark(GtkButton *button, gpointer user_data)
{
    ProcWindow *pw = user_data;
    if (!pw_toggle_bookmark(pw)) return;
    GtkWidget *pop = gtk_widget_get_ancestor(GTK_WIDGET(button),
                                             GTK_TYPE_POPOVER);
    if (pop)
        gtk_popover_popdown(GTK_POPOVER(pop));
}

static GtkWidget *
bookmark_row_new(ProcWindow *pw, const ns_bookmark *bm)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    char *host = ns_proc_url_host(bm->url);
    GtkWidget *text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(text),
                   panel_label_new(bm->title && *bm->title ? bm->title
                                                           : bm->url, NULL));
    gtk_box_append(GTK_BOX(text),
                   panel_label_new(host && *host ? host : bm->url,
                                   "dim-label"));
    g_free(host);
    GtkWidget *open = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(open), text);
    gtk_widget_add_css_class(open, "ns-row");
    gtk_widget_set_hexpand(open, TRUE);
    gtk_widget_set_tooltip_text(open, bm->url);
    g_object_set_data_full(G_OBJECT(open), "ns-bm-url", g_strdup(bm->url),
                           g_free);
    g_signal_connect(open, "clicked", G_CALLBACK(on_bookmark_activate), pw);
    GtkWidget *del = ns_icon_button_new("nordstjernen-close-symbolic");
    gtk_widget_add_css_class(del, "ns-icon-button");
    gtk_widget_set_valign(del, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(del, ns_i18n("Remove bookmark"));
    set_accessible_label(del, ns_i18n("Remove bookmark"));
    g_object_set_data_full(G_OBJECT(del), "ns-bm-url", g_strdup(bm->url),
                           g_free);
    g_signal_connect(del, "clicked", G_CALLBACK(on_bookmark_remove), pw);
    gtk_box_append(GTK_BOX(row), open);
    gtk_box_append(GTK_BOX(row), del);
    return row;
}

static GtkWidget *
bookmark_toggle_new(ProcWindow *pw)
{
    gboolean saved = current_page_bookmarked(pw);
    GtkWidget *content = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(content),
                   ns_icon_image_new(saved
                                     ? "nordstjernen-star-filled-symbolic"
                                     : "nordstjernen-star-symbolic"));
    gtk_box_append(GTK_BOX(content),
                   panel_label_new(saved ? ns_i18n("Remove bookmark")
                                         : ns_i18n("Bookmark This Page"),
                                   NULL));
    GtkWidget *toggle = gtk_button_new();
    gtk_button_set_child(GTK_BUTTON(toggle), content);
    gtk_widget_add_css_class(toggle, "ns-row");
    g_signal_connect(toggle, "clicked", G_CALLBACK(on_add_bookmark), pw);
    return toggle;
}

static GtkWidget *
build_bookmarks_popover(ProcWindow *pw)
{
    GtkWidget *box = panel_box_new(0);
    gtk_widget_set_size_request(box, ns_ui_px(NS_BOOKMARKS_WIDTH), -1);
    gtk_box_append(GTK_BOX(box), bookmark_toggle_new(pw));
    GtkWidget *line = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_margin_top(line, 4);
    gtk_widget_set_margin_bottom(line, 4);
    gtk_box_append(GTK_BOX(box), line);

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(
        GTK_SCROLLED_WINDOW(scroll), TRUE);
    gtk_scrolled_window_set_max_content_height(
        GTK_SCROLLED_WINDOW(scroll), ns_ui_px(NS_BOOKMARKS_MAX_HEIGHT));
    GtkWidget *list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    guint n = pw->bookmarks ? ns_bookmarks_count(pw->bookmarks) : 0;
    if (n == 0) {
        GtkWidget *empty = gtk_label_new(ns_i18n("No bookmarks yet"));
        gtk_widget_add_css_class(empty, "dim-label");
        gtk_widget_set_margin_top(empty, 12);
        gtk_widget_set_margin_bottom(empty, 12);
        gtk_box_append(GTK_BOX(list), empty);
    }
    for (guint i = 0; i < n; i++) {
        const ns_bookmark *bm = ns_bookmarks_get(pw->bookmarks, i);
        if (bm && bm->url)
            gtk_box_append(GTK_BOX(list), bookmark_row_new(pw, bm));
    }
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), list);
    gtk_box_append(GTK_BOX(box), scroll);

    GtkWidget *pop = gtk_popover_new();
    gtk_popover_set_has_arrow(GTK_POPOVER(pop), FALSE);
    gtk_popover_set_child(GTK_POPOVER(pop), box);
    return pop;
}

static gboolean
popover_unparent_idle(gpointer pop)
{
    if (gtk_widget_get_parent(GTK_WIDGET(pop)))
        gtk_widget_unparent(GTK_WIDGET(pop));
    g_object_unref(pop);
    return G_SOURCE_REMOVE;
}

static void
on_popover_closed_unparent(GtkPopover *pop, gpointer user_data)
{
    (void)user_data;
    g_idle_add(popover_unparent_idle, g_object_ref(pop));
}

static void
on_bookmarks_clicked(GtkButton *button, gpointer user_data)
{
    ProcWindow *pw = user_data;
    GtkWidget *pop = build_bookmarks_popover(pw);
    gtk_widget_set_parent(pop, GTK_WIDGET(button));
    gtk_popover_set_position(GTK_POPOVER(pop), GTK_POS_BOTTOM);
    g_signal_connect(pop, "closed",
                     G_CALLBACK(on_popover_closed_unparent), NULL);
    gtk_popover_popup(GTK_POPOVER(pop));
}

typedef struct {
    char    *url;
    gboolean private_mode;
} ProcAppCtx;

static void
on_proc_activate(GtkApplication *app, gpointer user_data)
{
    ProcAppCtx *ctx = user_data;
    setlocale(LC_NUMERIC, "C");
    install_icon_search_paths();
    ns_icon_install_window_icon("nordstjernen");
#ifdef __APPLE__
    ns_macos_set_dock_icon();
#endif
    install_chrome_css();
    ProcWindow *pw = proc_window_new(app);
    gtk_window_present(GTK_WINDOW(pw->window));
    publish_screen_size(pw);
    publish_touch_points(pw);
    apply_media_preferences(pw);

    gboolean crashed = ns_crashmark_open();
    proc_window_add_tab_full(pw, ctx->url ? ctx->url : "about:start", TRUE,
                             ctx->private_mode);
    if (crashed) {
        char *note = g_markup_escape_text(
            ns_i18n("Nordstjernen crashed the last time it ran."), -1);
        pw_show_page_notice(pw, note, NS_CRASH_NOTE_SECONDS);
        g_free(note);
    }
    ns_remote_control_init();
}

#ifndef _WIN32
static int
procapp_open_dir_nofollow(int parent, const char *name)
{
    return openat(parent, name,
                  O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
}

static void
procapp_clear_dir_fd(int dfd, gboolean by_age, gint64 cutoff, guint depth,
                     guint *budget)
{
    DIR *dir = fdopendir(dfd);
    if (!dir) {
        close(dfd);
        return;
    }
    struct dirent *ent;
    while (*budget > 0 && (ent = readdir(dir))) {
        const char *e = ent->d_name;
        if (strcmp(e, ".") == 0 || strcmp(e, "..") == 0)
            continue;
        (*budget)--;
        struct stat st;
        if (fstatat(dirfd(dir), e, &st, AT_SYMLINK_NOFOLLOW) != 0)
            continue;
        if (S_ISDIR(st.st_mode)) {
            if (depth >= 64)
                continue;
            int child = procapp_open_dir_nofollow(dirfd(dir), e);
            if (child < 0)
                continue;
            procapp_clear_dir_fd(child, by_age, cutoff, depth + 1, budget);
            unlinkat(dirfd(dir), e, AT_REMOVEDIR);
        } else if (!by_age || st.st_mtime < cutoff) {
            unlinkat(dirfd(dir), e, 0);
        }
    }
    closedir(dir);
}
#endif

static void
procapp_clear_cache_dir(const char *name, gint64 min_age_s)
{
    gint64 cutoff = g_get_real_time() / G_USEC_PER_SEC - min_age_s;
#ifndef _WIN32
    int root = open(g_get_user_cache_dir(),
                    O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (root < 0)
        return;
    int app = procapp_open_dir_nofollow(root, "nordstjernen");
    close(root);
    if (app < 0)
        return;
    int dfd = procapp_open_dir_nofollow(app, name);
    close(app);
    if (dfd < 0)
        return;
    guint budget = 100000;
    procapp_clear_dir_fd(dfd, min_age_s > 0, cutoff, 0, &budget);
#else
    char *dir = g_build_filename(g_get_user_cache_dir(), "nordstjernen",
                                 name, NULL);
    GQueue *stack = g_queue_new();
    GPtrArray *dirs = g_ptr_array_new_with_free_func(g_free);
    g_queue_push_head(stack, g_strdup(dir));
    guint guard = 0;
    while (!g_queue_is_empty(stack) && guard++ < 100000) {
        char *d = g_queue_pop_head(stack);
        GDir *gd = g_dir_open(d, 0, NULL);
        if (gd) {
            const char *e;
            while ((e = g_dir_read_name(gd))) {
                char *child = g_build_filename(d, e, NULL);
                if (g_file_test(child, G_FILE_TEST_IS_SYMLINK) ||
                    !g_file_test(child, G_FILE_TEST_IS_DIR)) {
                    GStatBuf st;
                    if (min_age_s <= 0 ||
                        (g_lstat(child, &st) == 0 && st.st_mtime < cutoff))
                        g_unlink(child);
                    g_free(child);
                } else {
                    g_queue_push_head(stack, child);
                }
            }
            g_dir_close(gd);
        }
        g_ptr_array_add(dirs, d);
    }
    for (guint i = dirs->len; i > 1; i--)
        g_rmdir(g_ptr_array_index(dirs, i - 1));
    g_queue_free_full(stack, g_free);
    g_ptr_array_free(dirs, TRUE);
    g_free(dir);
#endif
}

static void
procapp_clear_http_caches(gboolean at_exit)
{
    static const char *const object_dirs[] = {
        "cache", "jsbc", "webfonts", "frames",
    };
    static const char *const stream_dirs[] = { "msaudio", "msvideo" };
    for (gsize i = 0; i < G_N_ELEMENTS(object_dirs); i++)
        procapp_clear_cache_dir(object_dirs[i], at_exit ? 0 : 3600);
    for (gsize i = 0; i < G_N_ELEMENTS(stream_dirs); i++)
        procapp_clear_cache_dir(stream_dirs[i], 3600);
}

int
ns_procapp_run(const char *startup_url, gboolean private_mode)
{
    procapp_clear_http_caches(FALSE);
    if (!private_mode)
        ns_history_init();
    ns_perm_init(!private_mode);
    ProcAppCtx ctx = {
        .url = g_strdup(startup_url),
        .private_mode = private_mode,
    };
    GtkApplication *app =
        gtk_application_new(NS_PROC_APP_ID, G_APPLICATION_NON_UNIQUE);
    g_procapp = app;
    g_signal_connect(app, "activate", G_CALLBACK(on_proc_activate), &ctx);
    int status = g_application_run(G_APPLICATION(app), 0, NULL);
    ns_remote_control_shutdown();
    g_procapp = NULL;
    g_object_unref(app);
    ns_crashmark_close();
    ns_history_shutdown();
    ns_perm_shutdown();
    procapp_clear_http_caches(TRUE);
    g_free(ctx.url);
    return status;
}

static ProcWindow *
procwindow_of(GtkWindow *win)
{
    return win ? g_object_get_data(G_OBJECT(win), "ns-procwindow") : NULL;
}

static ProcWindow *
active_procwindow(void)
{
    if (!g_procapp)
        return NULL;
    ProcWindow *pw = procwindow_of(gtk_application_get_active_window(g_procapp));
    if (pw)
        return pw;
    for (GList *l = gtk_application_get_windows(g_procapp); l; l = l->next)
        if ((pw = procwindow_of(l->data)))
            return pw;
    return NULL;
}

static int
page_tab_id(GtkWidget *page)
{
    return page ? GPOINTER_TO_INT(g_object_get_data(G_OBJECT(page),
                                                    "ns-tab-id")) : 0;
}

static gboolean
find_tab(int id, ProcWindow **out_pw, GtkWidget **out_page)
{
    if (!g_procapp)
        return FALSE;
    if (id <= 0) {
        ProcWindow *pw = active_procwindow();
        if (!pw)
            return FALSE;
        int idx = gtk_notebook_get_current_page(GTK_NOTEBOOK(pw->notebook));
        GtkWidget *page = idx >= 0
            ? gtk_notebook_get_nth_page(GTK_NOTEBOOK(pw->notebook), idx) : NULL;
        if (!page)
            return FALSE;
        *out_pw = pw;
        *out_page = page;
        return TRUE;
    }
    for (GList *l = gtk_application_get_windows(g_procapp); l; l = l->next) {
        ProcWindow *pw = procwindow_of(l->data);
        if (!pw)
            continue;
        int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(pw->notebook));
        for (int i = 0; i < n; i++) {
            GtkWidget *page =
                gtk_notebook_get_nth_page(GTK_NOTEBOOK(pw->notebook), i);
            if (page_tab_id(page) == id) {
                *out_pw = pw;
                *out_page = page;
                return TRUE;
            }
        }
    }
    return FALSE;
}

GArray *
ns_procapp_tabs(void)
{
    GArray *tabs = g_array_new(FALSE, TRUE, sizeof(NsProcTab));
    if (!g_procapp)
        return tabs;
    ProcWindow *active = active_procwindow();
    int window = 0;
    for (GList *l = gtk_application_get_windows(g_procapp); l; l = l->next) {
        ProcWindow *pw = procwindow_of(l->data);
        if (!pw)
            continue;
        window++;
        int cur = gtk_notebook_get_current_page(GTK_NOTEBOOK(pw->notebook));
        int n = gtk_notebook_get_n_pages(GTK_NOTEBOOK(pw->notebook));
        for (int i = 0; i < n; i++) {
            GtkWidget *page =
                gtk_notebook_get_nth_page(GTK_NOTEBOOK(pw->notebook), i);
            NsProcView *v = view_for_page(page);
            if (!v)
                continue;
            NsProcTab t = {
                .id = page_tab_id(page),
                .window = window,
                .active = pw == active && i == cur,
                .view = v,
            };
            g_array_append_val(tabs, t);
        }
    }
    return tabs;
}

NsProcView *
ns_procapp_tab_view(int id)
{
    ProcWindow *pw = NULL;
    GtkWidget *page = NULL;
    return find_tab(id, &pw, &page) ? view_for_page(page) : NULL;
}

int
ns_procapp_tab_id(NsProcView *view)
{
    return view ? page_tab_id(ns_proc_view_widget(view)) : 0;
}

int
ns_procapp_tab_new(const char *url)
{
    ProcWindow *pw = active_procwindow();
    if (!pw)
        return 0;
    proc_window_add_tab(pw, url, TRUE);
    return ns_procapp_tab_id(current_view(pw));
}

int
ns_procapp_tab_new_beside(int id, const char *url)
{
    ProcWindow *pw = NULL;
    GtkWidget *page = NULL;
    if (!find_tab(id, &pw, &page))
        return 0;
    proc_window_add_tab(pw, url, TRUE);
    return ns_procapp_tab_id(current_view(pw));
}

char *
ns_procapp_resolve_url(const char *input)
{
    return normalize_url(input);
}

gboolean
ns_procapp_tab_close(int id)
{
    ProcWindow *pw = NULL;
    GtkWidget *page = NULL;
    if (!find_tab(id, &pw, &page))
        return FALSE;
    if (gtk_notebook_get_n_pages(GTK_NOTEBOOK(pw->notebook)) <= 1 &&
        g_list_length(gtk_application_get_windows(g_procapp)) <= 1)
        return FALSE;
    proc_window_close_page(pw, page);
    return TRUE;
}

gboolean
ns_procapp_tab_select(int id, gboolean present)
{
    ProcWindow *pw = NULL;
    GtkWidget *page = NULL;
    if (!find_tab(id, &pw, &page))
        return FALSE;
    int idx = gtk_notebook_page_num(GTK_NOTEBOOK(pw->notebook), page);
    if (idx >= 0 &&
        idx != gtk_notebook_get_current_page(GTK_NOTEBOOK(pw->notebook)))
        gtk_notebook_set_current_page(GTK_NOTEBOOK(pw->notebook), idx);
    if (present)
        gtk_window_present(GTK_WINDOW(pw->window));
    return TRUE;
}

gboolean
ns_procapp_tab_load(int id, const char *url)
{
    ProcWindow *pw = NULL;
    GtkWidget *page = NULL;
    if (!find_tab(id, &pw, &page) || !url)
        return FALSE;
    char *resolved = normalize_url(url);
    if (view_for_page(page) == current_view(pw))
        gtk_editable_set_text(GTK_EDITABLE(pw->address), resolved);
    ns_proc_view_load(view_for_page(page), resolved);
    g_free(resolved);
    return TRUE;
}

void
ns_procapp_set_remote_status(const char *controller)
{
    g_free(g_remote_status);
    g_remote_status = controller ? g_strdup(controller) : NULL;
    if (!g_procapp)
        return;
    for (GList *l = gtk_application_get_windows(g_procapp); l; l = l->next) {
        ProcWindow *pw = procwindow_of(l->data);
        if (pw)
            pw_apply_remote_status(pw);
    }
}
