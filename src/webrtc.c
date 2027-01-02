/* Nordstjernen — WebRTC peer connections and data channels over libdatachannel. */

#include "webrtc.h"
#include "js_internal.h"
#include "webrtc_media.h"
#include "webrtc_video.h"

#include <string.h>
#include <rtc/rtc.h>

#define NS_RTC_SDP_MAX 262144
#define NS_RTC_MAX_PEERS 16
#define NS_RTC_MAX_CHANNELS 256
#define NS_RTC_MAX_QUEUED 4096

typedef enum {
    NS_RTC_EV_STATE,
    NS_RTC_EV_ICE,
    NS_RTC_EV_GATHERING,
    NS_RTC_EV_SIGNALING,
    NS_RTC_EV_CANDIDATE,
    NS_RTC_EV_DATACHANNEL,
    NS_RTC_EV_TRACK,
    NS_RTC_EV_OPEN,
    NS_RTC_EV_CLOSED,
    NS_RTC_EV_ERROR,
    NS_RTC_EV_MESSAGE,
    NS_RTC_EV_LOW,
} ns_rtc_event_kind;

typedef enum {
    NS_RTC_KIND_DATA = 1,
    NS_RTC_KIND_TRACK,
} ns_rtc_channel_kind;

static const char *const ns_rtc_event_names[] = {
    "state", "ice", "gathering", "signaling", "candidate", "datachannel",
    "track", "open", "closed", "error", "message", "low",
};

typedef struct ns_rtc_host ns_rtc_host;

typedef struct ns_rtc_peer {
    ns_rtc_host *host;
    int          pc;
    JSContext   *ctx;
    JSValue      callback;
    GHashTable  *channels;
    GHashTable  *pending_channels;
    ns_rtc_media *media;
    ns_rtc_video *video;
    gboolean     closed;
    gpointer     handle;
    guint        entered;
} ns_rtc_peer;

typedef struct ns_rtc_event {
    ns_rtc_event_kind kind;
    int               pc;
    int               id;
    int               number;
    char             *text;
    char             *extra;
    GBytes           *bytes;
} ns_rtc_event;

struct ns_rtc_host {
    gint          refs;
    ns_js        *js;
    GMainContext *context;
    GMutex        lock;
    GQueue        events;
    gboolean      wake_pending;
    gboolean      dead;
    GHashTable   *peers;
    GSource      *retry_source;
};

static GMutex      g_rtc_handles_lock;
static GCond       g_rtc_handles_idle;
static GHashTable *g_rtc_handles;
static guint       g_rtc_handle_next;

static void
ns_rtc_peer_publish(ns_rtc_peer *peer)
{
    g_mutex_lock(&g_rtc_handles_lock);
    if (!g_rtc_handles)
        g_rtc_handles = g_hash_table_new(g_direct_hash, g_direct_equal);
    do {
        peer->handle = GUINT_TO_POINTER(++g_rtc_handle_next);
    } while (!peer->handle ||
             g_hash_table_contains(g_rtc_handles, peer->handle));
    g_hash_table_insert(g_rtc_handles, peer->handle, peer);
    g_mutex_unlock(&g_rtc_handles_lock);
}

static ns_rtc_peer *
ns_rtc_peer_enter(gpointer handle)
{
    if (!handle) return NULL;
    g_mutex_lock(&g_rtc_handles_lock);
    ns_rtc_peer *peer = g_rtc_handles
        ? g_hash_table_lookup(g_rtc_handles, handle) : NULL;
    if (peer) peer->entered++;
    g_mutex_unlock(&g_rtc_handles_lock);
    return peer;
}

static void
ns_rtc_peer_leave(ns_rtc_peer *peer)
{
    if (!peer) return;
    g_mutex_lock(&g_rtc_handles_lock);
    if (--peer->entered == 0) g_cond_broadcast(&g_rtc_handles_idle);
    g_mutex_unlock(&g_rtc_handles_lock);
}

static void
ns_rtc_peer_retract(ns_rtc_peer *peer)
{
    g_mutex_lock(&g_rtc_handles_lock);
    g_hash_table_remove(g_rtc_handles, peer->handle);
    while (peer->entered > 0)
        g_cond_wait(&g_rtc_handles_idle, &g_rtc_handles_lock);
    g_mutex_unlock(&g_rtc_handles_lock);
}

static void
ns_rtc_event_free(ns_rtc_event *ev)
{
    if (!ev) return;
    g_free(ev->text);
    g_free(ev->extra);
    if (ev->bytes) g_bytes_unref(ev->bytes);
    g_free(ev);
}

static ns_rtc_host *
ns_rtc_host_ref(ns_rtc_host *host)
{
    g_atomic_int_inc(&host->refs);
    return host;
}

static void
ns_rtc_host_unref(gpointer data)
{
    ns_rtc_host *host = data;
    if (!g_atomic_int_dec_and_test(&host->refs)) return;
    ns_rtc_event *ev;
    while ((ev = g_queue_pop_head(&host->events))) ns_rtc_event_free(ev);
    g_main_context_unref(host->context);
    g_mutex_clear(&host->lock);
    g_free(host);
}

static gboolean ns_rtc_host_drain(gpointer data);

static void
ns_rtc_host_push(ns_rtc_host *host, ns_rtc_event *ev)
{
    g_mutex_lock(&host->lock);
    if (host->dead || host->events.length >= NS_RTC_MAX_QUEUED) {
        g_mutex_unlock(&host->lock);
        ns_rtc_event_free(ev);
        return;
    }
    g_queue_push_tail(&host->events, ev);
    gboolean wake = !host->wake_pending;
    host->wake_pending = TRUE;
    g_mutex_unlock(&host->lock);
    if (wake) {
        GSource *src = g_idle_source_new();
        g_source_set_priority(src, G_PRIORITY_DEFAULT);
        g_source_set_callback(src, ns_rtc_host_drain, ns_rtc_host_ref(host),
                              ns_rtc_host_unref);
        g_source_attach(src, host->context);
        g_source_unref(src);
    }
}

static ns_rtc_event *
ns_rtc_event_new(ns_rtc_event_kind kind, int pc, int id)
{
    ns_rtc_event *ev = g_new0(ns_rtc_event, 1);
    ev->kind = kind;
    ev->pc = pc;
    ev->id = id;
    return ev;
}

static void
ns_rtc_emit(gpointer handle, ns_rtc_event_kind kind, int id, int number,
            const char *text, const char *extra)
{
    ns_rtc_peer *peer = ns_rtc_peer_enter(handle);
    if (!peer) return;
    ns_rtc_event *ev = ns_rtc_event_new(kind, peer->pc, id);
    ev->number = number;
    ev->text = g_strdup(text);
    ev->extra = g_strdup(extra);
    ns_rtc_host_push(peer->host, ev);
    ns_rtc_peer_leave(peer);
}

