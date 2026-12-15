/* audio_output_null.h: the timer-paced mixer thread an output falls back to without a sound device. */
#ifndef NS_AUDIO_OUTPUT_NULL_H
#define NS_AUDIO_OUTPUT_NULL_H

typedef int (*ns_audio_feed_fn)(void);

int  ns_audio_null_start(ns_audio_feed_fn feed, int rate);
void ns_audio_null_set_rate(int rate);
void ns_audio_null_stop(void);
void ns_audio_null_lock(void);
void ns_audio_null_unlock(void);

#endif
