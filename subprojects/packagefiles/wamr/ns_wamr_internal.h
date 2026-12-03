/* Nordstjernen — hooks the patched WAMR runtime calls back into ns_wamr.c. */

#ifndef NS_WAMR_INTERNAL_H
#define NS_WAMR_INTERNAL_H

#include <stdbool.h>
#include <stdint.h>

struct WASMMemoryInstance;

struct WASMMemoryInstance *ns_wamr_take_adopted_memory(void);
struct WASMMemoryInstance *ns_wamr_shared_memory_new_internal(uint32_t init_pages,
                                                              uint32_t max_pages);
bool ns_wamr_shared_memory_destroy_standalone(struct WASMMemoryInstance *memory);

#endif
