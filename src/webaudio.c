/* Nordstjernen — Web Audio graph rendering, offline and to the audio helper (QuickJS).
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */
#include "js_internal.h"

#include <math.h>
#include <string.h>

#include <glib.h>

#define NS_WA_MAX_DEPTH 32
#define NS_WA_MAX_NODE_RENDERS 4096
#define NS_WA_MAX_SCRATCH_FRAMES (G_GUINT64_CONSTANT(1) << 28)

typedef struct ns_wa_walk {
    int      depth;
    guint    renders_left;
    gboolean realtime;
    double   t0;
    int      channel;
    double   chunk;
    gboolean failed;
} ns_wa_walk;

static void ns_wa_render(JSContext *ctx, JSValueConst node, uint32_t frames,
                         double rate, float *out, ns_wa_walk *walk);

static JSValue
ns_wa_or_undefined(JSContext *ctx, JSValue v)
{
    if (!JS_IsException(v)) return v;
    JS_FreeValue(ctx, JS_GetException(ctx));
    return JS_UNDEFINED;
}

static JSValue
ns_wa_get(JSContext *ctx, JSValueConst obj, const char *name)
{
    return ns_wa_or_undefined(ctx, JS_GetPropertyStr(ctx, obj, name));
}

static JSValue
ns_wa_get_index(JSContext *ctx, JSValueConst arr, uint32_t i)
{
    return ns_wa_or_undefined(ctx, JS_GetPropertyUint32(ctx, arr, i));
}

static uint32_t
ns_wa_length(JSContext *ctx, JSValueConst arr)
{
    if (!JS_IsObject(arr)) return 0;
    uint32_t n = ns_js_array_length(ctx, arr);
    if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
    return n;
}

static double
ns_wa_num(JSContext *ctx, JSValueConst obj, const char *name, double dflt)
{
    JSValue v = JS_GetPropertyStr(ctx, obj, name);
    if (JS_IsException(v)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return dflt;
    }
    double d = dflt;
    if (!JS_IsUndefined(v) && !JS_IsNull(v) && JS_ToFloat64(ctx, &d, v) < 0) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        d = dflt;
    }
    JS_FreeValue(ctx, v);
    return d;
}

static char *
ns_wa_str(JSContext *ctx, JSValueConst obj, const char *name)
{
    JSValue v = JS_GetPropertyStr(ctx, obj, name);
    if (JS_IsException(v)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return g_strdup("");
    }
    const char *s = JS_ToCString(ctx, v);
    if (!s && JS_HasException(ctx))
        JS_FreeValue(ctx, JS_GetException(ctx));
    char *r = g_strdup(s ? s : "");
    if (s) JS_FreeCString(ctx, s);
    JS_FreeValue(ctx, v);
    return r;
}