static void RTC_API
ns_rtc_on_state(int pc, rtcState state, void *ptr)
{
    static const char *const names[] = {
        "new", "connecting", "connected", "disconnected", "failed", "closed",
    };
    (void)pc;
    if ((unsigned)state < G_N_ELEMENTS(names))
        ns_rtc_emit(ptr, NS_RTC_EV_STATE, 0, 0, names[state], NULL);
}

static void RTC_API
ns_rtc_on_ice_state(int pc, rtcIceState state, void *ptr)
{
    static const char *const names[] = {
        "new", "checking", "connected", "completed", "failed", "disconnected",
        "closed",
    };
    (void)pc;
    if ((unsigned)state < G_N_ELEMENTS(names))
        ns_rtc_emit(ptr, NS_RTC_EV_ICE, 0, 0, names[state], NULL);
}

static void RTC_API
ns_rtc_on_gathering(int pc, rtcGatheringState state, void *ptr)
{
    static const char *const names[] = { "new", "gathering", "complete" };
    (void)pc;
    if ((unsigned)state < G_N_ELEMENTS(names))
        ns_rtc_emit(ptr, NS_RTC_EV_GATHERING, 0, 0, names[state], NULL);
}

static void RTC_API
ns_rtc_on_signaling(int pc, rtcSignalingState state, void *ptr)
{
    static const char *const names[] = {
        "stable", "have-local-offer", "have-remote-offer",
        "have-local-pranswer", "have-remote-pranswer",
    };
    (void)pc;
    if ((unsigned)state < G_N_ELEMENTS(names))
        ns_rtc_emit(ptr, NS_RTC_EV_SIGNALING, 0, 0, names[state], NULL);
}

static void RTC_API
ns_rtc_on_candidate(int pc, const char *cand, const char *mid, void *ptr)
{
    (void)pc;
    ns_rtc_emit(ptr, NS_RTC_EV_CANDIDATE, 0, 0, cand, mid);
}

static void RTC_API
ns_rtc_on_open(int id, void *ptr)
{
    ns_rtc_emit(ptr, NS_RTC_EV_OPEN, id, 0, NULL, NULL);
}

static void RTC_API
ns_rtc_on_closed(int id, void *ptr)
{
    ns_rtc_emit(ptr, NS_RTC_EV_CLOSED, id, 0, NULL, NULL);
}

static void RTC_API
ns_rtc_on_error(int id, const char *error, void *ptr)
{
    ns_rtc_emit(ptr, NS_RTC_EV_ERROR, id, 0, error, NULL);
}

static void RTC_API
ns_rtc_on_low(int id, void *ptr)
{
    ns_rtc_emit(ptr, NS_RTC_EV_LOW, id, 0, NULL, NULL);
}

static void RTC_API
ns_rtc_on_message(int id, const char *message, int size, void *ptr)
{
    ns_rtc_peer *peer = ns_rtc_peer_enter(ptr);
    if (!peer) return;
    ns_rtc_event *ev = ns_rtc_event_new(NS_RTC_EV_MESSAGE, peer->pc, id);
    if (size < 0)
        ev->text = g_strdup(message ? message : "");
    else
        ev->bytes = g_bytes_new(message, (gsize)size);
    ns_rtc_host_push(peer->host, ev);
    ns_rtc_peer_leave(peer);
}

static void
ns_rtc_channel_listen(ns_rtc_peer *peer, int id)
{
    rtcSetUserPointer(id, peer->handle);
    rtcSetOpenCallback(id, ns_rtc_on_open);
    rtcSetClosedCallback(id, ns_rtc_on_closed);
    rtcSetErrorCallback(id, ns_rtc_on_error);
    rtcSetMessageCallback(id, ns_rtc_on_message);
    rtcSetBufferedAmountLowCallback(id, ns_rtc_on_low);
}

static gboolean
ns_rtc_peer_track_pending(ns_rtc_peer *peer, int id)
{
    g_mutex_lock(&peer->host->lock);
    gboolean live = !peer->closed && !peer->host->dead &&
        g_hash_table_size(peer->pending_channels) < NS_RTC_MAX_CHANNELS;
    if (live) g_hash_table_add(peer->pending_channels, GINT_TO_POINTER(id));
    g_mutex_unlock(&peer->host->lock);
    return live;
}

static void RTC_API
ns_rtc_on_datachannel(int pc, int dc, void *ptr)
{
    ns_rtc_peer *peer = ns_rtc_peer_enter(ptr);
    (void)pc;
    if (!peer || !ns_rtc_peer_track_pending(peer, dc)) {
        ns_rtc_peer_leave(peer);
        rtcSetUserPointer(dc, NULL);
        rtcDelete(dc);
        return;
    }
    ns_rtc_channel_listen(peer, dc);
    ns_rtc_peer_leave(peer);
    ns_rtc_emit(ptr, NS_RTC_EV_DATACHANNEL, dc, 0, NULL, NULL);
}

static void RTC_API
ns_rtc_on_track(int pc, int tr, void *ptr)
{
    ns_rtc_peer *peer = ns_rtc_peer_enter(ptr);
    char mid[64] = "";
    (void)pc;
    if (!peer || !ns_rtc_peer_track_pending(peer, tr)) {
        ns_rtc_peer_leave(peer);
        rtcSetUserPointer(tr, NULL);
        rtcDelete(tr);
        return;
    }
    rtcSetUserPointer(tr, peer->handle);
    rtcSetOpenCallback(tr, ns_rtc_on_open);
    rtcSetClosedCallback(tr, ns_rtc_on_closed);
    ns_rtc_peer_leave(peer);
    rtcGetTrackMid(tr, mid, sizeof mid);
    ns_rtc_emit(ptr, NS_RTC_EV_TRACK, tr, 0, mid, NULL);
}

static void *RTC_API
ns_rtc_on_media(int pc, const char *message, int size, void *ptr)
{
    ns_rtc_peer *peer = ns_rtc_peer_enter(ptr);
    (void)pc;
    if (!peer) return (void *)message;
    const guint8 *data = (const guint8 *)message;
    gboolean taken = FALSE;
    if (size >= 2 && data[1] >= 192 && data[1] <= 223)
        ns_rtc_video_rtcp(peer->video, data, size);
    else
        taken = ns_rtc_video_rtp(peer->video, data, size);
    if (!taken) taken = ns_rtc_media_incoming(peer->media, data, size);
    ns_rtc_peer_leave(peer);
    return taken ? NULL : (void *)message;
}

