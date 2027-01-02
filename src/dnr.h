/* Nordstjernen — declarativeNetRequest rules: parse, index and match requests against them.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#ifndef NS_DNR_H
#define NS_DNR_H

#include <glib.h>
#include "ns_quickjs.h"

G_BEGIN_DECLS

typedef enum {
    NS_DNR_MAIN_FRAME,
    NS_DNR_SUB_FRAME,
    NS_DNR_STYLESHEET,
    NS_DNR_SCRIPT,
    NS_DNR_IMAGE,
    NS_DNR_FONT,
    NS_DNR_OBJECT,
    NS_DNR_XMLHTTPREQUEST,
    NS_DNR_PING,
    NS_DNR_CSP_REPORT,
    NS_DNR_MEDIA,
    NS_DNR_WEBSOCKET,
    NS_DNR_WEBTRANSPORT,
    NS_DNR_WEBBUNDLE,
    NS_DNR_OTHER,
    NS_DNR_TYPE_COUNT,
    NS_DNR_ANY = NS_DNR_TYPE_COUNT,
} ns_dnr_type;

typedef enum {
    NS_DNR_NONE,
    NS_DNR_REDIRECT,
    NS_DNR_UPGRADE,
    NS_DNR_BLOCK,
    NS_DNR_ALLOW_ALL,
    NS_DNR_ALLOW,
    NS_DNR_MODIFY_HEADERS,
} ns_dnr_action;

typedef enum {
    NS_DNR_HEADER_APPEND,
    NS_DNR_HEADER_SET,
    NS_DNR_HEADER_REMOVE,
} ns_dnr_header_kind;

typedef struct {
    const char        *name;
    const char        *value;
    ns_dnr_header_kind kind;
} ns_dnr_header_op;

typedef struct ns_dnr_rule    ns_dnr_rule;
typedef struct ns_dnr_ruleset ns_dnr_ruleset;
typedef struct ns_dnr_request ns_dnr_request;

typedef struct {
    const ns_dnr_rule *rule;
    ns_dnr_action      action;
    int                priority;
} ns_dnr_match;

char           *ns_dnr_js_string(JSContext *ctx, JSValueConst obj,
                                 const char *key);
ns_dnr_type     ns_dnr_type_from_name(const char *name);

ns_dnr_ruleset *ns_dnr_ruleset_new(void);
void            ns_dnr_ruleset_free(ns_dnr_ruleset *rs);
guint           ns_dnr_ruleset_size(const ns_dnr_ruleset *rs);
guint           ns_dnr_ruleset_add_json(ns_dnr_ruleset *rs, JSContext *ctx,
                                        JSValueConst rules);
guint           ns_dnr_ruleset_add_filter_list(ns_dnr_ruleset *rs,
                                               const char *text);
void            ns_dnr_ruleset_finish(ns_dnr_ruleset *rs);

ns_dnr_request *ns_dnr_request_new(const char *url, const char *initiator,
                                   const char *method, ns_dnr_type type);
void            ns_dnr_request_free(ns_dnr_request *req);
gboolean        ns_dnr_request_applies(const ns_dnr_request *req);

void            ns_dnr_ruleset_match(const ns_dnr_ruleset *rs,
                                     const ns_dnr_request *req,
                                     ns_dnr_match *best,
                                     GPtrArray *header_rules);

char           *ns_dnr_rule_redirect(const ns_dnr_rule *rule,
                                     const ns_dnr_request *req,
                                     gboolean *extension_path);
const GPtrArray *ns_dnr_rule_headers(const ns_dnr_rule *rule,
                                     gboolean response);

G_END_DECLS

#endif