static float *
ns_wa_float32(JSContext *ctx, JSValueConst arr, uint32_t *count)
{
    *count = 0;
    if (!JS_IsObject(arr)) return NULL;
    size_t off = 0, blen = 0, bpe = 0, total = 0;
    JSValue buf = JS_GetTypedArrayBuffer(ctx, arr, &off, &blen, &bpe);
    if (JS_IsException(buf)) { JS_FreeValue(ctx, JS_GetException(ctx)); return NULL; }
    uint8_t *base = JS_GetArrayBuffer(ctx, &total, buf);
    if (!base && JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
    JS_FreeValue(ctx, buf);
    if (!base || bpe != sizeof(float) || off > total || blen > total - off)
        return NULL;
    if ((off % sizeof(float)) != 0) return NULL;
    *count = (uint32_t)(blen / sizeof(float));
    return (float *)(void *)(base + off);
}

static double *
ns_wa_float64(JSContext *ctx, JSValueConst arr, uint32_t *count)
{
    *count = 0;
    if (!JS_IsObject(arr)) return NULL;
    size_t off = 0, blen = 0, bpe = 0, total = 0;
    JSValue buf = JS_GetTypedArrayBuffer(ctx, arr, &off, &blen, &bpe);
    if (JS_IsException(buf)) { JS_FreeValue(ctx, JS_GetException(ctx)); return NULL; }
    uint8_t *base = JS_GetArrayBuffer(ctx, &total, buf);
    if (!base && JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
    JS_FreeValue(ctx, buf);
    if (!base || bpe != sizeof(double) || off > total || blen > total - off)
        return NULL;
    if (((uintptr_t)(base + off) % _Alignof(double)) != 0) return NULL;
    *count = (uint32_t)MIN(blen / sizeof(double), (size_t)G_MAXUINT32);
    return (double *)(void *)(base + off);
}

/* A zeroed Float64Array of n elements from the realm's constructor. */
static JSValue
ns_wa_new_float64(JSContext *ctx, uint32_t n)
{
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue ctor = ns_wa_get(ctx, global, "Float64Array");
    JS_FreeValue(ctx, global);
    JSValue arg = JS_NewInt64(ctx, n);
    JSValue arr = JS_IsFunction(ctx, ctor)
        ? JS_CallConstructor(ctx, ctor, 1, &arg) : JS_UNDEFINED;
    JS_FreeValue(ctx, arg);
    JS_FreeValue(ctx, ctor);
    if (JS_IsException(arr)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        arr = JS_UNDEFINED;
    }
    return arr;
}

/* ---- AudioParam automation ------------------------------------------------
 * Events live in param._ev, a Float64Array of [type, value, time, timeConstant]
 * quads sorted by time, with param._evn in use; param._base is the value
 * before the first event.  While events are pending the renderer writes the
 * computed value to param.value and remembers it in param._shown; a script
 * assignment to value (no longer matching _shown) cancels the automation, as
 * setting value does in browsers.  Params evaluate k-rate, at the start of
 * each rendered chunk. */

#define NS_WA_MAX_EVENTS 4096

enum {
    NS_WA_EV_SET,
    NS_WA_EV_LINEAR,
    NS_WA_EV_EXPO,
    NS_WA_EV_TARGET,
};

/* Reads the event count and drops the automation if script assigned value. */
static uint32_t
ns_wa_param_sync(JSContext *ctx, JSValueConst p)
{
    double count = ns_wa_num(ctx, p, "_evn", 0.0);
    if (!(count >= 1.0)) return 0;
    uint32_t n = count >= NS_WA_MAX_EVENTS ? NS_WA_MAX_EVENTS : (uint32_t)count;
    double shown = ns_wa_num(ctx, p, "_shown", NAN);
    double value = ns_wa_num(ctx, p, "value", NAN);
    if (!isnan(shown) && value != shown) {
        JS_SetPropertyStr(ctx, p, "_evn", JS_NewInt32(ctx, 0));
        JS_SetPropertyStr(ctx, p, "_shown", JS_UNDEFINED);
        return 0;
    }
    return n;
}

/* Value of the automation at time t.  With prune, drops events that no longer
 * matter (render time only moves forward) and updates the count. */
static double
ns_wa_param_eval(double *ev, uint32_t *pn, double base, double t,
                 gboolean prune)
{
    uint32_t n = *pn;
    double pv = base, pt = 0.0;
    gboolean target = FALSE;
    double tv = 0.0, tc = 1.0, tt = 0.0, tv0 = 0.0;
    gboolean settled = FALSE;
    uint32_t settle = 0;
    double v = base;
    uint32_t i = 0;
    for (; i < n; i++) {
        const double *e = ev + 4 * i;
        int type = e[0] >= NS_WA_EV_SET && e[0] <= NS_WA_EV_TARGET
                 ? (int)e[0] : NS_WA_EV_SET;
        double ev_v = e[1], et = e[2];
        gboolean ramp = type == NS_WA_EV_LINEAR || type == NS_WA_EV_EXPO;
        if (target && !ramp) {
            double until = MIN(et, t);
            pv = tv + (tv0 - tv) * exp(-(until - tt) / tc);
            pt = until;
        }
        target = FALSE;     /* a ramp takes over from the target's start */
        if (et > t) {
            double span = et - pt;
            double frac = span > 0 ? (t - pt) / span : 1.0;
            frac = CLAMP(frac, 0.0, 1.0);
            if (type == NS_WA_EV_LINEAR)
                v = pv + (ev_v - pv) * frac;
            else if (type == NS_WA_EV_EXPO && pv * ev_v > 0)
                v = pv * pow(ev_v / pv, frac);
            else
                v = pv;
            break;
        }
        if (type == NS_WA_EV_TARGET) {
            target = TRUE;
            tv = ev_v;
            tc = e[3] > 0 ? e[3] : 1e-9;
            tt = et;
            tv0 = pv;
            pt = et;
        } else {
            pv = ev_v;
            pt = et;
            settled = TRUE;
            settle = i;
        }
    }
    if (i == n) {
        v = target ? tv + (tv0 - tv) * exp(-(t - tt) / tc) : pv;
        if (prune && (!target || (t - tt) > 10.0 * tc)) {
            /* Every event has passed: the param holds a plain value again. */
            *pn = 0;
            return target ? tv : v;
        }
    }
    if (prune && settled) {
        if (settle > 0) {
            memmove(ev, ev + 4 * settle, (size_t)(n - settle) * 4 * sizeof(double));
            n -= settle;
        }
        ev[0] = NS_WA_EV_SET;
        *pn = n;
    }
    return v;
}

/* Reads node[name] as an AudioParam's value at time t, applying automation. */
static double
ns_wa_param_at(JSContext *ctx, JSValueConst node, const char *name,
               double dflt, double t)
{
    JSValue p = ns_wa_get(ctx, node, name);
    if (!JS_IsObject(p)) { JS_FreeValue(ctx, p); return dflt; }
    double v = ns_wa_num(ctx, p, "value", dflt);
    uint32_t n = ns_wa_param_sync(ctx, p);
    if (n) {
        double base = ns_wa_num(ctx, p, "_base", v);
        JSValue arr = ns_wa_get(ctx, p, "_ev");
        uint32_t cap = 0;
        double *ev = ns_wa_float64(ctx, arr, &cap);
        if (ev && n <= cap / 4) {
            v = ns_wa_param_eval(ev, &n, base, t, TRUE);
            if (!isfinite(v)) v = dflt;
            JS_SetPropertyStr(ctx, p, "_evn", JS_NewInt32(ctx, (int32_t)n));
            JS_SetPropertyStr(ctx, p, "value", JS_NewFloat64(ctx, v));
            JS_SetPropertyStr(ctx, p, "_shown",
                              n ? JS_NewFloat64(ctx, v) : JS_UNDEFINED);
        } else {
            JS_SetPropertyStr(ctx, p, "_evn", JS_NewInt32(ctx, 0));
        }
        JS_FreeValue(ctx, arr);
    }
    JS_FreeValue(ctx, p);
    return v;
}

/* Reads an argument as a finite double, throwing TypeError otherwise. */
static int
ns_wa_arg_finite(JSContext *ctx, int argc, JSValueConst *argv, int i,
                 double *out)
{
    double d = NAN;
    if (i < argc && JS_ToFloat64(ctx, &d, argv[i]) < 0) return -1;
    if (!isfinite(d)) {
        JS_ThrowTypeError(ctx, "AudioParam: argument %d is not a finite number",
                          i + 1);
        return -1;
    }
    *out = d;
    return 0;
}

/* Inserts an event after any existing events at the same time. */
static void
ns_wa_param_insert(JSContext *ctx, JSValueConst p, int type, double value,
                   double time, double tc)
{
    uint32_t n = ns_wa_param_sync(ctx, p);
    if (n == 0) {
        double cur = ns_wa_num(ctx, p, "value", 0.0);
        JS_SetPropertyStr(ctx, p, "_base", JS_NewFloat64(ctx, cur));
        /* A ramp or target with nothing before it starts now, from the
         * current value, not from time zero. */
        if (type != NS_WA_EV_SET) {
            JSValue ac = ns_wa_get(ctx, p, "_ac");
            double now = JS_IsObject(ac) ? ns_wa_num(ctx, ac, "currentTime", 0.0)
                                         : 0.0;
            JS_FreeValue(ctx, ac);
            if (isfinite(now) && now > 0 && now < time) {
                ns_wa_param_insert(ctx, p, NS_WA_EV_SET, cur, now, 0.0);
                n = ns_wa_param_sync(ctx, p);
            }
        }
    }
    if (n >= NS_WA_MAX_EVENTS) return;
    JSValue arr = ns_wa_get(ctx, p, "_ev");
    uint32_t cap = 0;
    if (!ns_wa_float64(ctx, arr, &cap) || cap < (n + 1) * 4) {
        uint32_t want = MAX(16u, (n + 1) * 8);
        JSValue grown = ns_wa_new_float64(ctx, want);
        uint32_t gcap = 0, ocap = 0;
        double *gev = ns_wa_float64(ctx, grown, &gcap);
        const double *old = ns_wa_float64(ctx, arr, &ocap);
        if (!gev || gcap < want) {
            JS_FreeValue(ctx, grown);
            JS_FreeValue(ctx, arr);
            return;
        }
        if (old && n <= ocap / 4) memmove(gev, old, (size_t)n * 4 * sizeof(double));
        else n = 0;
        JS_FreeValue(ctx, arr);
        JS_SetPropertyStr(ctx, p, "_ev", JS_DupValue(ctx, grown));
        arr = grown;
    }
    /* Borrow only now: setting _ev above may have run script. */
    double *ev = ns_wa_float64(ctx, arr, &cap);
    if (!ev || cap < (n + 1) * 4) {
        JS_FreeValue(ctx, arr);
        return;
    }
    uint32_t at = n;
    while (at > 0 && ev[4 * (at - 1) + 2] > time) at--;
    memmove(ev + 4 * (at + 1), ev + 4 * at, (size_t)(n - at) * 4 * sizeof(double));
    ev[4 * at + 0] = type;
    ev[4 * at + 1] = value;
    ev[4 * at + 2] = time;
    ev[4 * at + 3] = tc;
    JS_FreeValue(ctx, arr);
    JS_SetPropertyStr(ctx, p, "_evn", JS_NewInt32(ctx, (int32_t)(n + 1)));
    double shown = ns_wa_num(ctx, p, "value", 0.0);
    JS_SetPropertyStr(ctx, p, "_shown", JS_NewFloat64(ctx, shown));
}

/* Removes events at or after time; with hold, keeps the value reached there. */
static void
ns_wa_param_cancel(JSContext *ctx, JSValueConst p, double time, gboolean hold)
{
    uint32_t n = ns_wa_param_sync(ctx, p);
    if (!n) return;
    double base = ns_wa_num(ctx, p, "_base", 0.0);
    JSValue arr = ns_wa_get(ctx, p, "_ev");
    uint32_t cap = 0;
    double *ev = ns_wa_float64(ctx, arr, &cap);
    double held = NAN;
    if (ev && n <= cap / 4) {
        if (hold) {
            uint32_t m = n;
            held = ns_wa_param_eval(ev, &m, base, time, FALSE);
        }
        uint32_t keep = 0;
        while (keep < n && ev[4 * keep + 2] < time) keep++;
        n = keep;
    } else {
        n = 0;
    }
    JS_FreeValue(ctx, arr);
    JS_SetPropertyStr(ctx, p, "_evn", JS_NewInt32(ctx, (int32_t)n));
    if (hold && isfinite(held))
        ns_wa_param_insert(ctx, p, NS_WA_EV_SET, held, time, 0.0);
}

/* AudioParam automation methods; magic selects the method.  Each returns this. */
static JSValue
ns_wa_param_method(JSContext *ctx, JSValueConst this_val, int argc,
                   JSValueConst *argv, int magic)
{
    double value = 0.0, time = 0.0, extra = 0.0;
    switch (magic) {
    case 0: /* setValueAtTime(value, startTime) */
    case 1: /* linearRampToValueAtTime(value, endTime) */
    case 2: /* exponentialRampToValueAtTime(value, endTime) */
        if (ns_wa_arg_finite(ctx, argc, argv, 0, &value) < 0 ||
            ns_wa_arg_finite(ctx, argc, argv, 1, &time) < 0)
            return JS_EXCEPTION;
        if (time < 0)
            return JS_ThrowRangeError(ctx, "AudioParam: time must not be negative");
        if (magic == 2 && value == 0.0)
            return JS_ThrowRangeError(ctx,
                "exponentialRampToValueAtTime: value must not be zero");
        ns_wa_param_insert(ctx, this_val,
                           magic == 0 ? NS_WA_EV_SET
                           : magic == 1 ? NS_WA_EV_LINEAR : NS_WA_EV_EXPO,
                           value, time, 0.0);
        break;
    case 3: /* setTargetAtTime(target, startTime, timeConstant) */
        if (ns_wa_arg_finite(ctx, argc, argv, 0, &value) < 0 ||
            ns_wa_arg_finite(ctx, argc, argv, 1, &time) < 0 ||
            ns_wa_arg_finite(ctx, argc, argv, 2, &extra) < 0)
            return JS_EXCEPTION;
        if (time < 0 || extra < 0)
            return JS_ThrowRangeError(ctx,
                "setTargetAtTime: time and timeConstant must not be negative");
        ns_wa_param_insert(ctx, this_val,
                           extra == 0 ? NS_WA_EV_SET : NS_WA_EV_TARGET,
                           value, time, extra);
        break;
    case 4: { /* setValueCurveAtTime(values, startTime, duration) */
        if (ns_wa_arg_finite(ctx, argc, argv, 1, &time) < 0 ||
            ns_wa_arg_finite(ctx, argc, argv, 2, &extra) < 0)
            return JS_EXCEPTION;
        if (time < 0 || extra <= 0)
            return JS_ThrowRangeError(ctx,
                "setValueCurveAtTime: bad start time or duration");
        uint32_t len = argc >= 1 ? ns_js_array_length(ctx, argv[0]) : 0;
        if (len < 2)
            return JS_ThrowTypeError(ctx,
                "setValueCurveAtTime: curve needs at least two values");
        /* Sample the curve into at most 64 linear segments. */
        uint32_t steps = MIN(len - 1, 64u);
        for (uint32_t s = 0; s <= steps; s++) {
            uint32_t k = (uint32_t)((uint64_t)s * (len - 1) / steps);
            JSValue item = JS_GetPropertyUint32(ctx, argv[0], k);
            double cv = 0.0;
            int rc = JS_ToFloat64(ctx, &cv, item);
            JS_FreeValue(ctx, item);
            if (rc < 0) return JS_EXCEPTION;
            if (!isfinite(cv)) cv = 0.0;
            ns_wa_param_insert(ctx, this_val,
                               s == 0 ? NS_WA_EV_SET : NS_WA_EV_LINEAR, cv,
                               time + extra * s / steps, 0.0);
        }
        break;
    }
    case 5: /* cancelScheduledValues(cancelTime) */
    case 6: /* cancelAndHoldAtTime(cancelTime) */
        if (ns_wa_arg_finite(ctx, argc, argv, 0, &time) < 0)
            return JS_EXCEPTION;
        if (time < 0)
            return JS_ThrowRangeError(ctx, "AudioParam: time must not be negative");
        ns_wa_param_cancel(ctx, this_val, time, magic == 6);
        break;
    default:
        break;
    }
    return JS_DupValue(ctx, this_val);
}

void
ns_webaudio_bind_param(JSContext *ctx, JSValueConst param)
{
    static const struct { const char *name; int argc; } methods[] = {
        { "setValueAtTime", 2 },
        { "linearRampToValueAtTime", 2 },
        { "exponentialRampToValueAtTime", 2 },
        { "setTargetAtTime", 3 },
        { "setValueCurveAtTime", 3 },
        { "cancelScheduledValues", 1 },
        { "cancelAndHoldAtTime", 1 },
    };
    for (gsize i = 0; i < G_N_ELEMENTS(methods); i++)
        JS_SetPropertyStr(ctx, param, methods[i].name,
            JS_NewCFunctionMagic(ctx, ns_wa_param_method, methods[i].name,
                                 methods[i].argc, JS_CFUNC_generic_magic,
                                 (int)i));
}

/* An AudioParam's value for the chunk being rendered: at its start time in
 * real time, at time zero for an offline render. */
static double
ns_wa_param(JSContext *ctx, JSValueConst node, const char *name, double dflt,
            const ns_wa_walk *walk)
{
    return ns_wa_param_at(ctx, node, name, dflt,
                          walk->realtime ? walk->t0 : 0.0);
}

static void
ns_wa_window(JSContext *ctx, JSValueConst node, uint32_t frames, double rate,
             const ns_wa_walk *walk, uint32_t *first, uint32_t *last)
{
    double start = ns_wa_num(ctx, node, "_startTime", -1.0);
    double stop = ns_wa_num(ctx, node, "_stopTime", -1.0);
    *first = 0;
    *last = frames;
    if (!(start >= 0)) { *last = 0; return; }
    if (walk->realtime) {
        double f = ceil((start - walk->t0) * rate);
        *first = f <= 0 ? 0 : f >= frames ? frames : (uint32_t)f;
        if (stop >= 0) {
            double e = ceil((stop - walk->t0) * rate);
            uint32_t ue = e <= 0 ? 0 : e >= frames ? frames : (uint32_t)e;
            if (ue < *last) *last = ue;
        }
        if (*last < *first) *last = *first;
        return;
    }
    if (start > 0) {
        double f = start * rate;
        *first = f >= frames ? frames : (uint32_t)f;
    }
    if (stop >= 0) {
        double f = stop * rate;
        uint32_t e = f >= frames ? frames : (uint32_t)f;
        if (e < *last) *last = e;
    }
    if (*last < *first) *last = *first;
}

static void
ns_wa_oscillator(JSContext *ctx, JSValueConst node, uint32_t frames,
                 double rate, float *out, const ns_wa_walk *walk)
{
    double freq = ns_wa_param(ctx, node, "frequency", 440.0, walk);
    double detune = ns_wa_param(ctx, node, "detune", 0.0, walk);
    double f = freq * pow(2.0, detune / 1200.0);
    if (!(f > 0) || f > rate * 0.5) f = f > 0 ? rate * 0.5 : 0.0;
    char *type = ns_wa_str(ctx, node, "type");
    uint32_t first, last;
    ns_wa_window(ctx, node, frames, rate, walk, &first, &last);
    double step = f / rate, phase = 0.0;
    if (walk->realtime) {
        /* Carry the phase over from the previous chunk, so a frequency that
         * changes (automation) stays continuous instead of clicking.  The
         * left and right passes of one chunk start from the same phase. */
        double chunk = ns_wa_num(ctx, node, "_phChunk", -1.0);
        if (chunk == walk->chunk) {
            phase = ns_wa_num(ctx, node, "_phStart", 0.0);
        } else {
            double end = ns_wa_num(ctx, node, "_phEnd", NAN);
            if (chunk == walk->chunk - 1 && end >= 0 && end < 1) {
                phase = end;
            } else {
                double since = walk->t0 + first / rate -
                               ns_wa_num(ctx, node, "_startTime", 0.0);
                phase = since > 0 ? fmod(since * f, 1.0) : 0.0;
            }
            JS_SetPropertyStr(ctx, node, "_phChunk",
                              JS_NewFloat64(ctx, walk->chunk));
            JS_SetPropertyStr(ctx, node, "_phStart", JS_NewFloat64(ctx, phase));
        }
        if (!(phase >= 0 && phase < 1)) phase = 0.0;
    }
    for (uint32_t i = first; i < last; i++) {
        double v;
        if (strcmp(type, "square") == 0)
            v = phase < 0.5 ? 1.0 : -1.0;
        else if (strcmp(type, "sawtooth") == 0)
            v = 2.0 * phase - 1.0;
        else if (strcmp(type, "triangle") == 0)
            v = phase < 0.5 ? 4.0 * phase - 1.0 : 3.0 - 4.0 * phase;
        else
            v = sin(2.0 * G_PI * phase);
        out[i] = (float)v;
        phase += step;
        if (phase >= 1.0) phase -= floor(phase);
    }
    if (walk->realtime)
        JS_SetPropertyStr(ctx, node, "_phEnd", JS_NewFloat64(ctx, phase));
    g_free(type);
}

static void
ns_wa_buffer_source(JSContext *ctx, JSValueConst node, uint32_t frames,
                    double rate, float *out, const ns_wa_walk *walk)
{
    JSValue buf = ns_wa_get(ctx, node, "buffer");
    if (!JS_IsObject(buf)) { JS_FreeValue(ctx, buf); return; }
    double ratio = ns_wa_param(ctx, node, "playbackRate", 1.0, walk);
    double brate = ns_wa_num(ctx, buf, "sampleRate", rate);
    if (!(ratio > 0)) ratio = 1.0;
    double step = ratio * (brate > 0 ? brate / rate : 1.0);
    if (!isfinite(step)) step = 1.0;
    JSValue loop_v = ns_wa_get(ctx, node, "loop");
    gboolean loop = JS_ToBool(ctx, loop_v);
    JS_FreeValue(ctx, loop_v);
    uint32_t first, last;
    ns_wa_window(ctx, node, frames, rate, walk, &first, &last);
    JSValue chans = ns_wa_get(ctx, buf, "_chans");
    uint32_t nch = ns_wa_length(ctx, chans);
    uint32_t pick = walk->realtime && nch > 0 && (uint32_t)walk->channel < nch
                  ? (uint32_t)walk->channel : (nch > 0 ? nch - 1 : 0);
    if (!walk->realtime) pick = 0;
    double start_time = walk->realtime
        ? ns_wa_num(ctx, node, "_startTime", 0.0) : 0.0;
    JSValue ch0 = ns_wa_get_index(ctx, chans, pick);
    uint32_t n = 0;
    const float *src = ns_wa_float32(ctx, ch0, &n);
    if (src && n) {
        double pos = 0.0;
        if (walk->realtime) {
            double since = walk->t0 + first / rate - start_time;
            pos = since > 0 ? since * rate * step : 0.0;
            if (pos >= n && !loop) first = last;
        }
        for (uint32_t i = first; i < last; i++) {
            if (!(pos < n)) {
                if (!loop || !isfinite(pos)) break;
                pos = fmod(pos, (double)n);
            }
            out[i] = src[(uint32_t)pos];
            pos += step;
        }
    }
    JS_FreeValue(ctx, ch0);
    JS_FreeValue(ctx, chans);
    JS_FreeValue(ctx, buf);
}

float *
ns_webaudio_scratch_new(ns_js *js, uint32_t frames)
{
    if (!js || js->webaudio_scratch + frames > NS_WA_MAX_SCRATCH_FRAMES)
        return NULL;
    float *buf = g_try_new0(float, frames);
    if (buf) js->webaudio_scratch += frames;
    return buf;
}

void
ns_webaudio_scratch_free(ns_js *js, float *buf, uint32_t frames)
{
    if (!buf) return;
    js->webaudio_scratch -= frames;
    g_free(buf);
}

static void
ns_wa_sum_inputs(JSContext *ctx, JSValueConst node, uint32_t frames,
                 double rate, float *out, ns_wa_walk *walk)
{
    if (walk->depth >= NS_WA_MAX_DEPTH) return;
    JSValue ins = ns_wa_get(ctx, node, "_inputs");
    if (!JS_IsObject(ins)) { JS_FreeValue(ctx, ins); return; }
    uint32_t n = ns_wa_length(ctx, ins);
    if (!n) { JS_FreeValue(ctx, ins); return; }
    ns_js *js = js_from_ctx(ctx);
    float *tmp = ns_webaudio_scratch_new(js, frames);
    if (!tmp) {
        walk->failed = TRUE;
        JS_FreeValue(ctx, ins);
        return;
    }
    walk->depth++;
    for (uint32_t i = 0; i < n && walk->renders_left > 0 && !walk->failed; i++) {
        JSValue src = ns_wa_get_index(ctx, ins, i);
        if (JS_IsObject(src)) {
            memset(tmp, 0, frames * sizeof(float));
            ns_wa_render(ctx, src, frames, rate, tmp, walk);
            for (uint32_t j = 0; j < frames; j++) out[j] += tmp[j];
        } else {
            walk->renders_left--;
        }
        JS_FreeValue(ctx, src);
    }
    walk->depth--;
    ns_webaudio_scratch_free(js, tmp, frames);
    JS_FreeValue(ctx, ins);
}

static void
ns_wa_compressor(JSContext *ctx, JSValueConst node, uint32_t frames,
                 double rate, float *out, const ns_wa_walk *walk)
{
    double threshold = ns_wa_param(ctx, node, "threshold", -24.0, walk);
    double knee = ns_wa_param(ctx, node, "knee", 30.0, walk);
    double ratio = ns_wa_param(ctx, node, "ratio", 12.0, walk);
    double attack = ns_wa_param(ctx, node, "attack", 0.003, walk);
    double release = ns_wa_param(ctx, node, "release", 0.25, walk);
    if (ratio < 1.0) ratio = 1.0;
    if (knee < 0.0) knee = 0.0;
    double atk = attack > 0 ? exp(-1.0 / (attack * rate)) : 0.0;
    double rel = release > 0 ? exp(-1.0 / (release * rate)) : 0.0;
    double env = 0.0;
    for (uint32_t i = 0; i < frames; i++) {
        double x = fabs((double)out[i]);
        double db = x > 1e-9 ? 20.0 * log10(x) : -180.0;
        double over = db - threshold;
        double reduction;
        if (knee > 0 && over > -knee * 0.5 && over < knee * 0.5) {
            double t = over + knee * 0.5;
            reduction = (1.0 / ratio - 1.0) * t * t / (2.0 * knee);
        } else if (over <= 0) {
            reduction = 0.0;
        } else {
            reduction = over * (1.0 / ratio - 1.0);
        }
        double coeff = reduction < env ? atk : rel;
        env = coeff * env + (1.0 - coeff) * reduction;
        out[i] = (float)((double)out[i] * pow(10.0, env / 20.0));
    }
}

static void
ns_wa_biquad(JSContext *ctx, JSValueConst node, uint32_t frames,
             double rate, float *out, const ns_wa_walk *walk)
{
    double f0 = ns_wa_param(ctx, node, "frequency", 350.0, walk);
    double q = ns_wa_param(ctx, node, "Q", 1.0, walk);
    double gain_db = ns_wa_param(ctx, node, "gain", 0.0, walk);
    char *type = ns_wa_str(ctx, node, "type");
    if (!(f0 > 0)) f0 = 350.0;
    if (f0 > rate * 0.5) f0 = rate * 0.5;
    if (strcmp(type, "lowpass") == 0 || strcmp(type, "highpass") == 0)
        q = pow(10.0, q / 20.0);
    if (!(q > 0)) q = 1e-4;
    double w0 = 2.0 * G_PI * f0 / rate;
    double cw = cos(w0), sw = sin(w0), alpha = sw / (2.0 * q);
    double a0, a1, a2, b0, b1, b2;
    if (strcmp(type, "highpass") == 0) {
        b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = (1 + cw) / 2;
        a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
    } else if (strcmp(type, "bandpass") == 0) {
        b0 = alpha; b1 = 0; b2 = -alpha;
        a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
    } else if (strcmp(type, "notch") == 0) {
        b0 = 1; b1 = -2 * cw; b2 = 1;
        a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
    } else if (strcmp(type, "allpass") == 0) {
        b0 = 1 - alpha; b1 = -2 * cw; b2 = 1 + alpha;
        a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
    } else if (strcmp(type, "peaking") == 0) {
        double A = pow(10.0, gain_db / 40.0);
        b0 = 1 + alpha * A; b1 = -2 * cw; b2 = 1 - alpha * A;
        a0 = 1 + alpha / A; a1 = -2 * cw; a2 = 1 - alpha / A;
    } else if (strcmp(type, "lowshelf") == 0 ||
               strcmp(type, "highshelf") == 0) {
        double A = pow(10.0, gain_db / 40.0);
        double side = strcmp(type, "lowshelf") == 0 ? 1.0 : -1.0;
        double c = side * cw, slope = sw * sqrt(2.0 * A);
        b0 = A * ((A + 1) - (A - 1) * c + slope);
        b1 = side * 2 * A * ((A - 1) - (A + 1) * c);
        b2 = A * ((A + 1) - (A - 1) * c - slope);
        a0 = (A + 1) + (A - 1) * c + slope;
        a1 = side * -2 * ((A - 1) + (A + 1) * c);
        a2 = (A + 1) + (A - 1) * c - slope;
    } else {
        b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = (1 - cw) / 2;
        a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha;
    }
    g_free(type);
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    for (uint32_t i = 0; i < frames; i++) {
        double x = out[i];
        double y = (b0 / a0) * x + (b1 / a0) * x1 + (b2 / a0) * x2
                 - (a1 / a0) * y1 - (a2 / a0) * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        out[i] = (float)y;
    }
}

static void
ns_wa_delay(JSContext *ctx, JSValueConst node, uint32_t frames,
            double rate, float *out, const ns_wa_walk *walk)
{
    double t = ns_wa_param(ctx, node, "delayTime", 0.0, walk);
    if (!(t > 0)) return;
    double sd = t * rate;
    if (!isfinite(sd) || sd >= (double)frames) {
        memset(out, 0, frames * sizeof(float));
        return;
    }
    uint32_t d = (uint32_t)sd;
    if (d == 0) return;
    for (uint32_t i = frames; i-- > d;) out[i] = out[i - d];
    memset(out, 0, d * sizeof(float));
}

static void
ns_wa_waveshaper(JSContext *ctx, JSValueConst node, uint32_t frames,
                 float *out)
{
    JSValue curve = ns_wa_get(ctx, node, "curve");
    uint32_t n = 0;
    const float *c = ns_wa_float32(ctx, curve, &n);
    if (c && n >= 2) {
        for (uint32_t i = 0; i < frames; i++) {
            double x = out[i];
            if (!isfinite(x)) x = 0.0;
            if (x < -1.0) x = -1.0;
            if (x > 1.0) x = 1.0;
            double pos = (x + 1.0) * 0.5 * (n - 1);
            uint32_t k = (uint32_t)pos;
            if (k >= n - 1) { out[i] = c[n - 1]; continue; }
            double frac = pos - k;
            out[i] = (float)(c[k] * (1.0 - frac) + c[k + 1] * frac);
        }
    }
    JS_FreeValue(ctx, curve);
}

static void
ns_wa_script_processor(JSContext *ctx, JSValueConst node, uint32_t frames,
                       float *out, const ns_wa_walk *walk)
{
    if (!walk->realtime) return;
    double size = ns_wa_num(ctx, node, "bufferSize", 1024.0);
    if (!(size >= frames)) return;
    if (ns_wa_num(ctx, node, "_rtChunk", -1.0) != walk->chunk) {
        double pos = ns_wa_num(ctx, node, "_rtPos", size);
        if (pos + frames > size) {
            JSValue outbuf = ns_wa_get(ctx, node, "_rtOut");
            JSValue chans = ns_wa_get(ctx, outbuf, "_chans");
            uint32_t nch = ns_wa_length(ctx, chans);
            nch = MIN(nch, NS_WEBAUDIO_MAX_CHANNELS);
            for (uint32_t c = 0; c < nch; c++) {
                JSValue arr = ns_wa_get_index(ctx, chans, c);
                uint32_t n = 0;
                float *data = ns_wa_float32(ctx, arr, &n);
                if (data) memset(data, 0, n * sizeof(float));
                JS_FreeValue(ctx, arr);
            }
            JS_FreeValue(ctx, chans);
            JSValue handler = ns_wa_get(ctx, node, "onaudioprocess");
            if (JS_IsFunction(ctx, handler)) {
                JSValue ev = JS_NewObject(ctx);
                JS_SetPropertyStr(ctx, ev, "type", JS_NewString(ctx, "audioprocess"));
                JS_SetPropertyStr(ctx, ev, "target", JS_DupValue(ctx, node));
                JS_SetPropertyStr(ctx, ev, "outputBuffer", JS_DupValue(ctx, outbuf));
                JS_SetPropertyStr(ctx, ev, "inputBuffer",
                                  ns_wa_get(ctx, node, "_rtIn"));
                JS_SetPropertyStr(ctx, ev, "playbackTime",
                                  JS_NewFloat64(ctx, walk->t0));
                JSValue r = JS_Call(ctx, handler, node, 1, (JSValueConst *)&ev);
                if (JS_IsException(r)) JS_FreeValue(ctx, JS_GetException(ctx));
                JS_FreeValue(ctx, r);
                JS_FreeValue(ctx, ev);
            }
            JS_FreeValue(ctx, handler);
            JS_FreeValue(ctx, outbuf);
            pos = 0;
        }
        JS_SetPropertyStr(ctx, node, "_rtChunk", JS_NewFloat64(ctx, walk->chunk));
        JS_SetPropertyStr(ctx, node, "_rtChunkPos", JS_NewFloat64(ctx, pos));
        JS_SetPropertyStr(ctx, node, "_rtPos", JS_NewFloat64(ctx, pos + frames));
    }
    double at_d = ns_wa_num(ctx, node, "_rtChunkPos", 0.0);
    if (!isfinite(at_d) || at_d < 0.0 || at_d >= (double)G_MAXUINT32) return;
    uint32_t at = (uint32_t)at_d;
    JSValue outbuf = ns_wa_get(ctx, node, "_rtOut");
    JSValue chans = ns_wa_get(ctx, outbuf, "_chans");
    uint32_t nch = ns_wa_length(ctx, chans);
    if (nch) {
        uint32_t c = (uint32_t)walk->channel < nch ? (uint32_t)walk->channel : nch - 1;
        JSValue arr = ns_wa_get_index(ctx, chans, c);
        uint32_t n = 0;
        const float *data = ns_wa_float32(ctx, arr, &n);
        for (uint32_t i = 0; data && i < frames && at + i < n; i++)
            out[i] = data[at + i];
        JS_FreeValue(ctx, arr);
    }
    JS_FreeValue(ctx, chans);
    JS_FreeValue(ctx, outbuf);
}

static void
ns_wa_render(JSContext *ctx, JSValueConst node, uint32_t frames,
             double rate, float *out, ns_wa_walk *walk)
{
    if (walk->renders_left == 0 || walk->failed || !JS_IsObject(node)) return;
    if (ns_js_interrupt_due(js_from_ctx(ctx))) {
        walk->failed = TRUE;
        return;
    }
    walk->renders_left--;
    char *kind = ns_wa_str(ctx, node, "_kind");

    if (strcmp(kind, "oscillator") == 0) {
        ns_wa_oscillator(ctx, node, frames, rate, out, walk);
    } else if (strcmp(kind, "buffersource") == 0) {
        ns_wa_buffer_source(ctx, node, frames, rate, out, walk);
    } else if (strcmp(kind, "scriptprocessor") == 0) {
        ns_wa_script_processor(ctx, node, frames, out, walk);
    } else if (strcmp(kind, "constant") == 0) {
        double v = ns_wa_param(ctx, node, "offset", 1.0, walk);
        uint32_t first, last;
        ns_wa_window(ctx, node, frames, rate, walk, &first, &last);
        for (uint32_t i = first; i < last; i++) out[i] = (float)v;
    } else {
        ns_wa_sum_inputs(ctx, node, frames, rate, out, walk);
        if (strcmp(kind, "gain") == 0) {
            double g = ns_wa_param(ctx, node, "gain", 1.0, walk);
            for (uint32_t i = 0; i < frames; i++) out[i] = (float)(out[i] * g);
        } else if (strcmp(kind, "compressor") == 0) {
            ns_wa_compressor(ctx, node, frames, rate, out, walk);
        } else if (strcmp(kind, "biquad") == 0) {
            ns_wa_biquad(ctx, node, frames, rate, out, walk);
        } else if (strcmp(kind, "delay") == 0) {
            ns_wa_delay(ctx, node, frames, rate, out, walk);
        } else if (strcmp(kind, "waveshaper") == 0) {
            ns_wa_waveshaper(ctx, node, frames, out);
        } else if (strcmp(kind, "stereopanner") == 0 ||
                   strcmp(kind, "panner") == 0) {
            double g = 1.0 - fabs(ns_wa_param(ctx, node, "pan", 0.0, walk)) * 0.5;
            for (uint32_t i = 0; i < frames; i++) out[i] = (float)(out[i] * g);
        }
    }
    g_free(kind);
}

gboolean
ns_webaudio_render_offline(JSContext *ctx, JSValueConst destination,
                           uint32_t frames, double rate, float *out)
{
    if (!ctx || !out || !frames || !(rate > 0)) return FALSE;
    memset(out, 0, frames * sizeof(float));
    if (!JS_IsObject(destination)) return FALSE;
    ns_wa_walk walk = { .renders_left = NS_WA_MAX_NODE_RENDERS };
    ns_wa_render(ctx, destination, frames, rate, out, &walk);
    for (uint32_t i = 0; i < frames; i++) {
        if (out[i] > 1.0f) out[i] = 1.0f;
        else if (out[i] < -1.0f) out[i] = -1.0f;
    }
    return !walk.failed;
}

#define NS_WA_RT_CHUNK      256u
#define NS_WA_RT_LEAD_S     0.12
#define NS_WA_RT_BEHIND_S   0.25
#define NS_WA_RT_MAX_RATE   24000.0
#define NS_WA_RT_LINE_BYTES 2400u

typedef struct ns_wa_rt {
    JSContext *ctx;
    JSValue    obj;
    double     rate;
    char       token[32];
    gboolean   running;
    gboolean   closed;
    gboolean   has_inputs;
    gint64     start_us;
    double     base_frames;
    double     frames_done;
    double     chunks;
} ns_wa_rt;

static ns_wa_rt *
ns_wa_rt_find(ns_js *js, JSValueConst obj)
{
    if (!JS_IsObject(obj)) return NULL;
    for (guint i = 0; js->webaudio_rt && i < js->webaudio_rt->len; i++) {
        ns_wa_rt *rt = g_ptr_array_index(js->webaudio_rt, i);
        if (JS_VALUE_GET_PTR(rt->obj) == JS_VALUE_GET_PTR(obj)) return rt;
    }
    return NULL;
}

static double
ns_wa_rt_elapsed(const ns_wa_rt *rt, gint64 now)
{
    if (!rt->running) return rt->base_frames;
    return rt->base_frames + (double)(now - rt->start_us) * rt->rate / 1e6;
}

static void
ns_wa_rt_free_one(gpointer data)
{
    ns_wa_rt *rt = data;
    JS_FreeValue(rt->ctx, rt->obj);
    g_free(rt);
}

void
ns_webaudio_rt_add(ns_js *js, JSContext *ctx, JSValueConst obj, double rate,
                   gboolean running)
{
    static guint serial;
    if (!js || !JS_IsObject(obj)) return;
    if (!js->webaudio_rt)
        js->webaudio_rt = g_ptr_array_new_with_free_func(ns_wa_rt_free_one);
    ns_wa_rt *rt = g_new0(ns_wa_rt, 1);
    rt->ctx = ctx;
    ns_js_pin_realm(ctx);
    rt->obj = JS_DupValue(ctx, obj);
    if (!isfinite(rate) || rate <= 0.0) rate = 44100.0;
    else if (rate < 3000.0) rate = 3000.0;
    else if (rate > 384000.0) rate = 384000.0;
    rt->rate = rate;
    g_snprintf(rt->token, sizeof rt->token, "wa%u", ++serial);
    rt->running = running;
    rt->has_inputs = TRUE;
    rt->start_us = g_get_monotonic_time();
    g_ptr_array_add(js->webaudio_rt, rt);
}

static void
ns_wa_rt_close(ns_js *js, ns_wa_rt *rt)
{
    rt->closed = TRUE;
    if (!js->audio_cb) return;
    char *cmd = g_strdup_printf("stop %s", rt->token);
    js->audio_cb(cmd, js->audio_user_data);
    g_free(cmd);
}

gboolean
ns_webaudio_rt_close_realm(ns_js *js, const JSContext *realm)
{
    gboolean any = FALSE;
    for (guint i = 0; js->webaudio_rt && i < js->webaudio_rt->len; i++) {
        ns_wa_rt *rt = g_ptr_array_index(js->webaudio_rt, i);
        if (rt->ctx != realm || rt->closed) continue;
        ns_wa_rt_close(js, rt);
        any = TRUE;
    }
    return any;
}

void
ns_webaudio_rt_set_state(ns_js *js, JSValueConst obj, const char *state)
{
    ns_wa_rt *rt = js ? ns_wa_rt_find(js, obj) : NULL;
    if (!rt || rt->closed) return;
    gint64 now = g_get_monotonic_time();
    gboolean run = strcmp(state, "running") == 0;
    if (run && !rt->running) {
        rt->running = TRUE;
        rt->has_inputs = TRUE;
        rt->start_us = now;
        if (rt->frames_done < rt->base_frames) rt->frames_done = rt->base_frames;
    } else if (!run && rt->running) {
        rt->base_frames = ns_wa_rt_elapsed(rt, now);
        rt->running = FALSE;
    }
    if (strcmp(state, "closed") == 0) ns_wa_rt_close(js, rt);
    JS_SetPropertyStr(rt->ctx, rt->obj, "state", JS_NewString(rt->ctx, state));
}

void
ns_webaudio_rt_touch(ns_js *js)
{
    for (guint i = 0; js && js->webaudio_rt && i < js->webaudio_rt->len; i++) {
        ns_wa_rt *rt = g_ptr_array_index(js->webaudio_rt, i);
        rt->has_inputs = TRUE;
    }
}

static gboolean
ns_wa_rt_read_inputs(const ns_wa_rt *rt)
{
    JSValue dest = ns_wa_get(rt->ctx, rt->obj, "destination");
    JSValue ins = ns_wa_get(rt->ctx, dest, "_inputs");
    gboolean any = ns_wa_length(rt->ctx, ins) > 0;
    JS_FreeValue(rt->ctx, ins);
    JS_FreeValue(rt->ctx, dest);
    return any;
}

gboolean
ns_webaudio_rt_busy(const ns_js *js)
{
    if (!js || js->halted) return FALSE;
    for (guint i = 0; js->webaudio_rt && i < js->webaudio_rt->len; i++) {
        const ns_wa_rt *rt = g_ptr_array_index(js->webaudio_rt, i);
        if (rt->running && !rt->closed && rt->has_inputs) return TRUE;
    }
    return FALSE;
}

static void
ns_wa_rt_emit(ns_js *js, const ns_wa_rt *rt, double tx_rate,
              const gint16 *pcm, gsize frames)
{
    gsize bytes = frames * 2 * sizeof(gint16);
    const guint8 *p = (const guint8 *)pcm;
    for (gsize off = 0; off < bytes; off += NS_WA_RT_LINE_BYTES) {
        gsize n = MIN(NS_WA_RT_LINE_BYTES, bytes - off);
        gchar *b64 = g_base64_encode(p + off, n);
        char *cmd = g_strdup_printf("pcm %s %d 2 %s", rt->token, (int)tx_rate, b64);
        js->audio_cb(cmd, js->audio_user_data);
        g_free(cmd);
        g_free(b64);
    }
}

static gint16
ns_wa_s16(float v)
{
    if (v > 1.0f) v = 1.0f;
    else if (v < -1.0f) v = -1.0f;
    return (gint16)lrintf(v * 32767.0f);
}

static void
ns_wa_rt_render(ns_js *js, ns_wa_rt *rt, gint64 now)
{
    JSContext *ctx = rt->ctx;
    double elapsed = ns_wa_rt_elapsed(rt, now);
    JS_SetPropertyStr(ctx, rt->obj, "currentTime",
                      JS_NewFloat64(ctx, elapsed / rt->rate));
    if (!rt->running || rt->closed) return;
    if (rt->frames_done < elapsed - NS_WA_RT_BEHIND_S * rt->rate)
        rt->frames_done = floor(elapsed);
    double target = elapsed + NS_WA_RT_LEAD_S * rt->rate;
    if (rt->frames_done >= target) return;
    rt->has_inputs = ns_wa_rt_read_inputs(rt);
    if (!rt->has_inputs) {
        rt->frames_done = target;
        return;
    }
    double need_chunks = ceil((target - rt->frames_done) / NS_WA_RT_CHUNK);
    if (!isfinite(need_chunks) || need_chunks <= 0.0) return;
    guint chunks = need_chunks > 1024.0 ? 1024u : (guint)need_chunks;
    gboolean halve = rt->rate > NS_WA_RT_MAX_RATE;
    double tx_rate = halve ? rt->rate / 2 : rt->rate;
    gsize cap = (gsize)chunks * NS_WA_RT_CHUNK;
    gint16 *pcm = g_try_new0(gint16, cap * 2);
    if (!pcm) return;
    gsize out_frames = 0;
    gboolean audible = FALSE;
    float left[NS_WA_RT_CHUNK], right[NS_WA_RT_CHUNK];
    JSValue dest = ns_wa_get(ctx, rt->obj, "destination");
    for (guint c = 0; c < chunks && !rt->closed && !js->halted; c++) {
        ns_wa_walk walk = { 0, NS_WA_MAX_NODE_RENDERS, TRUE,
                            rt->frames_done / rt->rate, 0, rt->chunks, FALSE };
        memset(left, 0, sizeof left);
        ns_wa_render(ctx, dest, NS_WA_RT_CHUNK, rt->rate, left, &walk);
        if (rt->closed || walk.failed) break;
        walk.depth = 0;
        walk.renders_left = NS_WA_MAX_NODE_RENDERS;
        walk.channel = 1;
        memset(right, 0, sizeof right);
        ns_wa_render(ctx, dest, NS_WA_RT_CHUNK, rt->rate, right, &walk);
        if (rt->closed || walk.failed) break;
        rt->chunks += 1;
        rt->frames_done += NS_WA_RT_CHUNK;
        guint step = halve ? 2 : 1;
        for (guint i = 0; i + step <= NS_WA_RT_CHUNK; i += step) {
            float l = halve ? (left[i] + left[i + 1]) * 0.5f : left[i];
            float r = halve ? (right[i] + right[i + 1]) * 0.5f : right[i];
            if (l != 0.0f || r != 0.0f) audible = TRUE;
            pcm[out_frames * 2] = ns_wa_s16(l);
            pcm[out_frames * 2 + 1] = ns_wa_s16(r);
            out_frames++;
        }
    }
    JS_FreeValue(ctx, dest);
    if (audible && js->audio_cb) ns_wa_rt_emit(js, rt, tx_rate, pcm, out_frames);
    g_free(pcm);
}

double
ns_webaudio_schedule_floor(ns_js *js, JSContext *ctx, JSValueConst audio_ctx)
{
    const ns_wa_rt *rt = js ? ns_wa_rt_find(js, audio_ctx) : NULL;
    if (!rt || rt->closed || !(rt->rate > 0))
        return ns_wa_num(ctx, audio_ctx, "currentTime", 0.0);
    double elapsed = ns_wa_rt_elapsed(rt, g_get_monotonic_time());
    double next = rt->frames_done < elapsed - NS_WA_RT_BEHIND_S * rt->rate
                ? floor(elapsed) : rt->frames_done;
    return next / rt->rate;
}

typedef struct {
    ns_js    *js;
    ns_wa_rt *rt;
    gint64    now;
    gboolean  entered;
} ns_wa_rt_pass;

static void
ns_wa_rt_render_pass(gpointer data)
{
    ns_wa_rt_pass *pass = data;
    pass->entered = TRUE;
    ns_wa_rt_render(pass->js, pass->rt, pass->now);
}

gboolean
ns_webaudio_rt_pump(ns_js *js)
{
    if (!js || !js->webaudio_rt) return FALSE;
    gint64 now = g_get_monotonic_time();
    for (guint i = 0; !js->halted && js->webaudio_rt &&
                      i < js->webaudio_rt->len; ) {
        ns_wa_rt *rt = g_ptr_array_index(js->webaudio_rt, i);
        if (rt->closed) {
            g_ptr_array_remove_index(js->webaudio_rt, i);
            continue;
        }
        ns_wa_rt_pass pass = { js, rt, now, FALSE };
        ns_js_run_in_realm(js, rt->ctx, ns_wa_rt_render_pass, &pass);
        if (!pass.entered) ns_wa_rt_close(js, rt);
        i++;
    }
    return js->webaudio_rt && js->webaudio_rt->len > 0;
}

void
ns_webaudio_rt_free(ns_js *js)
{
    if (!js || !js->webaudio_rt) return;
    for (guint i = 0; i < js->webaudio_rt->len && js->audio_cb; i++) {
        ns_wa_rt *rt = g_ptr_array_index(js->webaudio_rt, i);
        char *cmd = g_strdup_printf("stop %s", rt->token);
        js->audio_cb(cmd, js->audio_user_data);
        g_free(cmd);
    }
    g_clear_pointer(&js->webaudio_rt, g_ptr_array_unref);
}
