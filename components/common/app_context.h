#pragma once
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

static constexpr UBaseType_t kSystemQueueLength = 10;
static constexpr UBaseType_t kNetworkQueueLength = 10;

struct Queues {
    QueueHandle_t system_in_queue;      // SystemEvent: the button and the setup page
    QueueHandle_t network_in_queue;     // NetworkCommand
    QueueHandle_t network_state_box;    // one NetworkState: always the latest, never full
    QueueHandle_t mode_request_box;     // one ModeRequest: always the latest, never full
};
