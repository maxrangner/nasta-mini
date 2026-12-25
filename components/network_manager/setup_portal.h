#pragma once

#include "esp_http_server.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "settings.h"

struct PortalContext {
    QueueHandle_t system_in_queue;      // settings to save go to SystemManager
    QueueHandle_t network_in_queue;     // factory reset goes to the network task
    const char* token;                  // the page's session token for this setup
};

bool startSetupPortal(httpd_handle_t* server, const PortalContext& context, const DeviceSettings& settings);
void stopSetupPortal(httpd_handle_t* server);
void pollSetupPortal();
// xTaskGetTickCount() of the last request of any kind, the phone's own
// background checks too (0 = none yet).
TickType_t setupPortalLastRequestTick();
// The same for the setup page's own requests: someone is using the page.
TickType_t setupPortalLastPageTick();