static ns_rtc_host *
ns_rtc_host_for(ns_js *js, gboolean create)
{
    if (!js) return NULL;
    if (js->webrtc || !create) return js->webrtc;
    ns_rtc_host *host = g_new0(ns_rtc_host, 1);
    host->refs = 1;
    host->js = js;
    GMainContext *context = g_main_context_get_thread_default();
    host->context = g_main_context_ref(context ? context
                                               : g_main_context_default());
    g_mutex_init(&host->lock);
    g_queue_init(&host->events);
    host->peers = g_hash_table_new(g_direct_hash, g_direct_equal);
    js->webrtc = host;
    return host;
}

static void
ns_rtc_peer_close(ns_rtc_peer *peer)
{
    g_mutex_lock(&peer->host->lock);
    if (peer->closed) {
        g_mutex_unlock(&peer->host->lock);
        return;
    }
    peer->closed = TRUE;
    GHashTable *pending = peer->pending_channels;
    peer->pending_channels = g_hash_table_new(g_direct_hash, g_direct_equal);
    g_mutex_unlock(&peer->host->lock);

    ns_rtc_media_stop(peer->media);
    ns_rtc_video_stop(peer->video);

    rtcSetMediaInterceptorCallback(peer->pc, NULL);
    rtcSetUserPointer(peer->pc, NULL);

    GHashTableIter it;
    gpointer key;
    g_hash_table_iter_init(&it, peer->channels);
    while (g_hash_table_iter_next(&it, &key, NULL)) {
        int id = GPOINTER_TO_INT(key);
        rtcSetUserPointer(id, NULL);
        rtcDelete(id);
    }
    g_hash_table_remove_all(peer->channels);

    g_hash_table_iter_init(&it, pending);
    while (g_hash_table_iter_next(&it, &key, NULL)) {
        int id = GPOINTER_TO_INT(key);
        rtcSetUserPointer(id, NULL);
        rtcDelete(id);
    }
    g_hash_table_destroy(pending);

    rtcDeletePeerConnection(peer->pc);
}

static void
ns_rtc_peer_free(ns_rtc_peer *peer)
{
    ns_rtc_peer_close(peer);
    ns_rtc_peer_retract(peer);
    ns_rtc_media_free(peer->media);
    ns_rtc_video_free(peer->video);
    JS_FreeValue(peer->ctx, peer->callback);
    g_hash_table_destroy(peer->channels);
    g_hash_table_destroy(peer->pending_channels);
    g_free(peer);
}

static JSValue
ns_rtc_event_payload(JSContext *ctx, const ns_rtc_event *ev)
{
    if (ev->bytes) {
        gsize len = 0;
        const guint8 *data = g_bytes_get_data(ev->bytes, &len);
        return JS_NewArrayBufferCopy(ctx, data ? data : (const guint8 *)"", len);
    }
    if (ev->text) return JS_NewString(ctx, ev->text);
    return JS_NULL;
}

static gboolean
ns_rtc_host_retry(gpointer data)
{
    ns_rtc_host *host = data;
    if (host->retry_source) {
        g_source_unref(host->retry_source);
        host->retry_source = NULL;
    }
    ns_rtc_host_drain(host);
    return G_SOURCE_REMOVE;
}

static gboolean
ns_rtc_host_drain(gpointer data)
{
    ns_rtc_host *host = data;
    if (host->dead || !host->js) return G_SOURCE_REMOVE;
    if (ns_js_page_busy(host->js)) {
        if (!host->retry_source) {
            GSource *src = g_timeout_source_new(5);
            g_source_set_callback(src, ns_rtc_host_retry,
                                  ns_rtc_host_ref(host), ns_rtc_host_unref);
            g_source_attach(src, host->context);
            host->retry_source = src;
        }
        return G_SOURCE_REMOVE;
    }
    for (;;) {
        g_mutex_lock(&host->lock);
        ns_rtc_event *ev = g_queue_pop_head(&host->events);
        if (!ev) host->wake_pending = FALSE;
        g_mutex_unlock(&host->lock);
        if (!ev) break;
        ns_rtc_peer *peer = g_hash_table_lookup(host->peers,
                                                GINT_TO_POINTER(ev->pc));
        if (peer && !JS_IsUndefined(peer->callback)) {
            JSContext *ctx = peer->ctx;
            JSValue cb = JS_DupValue(ctx, peer->callback);
            JSValue args[4] = {
                JS_NewString(ctx, ns_rtc_event_names[ev->kind]),
                JS_NewInt32(ctx, ev->id),
                ns_rtc_event_payload(ctx, ev),
                ev->extra ? JS_NewString(ctx, ev->extra) : JS_NULL,
            };
            ns_js_call_task(host->js, cb, 4, args, "WebRTC event");
            for (int i = 0; i < 4; i++) JS_FreeValue(ctx, args[i]);
            JS_FreeValue(ctx, cb);
        }
        ns_rtc_event_free(ev);
        if (host->dead) break;
    }
    return G_SOURCE_REMOVE;
}

static JSValue
ns_rtc_throw(JSContext *ctx, const char *what, int code)
{
    const char *why = code == RTC_ERR_INVALID ? "invalid argument"
                    : code == RTC_ERR_NOT_AVAIL ? "not available"
                    : code == RTC_ERR_TOO_SMALL ? "result too large"
                    : "operation failed";
    return JS_ThrowTypeError(ctx, "WebRTC %s: %s", what, why);
}

static ns_rtc_peer *
ns_rtc_peer_by_id(JSContext *ctx, int32_t id)
{
    ns_rtc_host *host = ns_rtc_host_for(js_from_ctx(ctx), FALSE);
    if (!host) return NULL;
    ns_rtc_peer *peer = g_hash_table_lookup(host->peers, GINT_TO_POINTER(id));
    return peer && !peer->closed && peer->ctx == ctx ? peer : NULL;
}

static ns_rtc_peer *
ns_rtc_peer_arg(JSContext *ctx, JSValueConst v)
{
    int32_t id = 0;
    if (JS_ToInt32(ctx, &id, v)) return NULL;
    return ns_rtc_peer_by_id(ctx, id);
}

static ns_rtc_peer *
ns_rtc_channel_arg(JSContext *ctx, JSValueConst peer_v, JSValueConst id_v,
                   ns_rtc_channel_kind kind, int *out_id)
{
    int32_t peer_id = 0, id = 0;
    if (JS_ToInt32(ctx, &peer_id, peer_v) || JS_ToInt32(ctx, &id, id_v))
        return NULL;
    ns_rtc_peer *peer = ns_rtc_peer_by_id(ctx, peer_id);
    if (!peer || GPOINTER_TO_INT(g_hash_table_lookup(
                     peer->channels, GINT_TO_POINTER(id))) != (int)kind)
        return NULL;
    *out_id = id;
    return peer;
}

