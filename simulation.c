#include "simulation.h"
#include "config.h"
#include "driver.h"
#include <stdio.h>
#include <stdlib.h>

static List runq;
static List waitq;
static uint64_t current_time;
static Process *current_process;

static void print_settings() {
    const char *strategies[] = {"FIFO", "LOOK", "NLOOK"};
    printf("Settings (times in us):\n");
    printf("\tcache LFU, driver %s\n", strategies[IO_STRATEGY]);
    printf("\tsyscall_read_before_cache\t%u\n", syscall_read_time_before_cache);
    printf("\tsyscall_read_before_driver\t%u\n", syscall_read_time_before_driver);
    printf("\tsyscall_write_before_cache\t%u\n", syscall_write_time_before_cache);
    printf("\tsyscall_write_before_driver\t%u\n", syscall_write_time_before_driver);
    printf("\tdisk_intr_time\t%u\n", disk_intr_time);
    printf("\tquantum_time\t%u\n", quantum_time);
    printf("\tbefore_writing_time\t%u\n", before_writing_time);
    printf("\tafter_reading_time\t%u\n", after_reading_time);
    printf("\tbuffers_num\t%u\n", buffers_num);
    printf("\tlfu_left_limit\t%u\n", lfu_left_limit);
    printf("\tlfu_middle_limit\t%u\n", lfu_middle_limit);
    printf("\ttracks_num\t%u\n", tracks_num);
    printf("\tsectors_per_track\t%u\n", sectors_per_track);
    printf("\ttrack_seek_time\t%u\n", track_seek_time);
    printf("\trewind_seek_time\t%u\n", rewind_seek_time);
    printf("\trpm\t%u\n", rpm);
    printf("\trotation_delay_time\t%u\n", rotation_delay_time);
    printf("\tsector_access_time\t%u\n", sector_access_time);
    printf("\tLOOK consecutive limit\t%u\n", look_max_consecutive_per_track);
    printf("\tNLOOK queue capacity\t%u\n", nlook_max_queue_size);
    printf("\tinitial processes:\n");
    for (ListNode *n = runq.tail; n; n = n->prev) {
        Process *p = field_parent_ptr(n, Process, node);
        printf("\t%s [", p->name);
        for (size_t i = p->requests_processed; i < p->request_count; i++) {
            printf("%c(%zu) ", p->requests[i].read_not_write ? 'r' : 'w', p->requests[i].sector);
        }
        printf("]\n");
    }
    printf("\n");
}


uint64_t simulation_current_time() {
    return current_time;
}

void simulation_sch_enqueue(Process *p) {
    if (p->requests_processed == p->request_count) return;
    list_insert_before(&runq, runq.head, &p->node);
}

static Process *simulation_sch_dequeue() {
    if (!runq.tail) return NULL;
    Process *p = field_parent_ptr(runq.tail, Process, node);
    list_delete_node(&runq, &p->node);
    return p;
}

static void isr() {
    Interrupt *ir = get_pending_interrupt();
    printf("%lu| Interrupt: %s sector %zu\n", current_time, ir->writeback ? "WRITE" : "READ", ir->buf->sector);
    if (ir->writeback) {
        ir->buf->dirty = false;
        lfu_add_free(ir->buf);
        lfu_print_state();
    }
    else {
        lfu_add(ir->buf);
    }
    // Wake readers of this sector and processes waiting for a buffer
    for (ListNode *n = waitq.tail; n;) {
        ListNode *previous = n->prev;
        Process *p = field_parent_ptr(n, Process, node);
        if (p->waiting_for_buffer || p->requests[p->requests_processed].sector == ir->buf->sector) {
            list_delete_node(&waitq, n);
            printf("%lu| Wake process %s: %s\n", current_time, p->name, p->waiting_for_buffer ? "retry buffer allocation" : "retry sector lookup");
            simulation_sch_enqueue(p);
        }
        n = previous;
    }
    current_time += disk_intr_time;
    interrupt_processed();
}

static uint64_t quantum_left() {
    uint64_t elapsed = current_time - current_process->time_started;
    return elapsed < quantum_time ? quantum_time - elapsed : 0;
}

static uint64_t work(uint64_t duration, bool kernel) {
    uint64_t done = 0;
    while (done < duration) {
        uint64_t step = duration - done;
        if (!kernel) {
            uint64_t remaining = quantum_left();
            if (!remaining) break;
            if (step > remaining) step = remaining;
        }
        Interrupt *ir = get_pending_interrupt();
        if (ir && ir->time - current_time <= step) {
            uint64_t until_interrupt = ir->time - current_time;
            current_time += until_interrupt;
            done += until_interrupt;
            isr();
        }
        else {
            current_time += step;
            done += step;
        }
    }
    return done;
}

