#include "simulation.h"

int main() {
    Request p1r[] = {
        {.read_not_write = true, .sector = 1000, .state = REQUEST_NEW},
        {.read_not_write = false, .sector = 1000, .state = REQUEST_NEW},
        {.read_not_write = false, .sector = 421, .state = REQUEST_NEW},
    };
    Process p1 = {
        .name = "A",
        .requests = &p1r[0],
        .request_count = sizeof(p1r) / sizeof(p1r[0]),
        .requests_processed = 0,
    };
    simulation_sch_enqueue(&p1);

    Request p2r[] = {
        {.read_not_write = false, .sector = 1000, .state = REQUEST_NEW},
        {.read_not_write = true, .sector = 500, .state = REQUEST_NEW},
    };
    Process p2 = {
        .name = "B",
        .requests = &p2r[0],
        .request_count = sizeof(p2r) / sizeof(p2r[0]),
        .requests_processed = 0,
    };
    simulation_sch_enqueue(&p2);

    Request p3r[] = {
        {.read_not_write = true, .sector = 2000, .state = REQUEST_NEW},
        {.read_not_write = false, .sector = 20, .state = REQUEST_NEW},
        {.read_not_write = false, .sector = 4231, .state = REQUEST_NEW},
    };
    Process p3 = {
        .name = "C",
        .requests = &p3r[0],
        .request_count = sizeof(p3r) / sizeof(p3r[0]),
        .requests_processed = 0,
    };
    simulation_sch_enqueue(&p3);
    simulation_run();
}
