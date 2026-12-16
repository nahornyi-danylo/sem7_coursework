#include "config.h"
#include "driver.h"
#include <stdio.h>
#include <stdlib.h>

static size_t current_sector;
static Interrupt *pending_interrupt;

static void (*strategy_enqueue)(Interrupt *ir);
static void (*strategy_try_send_next)();
static bool (*strategy_sector_pending)(size_t sector);

static uint64_t optimal_time_to_reach(size_t destination) {
    size_t current_track = current_sector / sectors_per_track;
    size_t dst_track = destination / sectors_per_track;

    size_t distance = current_track > dst_track ? current_track - dst_track : dst_track - current_track;
    size_t edge_distance = dst_track < tracks_num - 1 - dst_track ? dst_track : tracks_num - 1 - dst_track;

    uint64_t direct = (uint64_t)distance * track_seek_time;
    uint64_t rewind = rewind_seek_time + (uint64_t)edge_distance * track_seek_time;
    if (direct < rewind) {
        printf("%lu| DRIVER: for track move %zu => %zu direct move is best, takes %lu us\n", simulation_current_time(), current_track, dst_track, direct);
        return direct;
    }
    else {
        printf("%lu| DRIVER: for track move %zu => %zu rewind + move is best, takes %lu us\n", simulation_current_time(), current_track, dst_track, rewind);
        return rewind;
    }
}

Interrupt *get_pending_interrupt() {
    return pending_interrupt;
}

// > FIFO

static List fifo_queue;

static void fifo_try_send_next() {
    if (pending_interrupt || !fifo_queue.tail) return;
    pending_interrupt = field_parent_ptr(fifo_queue.head, Interrupt, node);
    list_delete_node(&fifo_queue, &pending_interrupt->node);
}

static void fifo_enqueue(Interrupt *ir) {
    list_insert_after(&fifo_queue, fifo_queue.tail, &ir->node);
}

static bool fifo_sector_pending(size_t sector) {
    for (ListNode *n = fifo_queue.head; n; n = n->next) {
        if (field_parent_ptr(n, Interrupt, node)->buf->sector == sector) {
            return true;
        }
    }
    return false;
}

// < FIFO
// > LOOK
static List look_queue;

static size_t look_counter;
static bool up = true;

static void look_try_send_next() {
    if (pending_interrupt) return;
    if (!look_queue.size) {
        look_counter = 0;
        return;
    }

    size_t cur_track = current_sector / sectors_per_track;

    bool limit_reached = look_counter >= look_max_consecutive_per_track;
    ListNode *candidate = NULL;

    for (ListNode *n = up ? look_queue.head : look_queue.tail; n; n = up ? n->next : n->prev) {
        Interrupt *ir = field_parent_ptr(n, Interrupt, node);
        size_t sector = ir->buf->sector;
        size_t track = sector / sectors_per_track;
        if (up ? sector < current_sector : sector > current_sector) continue;
        if (limit_reached && track == cur_track) continue;
        candidate = n;
        break;
    }

    if (!candidate) {
        Interrupt *first = field_parent_ptr(look_queue.head, Interrupt, node);
        Interrupt *last = field_parent_ptr(look_queue.tail, Interrupt, node);
        bool first_allowed = !limit_reached || first->buf->sector / sectors_per_track != cur_track;
        bool last_allowed = !limit_reached || last->buf->sector / sectors_per_track != cur_track;

        // All queued requests are on the capped track. Start another sweep
        // rather than leaving the disk idle forever with work queued
        if (!first_allowed && !last_allowed) {
            look_counter = 0;
            first_allowed = true;
            last_allowed = true;
        }

        if (first_allowed && (!last_allowed || optimal_time_to_reach(first->buf->sector) < optimal_time_to_reach(last->buf->sector))) {
            candidate = look_queue.head;
            up = true;
        }
        else {
            candidate = look_queue.tail;
            up = false;
        }
    }

    pending_interrupt = field_parent_ptr(candidate, Interrupt, node);
    list_delete_node(&look_queue, candidate);
    size_t next_track = pending_interrupt->buf->sector / sectors_per_track;
    if (look_counter && next_track == cur_track) {
        look_counter++;
    }
    else {
        look_counter = 1;
    }
    printf("%lu| LOOK: select sector %zu, consecutive track requests: %zu/%u on\n", simulation_current_time(), pending_interrupt->buf->sector, look_counter, look_max_consecutive_per_track);
}

