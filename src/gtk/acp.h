/* Nordstjernen: Agent Client Protocol client that talks to the user's agent program. */

#ifndef NORDSTJERNEN_GTK_ACP_H
#define NORDSTJERNEN_GTK_ACP_H

#include <glib.h>

#include "rjson.h"

G_BEGIN_DECLS

typedef struct NsAcp NsAcp;

typedef struct {
    char *value;
    char *name;
} NsAcpChoice;

typedef enum {
    NS_ACP_FAIL_MISSING,
    NS_ACP_FAIL_SIGN_IN,
    NS_ACP_FAIL_EXITED,
    NS_ACP_FAIL_PROTOCOL
} NsAcpFailure;

typedef enum {
    NS_ACP_TOOL_PENDING,
    NS_ACP_TOOL_DONE,
    NS_ACP_TOOL_FAILED
} NsAcpToolState;

typedef struct {
    void (*ready)(NsAcp *acp, gpointer user_data);
    void (*text)(NsAcp *acp, const char *chunk, gpointer user_data);
    void (*tool)(NsAcp *acp, const char *call_id, const char *tool,
                 NsAcpToolState state, const RjValue *input,
                 const char *output, gpointer user_data);
    void (*turn_done)(NsAcp *acp, const char *stop_reason, gpointer user_data);
    void (*failed)(NsAcp *acp, NsAcpFailure why, const char *detail,
                   gpointer user_data);
} NsAcpEvents;

typedef struct {
    const char *program;
    const char *mcp_command;
    guint16     mcp_port;
    const char *mcp_token;
    const char *instructions;
    const char *model;
} NsAcpConfig;

NsAcp           *ns_acp_new(const NsAcpConfig *config, const NsAcpEvents *events,
                            gpointer user_data);
void             ns_acp_free(NsAcp *acp);
gboolean         ns_acp_ready(NsAcp *acp);
gboolean         ns_acp_failed(NsAcp *acp);
gboolean         ns_acp_busy(NsAcp *acp);
void             ns_acp_prompt(NsAcp *acp, const char *context, const char *text);
void             ns_acp_cancel(NsAcp *acp);
const GPtrArray *ns_acp_models(NsAcp *acp);
const char      *ns_acp_model(NsAcp *acp);
const char      *ns_acp_model_name(NsAcp *acp);
void             ns_acp_set_model(NsAcp *acp, const char *value);

G_END_DECLS

#endif