static JSValue
ns_rtc_create(JSContext *ctx, JSValueConst this_val, int argc,
              JSValueConst *argv)
{
    (void)this_val;
    ns_js *js = js_from_ctx(ctx);
    ns_rtc_host *host = ns_rtc_host_for(js, TRUE);
    if (!host || argc < 3 || !JS_IsFunction(ctx, argv[2]))
        return JS_ThrowTypeError(ctx, "WebRTC is not available");
    if (g_hash_table_size(host->peers) >= NS_RTC_MAX_PEERS)
        return JS_ThrowTypeError(ctx, "Too many peer connections");

    GPtrArray *servers = g_ptr_array_new_with_free_func(g_free);
    uint32_t count = JS_IsArray(argv[0]) ? ns_js_array_length(ctx, argv[0]) : 0;
    for (uint32_t i = 0; i < count && i < 32; i++) {
        JSValue item = JS_GetPropertyUint32(ctx, argv[0], i);
        const char *url = JS_ToCString(ctx, item);
        if (url && *url) g_ptr_array_add(servers, g_strdup(url));
        if (url) JS_FreeCString(ctx, url);
        JS_FreeValue(ctx, item);
    }

    rtcConfiguration config;
    memset(&config, 0, sizeof config);
    config.iceServers = (const char **)servers->pdata;
    config.iceServersCount = (int)servers->len;
    config.iceTransportPolicy = JS_ToBool(ctx, argv[1])
        ? RTC_TRANSPORT_POLICY_RELAY : RTC_TRANSPORT_POLICY_ALL;
    config.disableAutoNegotiation = true;
    config.forceMediaTransport = true;
    int pc = rtcCreatePeerConnection(&config);
    g_ptr_array_free(servers, TRUE);
    if (pc < 0) return ns_rtc_throw(ctx, "peer connection", pc);

    ns_rtc_peer *peer = g_new0(ns_rtc_peer, 1);
    peer->host = host;
    peer->pc = pc;
    peer->ctx = ctx;
    peer->callback = JS_DupValue(ctx, argv[2]);
    peer->channels = g_hash_table_new(g_direct_hash, g_direct_equal);
    peer->pending_channels = g_hash_table_new(g_direct_hash, g_direct_equal);
    peer->media = ns_rtc_media_new();
    peer->video = ns_rtc_video_new();
    g_hash_table_insert(host->peers, GINT_TO_POINTER(pc), peer);

    ns_rtc_peer_publish(peer);
    rtcSetUserPointer(pc, peer->handle);
    rtcSetStateChangeCallback(pc, ns_rtc_on_state);
    rtcSetIceStateChangeCallback(pc, ns_rtc_on_ice_state);
    rtcSetGatheringStateChangeCallback(pc, ns_rtc_on_gathering);
    rtcSetSignalingStateChangeCallback(pc, ns_rtc_on_signaling);
    rtcSetLocalCandidateCallback(pc, ns_rtc_on_candidate);
    rtcSetDataChannelCallback(pc, ns_rtc_on_datachannel);
    rtcSetTrackCallback(pc, ns_rtc_on_track);
    rtcSetMediaInterceptorCallback(pc, ns_rtc_on_media);
    return JS_NewInt32(ctx, pc);
}

static JSValue
ns_rtc_close(JSContext *ctx, JSValueConst this_val, int argc,
             JSValueConst *argv)
{
    (void)this_val;
    ns_rtc_peer *peer = argc > 0 ? ns_rtc_peer_arg(ctx, argv[0]) : NULL;
    if (!peer) return JS_UNDEFINED;
    ns_rtc_host *host = peer->host;
    g_hash_table_remove(host->peers, GINT_TO_POINTER(peer->pc));
    ns_rtc_peer_free(peer);
    return JS_UNDEFINED;
}

typedef int (*ns_rtc_sdp_fn)(int pc, char *buffer, int size);

static JSValue
ns_rtc_sdp_result(JSContext *ctx, ns_rtc_peer *peer, ns_rtc_sdp_fn fn,
                  const char *what)
{
    char *buffer = g_malloc(NS_RTC_SDP_MAX);
    int n = fn(peer->pc, buffer, NS_RTC_SDP_MAX);
    JSValue out = n == RTC_ERR_NOT_AVAIL ? JS_NULL
                : n < 0 ? ns_rtc_throw(ctx, what, n)
                : JS_NewString(ctx, buffer);
    g_free(buffer);
    return out;
}

static JSValue
ns_rtc_offer(JSContext *ctx, JSValueConst this_val, int argc,
             JSValueConst *argv)
{
    (void)this_val;
    ns_rtc_peer *peer = argc > 0 ? ns_rtc_peer_arg(ctx, argv[0]) : NULL;
    if (!peer) return JS_ThrowTypeError(ctx, "The peer connection is closed");
    return ns_rtc_sdp_result(ctx, peer, rtcCreateOffer, "offer");
}

static JSValue
ns_rtc_answer(JSContext *ctx, JSValueConst this_val, int argc,
              JSValueConst *argv)
{
    (void)this_val;
    ns_rtc_peer *peer = argc > 0 ? ns_rtc_peer_arg(ctx, argv[0]) : NULL;
    if (!peer) return JS_ThrowTypeError(ctx, "The peer connection is closed");
    return ns_rtc_sdp_result(ctx, peer, rtcCreateAnswer, "answer");
}

static JSValue
ns_rtc_local(JSContext *ctx, JSValueConst this_val, int argc,
             JSValueConst *argv)
{
    (void)this_val;
    ns_rtc_peer *peer = argc > 0 ? ns_rtc_peer_arg(ctx, argv[0]) : NULL;
    if (!peer) return JS_NULL;
    return ns_rtc_sdp_result(ctx, peer, rtcGetLocalDescription, "description");
}

static JSValue
ns_rtc_remote(JSContext *ctx, JSValueConst this_val, int argc,
              JSValueConst *argv)
{
    (void)this_val;
    ns_rtc_peer *peer = argc > 0 ? ns_rtc_peer_arg(ctx, argv[0]) : NULL;
    if (!peer) return JS_NULL;
    return ns_rtc_sdp_result(ctx, peer, rtcGetRemoteDescription, "description");
}

static JSValue
ns_rtc_set_local(JSContext *ctx, JSValueConst this_val, int argc,
                 JSValueConst *argv)
{
    (void)this_val;
    int32_t peer_id = 0;
    if (argc <= 0 || JS_ToInt32(ctx, &peer_id, argv[0]))
        return JS_ThrowTypeError(ctx, "The peer connection is closed");
    const char *type = argc > 1 && JS_IsString(argv[1])
        ? JS_ToCString(ctx, argv[1]) : NULL;
    ns_rtc_peer *peer = ns_rtc_peer_by_id(ctx, peer_id);
    if (!peer) {
        if (type) JS_FreeCString(ctx, type);
        return JS_ThrowTypeError(ctx, "The peer connection is closed");
    }
    int r = rtcSetLocalDescription(peer->pc, type);
    if (type) JS_FreeCString(ctx, type);
    if (r < 0) return ns_rtc_throw(ctx, "setLocalDescription", r);
    return JS_UNDEFINED;
}

