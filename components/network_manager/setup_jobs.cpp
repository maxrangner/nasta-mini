#include "setup_jobs.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <string.h>

namespace setupjobs {

static SemaphoreHandle_t s_mutex = nullptr;
static State s_state = {};

void init() {
    if (s_mutex == nullptr) {
        s_mutex = xSemaphoreCreateMutex();
    }
}

State* lock() {
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    return &s_state;
}

void unlock() {
    xSemaphoreGive(s_mutex);
}

void reset() {
    State* state = lock();
    uint32_t stops_count = state->stops_count;   // the stored list stays
    uint32_t save_id = state->save_id;
    memset(state, 0, sizeof(*state));
    state->stops_count = stops_count;
    state->save_id = save_id;
    unlock();
}

}  // namespace setupjobs
