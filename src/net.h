/* Nordstjernen — libcurl-backed async fetcher API.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#ifndef NS_NET_H
#define NS_NET_H

#include <gio/gio.h>
#include <glib.h>

#include "config.h"
#include "csp.h"
#include "netutil.h"
#include "version.h"

G_BEGIN_DECLS

#define NS_MAX_REDIRECTS 10
#define NS_DEFAULT_TIMEOUT_S 30
#define NS_MAX_TIMEOUT_S 60
#define NS_STREAM_TIMEOUT_S 600
#define NS_CHROME_MAJOR   "150"
#define NS_CHROME_VERSION NS_CHROME_MAJOR ".0.0.0"

#if defined(__ANDROID__)
#  define NS_NAV_PLATFORM        "Linux armv8l"
#  define NS_UA_HINT_PLATFORM    "Android"
#  define NS_UA_HINT_MOBILE      1
#  define NS_USER_AGENT \
       "Mozilla/5.0 (Linux; Android 14; K) AppleWebKit/537.36 " \
       "(KHTML, like Gecko) Chrome/" NS_CHROME_VERSION \
       " Mobile Safari/537.36 Nordstjernen/1.0"
#  define NS_DESKTOP_USER_AGENT \
       "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 " \
       "(KHTML, like Gecko) Chrome/" NS_CHROME_VERSION \
       " Safari/537.36 Nordstjernen/1.0"
#else
#  if defined(_WIN32)
#    define NS_UA_PLATFORM_TOKEN "Windows NT 10.0; Win64; x64"
#    define NS_NAV_PLATFORM      "Win32"
#    define NS_UA_HINT_PLATFORM  "Windows"
#  elif defined(__APPLE__)
#    define NS_UA_PLATFORM_TOKEN "Macintosh; Intel Mac OS X 10_15_7"
#    define NS_NAV_PLATFORM      "MacIntel"
#    define NS_UA_HINT_PLATFORM  "macOS"
#  else
#    define NS_UA_PLATFORM_TOKEN "X11; Linux x86_64"
#    define NS_NAV_PLATFORM      "Linux x86_64"
#    define NS_UA_HINT_PLATFORM  "Linux"
#  endif
#  define NS_UA_HINT_MOBILE      0
#  define NS_USER_AGENT \
       "Mozilla/5.0 (" NS_UA_PLATFORM_TOKEN ") AppleWebKit/537.36 " \
       "(KHTML, like Gecko) Chrome/" NS_CHROME_VERSION \
       " Safari/537.36 Nordstjernen/1.0"
#  define NS_UA_LADYBIRD \
       "Mozilla/5.0 (" NS_UA_PLATFORM_TOKEN ") AppleWebKit/537.36 " \
       "(KHTML, like Gecko) Chrome/" NS_CHROME_VERSION \
       " Safari/537.36 Ladybird/1.0"
#  define NS_UA_FIREFOX \
       "Mozilla/5.0 (" NS_UA_PLATFORM_TOKEN "; rv:143.0) " \
       "Gecko/20100101 Firefox/143.0"
#endif
#ifndef NS_UA_LADYBIRD
#  define NS_UA_LADYBIRD NS_USER_AGENT
#endif
#ifndef NS_UA_FIREFOX
#  define NS_UA_FIREFOX  NS_USER_AGENT
#endif

const char *ns_user_agent_for_mode(const char *compat_mode);
gboolean    ns_user_agent_has_client_hints(const char *user_agent);
gboolean    ns_net_is_mobile_mode(void);
const char *ns_net_navigator_platform(void);
const char *ns_net_ua_hint_platform(void);

typedef struct ns_response {
    long  status;
    char *final_url;
    char *content_type;
    char *content_disposition;
    char *csp_header;
    char *xframe_options;
    char *x_content_type_options;
    char *cors_allow_origin;
    char *refresh;
    char *content_language;
    char *raw_headers;
    GByteArray *body;
    char *error;
    char *tls_warning;
    char *remote_ip;
    char *next_hop_protocol;
    gint64 request_start_us;
    double request_start_real_ms;
    double domain_lookup_ms;
    double connect_ms;
    double tls_ms;
    double pretransfer_ms;
    double response_start_ms;
    double response_end_ms;
    int   security;
    int   redirect_count;
    char *handoff_url;
    gboolean cors_tainted;
    gpointer       document;
    gsize          document_bytes;
    GDestroyNotify document_free;
} ns_response;

void ns_response_free(ns_response *resp);

gboolean ns_net_header_begins_response(const char *line, gsize len,
                                       gboolean *in_block);

char *ns_build_error_page(const char *url, long status,
                          const char *transport_error);

void ns_net_init(void);
void ns_net_shutdown(void);

gboolean ns_net_idle(void);

char *ns_net_exe_dir(void);

typedef GBytes *(*ns_net_blob_resolver)(const char *url, char **out_type,
                                        gpointer user_data);
void ns_net_set_blob_resolver(ns_net_blob_resolver resolver, gpointer user_data);
void ns_net_csp_register(gconstpointer owner, const char *doc_url,
                         const char *const *headers);
void ns_net_csp_unregister(gconstpointer owner);
void ns_net_referrer_policy_register(gconstpointer owner, const char *doc_url,
                                     const char *value);
void ns_net_referrer_policy_unregister(gconstpointer owner);
void ns_net_coep_register(gconstpointer owner, const char *doc_url);
gboolean ns_net_document_cross_origin_isolated(const char *url,
                                               const char *raw_headers);
void ns_net_coep_unregister(gconstpointer owner);
void ns_net_connection_allowlist_register(gconstpointer owner,
                                          const char *doc_url,
                                          const char *header,
                                          gboolean replace);
void ns_net_connection_allowlist_unregister(gconstpointer owner);
gboolean ns_net_connection_allowlist_allows(const char *doc_url,
                                            const char *url);
gboolean ns_net_csp_allows(const char *doc_url, ns_csp_kind kind,
                           const char *url, const char *nonce,
                           gboolean parser_inserted);
gboolean ns_net_csp_registered(void);
gboolean ns_net_csp_inline_style_allows(const char *doc_url, const char *body,
                                        gsize body_len, const char *nonce,
                                        gboolean is_attribute);
gboolean ns_net_blob_url_visible_to(const char *blob_url, const char *doc_url,
                                    gboolean opaque_origin);

void ns_net_fetch_async(const char        *url,
                        const char        *top_url,
                        GCancellable      *cancellable,
                        GAsyncReadyCallback callback,
                        gpointer            user_data);

void ns_net_fetch_media_async(const char        *url,
                              const char        *top_url,
                              const char *const *client_headers,
                              GCancellable      *cancellable,
                              GAsyncReadyCallback callback,
                              gpointer            user_data);

void ns_net_preconnect_async(const char *url, const char *document_url);

void ns_net_request_async(const char         *url,
                          const char         *top_url,
                          const char         *method,
                          const void         *body,
                          gsize               body_len,
                          const char         *content_type,
                          const char *const  *extra_headers,
                          GCancellable       *cancellable,
                          GAsyncReadyCallback callback,
                          gpointer            user_data);

typedef void (*ns_net_chunk_fn)(gpointer user_data, const char *url,
                                long status, const char *raw_headers,
                                const guint8 *data, gsize len);

void ns_net_request_async_streaming(const char         *url,
                                    const char         *top_url,
                                    const char         *method,
                                    const void         *body,
                                    gsize               body_len,
                                    const char         *content_type,
                                    const char *const  *extra_headers,
                                    GCancellable       *cancellable,
                                    ns_net_chunk_fn     on_chunk,
                                    gpointer            chunk_data,
                                    GAsyncReadyCallback callback,
                                    gpointer            user_data);

void ns_net_request_async_document(const char         *url,
                                   const char         *top_url,
                                   const char         *method,
                                   const void         *body,
                                   gsize               body_len,
                                   const char         *content_type,
                                   const char *const  *extra_headers,
                                   ns_net_chunk_fn     on_chunk,
                                   gpointer            chunk_data,
                                   GAsyncReadyCallback callback,
                                   gpointer            user_data);

void ns_net_download_async(const char         *url,
                           const char         *top_url,
                           const char *const  *extra_headers,
                           GCancellable       *cancellable,
                           ns_net_chunk_fn     on_chunk,
                           gpointer            chunk_data,
                           GAsyncReadyCallback callback,
                           gpointer            user_data);

ns_response *ns_net_fetch_finish(GAsyncResult *result, GError **error);

typedef enum {
    NS_FETCH_DEST_DEFAULT = 0,
    NS_FETCH_DEST_SCRIPT,
    NS_FETCH_DEST_STYLE,
    NS_FETCH_DEST_IMAGE,
    NS_FETCH_DEST_FONT,
} ns_fetch_destination;

const char *const *ns_net_accept_headers_for(ns_fetch_destination dest);
const char *ns_net_fetch_priority_hint(const char *fetchpriority);
char **ns_net_headers_with_fetch_priority(const char *const *headers,
                                        const char *hint);
char **ns_net_image_request_headers(const char *url, const char *doc_url,
                                    const char *const *client_headers,
                                    const char *priority_hint,
                                    gboolean anonymous);
gboolean ns_net_crossorigin_is_anonymous(const char *crossorigin);
gboolean ns_net_crossorigin_uses_credentials(const char *crossorigin);
char **ns_net_module_request_headers(const char *url, const char *doc_url,
                                     gboolean use_credentials);

gboolean ns_net_request_shared(const char        *url,
                               const char        *top_url,
                               const char        *method,
                               const char *const *extra_headers);

char *ns_net_request_key(const char        *url,
                         const char        *top_url,
                         const char        *method,
                         const char *const *extra_headers);

void         ns_net_preload_expect(const char *key);
void         ns_net_preload_keep(const char *key, const ns_response *resp);
void         ns_net_preload_clear(void);
void         ns_net_preload_clear_except(const char *const *keep_keys);

typedef struct ns_net_link_hint {
    char *url;
    char *rel;
    char *as;
} ns_net_link_hint;

typedef void (*ns_net_early_hints_fn)(const char *document_url,
                                      GPtrArray  *hints);
void         ns_net_set_early_hints_handler(ns_net_early_hints_fn handler);

ns_response *ns_net_request_blocking(const char        *url,
                                     const char        *top_url,
                                     const char        *method,
                                     const void        *body,
                                     gsize              body_len,
                                     const char        *content_type,
                                     const char *const *extra_headers,
                                     GCancellable      *cancellable,
                                     GError           **error);

gboolean ns_net_hsts_should_upgrade(const char *host);
char    *ns_net_https_first_upgrade(const char *url);
gboolean ns_net_header_is_nosniff(const char *value);
char    *ns_net_referer_for(const char *url, const char *referrer_url,
                            ns_referer_policy policy);

void  ns_net_log_clear(void);
char *ns_net_log_dump(void);

char *ns_url_host_from(const char *url);
char *ns_url_origin_from(const char *url);
gboolean ns_url_same_origin(const char *a, const char *b);
gboolean ns_url_is_same_site(const char *a, const char *b);
char    *ns_host_registrable_domain(const char *host);
char *ns_net_raw_header_values(const char *raw, const char *name);
gboolean ns_url_is_http_or_https(const char *url);
gboolean ns_net_url_is_chrome_page(const char *url);
gboolean ns_net_url_is_privileged_page(const char *url);

gboolean ns_net_parse_refresh(const char *input, double *time_out,
                              char **url_out);

gboolean ns_data_url_decode(const char *url, GByteArray *out, guint64 budget,
                            char **out_content_type, gboolean *too_large);
gboolean ns_url_is_valid_absolute(const char *url);
char    *ns_url_strip_tracking_params(const char *url);
char    *ns_url_resolve(const char *base, const char *href);
char    *ns_url_resolve_len(const char *base, const char *href, size_t href_len);
char    *ns_url_set_component_len(const char *href, const char *component,
                                  const char *value, size_t value_len);

typedef struct ns_url_parts {
    char *href;
    char *protocol;
    char *origin;
    char *host;
    char *hostname;
    char *port;
    char *pathname;
    char *search;
    char *hash;
    char *username;
    char *password;
} ns_url_parts;

ns_url_parts *ns_url_parts_new(const char *url);
void          ns_url_parts_free(ns_url_parts *parts);
G_DEFINE_AUTOPTR_CLEANUP_FUNC(ns_url_parts, ns_url_parts_free)

char *ns_net_cookies_for_js(const char *url, const char *top_url);
char *ns_net_cookies_json_for_js(const char *url, const char *top_url);
char *ns_net_cookies_json_for_webdriver(const char *url);
gboolean ns_net_cookie_set_for_webdriver(const char *url, const char *set_cookie);
void  ns_net_cookie_store_from_js(const char *url, const char *top_url,
                                  const char *cookie);
void  ns_net_curl_apply_cookies(void *curl_handle, const char *url,
                                const char *origin, const char *top_url);

gboolean ns_net_history_clear_pending(void);
char    *ns_net_take_plugin_request(void);

void  ns_net_set_proxy_override(const char *proxy_url);
void  ns_net_set_allow_file_urls(gboolean allow);
void  ns_net_set_log_fetches(gboolean on);
void  ns_net_perf_snapshot(guint64 *fetches, guint64 *bytes,
                           double *sum_ms, double *span_ms);
void  ns_net_apply_curl_proxy(void *curl_handle, const char *url);
void  ns_net_apply_curl_tls(void *curl_handle);

typedef enum {
    NS_ADDRESS_SPACE_UNKNOWN = -1,
    NS_ADDRESS_SPACE_PUBLIC = 0,
    NS_ADDRESS_SPACE_PRIVATE = 1,
    NS_ADDRESS_SPACE_LOCAL = 2,
} ns_address_space;

typedef struct ns_net_address_guard {
    ns_address_space document_space;
    gboolean         blocked;
    gboolean         by_policy;
    gboolean         proxied;
} ns_net_address_guard;

void  ns_net_address_guard_init(ns_net_address_guard *guard,
                                const char *document_url,
                                const char *request_url);
void  ns_net_apply_curl_address_guard(void *curl_handle,
                                      ns_net_address_guard *guard);
const char *ns_net_address_guard_message(const ns_net_address_guard *guard);
void  ns_net_policy_set(gboolean offline, gboolean block_file,
                        gboolean block_private, const char *allow_hosts,
                        const char *deny_hosts);
gboolean ns_net_policy_allows(const char *url);
const char *ns_net_policy_message(void);


char *ns_multipart_boundary(void);

void  ns_form_set_submission_charset(const char *charset);
void  ns_form_urlencoded_append_pair(GString *out, gboolean *first,
                                     const char *name, const char *value);

G_END_DECLS

#endif
