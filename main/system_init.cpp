#include "system_init.h"
#include "nvs_flash.h"
#include "esp_netif.h"
#include "esp_log.h"
#include "esp_event.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "cJSON.h"
#include "firmware_version.h"
#include "event_log.h"

static const char *TAG = "system init";

// cJSON allocates one small block per node, key and string. Small blocks
// would go to internal RAM first and drain it during a big SL parse, so the
// whole tree is put in PSRAM instead.
static void* cjsonMalloc(size_t size) {
    return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

static void cjsonFree(void* ptr) {
    heap_caps_free(ptr);
}

void systemInit()
{
    bool nvs_erased = false;
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGE(TAG, "NVS unusable (%s), erasing all saved settings", esp_err_to_name(ret));
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
        nvs_erased = true;
    }
    ESP_ERROR_CHECK(ret);

    eventLogInit(firmwareVersion(), nvs_erased);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    cJSON_Hooks hooks = {
        .malloc_fn = cjsonMalloc,
        .free_fn = cjsonFree,
    };
    cJSON_InitHooks(&hooks);

    ESP_LOGI(TAG, "Free heap: internal %u, PSRAM %u",
        static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
        static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    ESP_LOGI(TAG, "System initialization complete.");
}
