#include "config.h"
#include "cache.h"
#include "driver.h"
#include <stdio.h>
#include <stdlib.h>

static Buffer *bufs;
static List free_bufs;
static List left;
static List middle;
static List right;

static void lfu_print_segment(const char *name, List *list) {
    printf("\t%s [%zu]: ", name, list->size);
    for (ListNode *n = list->head; n; n = n->next) {
        Buffer *b = field_parent_ptr(n, Buffer, node);
        printf("(%zu, count = %zu%s) ", b->sector, b->touch_count, b->dirty ? "(dirty)" : "");
    }
    printf("\n");
}

void lfu_print_state() {
    size_t present = free_bufs.size + left.size + middle.size + right.size;
    printf("%lu| CACHE: LFU state\n", simulation_current_time());
    printf("\tfree: %zu reserved: %zu total: %u\n", free_bufs.size, buffers_num - present, buffers_num);
    lfu_print_segment("left", &left);
    lfu_print_segment("middle", &middle);
    lfu_print_segment("right", &right);
}

void lfu_add_free(Buffer *buf) {
    list_insert_before(&free_bufs, free_bufs.head, &buf->node);
}

void lfu_init() {
    free_bufs = left = middle = right = (List){0};
    bufs = calloc(buffers_num, sizeof(*bufs));
    if (!bufs) {
        printf("Inconceivable! %s:%u\n", __FILE__, __LINE__);
        exit(1);
    }
    for (size_t i = 0; i < buffers_num; i++) {
        lfu_add_free(&bufs[i]);
    }
    lfu_print_state();
}

static void rebalance() {
    if (left.size > lfu_left_limit) {
        ListNode *n = left.tail;
        list_delete_node(&left, n);
        list_insert_before(&middle, middle.head, n);
    }
    if (middle.size > lfu_middle_limit) {
        ListNode *n = middle.tail;
        list_delete_node(&middle, n);
        list_insert_before(&right, right.head, n);
    }
}

Buffer *lfu_reserve_buffer() {
    if (free_bufs.tail) {
        Buffer *b = field_parent_ptr(free_bufs.tail, Buffer, node);
        list_delete_node(&free_bufs, &b->node);
        lfu_print_state();
        return b;
    }
    if (!right.tail) {
        printf("%lu| CACHE: no free buffer and right list is empty, process should wait for I/O\n", simulation_current_time());
        lfu_print_state();
        return NULL;
    }
    Buffer *victim = field_parent_ptr(right.tail, Buffer, node);
    for (ListNode *n = right.tail->prev; n; n = n->prev) {
        Buffer *b = field_parent_ptr(n, Buffer, node);
        // traverse oldest first and keep the oldest on equal counts
        if (b->touch_count < victim->touch_count) victim = b;
    }
    list_delete_node(&right, &victim->node);
    printf("%lu| CACHE: Evict sector %zu (count %zu, dirty %d)\n", simulation_current_time(), victim->sector, victim->touch_count, victim->dirty);
    lfu_print_state();
    return victim;
}

static Buffer *find_sector_remove(size_t sector, List *list) {
    for (ListNode *n = list->head; n; n = n->next) {
        Buffer *b = field_parent_ptr(n, Buffer, node);
        if (b->sector == sector) {
            list_delete_node(list, n);
            return b;
        }
    }
    return NULL;
}

bool lfu_query(size_t sector, bool mark_dirty) {
    Buffer *b = find_sector_remove(sector, &left);
    if (!b) {
        b = find_sector_remove(sector, &middle);
        if (!b) b = find_sector_remove(sector, &right);
        if (b) b->touch_count++;
    }
    if (!b) {
        printf("%lu| CACHE: miss on sector %zu\n", simulation_current_time(), sector);
        return false;
    }
    if (mark_dirty) b->dirty = true;
    list_insert_before(&left, left.head, &b->node);
    rebalance();
    printf("%lu| CACHE: Hit on sector %zu (count %zu, dirty %d)\n", simulation_current_time(), sector, b->touch_count, b->dirty);
    lfu_print_state();
    return true;
}

void lfu_add(Buffer *buf) {
    buf->touch_count = 1;
    buf->dirty = false;
    list_insert_before(&left, left.head, &buf->node);
    rebalance();
    printf("%lu| CACHE: Added sector %zu\n", simulation_current_time(), buf->sector);
    lfu_print_state();
}

void lfu_flush() {
    List *segments[] = {&left, &middle, &right};
    for (size_t i = 0; i < 3; i++) {
        while (segments[i]->tail) {
            Buffer *b = field_parent_ptr(segments[i]->tail, Buffer, node);
            list_delete_node(segments[i], &b->node);
            printf("%lu| CACHE: flush sector %zu (%s)\n", simulation_current_time(), b->sector, b->dirty ? "queue WRITE" : "return clean buffer");
            if (b->dirty) driver_queue_io(b);
            else lfu_add_free(b);
            lfu_print_state();
        }
    }
}

void lfu_destroy() {
    free(bufs);
    bufs = NULL;
    free_bufs = (List){0};
    left = (List){0};
    middle = (List){0};
    right = (List){0};
}
