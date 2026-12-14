/* Nordstjernen — WebRTC video: VP8 over RTP, decoded into textures and encoded from the camera. */

#ifndef NS_WEBRTC_VIDEO_H
#define NS_WEBRTC_VIDEO_H

#include <glib.h>

#include "texture.h"

G_BEGIN_DECLS

typedef struct ns_rtc_video ns_rtc_video;

typedef struct ns_rtc_video_stats {
    guint ssrc_received;
    guint packets_received;
    guint bytes_received;
    guint frames_decoded;
    guint key_frames_decoded;
    guint packets_lost;
    guint pli_sent;
    int   width_received;
    int   height_received;
    guint packets_sent;
    guint bytes_sent;
    guint frames_encoded;
    guint key_frames_encoded;
    guint pli_received;
    int   width_sent;
    int   height_sent;
} ns_rtc_video_stats;

ns_rtc_video *ns_rtc_video_new(void);
void          ns_rtc_video_stop(ns_rtc_video *video);
void          ns_rtc_video_free(ns_rtc_video *video);
gboolean      ns_rtc_video_rtp(ns_rtc_video *video, const guint8 *data, int size);
void          ns_rtc_video_rtcp(ns_rtc_video *video, const guint8 *data, int size);
const char   *ns_rtc_video_receive(ns_rtc_video *video, const char *mid,
                                   int payload_type, const guint32 *ssrcs,
                                   int n_ssrcs, int track, int mid_ext);
void          ns_rtc_video_send(ns_rtc_video *video, gboolean on, int track,
                                guint32 ssrc, int payload_type);
void          ns_rtc_video_stats_get(ns_rtc_video *video, ns_rtc_video_stats *out);
ns_texture   *ns_rtc_video_frame(const char *token, guint *serial);

G_END_DECLS

#endif
