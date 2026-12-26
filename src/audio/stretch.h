/* stretch.h: plays decoded stereo audio faster or slower without changing its pitch. */
#ifndef NS_AUDIO_STRETCH_H
#define NS_AUDIO_STRETCH_H

#include <stddef.h>

#define NS_STRETCH_MIN_RATE 0.25
#define NS_STRETCH_MAX_RATE 4.0

typedef struct ns_stretch ns_stretch;

typedef struct {
    const float *pcm;
    size_t       first;
    size_t       end;
} ns_stretch_source;

ns_stretch *ns_stretch_new(void);
void        ns_stretch_free(ns_stretch *s);
int         ns_stretch_active(const ns_stretch *s, double cursor);
double      ns_stretch_run(ns_stretch *s, const ns_stretch_source *src,
                           int sample_rate, double cursor, double speed,
                           float *out, int nframes);

#endif
