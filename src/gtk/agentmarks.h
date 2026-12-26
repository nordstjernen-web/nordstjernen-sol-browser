/* Nordstjernen: what the agent shows on the page it drives: the edge, its pointer and the bar with Stop. */

#ifndef NORDSTJERNEN_GTK_AGENTMARKS_H
#define NORDSTJERNEN_GTK_AGENTMARKS_H

#include <gtk/gtk.h>

G_BEGIN_DECLS

typedef struct NsAgentMarks NsAgentMarks;

NsAgentMarks *ns_agent_marks_new(void (*stop)(gboolean taken_over,
                                              gpointer user_data),
                                 gpointer user_data);
void          ns_agent_marks_free(NsAgentMarks *marks);
void          ns_agent_marks_attach(NsAgentMarks *marks, int tab);
void          ns_agent_marks_detach(NsAgentMarks *marks);
void          ns_agent_marks_say(NsAgentMarks *marks, const char *text);
void          ns_agent_marks_point(NsAgentMarks *marks);

G_END_DECLS

#endif