static JSValue
ns_rtc_set_remote(JSContext *ctx, JSValueConst this_val, int argc,
                  JSValueConst *argv)
{
    (void)this_val;
    int32_t peer_id = 0;
    if (argc <= 2 || JS_ToInt32(ctx, &peer_id, argv[0]))
        return JS_ThrowTypeError(ctx, "The peer connection is closed");
    const char *sdp = JS_ToCString(ctx, argv[1]);
    const char *type = JS_ToCString(ctx, argv[2]);
    ns_rtc_peer *peer = ns_rtc_peer_by_id(ctx, peer_id);
    if (!peer) {
        if (sdp) JS_FreeCString(ctx, sdp);
        if (type) JS_FreeCString(ctx, type);
        return JS_ThrowTypeError(ctx, "The peer connection is closed");
    }
    int r = sdp && type ? rtcSetRemoteDescription(peer->pc, sdp, type)
                        : RTC_ERR_INVALID;
    if (sdp) JS_FreeCString(ctx, sdp);
    if (type) JS_FreeCString(ctx, type);
    if (r < 0) return ns_rtc_throw(ctx, "setRemoteDescription", r);
    return JS_UNDEFINED;
}

static JSValue
ns_rtc_add_candidate(JSContext *ctx, JSValueConst this_val, int argc,
                     JSValueConst *argv)
{
    (void)this_val;
    int32_t peer_id = 0;
    if (argc <= 1 || JS_ToInt32(ctx, &peer_id, argv[0]))
        return JS_ThrowTypeError(ctx, "The peer connection is closed");
    const char *cand = JS_ToCString(ctx, argv[1]);
    const char *mid = argc > 2 && JS_IsString(argv[2])
        ? JS_ToCString(ctx, argv[2]) : NULL;
    ns_rtc_peer *peer = ns_rtc_peer_by_id(ctx, peer_id);
    if (!peer) {
        if (cand) JS_FreeCString(ctx, cand);
        if (mid) JS_FreeCString(ctx, mid);
        return JS_ThrowTypeError(ctx, "The peer connection is closed");
    }
    int r = cand ? rtcAddRemoteCandidate(peer->pc, cand, mid) : RTC_ERR_INVALID;
    if (cand) JS_FreeCString(ctx, cand);
    if (mid) JS_FreeCString(ctx, mid);
    if (r < 0) return ns_rtc_throw(ctx, "addIceCandidate", r);
    return JS_UNDEFINED;
}

static gboolean
ns_rtc_flag(JSContext *ctx, JSValueConst obj, const char *name)
{
    JSValue v = JS_GetPropertyStr(ctx, obj, name);
    gboolean out = JS_ToBool(ctx, v) > 0;
    JS_FreeValue(ctx, v);
    return out;
}

static int
ns_rtc_number(JSContext *ctx, JSValueConst obj, const char *name)
{
    JSValue v = JS_GetPropertyStr(ctx, obj, name);
    int32_t out = -1;
    if (JS_IsNumber(v)) JS_ToInt32(ctx, &out, v);
    JS_FreeValue(ctx, v);
    return out;
}

static JSValue
ns_rtc_channel_create(JSContext *ctx, JSValueConst this_val, int argc,
                      JSValueConst *argv)
{
    (void)this_val;
    int32_t peer_id = 0;
    if (argc <= 2 || JS_ToInt32(ctx, &peer_id, argv[0]) ||
        !ns_rtc_peer_by_id(ctx, peer_id))
        return JS_ThrowTypeError(ctx, "The peer connection is closed");
    const char *label = JS_ToCString(ctx, argv[1]);
    JSValue protocol_v = JS_GetPropertyStr(ctx, argv[2], "protocol");
    const char *protocol = JS_IsString(protocol_v)
        ? JS_ToCString(ctx, protocol_v) : NULL;
    int lifetime = ns_rtc_number(ctx, argv[2], "maxPacketLifeTime");
    int retransmits = ns_rtc_number(ctx, argv[2], "maxRetransmits");
    int stream = ns_rtc_number(ctx, argv[2], "id");

    rtcDataChannelInit init;
    memset(&init, 0, sizeof init);
    init.reliability.unordered = !ns_rtc_flag(ctx, argv[2], "ordered");
    init.reliability.unreliable = lifetime >= 0 || retransmits >= 0;
    init.reliability.maxPacketLifeTime = lifetime >= 0 ? (unsigned)lifetime : 0;
    init.reliability.maxRetransmits = retransmits >= 0 ? (unsigned)retransmits : 0;
    init.protocol = protocol;
    init.negotiated = ns_rtc_flag(ctx, argv[2], "negotiated");
    init.manualStream = stream >= 0 && stream < 65535;
    init.stream = init.manualStream ? (uint16_t)stream : 0;
    ns_rtc_peer *peer = ns_rtc_peer_by_id(ctx, peer_id);
    if (!peer || g_hash_table_size(peer->channels) >= NS_RTC_MAX_CHANNELS) {
        if (label) JS_FreeCString(ctx, label);
        if (protocol) JS_FreeCString(ctx, protocol);
        JS_FreeValue(ctx, protocol_v);
        return JS_ThrowTypeError(ctx, !peer ? "The peer connection is closed"
                                            : "Too many data channels");
    }
    int dc = label ? rtcCreateDataChannelEx(peer->pc, label, &init)
                   : RTC_ERR_INVALID;
    if (label) JS_FreeCString(ctx, label);
    if (protocol) JS_FreeCString(ctx, protocol);
    JS_FreeValue(ctx, protocol_v);
    if (dc < 0) return ns_rtc_throw(ctx, "createDataChannel", dc);
    g_hash_table_insert(peer->channels, GINT_TO_POINTER(dc),
                        GINT_TO_POINTER(NS_RTC_KIND_DATA));
    ns_rtc_channel_listen(peer, dc);
    return JS_NewInt32(ctx, dc);
}

