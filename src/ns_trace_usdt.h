/* Nordstjernen — the Linux trace backend of ns_trace.h: each span end and mark is a USDT probe guarded by its semaphore.
 * Copyright 2026 Christoffer Haglund
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#ifndef NS_TRACE_H
#error "include ns_trace.h, not ns_trace_usdt.h"
#endif

#include <stdint.h>

#define _SDT_HAS_SEMAPHORES 1
#define STAP_SDT_ARG_CONSTRAINT r
#include <sys/sdt.h>

#if defined(__has_attribute) && __has_attribute(retain)
#define NS_TRACE_RETAIN_ __attribute__((retain))
#else
#define NS_TRACE_RETAIN_
#endif

#define NS_TRACE_SEMAPHORE_(category, probe) ns_##category##_##probe##_semaphore
#define NS_TRACE_DEFINE_(category, probe)                              \
    __attribute__((weak, section(".probes"), visibility("hidden")))    \
    volatile unsigned short NS_TRACE_SEMAPHORE_(category, probe) = 0

#define NS_TRACE_SPAN_(category, span)          \
    NS_TRACE_DEFINE_(category, span##__start);  \
    NS_TRACE_DEFINE_(category, span##__done)
#define NS_TRACE_POINT_(category, probe) NS_TRACE_DEFINE_(category, probe)

#define NS_TRACE_ACTIVE_(category, probe) \
    __builtin_expect(NS_TRACE_SEMAPHORE_(category, probe), 0)
#define NS_TRACE_NAMES_(category, probe, names)                            \
    static const char ns_trace_names_[]                                    \
        __attribute__((used, section("ns_trace_args"))) NS_TRACE_RETAIN_ =  \
        "ns_" #category ":" #probe "=" names

#define NS_TRACE_PROBE1_(c, p, k1, v1)                 \
    NS_TRACE_NAMES_(c, p, k1);                         \
    if (NS_TRACE_ACTIVE_(c, p))                        \
        STAP_PROBE1(ns_##c, p, (int64_t)(v1))
#define NS_TRACE_PROBE2_(c, p, k1, v1, k2, v2)         \
    NS_TRACE_NAMES_(c, p, k1 "," k2);                  \
    if (NS_TRACE_ACTIVE_(c, p))                        \
        STAP_PROBE2(ns_##c, p, (int64_t)(v1), (int64_t)(v2))
#define NS_TRACE_PROBE3_(c, p, k1, v1, k2, v2, k3, v3) \
    NS_TRACE_NAMES_(c, p, k1 "," k2 "," k3);           \
    if (NS_TRACE_ACTIVE_(c, p))                        \
        STAP_PROBE3(ns_##c, p, (int64_t)(v1), (int64_t)(v2), (int64_t)(v3))

#define NS_TRACE_BEGIN_(category, span)                           \
    const unsigned char NS_TRACE_SPAN_HANDLE_(span) = 0;          \
    do {                                                          \
        if (NS_TRACE_ACTIVE_(category, span##__start))            \
            STAP_PROBE(ns_##category, span##__start);             \
    } while (0)
#define NS_TRACE_END_(category, span, ...)                    \
    do {                                                      \
        (void)NS_TRACE_SPAN_HANDLE_(span);                    \
        NS_TRACE_BY_FIELD_COUNT_(NS_TRACE_PROBE, __VA_ARGS__) \
            (category, span##__done, __VA_ARGS__);            \
    } while (0)
#define NS_TRACE_MARK_(category, probe, ...)                  \
    do {                                                      \
        NS_TRACE_BY_FIELD_COUNT_(NS_TRACE_PROBE, __VA_ARGS__) \
            (category, probe, __VA_ARGS__);                   \
    } while (0)
