/* Nordstjernen — the Windows trace backend of ns_trace.h: each span start, end and mark is a TraceLogging event on ETW.
 * Copyright 2026 Christoffer Haglund
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#ifndef NS_TRACE_H
#error "include ns_trace.h, not ns_trace_tracelogging.h"
#endif

#include <stdint.h>

#define NS_TRACE_KEYWORD_render 0x1u
#define NS_TRACE_KEYWORD_js 0x2u
#define NS_TRACE_KEYWORD_net 0x4u
#define NS_TRACE_KEYWORD_media 0x8u

#define NS_TRACE_OPCODE_INFO_ 0
#define NS_TRACE_OPCODE_START_ 1
#define NS_TRACE_OPCODE_STOP_ 2

typedef struct {
    const void *metadata;
    uint8_t opcode;
    uint64_t keyword;
} ns_trace_event_;

extern volatile uint64_t ns_trace_enabled_keywords_;
void ns_trace_write_(const ns_trace_event_ *event, const int64_t *values,
                     unsigned count);

#define NS_TRACE_DECLARED_(category, probe) ns_trace_##category##_##probe##_declared
#define NS_TRACE_SPAN_(category, span) \
    enum { NS_TRACE_DECLARED_(category, span) }
#define NS_TRACE_POINT_(category, probe) \
    enum { NS_TRACE_DECLARED_(category, probe) }

#define NS_TRACE_ACTIVE_(category)                                         \
    __builtin_expect((ns_trace_enabled_keywords_ &                         \
                      NS_TRACE_KEYWORD_##category) != 0, 0)

#define NS_TRACE_METADATA_(name, fields) "\0" name "\0" fields
#define NS_TRACE_EMIT_(category, opcode, name, fields, values, count)      \
    do {                                                                   \
        if (NS_TRACE_ACTIVE_(category)) {                                  \
            static const struct {                                          \
                uint16_t size;                                             \
                char bytes[sizeof NS_TRACE_METADATA_(name, fields)];       \
            } metadata_ = {sizeof NS_TRACE_METADATA_(name, fields) + 1,    \
                           NS_TRACE_METADATA_(name, fields)};              \
            static const ns_trace_event_ event_ = {                        \
                &metadata_, opcode, NS_TRACE_KEYWORD_##category};          \
            ns_trace_write_(&event_, values, count);                       \
        }                                                                  \
    } while (0)

#define NS_TRACE_FIELD_(name) name "\0" "\x09"
#define NS_TRACE_PROBE1_(c, o, p, k1, v1)                                  \
    NS_TRACE_EMIT_(c, o, #p, NS_TRACE_FIELD_(k1),                          \
                   ((const int64_t[]){(int64_t)(v1)}), 1)
#define NS_TRACE_PROBE2_(c, o, p, k1, v1, k2, v2)                          \
    NS_TRACE_EMIT_(c, o, #p, NS_TRACE_FIELD_(k1) NS_TRACE_FIELD_(k2),      \
                   ((const int64_t[]){(int64_t)(v1), (int64_t)(v2)}), 2)
#define NS_TRACE_PROBE3_(c, o, p, k1, v1, k2, v2, k3, v3)                  \
    NS_TRACE_EMIT_(c, o, #p,                                               \
                   NS_TRACE_FIELD_(k1) NS_TRACE_FIELD_(k2)                 \
                       NS_TRACE_FIELD_(k3),                                \
                   ((const int64_t[]){(int64_t)(v1), (int64_t)(v2),        \
                                      (int64_t)(v3)}),                     \
                   3)

#define NS_TRACE_BEGIN_(category, span)                                    \
    const unsigned char NS_TRACE_SPAN_HANDLE_(span) =                      \
        (unsigned char)NS_TRACE_DECLARED_(category, span);                 \
    NS_TRACE_EMIT_(category, NS_TRACE_OPCODE_START_, #span, "", 0, 0)
#define NS_TRACE_END_(category, span, ...)                                 \
    do {                                                                   \
        (void)NS_TRACE_SPAN_HANDLE_(span);                                 \
        NS_TRACE_BY_FIELD_COUNT_(NS_TRACE_PROBE, __VA_ARGS__)              \
            (category, NS_TRACE_OPCODE_STOP_, span, __VA_ARGS__);          \
    } while (0)
#define NS_TRACE_MARK_(category, probe, ...)                               \
    do {                                                                   \
        (void)NS_TRACE_DECLARED_(category, probe);                         \
        NS_TRACE_BY_FIELD_COUNT_(NS_TRACE_PROBE, __VA_ARGS__)              \
            (category, NS_TRACE_OPCODE_INFO_, probe, __VA_ARGS__);         \
    } while (0)
