/* Nordstjernen: the list of steps the agent took between two answers, folded once the turn is over. */

#ifndef NORDSTJERNEN_GTK_AGENTSTEPS_H
#define NORDSTJERNEN_GTK_AGENTSTEPS_H

#include <gtk/gtk.h>

#include "agentchat.h"

G_BEGIN_DECLS

typedef struct NsAgentSteps NsAgentSteps;

NsAgentSteps *ns_agent_steps_new(void);
void          ns_agent_steps_free(NsAgentSteps *steps);
GtkWidget    *ns_agent_steps_widget(NsAgentSteps *steps);
char         *ns_agent_steps_update(NsAgentSteps *steps, const char *call_id,
                                    const char *tool, NsAgentChatToolState state,
                                    const RjValue *input, const char *output);
gboolean      ns_agent_steps_has(NsAgentSteps *steps, const char *call_id);
gboolean      ns_agent_steps_live(NsAgentSteps *steps);
void          ns_agent_steps_settle(NsAgentSteps *steps);
void          ns_agent_steps_fold(NsAgentSteps *steps);

const char   *ns_agent_step_icon(const char *tool);
char         *ns_agent_filled(const char *pattern, const char *value);
char         *ns_agent_shorten(const char *text, glong max_chars);

G_END_DECLS

#endif
