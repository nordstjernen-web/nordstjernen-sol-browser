/* Nordstjernen: shows an answer of the agent, written in Markdown, as native widgets while it arrives. */

#ifndef NORDSTJERNEN_GTK_AGENTANSWER_H
#define NORDSTJERNEN_GTK_AGENTANSWER_H

#include <gtk/gtk.h>

G_BEGIN_DECLS

typedef void (*NsAgentOpenFn)(const char *url, gpointer user_data);

GtkWidget *ns_agent_answer_new(NsAgentOpenFn open, gpointer user_data);
void       ns_agent_answer_set(GtkWidget *answer, const char *markdown);
GtkWidget *ns_agent_copy_button(const char *text, const char *tooltip);
GtkWidget *ns_agent_label(const char *text, const char *css_class);

G_END_DECLS

#endif
