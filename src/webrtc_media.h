/* Nordstjernen — WebRTC media: Opus audio over RTP, captured and played through SDL. */

#ifndef NS_WEBRTC_MEDIA_H
#define NS_WEBRTC_MEDIA_H

#include <glib.h>

G_BEGIN_DECLS

typedef struct ns_rtc_media ns_rtc_media;

typedef struct ns_rtc_audio_stats {
    guint ssrc_received;
    guint packets_received;
    guint bytes_received;
    int   level_received;
    guint packets_sent;
    guint bytes_sent;
    int   level_sent;
} ns_rtc_audio_stats;

void          ns_rtc_put32(guint8 *p, guint32 v);

ns_rtc_media *ns_rtc_media_new(void);
void          ns_rtc_media_stop(ns_rtc_media *media);
void          ns_rtc_media_free(ns_rtc_media *media);
gboolean      ns_rtc_media_incoming(ns_rtc_media *media, const guint8 *data,
                                    int size);
void          ns_rtc_media_receive_audio(ns_rtc_media *media, int payload_type);
void          ns_rtc_media_audio_stats(ns_rtc_media *media,
                                       ns_rtc_audio_stats *out);
void          ns_rtc_media_play_audio(ns_rtc_media *media, gboolean playing);
void          ns_rtc_media_send_audio(ns_rtc_media *media, gboolean on, int track,
                                      guint32 ssrc, int payload_type,
                                      int level_ext);

G_END_DECLS

#endif