static JSValue
ns_rtc_channel_adopt(JSContext *ctx, JSValueConst this_val, int argc,
                     JSValueConst *argv)
{
    (void)this_val;
    int32_t peer_id = 0, id = 0;
    if (argc <= 1 || JS_ToInt32(ctx, &peer_id, argv[0]) ||
        JS_ToInt32(ctx, &id, argv[1]) || id <= 0)
        return JS_NULL;
    ns_rtc_peer *peer = ns_rtc_peer_by_id(ctx, peer_id);
    if (!peer || id == peer->pc || rtcGetUserPointer(id) != peer->handle)
        return JS_NULL;
    if (!g_hash_table_contains(peer->channels, GINT_TO_POINTER(id)) &&
        g_hash_table_size(peer->channels) >= NS_RTC_MAX_CHANNELS)
        return JS_NULL;
    g_mutex_lock(&peer->host->lock);
    g_hash_table_remove(peer->pending_channels, GINT_TO_POINTER(id));
    g_mutex_unlock(&peer->host->lock);

    char label[256] = "", protocol[256] = "", mid[64] = "";
    gboolean track = rtcGetTrackMid(id, mid, sizeof mid) >= 0;
    g_hash_table_insert(peer->channels, GINT_TO_POINTER(id),
                        GINT_TO_POINTER(track ? NS_RTC_KIND_TRACK
                                              : NS_RTC_KIND_DATA));
    rtcReliability rel;
    memset(&rel, 0, sizeof rel);
    JSValue info = JS_NewObject(ctx);
    if (track) {
        JS_SetPropertyStr(ctx, info, "mid", JS_NewString(ctx, mid));
        char *sdp = g_malloc(NS_RTC_SDP_MAX);
        if (rtcGetTrackDescription(id, sdp, NS_RTC_SDP_MAX) >= 0)
            JS_SetPropertyStr(ctx, info, "sdp", JS_NewString(ctx, sdp));
        g_free(sdp);
        return info;
    }
    rtcGetDataChannelLabel(id, label, sizeof label);
    rtcGetDataChannelProtocol(id, protocol, sizeof protocol);
    rtcGetDataChannelReliability(id, &rel);
    JS_SetPropertyStr(ctx, info, "label", JS_NewString(ctx, label));
    JS_SetPropertyStr(ctx, info, "protocol", JS_NewString(ctx, protocol));
    JS_SetPropertyStr(ctx, info, "id",
                      JS_NewInt32(ctx, rtcGetDataChannelStream(id)));
    JS_SetPropertyStr(ctx, info, "ordered", JS_NewBool(ctx, !rel.unordered));
    JS_SetPropertyStr(ctx, info, "open", JS_NewBool(ctx, rtcIsOpen(id)));
    return info;
}

static JSValue
ns_rtc_channel_send(JSContext *ctx, JSValueConst this_val, int argc,
                    JSValueConst *argv)
{
    (void)this_val;
    int id = 0;
    if (argc < 3 || !ns_rtc_channel_arg(ctx, argv[0], argv[1], NS_RTC_KIND_DATA, &id))
        return JS_ThrowTypeError(ctx, "The data channel is closed");
    int r;
    if (JS_IsString(argv[2])) {
        const char *text = JS_ToCString(ctx, argv[2]);
        r = text ? rtcSendMessage(id, text, -1) : RTC_ERR_INVALID;
        if (text) JS_FreeCString(ctx, text);
    } else {
        const uint8_t *data = NULL;
        size_t len = 0;
        JSValue holder = JS_UNDEFINED;
        if (!ns_js_value_bytes(ctx, argv[2], &data, &len, &holder))
            return JS_ThrowTypeError(ctx, "Data channel payload is not binary");
        r = len <= G_MAXINT ? rtcSendMessage(id, (const char *)data, (int)len)
                            : RTC_ERR_INVALID;
        JS_FreeValue(ctx, holder);
    }
    if (r < 0) return ns_rtc_throw(ctx, "send", r);
    return JS_UNDEFINED;
}

static JSValue
ns_rtc_channel_close(JSContext *ctx, JSValueConst this_val, int argc,
                     JSValueConst *argv)
{
    (void)this_val;
    int id = 0;
    if (argc < 2 || !ns_rtc_channel_arg(ctx, argv[0], argv[1], NS_RTC_KIND_DATA, &id))
        return JS_UNDEFINED;
    rtcClose(id);
    return JS_UNDEFINED;
}

static JSValue
ns_rtc_channel_buffered(JSContext *ctx, JSValueConst this_val, int argc,
                        JSValueConst *argv)
{
    (void)this_val;
    int id = 0;
    if (argc < 2 || !ns_rtc_channel_arg(ctx, argv[0], argv[1], NS_RTC_KIND_DATA, &id))
        return JS_NewInt32(ctx, 0);
    int32_t threshold = -1;
    if (argc > 2 && JS_IsNumber(argv[2]) &&
        !JS_ToInt32(ctx, &threshold, argv[2]) && threshold >= 0)
        rtcSetBufferedAmountLowThreshold(id, threshold);
    int n = rtcGetBufferedAmount(id);
    return JS_NewInt32(ctx, n > 0 ? n : 0);
}

static JSValue
ns_rtc_track_add(JSContext *ctx, JSValueConst this_val, int argc,
                 JSValueConst *argv)
{
    (void)this_val;
    int32_t peer_id = 0;
    if (argc <= 1 || JS_ToInt32(ctx, &peer_id, argv[0]) ||
        !ns_rtc_peer_by_id(ctx, peer_id))
        return JS_ThrowTypeError(ctx, "The peer connection is closed");
    const char *sdp = JS_ToCString(ctx, argv[1]);
    ns_rtc_peer *peer = ns_rtc_peer_by_id(ctx, peer_id);
    if (!peer || g_hash_table_size(peer->channels) >= NS_RTC_MAX_CHANNELS) {
        if (sdp) JS_FreeCString(ctx, sdp);
        return JS_ThrowTypeError(ctx, !peer ? "The peer connection is closed"
                                            : "Too many media sections");
    }
    int tr = sdp ? rtcAddTrack(peer->pc, sdp) : RTC_ERR_INVALID;
    if (sdp) JS_FreeCString(ctx, sdp);
    if (tr < 0) return ns_rtc_throw(ctx, "addTransceiver", tr);
    g_hash_table_insert(peer->channels, GINT_TO_POINTER(tr),
                        GINT_TO_POINTER(NS_RTC_KIND_TRACK));
    rtcSetUserPointer(tr, peer->handle);
    rtcSetOpenCallback(tr, ns_rtc_on_open);
    rtcSetClosedCallback(tr, ns_rtc_on_closed);
    return JS_NewInt32(ctx, tr);
}

static JSValue
ns_rtc_pair(JSContext *ctx, JSValueConst this_val, int argc,
            JSValueConst *argv)
{
    (void)this_val;
    ns_rtc_peer *peer = argc > 0 ? ns_rtc_peer_arg(ctx, argv[0]) : NULL;
    char local[512] = "", remote[512] = "";
    if (!peer || rtcGetSelectedCandidatePair(peer->pc, local, sizeof local,
                                             remote, sizeof remote) < 0)
        return JS_NULL;
    JSValue out = JS_NewArray(ctx);
    JS_SetPropertyUint32(ctx, out, 0, JS_NewString(ctx, local));
    JS_SetPropertyUint32(ctx, out, 1, JS_NewString(ctx, remote));
    return out;
}