static void block_current(bool waiting_for_buffer) {
    current_process->waiting_for_buffer = waiting_for_buffer;
    printf("%lu| Block process %s: %s, sector %zu\n", current_time, current_process->name, waiting_for_buffer ? "need replacement buffer" : "wait for sector I/O", current_process->requests[current_process->requests_processed].sector);
    list_insert_before(&waitq, waitq.head, &current_process->node);
    current_process = NULL;
}

static void handle_process() {
    while (current_process) {
        Process *p = current_process;
        Request *r = &p->requests[p->requests_processed];
        if (!quantum_left()) {
            printf("%lu| Quantum expired for %s\n", current_time, p->name);
            simulation_sch_enqueue(p);
            current_process = NULL;
            return;
        }

        switch (r->state) {
            case REQUEST_NEW:
                r->time = 0;
                r->state = r->read_not_write ? REQUEST_SYS_READ : REQUEST_DATA_PREP_OR_PROCESS;
                break;
            case REQUEST_DATA_PREP_OR_PROCESS: {
                printf("%lu| Process %s: user mode for %s sector %zu\n", current_time, p->name, r->read_not_write ? "read" : "write", r->sector);
                uint64_t duration;
                if (r->read_not_write) {
                    duration = after_reading_time;
                    printf("%lu| Processing read data for %lu us...\n", current_time, duration - r->time);
                }
                else {
                    duration = before_writing_time;
                    printf("%lu| Preparing write data for %lu us...\n", current_time, duration - r->time);
                }
                r->time += work(duration - r->time, false);
                if (r->time == duration) {
                    r->time = 0;
                    r->state = r->read_not_write ? REQUEST_END : REQUEST_SYS_WRITE;
                }
                break;
            }
            case REQUEST_SYS_READ:
            case REQUEST_SYS_WRITE: {
                printf("%lu| Process %s: syscall %s() sector %zu\n", current_time, p->name, r->read_not_write ? "read" : "write", r->sector);
                bool writing = r->state == REQUEST_SYS_WRITE;
                uint64_t before_cache = writing ? syscall_write_time_before_cache : syscall_read_time_before_cache;
                uint64_t before_driver = writing ? syscall_write_time_before_driver : syscall_read_time_before_driver;
                if (r->time < before_cache) {
                    printf("%lu| In syscall working before cache invocation for %lu us...\n", current_time, before_cache - r->time);
                    r->time += work(before_cache - r->time, true);
                }
                if (lfu_query(r->sector, writing)) {
                    r->time = 0;
                    r->state = writing ? REQUEST_END : REQUEST_DATA_PREP_OR_PROCESS;
                    break;
                }
                if (r->time < before_cache + before_driver) {
                    printf("%lu| In syscall working before driver invocation for %lu us...\n", current_time, before_cache + before_driver - r->time);
                    r->time += work(before_cache + before_driver - r->time, true);
                    // An interrupt during this work may have supplied the sector
                    if (lfu_query(r->sector, writing)) {
                        r->time = 0;
                        r->state = writing ? REQUEST_END : REQUEST_DATA_PREP_OR_PROCESS;
                        break;
                    }
                }
                bool waiting_for_buffer = false;
                if (!driver_sector_pending(r->sector)) {
                    Buffer *b = lfu_reserve_buffer();
                    waiting_for_buffer = !b || b->dirty;
                    if (b) {
                        if (!b->dirty) b->sector = r->sector;
                        driver_queue_io(b);
                    }
                }
                block_current(waiting_for_buffer);
                break;
            }
            case REQUEST_END:
                printf("%lu| Completed %s sector %zu for %s\n", current_time, r->read_not_write ? "read" : "write", r->sector, p->name);
                p->requests_processed++;
                if (p->requests_processed == p->request_count) {
                    printf("%lu| Process %s exited\n", current_time, p->name);
                    current_process = NULL;
                }
                break;
        }
    }
}

static void drain_interrupts() {
    while (get_pending_interrupt()) {
        current_time = get_pending_interrupt()->time;
        isr();
    }
}

void simulation_run() {
    printf("Starting simulation\n");
    print_settings();
    lfu_init();
    driver_init();
    while(1) {
        current_process = simulation_sch_dequeue();
        if (current_process) {
            current_process->time_started = current_time;
            printf("%lu| Current process: %s\n", current_time, current_process->name);
            handle_process();
            continue;
        }
        else if (get_pending_interrupt()) {
            current_time = get_pending_interrupt()->time;
            isr();
        }
        else {
            break;
        }
    }
    printf("%lu| Flushing buffer cache\n", current_time);
    lfu_flush();
    drain_interrupts();
    lfu_destroy();
    printf("%lu| Simulation completed!\n", current_time);
}
