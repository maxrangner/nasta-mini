#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "app_context.h"
#include "firmware_version.h"
#include "display.h"
#include "system_manager.h"
#include "network_manager.h"
#include "message_types.h"
#include "system_init.h"

const char* TAG = "main";

extern "C" void app_main(void)
{
    ESP_LOGI(TAG, "Nästa Mini - Booting firmware version %s", firmwareVersion());
    systemInit();

    static Queues queues = {
        .system_in_queue = xQueueCreate(kSystemQueueLength, sizeof(SystemEvent)),
        .network_in_queue = xQueueCreate(kNetworkQueueLength, sizeof(NetworkCommand)),
        .network_state_box = xQueueCreate(1, sizeof(NetworkState)),
        .mode_request_box = xQueueCreate(1, sizeof(ModeRequest)),
    };

    static Display display;
    static SystemManager system_manager(&queues, &display);
    static NetworkManager network_manager(&queues);
    
    display.init();
    network_manager.init();
    system_manager.init();
}
