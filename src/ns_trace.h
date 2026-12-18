/* Nordstjernen — trace spans per category with named integer fields, compiled to the platform's tracer or to nothing.
 * Copyright 2026 Christoffer Haglund
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#ifndef NS_TRACE_H
#define NS_TRACE_H

#define NS_TRACE_SPAN_HANDLE_(span) ns_trace_##span##_span
#define NS_TRACE_PICK_(_1, _2, _3, _4, _5, _6, n, ...) n
#define NS_TRACE_BY_FIELD_COUNT_(prefix, ...)                             \
    NS_TRACE_PICK_(__VA_ARGS__, prefix##3_, NS_TRACE_ODD_ARGUMENT_COUNT_, \
                   prefix##2_, NS_TRACE_ODD_ARGUMENT_COUNT_, prefix##1_,  \
                   NS_TRACE_ODD_ARGUMENT_COUNT_)

#if defined(NS_HAVE_USDT)
#include "ns_trace_usdt.h"
#elif defined(NS_HAVE_TRACELOGGING)
#include "ns_trace_tracelogging.h"
#else
#define NS_TRACE_DECLARED_(category, probe) ns_trace_##category##_##probe##_declared
#define NS_TRACE_SPAN_(category, span) \
    enum { NS_TRACE_DECLARED_(category, span) }
#define NS_TRACE_POINT_(category, probe) \
    enum { NS_TRACE_DECLARED_(category, probe) }

#define NS_TRACE_CHECK1_(k1, v1) (void)sizeof(k1 ""); (void)sizeof(v1)
#define NS_TRACE_CHECK2_(k1, v1, k2, v2) \
    NS_TRACE_CHECK1_(k1, v1); NS_TRACE_CHECK1_(k2, v2)
#define NS_TRACE_CHECK3_(k1, v1, k2, v2, k3, v3) \
    NS_TRACE_CHECK2_(k1, v1, k2, v2); NS_TRACE_CHECK1_(k3, v3)

#define NS_TRACE_BEGIN_(category, span)                      \
    const unsigned char NS_TRACE_SPAN_HANDLE_(span) =        \
        (unsigned char)NS_TRACE_DECLARED_(category, span)
#define NS_TRACE_END_(category, span, ...)                                  \
    do {                                                                    \
        (void)NS_TRACE_SPAN_HANDLE_(span);                                  \
        NS_TRACE_BY_FIELD_COUNT_(NS_TRACE_CHECK, __VA_ARGS__)(__VA_ARGS__); \
    } while (0)
#define NS_TRACE_MARK_(category, probe, ...)                                \
    do {                                                                    \
        (void)NS_TRACE_DECLARED_(category, probe);                          \
        NS_TRACE_BY_FIELD_COUNT_(NS_TRACE_CHECK, __VA_ARGS__)(__VA_ARGS__); \
    } while (0)
#endif

NS_TRACE_SPAN_(render, restyle);
NS_TRACE_SPAN_(render, relayout);
NS_TRACE_SPAN_(render, cascade);
NS_TRACE_SPAN_(render, rule_index);
NS_TRACE_SPAN_(render, style_pass);
NS_TRACE_SPAN_(render, layout);
NS_TRACE_SPAN_(render, containers);
NS_TRACE_SPAN_(render, paint);
NS_TRACE_SPAN_(render, tiles);
NS_TRACE_POINT_(render, incremental_style);
NS_TRACE_SPAN_(js, eval);
NS_TRACE_SPAN_(js, module);
NS_TRACE_POINT_(js, run_scripts);
NS_TRACE_POINT_(js, lifecycle_done);
NS_TRACE_SPAN_(media, mse_extend);

#define NS_TRACE_RENDER_BEGIN(span) NS_TRACE_BEGIN_(render, span)
#define NS_TRACE_RENDER_END(span, ...) NS_TRACE_END_(render, span, __VA_ARGS__)
#define NS_TRACE_RENDER_MARK(probe, ...) \
    NS_TRACE_MARK_(render, probe, __VA_ARGS__)

#define NS_TRACE_JS_BEGIN(span) NS_TRACE_BEGIN_(js, span)
#define NS_TRACE_JS_END(span, ...) NS_TRACE_END_(js, span, __VA_ARGS__)
#define NS_TRACE_JS_MARK(probe, ...) NS_TRACE_MARK_(js, probe, __VA_ARGS__)

#define NS_TRACE_NET_BEGIN(span) NS_TRACE_BEGIN_(net, span)
#define NS_TRACE_NET_END(span, ...) NS_TRACE_END_(net, span, __VA_ARGS__)
#define NS_TRACE_NET_MARK(probe, ...) NS_TRACE_MARK_(net, probe, __VA_ARGS__)

#define NS_TRACE_MEDIA_BEGIN(span) NS_TRACE_BEGIN_(media, span)
#define NS_TRACE_MEDIA_END(span, ...) NS_TRACE_END_(media, span, __VA_ARGS__)
#define NS_TRACE_MEDIA_MARK(probe, ...) \
    NS_TRACE_MARK_(media, probe, __VA_ARGS__)

#endif