static void look_enqueue(Interrupt *ir) {
    for (ListNode *n = look_queue.head; n; n = n->next) {
        if (field_parent_ptr(n, Interrupt, node)->buf->sector >= ir->buf->sector) {
            list_insert_before(&look_queue, n, &ir->node);
            return;
        }
    }
    list_insert_after(&look_queue, look_queue.tail, &ir->node);
}

static bool look_sector_pending(size_t sector) {
    for (ListNode *n = look_queue.head; n; n = n->next) {
        if (field_parent_ptr(n, Interrupt, node)->buf->sector == sector) {
            return true;
        }
    }
    return false;
}
// < LOOK
// > NLOOK
// Here we always go increasingly

typedef struct {
    List q;
    ListNode node;
} Nlook_Queue;

static List nlook_queues;

static void nlook_try_send_next() {
    if (pending_interrupt || !nlook_queues.size) return;
    size_t cur_track = current_sector / sectors_per_track;
    Nlook_Queue *current_queue_outer = field_parent_ptr(nlook_queues.head, Nlook_Queue, node);
    List *current_queue = &current_queue_outer->q;

    Interrupt *candidate = NULL;
    for (ListNode *n = current_queue->head; n; n = n->next) {
        Interrupt *ir = field_parent_ptr(n, Interrupt, node);
        if (ir->buf->sector / sectors_per_track >= cur_track) {
            candidate = ir;
            list_delete_node(current_queue, n);
            break;
        }
    }
    if (!candidate) {
        candidate = field_parent_ptr(current_queue->head, Interrupt, node);
        list_delete_node(current_queue, current_queue->head);
    }
    printf("%lu| NLOOK: select sector %zu from oldest queue (%zu remain)\n", simulation_current_time(), candidate->buf->sector, current_queue->size);
    if (current_queue->size == 0) {
        list_delete_node(&nlook_queues, &current_queue_outer->node);
        free(current_queue_outer);
    }
    pending_interrupt = candidate;
}

static void nlook_enqueue_new_queue() {
    Nlook_Queue *q = calloc(1, sizeof(*q));
    if (!q) {
        printf("No memory for new queue in nlook %s:%u\n", __FILE__, __LINE__);
        exit(1);
    }
    list_insert_after(&nlook_queues, nlook_queues.tail, &q->node);
}

static void nlook_enqueue(Interrupt *ir) {
    if (nlook_queues.size == 0) {
        nlook_enqueue_new_queue();
    }
    Nlook_Queue *last = field_parent_ptr(nlook_queues.tail, Nlook_Queue, node);
    if (last->q.size == nlook_max_queue_size) {
        nlook_enqueue_new_queue();
        last = field_parent_ptr(nlook_queues.tail, Nlook_Queue, node);
    }
    for (ListNode *n = last->q.head; n; n = n->next) {
        if (field_parent_ptr(n, Interrupt, node)->buf->sector >= ir->buf->sector) {
            list_insert_before(&last->q, n, &ir->node);
            return;
        }
    }
    list_insert_after(&last->q, last->q.tail, &ir->node);
}

static bool nlook_sector_pending(size_t sector) {
    for (ListNode *n = nlook_queues.head; n; n = n->next) {
        for (ListNode *m = field_parent_ptr(n, Nlook_Queue, node)->q.head; m; m = m->next) {
            if (field_parent_ptr(m, Interrupt, node)->buf->sector == sector) {
                return true;
            }
        }
    }
    return false;
}
// < NLOOK

static void driver_print_request(Interrupt *ir) {
    printf("%s(%zu:%zu)", ir->writeback ? "W" : "R", ir->buf->sector / sectors_per_track, ir->buf->sector);
}