static JSValue
ns_rtc_audio_receive(JSContext *ctx, JSValueConst this_val, int argc,
                     JSValueConst *argv)
{
    (void)this_val;
    int32_t peer_id = 0, pt = -1;
    if (argc > 1 && !JS_ToInt32(ctx, &peer_id, argv[0]) &&
        !JS_ToInt32(ctx, &pt, argv[1]) && pt >= 0 && pt < 128) {
        ns_rtc_peer *peer = ns_rtc_peer_by_id(ctx, peer_id);
        if (peer) ns_rtc_media_receive_audio(peer->media, pt);
    }
    return JS_UNDEFINED;
}

static JSValue
ns_rtc_audio_play(JSContext *ctx, JSValueConst this_val, int argc,
                  JSValueConst *argv)
{
    (void)this_val;
    int32_t peer_id = 0;
    if (argc > 1 && !JS_ToInt32(ctx, &peer_id, argv[0])) {
        gboolean play = JS_ToBool(ctx, argv[1]) > 0;
        ns_rtc_peer *peer = ns_rtc_peer_by_id(ctx, peer_id);
        if (peer) ns_rtc_media_play_audio(peer->media, play);
    }
    return JS_UNDEFINED;
}

static JSValue
ns_rtc_audio_send(JSContext *ctx, JSValueConst this_val, int argc,
                  JSValueConst *argv)
{
    (void)this_val;
    int32_t peer_id = 0;
    if (argc <= 1 || JS_ToInt32(ctx, &peer_id, argv[0])) return JS_FALSE;
    int track = 0;
    uint32_t ssrc = 0;
    int32_t pt = -1, ext = 0;
    gboolean on = JS_ToBool(ctx, argv[1]) > 0 && argc > 5 &&
                  ns_rtc_channel_arg(ctx, JS_NewInt32(ctx, peer_id), argv[2],
                                     NS_RTC_KIND_TRACK, &track) &&
                  !JS_ToUint32(ctx, &ssrc, argv[3]) &&
                  !JS_ToInt32(ctx, &pt, argv[4]) &&
                  !JS_ToInt32(ctx, &ext, argv[5]) && pt >= 0 && pt < 128 &&
                  ns_js_mic_granted(js_from_ctx(ctx), ctx);
    ns_rtc_peer *peer = ns_rtc_peer_by_id(ctx, peer_id);
    if (!peer) return JS_FALSE;
    ns_rtc_media_send_audio(peer->media, on, track, ssrc, pt, ext);
    return JS_NewBool(ctx, on);
}

static JSValue
ns_rtc_video_receive_js(JSContext *ctx, JSValueConst this_val, int argc,
                        JSValueConst *argv)
{
    (void)this_val;
    int32_t peer_id = 0;
    if (argc <= 5 || JS_ToInt32(ctx, &peer_id, argv[0]) ||
        !ns_rtc_peer_by_id(ctx, peer_id))
        return JS_NULL;
    int32_t pt = -1, mid_ext = 0;
    int track = -1;
    guint32 ssrcs[8];
    int n_ssrcs = 0;
    if (JS_ToInt32(ctx, &pt, argv[2]) || JS_ToInt32(ctx, &mid_ext, argv[5]) ||
        pt < 0 || pt > 127)
        return JS_NULL;
    for (uint32_t i = 0; i < G_N_ELEMENTS(ssrcs) && JS_IsObject(argv[3]); i++) {
        JSValue item = JS_GetPropertyUint32(ctx, argv[3], i);
        uint32_t ssrc = 0;
        gboolean have = JS_IsNumber(item) && !JS_ToUint32(ctx, &ssrc, item);
        JS_FreeValue(ctx, item);
        if (!have) break;
        ssrcs[n_ssrcs++] = ssrc;
    }
    if (!JS_IsNumber(argv[4]) ||
        !ns_rtc_channel_arg(ctx, JS_NewInt32(ctx, peer_id), argv[4],
                            NS_RTC_KIND_TRACK, &track))
        track = -1;
    const char *mid = JS_ToCString(ctx, argv[1]);
    ns_rtc_peer *peer = ns_rtc_peer_by_id(ctx, peer_id);
    const char *token = (peer && mid)
        ? ns_rtc_video_receive(peer->video, mid, pt, ssrcs, n_ssrcs, track, mid_ext)
        : NULL;
    JS_FreeCString(ctx, mid);
    return token ? JS_NewString(ctx, token) : JS_NULL;
}

static JSValue
ns_rtc_video_send_js(JSContext *ctx, JSValueConst this_val, int argc,
                     JSValueConst *argv)
{
    (void)this_val;
    int32_t peer_id = 0;
    if (argc <= 1 || JS_ToInt32(ctx, &peer_id, argv[0])) return JS_FALSE;
    int track = 0;
    uint32_t ssrc = 0;
    int32_t pt = -1;
    gboolean on = JS_ToBool(ctx, argv[1]) > 0 && argc > 4 &&
                  ns_rtc_channel_arg(ctx, JS_NewInt32(ctx, peer_id), argv[2],
                                     NS_RTC_KIND_TRACK, &track) &&
                  !JS_ToUint32(ctx, &ssrc, argv[3]) &&
                  !JS_ToInt32(ctx, &pt, argv[4]) && pt >= 0 && pt < 128 &&
                  ns_js_camera_granted(js_from_ctx(ctx), ctx);
    ns_rtc_peer *peer = ns_rtc_peer_by_id(ctx, peer_id);
    if (!peer) return JS_FALSE;
    ns_rtc_video_send(peer->video, on, track, ssrc, pt);
    return JS_NewBool(ctx, on);
}

static JSValue
ns_rtc_video_stats_js(JSContext *ctx, JSValueConst this_val, int argc,
                      JSValueConst *argv)
{
    (void)this_val;
    ns_rtc_peer *peer = argc > 0 ? ns_rtc_peer_arg(ctx, argv[0]) : NULL;
    if (!peer) return JS_NULL;
    ns_rtc_video_stats stats;
    ns_rtc_video_stats_get(peer->video, &stats);
    const struct { const char *name; double value; } fields[] = {
        { "ssrcReceived", stats.ssrc_received },
        { "packetsReceived", stats.packets_received },
        { "bytesReceived", stats.bytes_received },
        { "framesDecoded", stats.frames_decoded },
        { "keyFramesDecoded", stats.key_frames_decoded },
        { "packetsLost", stats.packets_lost },
        { "pliSent", stats.pli_sent },
        { "widthReceived", stats.width_received },
        { "heightReceived", stats.height_received },
        { "packetsSent", stats.packets_sent },
        { "bytesSent", stats.bytes_sent },
        { "framesEncoded", stats.frames_encoded },
        { "keyFramesEncoded", stats.key_frames_encoded },
        { "pliReceived", stats.pli_received },
        { "widthSent", stats.width_sent },
        { "heightSent", stats.height_sent },
    };
    JSValue out = JS_NewObject(ctx);
    for (gsize i = 0; i < G_N_ELEMENTS(fields); i++)
        JS_SetPropertyStr(ctx, out, fields[i].name,
                          JS_NewFloat64(ctx, fields[i].value));
    return out;
}

