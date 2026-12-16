#ifndef SIM_INCLUDE_GUARD
#define SIM_INCLUDE_GUARD
#include "list.h"
#include "cache.h"
#include <stddef.h>
#include <stdint.h>

typedef enum {
    REQUEST_NEW,
    REQUEST_SYS_WRITE,
    REQUEST_SYS_READ,
    REQUEST_DATA_PREP_OR_PROCESS,
    REQUEST_END,
} RequestState;

typedef struct {
    bool read_not_write;
    size_t sector;
    RequestState state;
    uint64_t time;
} Request;

typedef struct {
    const char *name;
    uint64_t time_started;
    Request *requests;
    size_t request_count;
    size_t requests_processed;
    bool waiting_for_buffer;
    ListNode node;
} Process;

typedef struct {
    uint64_t time;
    Buffer *buf;
    bool writeback;
    ListNode node;
} Interrupt;

void simulation_sch_enqueue(Process *p);
uint64_t simulation_current_time();
void simulation_run();
#endif