static void driver_print_queue(List *queue) {
    printf("[");
    for (ListNode *n = queue->head; n; n = n->next) {
        driver_print_request(field_parent_ptr(n, Interrupt, node));
        printf(" ");
    }
    printf("]\n");
}

static void driver_try_send_next() {
    if (pending_interrupt) return;
    strategy_try_send_next();
    if (!pending_interrupt) return;
    pending_interrupt->time = simulation_current_time() + optimal_time_to_reach(pending_interrupt->buf->sector) + rotation_delay_time + sector_access_time;
    printf("%lu| DRIVER: %s sector %zu, interrupt at %lu us\n", simulation_current_time(), pending_interrupt->writeback ? "WRITE" : "READ", pending_interrupt->buf->sector, pending_interrupt->time);
}

static void driver_print_state() {
    printf("%lu| DRIVER: state, last completed (%zu)\n", simulation_current_time(), current_sector);
    printf("\tactive: ");
    if (pending_interrupt) {
        driver_print_request(pending_interrupt);
        printf(" completes at %lu us\n", pending_interrupt->time);
    }
    else {
        printf(" none\n");
    }
    switch (IO_STRATEGY) {
        case IO_FIFO:
            printf("\tFIFO queue: ");
            driver_print_queue(&fifo_queue);
            break;
        case IO_LOOK:
            printf("\tLOOK direction: %s consecutive track requests: %zu/%u on track: %zu\n", up ? "UP" : "DOWN", look_counter, look_max_consecutive_per_track, pending_interrupt ? pending_interrupt->buf->sector / sectors_per_track : current_sector / sectors_per_track);
            printf("\tLOOK queue: ");
            driver_print_queue(&look_queue);
            break;
        case IO_NLOOK: {
            printf("\tNLOOK queues: %zu\n", nlook_queues.size);
            size_t rank = 1;
            for (ListNode *n = nlook_queues.head; n; n = n->next) {
                Nlook_Queue *q = field_parent_ptr(n, Nlook_Queue, node);
                printf("\tQ%zu%s size = %zu: ", rank, rank == 1 ? "(oldest)" : "", q->q.size);
                driver_print_queue(&q->q);
                rank++;
            }
            break;
        }
    }
}

void interrupt_processed() {
    current_sector = pending_interrupt->buf->sector;
    free(pending_interrupt);
    pending_interrupt = NULL;
    driver_try_send_next();
    driver_print_state();
}

void driver_queue_io(Buffer *slot) {
    Interrupt *ir = calloc(1, sizeof(Interrupt));
    if (!ir) {
        printf("Inconceivable! %s:%u\n", __FILE__, __LINE__);
        exit(1);
    }
    ir->buf = slot;
    ir->writeback = slot->dirty;
    printf("%lu| DRIVER: enqueue %s sector %zu\n", simulation_current_time(), ir->writeback ? "WRITE" : "READ", slot->sector);
    strategy_enqueue(ir);
    driver_try_send_next();
    driver_print_state();
}

bool driver_sector_pending(size_t sector) {
    if (pending_interrupt && pending_interrupt->buf->sector == sector) {
        return true;
    }
    return strategy_sector_pending(sector);
}

void driver_init() {
    switch (IO_STRATEGY) {
        case IO_FIFO:
            strategy_enqueue = fifo_enqueue;
            strategy_try_send_next = fifo_try_send_next;
            strategy_sector_pending = fifo_sector_pending;
            break;
        case IO_LOOK:
            strategy_enqueue = look_enqueue;
            strategy_try_send_next = look_try_send_next;
            strategy_sector_pending = look_sector_pending;
            break;
        case IO_NLOOK:
            strategy_enqueue = nlook_enqueue;
            strategy_try_send_next = nlook_try_send_next;
            strategy_sector_pending = nlook_sector_pending;
            break;
        default:
            printf("Actually unreachable %s:%u\n", __FILE__, __LINE__);
            exit(1);
    }
    driver_print_state();
}