static JSValue
ns_rtc_audio_stats_js(JSContext *ctx, JSValueConst this_val, int argc,
                      JSValueConst *argv)
{
    (void)this_val;
    ns_rtc_peer *peer = argc > 0 ? ns_rtc_peer_arg(ctx, argv[0]) : NULL;
    if (!peer) return JS_NULL;
    ns_rtc_audio_stats stats;
    ns_rtc_media_audio_stats(peer->media, &stats);
    JSValue out = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, out, "ssrcReceived",
                      JS_NewUint32(ctx, stats.ssrc_received));
    JS_SetPropertyStr(ctx, out, "packetsReceived",
                      JS_NewUint32(ctx, stats.packets_received));
    JS_SetPropertyStr(ctx, out, "bytesReceived",
                      JS_NewUint32(ctx, stats.bytes_received));
    JS_SetPropertyStr(ctx, out, "levelReceived",
                      JS_NewInt32(ctx, stats.level_received));
    JS_SetPropertyStr(ctx, out, "packetsSent",
                      JS_NewUint32(ctx, stats.packets_sent));
    JS_SetPropertyStr(ctx, out, "bytesSent", JS_NewUint32(ctx, stats.bytes_sent));
    JS_SetPropertyStr(ctx, out, "levelSent", JS_NewInt32(ctx, stats.level_sent));
    return out;
}

void
ns_webrtc_install(JSContext *ctx, JSValueConst global)
{
    JSValue api = JS_NewObject(ctx);
    ns_bind_fn(ctx, api, "create",          ns_rtc_create,           3);
    ns_bind_fn(ctx, api, "close",           ns_rtc_close,            1);
    ns_bind_fn(ctx, api, "offer",           ns_rtc_offer,            1);
    ns_bind_fn(ctx, api, "answer",          ns_rtc_answer,           1);
    ns_bind_fn(ctx, api, "local",           ns_rtc_local,            1);
    ns_bind_fn(ctx, api, "remote",          ns_rtc_remote,           1);
    ns_bind_fn(ctx, api, "setLocal",        ns_rtc_set_local,        2);
    ns_bind_fn(ctx, api, "setRemote",       ns_rtc_set_remote,       3);
    ns_bind_fn(ctx, api, "addCandidate",    ns_rtc_add_candidate,    3);
    ns_bind_fn(ctx, api, "channelCreate",   ns_rtc_channel_create,   3);
    ns_bind_fn(ctx, api, "channelAdopt",    ns_rtc_channel_adopt,    2);
    ns_bind_fn(ctx, api, "channelSend",     ns_rtc_channel_send,     3);
    ns_bind_fn(ctx, api, "channelClose",    ns_rtc_channel_close,    2);
    ns_bind_fn(ctx, api, "channelBuffered", ns_rtc_channel_buffered, 3);
    ns_bind_fn(ctx, api, "trackAdd",        ns_rtc_track_add,        2);
    ns_bind_fn(ctx, api, "pair",            ns_rtc_pair,             1);
    ns_bind_fn(ctx, api, "audioReceive",    ns_rtc_audio_receive,    2);
    ns_bind_fn(ctx, api, "audioPlay",       ns_rtc_audio_play,       2);
    ns_bind_fn(ctx, api, "audioSend",       ns_rtc_audio_send,       6);
    ns_bind_fn(ctx, api, "audioStats",      ns_rtc_audio_stats_js,   1);
    ns_bind_fn(ctx, api, "videoReceive",    ns_rtc_video_receive_js, 6);
    ns_bind_fn(ctx, api, "videoSend",       ns_rtc_video_send_js,    5);
    ns_bind_fn(ctx, api, "videoStats",      ns_rtc_video_stats_js,   1);
    JSAtom atom = JS_NewAtom(ctx, "__nd_rtc");
    JS_DefinePropertyValue(ctx, global, atom, api,
                           JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
    JS_FreeAtom(ctx, atom);
}

gboolean
ns_webrtc_realm_busy(const ns_js *js, JSContext *realm)
{
    const ns_rtc_host *host = js ? js->webrtc : NULL;
    if (!host) return FALSE;
    GHashTableIter it;
    gpointer value;
    g_hash_table_iter_init(&it, host->peers);
    while (g_hash_table_iter_next(&it, NULL, &value))
        if (((ns_rtc_peer *)value)->ctx == realm) return TRUE;
    return FALSE;
}

gboolean
ns_webrtc_has_peers(const ns_js *js)
{
    return js && js->webrtc && g_hash_table_size(js->webrtc->peers) > 0;
}

void
ns_webrtc_stop_ungranted(ns_js *js)
{
    ns_rtc_host *host = js ? js->webrtc : NULL;
    if (!host) return;
    GHashTableIter it;
    gpointer value;
    g_hash_table_iter_init(&it, host->peers);
    while (g_hash_table_iter_next(&it, NULL, &value)) {
        ns_rtc_peer *peer = value;
        if (!ns_js_mic_granted(js, peer->ctx))
            ns_rtc_media_send_audio(peer->media, FALSE, 0, 0, 0, 0);
        if (!ns_js_camera_granted(js, peer->ctx))
            ns_rtc_video_send(peer->video, FALSE, 0, 0, 0);
    }
}

void
ns_webrtc_free(ns_js *js)
{
    ns_rtc_host *host = js ? js->webrtc : NULL;
    if (!host) return;
    g_mutex_lock(&host->lock);
    host->dead = TRUE;
    g_mutex_unlock(&host->lock);
    GHashTableIter it;
    gpointer value;
    g_hash_table_iter_init(&it, host->peers);
    while (g_hash_table_iter_next(&it, NULL, &value))
        ns_rtc_peer_free(value);
    g_hash_table_destroy(host->peers);
    host->peers = NULL;
    if (host->retry_source) {
        g_source_destroy(host->retry_source);
        g_source_unref(host->retry_source);
        host->retry_source = NULL;
    }
    host->js = NULL;
    js->webrtc = NULL;
    ns_rtc_host_unref(host);
}
