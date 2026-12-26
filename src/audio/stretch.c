/* stretch.c: plays decoded stereo audio faster or slower without changing its pitch. */
#include "stretch.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>

#define STRETCH_MAX_SAMPLE_RATE 192000
#define STRETCH_HOP_MS          10
#define STRETCH_SEARCH_MS       15
#define STRETCH_COARSE          4
#define STRETCH_MAX_HOP    (STRETCH_MAX_SAMPLE_RATE * STRETCH_HOP_MS / 1000)
#define STRETCH_MAX_SEARCH (STRETCH_MAX_SAMPLE_RATE * STRETCH_SEARCH_MS / 1000)
#define STRETCH_MAX_REGION (2 * STRETCH_MAX_SEARCH + 2 * STRETCH_MAX_HOP)

struct ns_stretch {
    int    sample_rate;
    int    hop;
    int    search;
    int64_t   natural;
    double cursor;
    int    running;
    int    ready;
    int    taken;
    float  fade[STRETCH_MAX_HOP];
    float  block[STRETCH_MAX_HOP * 2];
    float  wanted[2 * STRETCH_MAX_HOP / STRETCH_COARSE * 2];
    float  region[(STRETCH_MAX_REGION / STRETCH_COARSE + 1) * 2];
};

ns_stretch *
ns_stretch_new(void)
{
    return calloc(1, sizeof(ns_stretch));
}

void
ns_stretch_free(ns_stretch *s)
{
    free(s);
}

static void
stretch_configure(ns_stretch *s, int sample_rate)
{
    if (sample_rate > STRETCH_MAX_SAMPLE_RATE)
        sample_rate = STRETCH_MAX_SAMPLE_RATE;
    s->sample_rate = sample_rate;
    s->hop = sample_rate * STRETCH_HOP_MS / 1000;
    s->search = sample_rate * STRETCH_SEARCH_MS / 1000;
    for (int i = 0; i < s->hop; i++)
        s->fade[i] = 0.5f - 0.5f * cosf((float)M_PI * ((float)i + 0.5f) /
                                        (float)s->hop);
    s->running = 0;
}

static const float *
source_frame(const ns_stretch_source *src, int64_t at)
{
    static const float silence[2] = { 0.0f, 0.0f };
    if (at < (int64_t)src->first || at >= (int64_t)src->end) return silence;
    return src->pcm + (at - (int64_t)src->first) * 2;
}

static void
source_coarse(const ns_stretch_source *src, int64_t at, int count, float *out)
{
    for (int i = 0; i < count; i++) {
        float left = 0.0f, right = 0.0f;
        for (int k = 0; k < STRETCH_COARSE; k++) {
            const float *f = source_frame(src, at + i * STRETCH_COARSE + k);
            left += f[0];
            right += f[1];
        }
        out[i * 2 + 0] = left;
        out[i * 2 + 1] = right;
    }
}

static double
likeness(double product, double energy)
{
    return product / sqrt(energy + 1e-9);
}

static int
best_coarse_offset(ns_stretch *s, const ns_stretch_source *src, int64_t from)
{
    int window = 2 * s->hop / STRETCH_COARSE;
    int steps = 2 * s->search / STRETCH_COARSE;
    source_coarse(src, s->natural, window, s->wanted);
    source_coarse(src, from, window + steps, s->region);
    int best = steps / 2;
    double best_likeness = -HUGE_VAL;
    for (int at = 0; at <= steps - 1; at++) {
        const float *candidate = s->region + at * 2;
        double product = 0.0, energy = 0.0;
        for (int i = 0; i < window * 2; i++) {
            product += (double)(candidate[i] * s->wanted[i]);
            energy += (double)(candidate[i] * candidate[i]);
        }
        double like = likeness(product, energy);
        if (like > best_likeness) {
            best_likeness = like;
            best = at;
        }
    }
    return best * STRETCH_COARSE;
}

static int64_t
best_position(ns_stretch *s, const ns_stretch_source *src, int64_t target)
{
    int64_t from = target - s->search;
    int64_t near = from + best_coarse_offset(s, src, from);
    int64_t best = near;
    double best_likeness = -HUGE_VAL;
    for (int64_t at = near - STRETCH_COARSE; at <= near + STRETCH_COARSE; at++) {
        double product = 0.0, energy = 0.0;
        for (int i = 0; i < 2 * s->hop; i++) {
            const float *a = source_frame(src, at + i);
            const float *b = source_frame(src, s->natural + i);
            product += (double)(a[0] * b[0] + a[1] * b[1]);
            energy += (double)(a[0] * a[0] + a[1] * a[1]);
        }
        double like = likeness(product, energy);
        if (like > best_likeness) {
            best_likeness = like;
            best = at;
        }
    }
    return best;
}

static void
stretch_next_block(ns_stretch *s, const ns_stretch_source *src, double speed)
{
    int64_t target = llround(s->cursor);
    int64_t chosen = s->natural;
    if (speed == 1.0)
        chosen = target;
    else if (llabs(s->natural - target) > s->search)
        chosen = best_position(s, src, target);
    for (int i = 0; i < s->hop; i++) {
        const float *old = source_frame(src, s->natural + i);
        const float *new = source_frame(src, chosen + i);
        float in = s->fade[i];
        s->block[i * 2 + 0] = old[0] * (1.0f - in) + new[0] * in;
        s->block[i * 2 + 1] = old[1] * (1.0f - in) + new[1] * in;
    }
    s->natural = chosen + s->hop;
    s->ready = s->hop;
    s->taken = 0;
}

int
ns_stretch_active(const ns_stretch *s, double cursor)
{
    if (!s || !s->running || fabs(cursor - s->cursor) > 1.0) return 0;
    return s->taken < s->ready || s->natural != llround(s->cursor);
}

double
ns_stretch_run(ns_stretch *s, const ns_stretch_source *src, int sample_rate,
               double cursor, double speed, float *out, int nframes)
{
    if (s->sample_rate != sample_rate) stretch_configure(s, sample_rate);
    if (!s->running || fabs(cursor - s->cursor) > 1.0) {
        s->cursor = cursor;
        s->natural = llround(cursor);
        s->ready = s->taken = 0;
        s->running = 1;
    }
    for (int done = 0; done < nframes; done++) {
        if (s->taken >= s->ready) stretch_next_block(s, src, speed);
        out[done * 2 + 0] = s->block[s->taken * 2 + 0];
        out[done * 2 + 1] = s->block[s->taken * 2 + 1];
        s->taken++;
        s->cursor += speed;
    }
    return s->cursor;
}
