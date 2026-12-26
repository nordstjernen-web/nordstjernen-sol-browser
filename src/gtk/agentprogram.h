/* Nordstjernen: what the trusted end of a conversation shares with the file that speaks each agent program's language. */

#ifndef NORDSTJERNEN_GTK_AGENTPROGRAM_H
#define NORDSTJERNEN_GTK_AGENTPROGRAM_H

#include "agentlink.h"
#include "rjson.h"

G_BEGIN_DECLS

typedef struct {
    const char *id;
    const char *label;
    const char *binary;
    const char *override_env;
    const char *inside_app;
    const char *installer;
    const char *install_page;
    const char *sign_in[2];
    const char *update;
    char **(*argv)(NsAgentLink *link, const char *program);
    void (*begin)(NsAgentLink *link);
    void (*line)(NsAgentLink *link, const RjValue *msg);
    void (*prompt)(NsAgentLink *link, const char *context, const char *text);
    void (*cancel)(NsAgentLink *link);
    void (*set_model)(NsAgentLink *link, const char *model);
} NsAgentProgram;

struct NsAgentLink {
    const NsAgentProgram *program;
    NsAgentLinkHost       host;
    gpointer              user_data;
    char                 *self_exe;
    char                 *token;
    int                   port;
    char                 *model;
    GHashTable           *models;
    GHashTable           *tools;
    char                 *thread_id;
    char                 *turn_id;
    RjValue              *thread_config;
    int                   next_id;
    gboolean              ready;
    gboolean              tools_checked;
    gboolean              refused;
};

extern const NsAgentProgram ns_agent_claude;
extern const NsAgentProgram ns_agent_codex;
extern const char ns_agent_link_instructions[];

const NsAgentProgram *ns_agent_program_find(const char *id);

void ns_agent_link_write(NsAgentLink *link, RjValue *msg);
typedef struct {
    const char *value;
    const char *name;
    const char *stands_for;
    const char *note;
    gboolean    older;
} NsAgentModel;

void ns_agent_link_add_model(NsAgentLink *link, RjValue *models,
                             const NsAgentModel *model);
void ns_agent_link_opened(NsAgentLink *link, RjValue *models, const char *model);
void ns_agent_link_not_opened(NsAgentLink *link, gboolean signed_out);
void ns_agent_link_checked(NsAgentLink *link);
void ns_agent_link_refuse(NsAgentLink *link, const char *tool);
void ns_agent_link_say(NsAgentLink *link, const char *text);
void ns_agent_link_new_paragraph(NsAgentLink *link);
void ns_agent_link_tool(NsAgentLink *link, const char *id, const char *tool,
                        const char *state, const RjValue *input,
                        const char *output);
void ns_agent_link_turn_done(NsAgentLink *link, const char *error,
                             gboolean signed_out);
RjValue *ns_agent_text_block(const char *text);
char    *ns_agent_content_text(const RjValue *content);

G_END_DECLS

#endif
