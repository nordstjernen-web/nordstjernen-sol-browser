/* Nordstjernen: the agent side panel: prompt box, conversation log and the marks it draws on a driven page. */

#ifndef NORDSTJERNEN_GTK_AGENTPANEL_H
#define NORDSTJERNEN_GTK_AGENTPANEL_H

#include <gtk/gtk.h>

G_BEGIN_DECLS

typedef struct NsAgentPanel NsAgentPanel;

typedef enum {
    NS_AGENT_IDLE,
    NS_AGENT_WORKING,
    NS_AGENT_YOUR_TURN
} NsAgentState;

typedef struct {
    int  (*current_tab)(gpointer host);
    void (*state_changed)(gpointer host, NsAgentState state, int tab);
    void (*show)(gpointer host);
    void (*close)(gpointer host);
    void (*open_url)(gpointer host, const char *url);
    void (*open_settings)(gpointer host);
} NsAgentHost;

#ifdef NS_HAVE_AGENT
gboolean      ns_agent_enabled(void);
NsAgentPanel *ns_agent_panel_new(const NsAgentHost *host, gpointer host_data);
void          ns_agent_panel_free(NsAgentPanel *panel);
GtkWidget    *ns_agent_panel_widget(NsAgentPanel *panel);
void          ns_agent_panel_opened(NsAgentPanel *panel, gboolean by_user);
void          ns_agent_panel_page_changed(NsAgentPanel *panel);
void          ns_agent_panel_prompt(NsAgentPanel *panel, const char *text);
void          ns_agent_panel_stop(NsAgentPanel *panel);
void          ns_agent_panel_tab_closed(NsAgentPanel *panel, int tab);
void          ns_agent_panel_tab_moved(NsAgentPanel *panel, int tab);

#else
static inline gboolean ns_agent_enabled(void) { return FALSE; }
static inline NsAgentPanel *ns_agent_panel_new(const NsAgentHost *host, gpointer host_data) { (void)host; (void)host_data; return NULL; }
static inline void ns_agent_panel_free(NsAgentPanel *panel) { (void)panel; }
static inline GtkWidget *ns_agent_panel_widget(NsAgentPanel *panel) { (void)panel; return NULL; }
static inline void ns_agent_panel_opened(NsAgentPanel *panel, gboolean by_user) { (void)panel; (void)by_user; }
static inline void ns_agent_panel_page_changed(NsAgentPanel *panel) { (void)panel; }
static inline void ns_agent_panel_prompt(NsAgentPanel *panel, const char *text) { (void)panel; (void)text; }
static inline void ns_agent_panel_tab_closed(NsAgentPanel *panel, int tab) { (void)panel; (void)tab; }
static inline void ns_agent_panel_tab_moved(NsAgentPanel *panel, int tab) { (void)panel; (void)tab; }
#endif

G_END_DECLS

#endif
