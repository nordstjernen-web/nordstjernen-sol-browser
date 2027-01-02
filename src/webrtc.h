/* Nordstjernen — WebRTC peer connections, data channels and media tracks over libdatachannel. */

#ifndef NS_WEBRTC_H
#define NS_WEBRTC_H

#include <glib.h>
#include "ns_quickjs.h"

G_BEGIN_DECLS

typedef struct ns_js ns_js;

void     ns_webrtc_install(JSContext *ctx, JSValueConst global);
void     ns_webrtc_free(ns_js *js);
gboolean ns_webrtc_realm_busy(const ns_js *js, JSContext *realm);
gboolean ns_webrtc_has_peers(const ns_js *js);
void     ns_webrtc_stop_ungranted(ns_js *js);

G_END_DECLS

#endif
