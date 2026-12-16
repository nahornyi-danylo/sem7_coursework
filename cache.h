#ifndef LFU_INCLUDE_GUARD
#define LFU_INCLUDE_GUARD
#include "list.h"
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    bool dirty;
    size_t touch_count;
    size_t sector;
    ListNode node;
} Buffer;

void lfu_add_free(Buffer *buf);
void lfu_init();
Buffer *lfu_reserve_buffer();
bool lfu_query(size_t sector, bool mark_dirty);
void lfu_add(Buffer *buf);
void lfu_print_state();
void lfu_flush();
void lfu_destroy();
#endif
