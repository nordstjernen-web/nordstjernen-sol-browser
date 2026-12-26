/* Nordstjernen: the windowless backend of the MCP server: answers the control-channel commands with sandboxed renderers of its own. */

#ifndef NORDSTJERNEN_GTK_MCP_HEADLESS_H
#define NORDSTJERNEN_GTK_MCP_HEADLESS_H

#include <glib.h>

#include "rjson.h"

G_BEGIN_DECLS

void     ns_mcp_headless_init(int viewport_width, int viewport_height);
RjValue *ns_mcp_headless_call(const char *cmd, int tab, const RjValue *req,
                              char **error);
void     ns_mcp_headless_pump(int ms);
gint64   ns_mcp_headless_idle(void);
void     ns_mcp_headless_stop(void);

G_END_DECLS

#endif
