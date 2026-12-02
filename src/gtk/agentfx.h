/* Nordstjernen: the moving parts of the agent panel: a shimmering status label and a drawn activity mark. */

#ifndef NORDSTJERNEN_GTK_AGENTFX_H
#define NORDSTJERNEN_GTK_AGENTFX_H

#include <gtk/gtk.h>

G_BEGIN_DECLS

typedef enum {
    NS_AGENT_MARK_RING,
    NS_AGENT_MARK_STAR
} NsAgentMarkKind;

gboolean   ns_agent_motion_enabled(void);
GtkWidget *ns_agent_shimmer_new(const char *text);
void       ns_agent_shimmer_set_text(GtkWidget *shimmer, const char *text);
GtkWidget *ns_agent_mark_new(NsAgentMarkKind kind, int size);

G_END_DECLS

#endif
