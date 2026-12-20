/* Nordstjernen — registers the Nordstjernen ETW provider at load and writes TraceLogging events for ns_trace_tracelogging.h.
 * Copyright 2026 Christoffer Haglund
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0602
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0602
#endif

#include "ns_trace.h"

#include <windows.h>
#include <evntprov.h>
#include <evntrace.h>

enum {
    NS_TRACE_CHANNEL_TRACELOGGING = 11,
    NS_TRACE_LEVEL_VERBOSE = 5,
    NS_TRACE_MAX_FIELDS = 3,
};

enum {
    NS_EVENT_DATA_DESCRIPTOR_TYPE_EVENT_METADATA = 1,
    NS_EVENT_DATA_DESCRIPTOR_TYPE_PROVIDER_METADATA = 2,
};

enum {
    NS_EVENT_PROVIDER_SET_TRAITS = 2,
};

volatile uint64_t ns_trace_enabled_keywords_;

static const GUID ns_trace_provider_id = {
    0x2d34f214, 0x5abc, 0x5f63,
    {0x5e, 0xf5, 0xce, 0xd0, 0xb6, 0x04, 0xc1, 0x94}};

static const struct {
    uint16_t size;
    char name[sizeof "Nordstjernen"];
} ns_trace_provider_traits = {sizeof ns_trace_provider_traits.name + 2,
                              "Nordstjernen"};

static REGHANDLE ns_trace_provider;

static void NTAPI ns_trace_enable_changed(LPCGUID source, ULONG control,
                                          UCHAR level, ULONGLONG any_keyword,
                                          ULONGLONG all_keyword,
                                          PEVENT_FILTER_DESCRIPTOR filter,
                                          PVOID context)
{
    (void)source;
    (void)all_keyword;
    (void)filter;
    (void)context;
    if (control == EVENT_CONTROL_CODE_CAPTURE_STATE)
        return;
    BOOL listening = control == EVENT_CONTROL_CODE_ENABLE_PROVIDER &&
                     (level == 0 || level >= NS_TRACE_LEVEL_VERBOSE);
    ns_trace_enabled_keywords_ =
        listening ? (any_keyword ? any_keyword : ~(ULONGLONG)0) : 0;
}

__attribute__((constructor)) static void ns_trace_register(void)
{
    if (EventRegister(&ns_trace_provider_id, ns_trace_enable_changed, NULL,
                      &ns_trace_provider) != ERROR_SUCCESS)
        return;
    EventSetInformation(ns_trace_provider,
                        (EVENT_INFO_CLASS)NS_EVENT_PROVIDER_SET_TRAITS,
                        (PVOID)&ns_trace_provider_traits,
                        ns_trace_provider_traits.size);
}

__attribute__((destructor)) static void ns_trace_unregister(void)
{
    ns_trace_enabled_keywords_ = 0;
    EventUnregister(ns_trace_provider);
}

void ns_trace_write_(const ns_trace_event_ *event, const int64_t *values,
                     unsigned count)
{
    EVENT_DESCRIPTOR descriptor = {
        .Channel = NS_TRACE_CHANNEL_TRACELOGGING,
        .Level = NS_TRACE_LEVEL_VERBOSE,
        .Opcode = event->opcode,
        .Keyword = event->keyword,
    };
    EVENT_DATA_DESCRIPTOR data[2 + NS_TRACE_MAX_FIELDS];
    EventDataDescCreate(&data[0], &ns_trace_provider_traits,
                        ns_trace_provider_traits.size);
    data[0].Reserved = NS_EVENT_DATA_DESCRIPTOR_TYPE_PROVIDER_METADATA;
    EventDataDescCreate(&data[1], event->metadata,
                        *(const uint16_t *)event->metadata);
    data[1].Reserved = NS_EVENT_DATA_DESCRIPTOR_TYPE_EVENT_METADATA;
    for (unsigned i = 0; i < count && i < NS_TRACE_MAX_FIELDS; i++)
        EventDataDescCreate(&data[2 + i], &values[i], sizeof values[i]);
    EventWriteTransfer(ns_trace_provider, &descriptor, NULL, NULL,
                       2 + (count < NS_TRACE_MAX_FIELDS ? count
                                                        : NS_TRACE_MAX_FIELDS),
                       data);
}
