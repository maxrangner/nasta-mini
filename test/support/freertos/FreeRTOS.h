#pragma once

#include <stdint.h>

typedef int BaseType_t;
typedef unsigned int UBaseType_t;
typedef uint32_t TickType_t;

struct HostQueue;

typedef HostQueue* QueueHandle_t;
typedef void* TaskHandle_t;
typedef void* TimerHandle_t;

#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
// 100 Hz, like the device (CONFIG_FREERTOS_HZ=100).
#define configTICK_RATE_HZ 100
#define portTICK_PERIOD_MS ((TickType_t)(1000 / configTICK_RATE_HZ))
#define pdMS_TO_TICKS(ms) ((TickType_t)((ms) / portTICK_PERIOD_MS))
