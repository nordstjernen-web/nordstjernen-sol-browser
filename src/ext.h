/* Nordstjernen — WebExtensions loader and content-script host.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#ifndef NS_EXT_H
#define NS_EXT_H

#include <glib.h>
#include "dnr.h"
#include "ns_quickjs.h"

G_BEGIN_DECLS

typedef struct {
    const char *id;
    const char *name;
    const char *version;
    guint       content_scripts;
    guint       blocking_rules;
} ns_ext_info;

typedef enum {
    NS_EXT_PASS,
    NS_EXT_BLOCK,
    NS_EXT_REDIRECT,
    NS_EXT_RESOURCE,
} ns_ext_outcome;

typedef struct {
    ns_ext_outcome outcome;
    char          *redirect_url;
    GBytes        *resource;
    char          *resource_type;
    GPtrArray     *request_headers;
    GPtrArray     *response_headers;
} ns_ext_verdict;

const char *ns_ext_api_source(void);
gboolean ns_ext_page_jobs(JSContext *ctx, JSContext *page, const char *url,
                          gboolean at_start, gboolean is_frame,
                          JSValue *host_out);
void     ns_ext_background_install(JSContext *ctx, const char *ext_id);
JSValue  ns_js_ext_spawn_background(JSContext *ctx, const char *ext_id,
                                    const char *url, const char *script,
                                    gboolean is_module);
void ns_js_ext_user_gesture(JSContext *ctx);
void     ns_ext_evaluate(const char *url, const char *initiator,
                         const char *method, const char *type,
                         ns_ext_verdict *out);
void     ns_ext_verdict_clear(ns_ext_verdict *verdict);
gboolean ns_ext_blocks(const char *url, const char *initiator,
                       const char *type);
char    *ns_ext_default_root(void);
guint    ns_ext_count(void);
void     ns_ext_preload(void);
gboolean ns_ext_get_info(guint index, ns_ext_info *out);

#define NS_EXT_DISABLED_SUFFIX ".disabled"

char    *ns_ext_installed_json(void);
char    *ns_ext_staging_dir(void);
char    *ns_ext_stage_package(const guint8 *data, gsize len, const char *name);

G_END_DECLS

#endif
