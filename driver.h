#ifndef DRIVER_INCLUDE_GUARD
#define DRIVER_INCLUDE_GUARD
#include "simulation.h"
#include "cache.h"

Interrupt *get_pending_interrupt();
void interrupt_processed();
void driver_queue_io(Buffer *slot);
bool driver_sector_pending(size_t sector);
void driver_init();
#endif
