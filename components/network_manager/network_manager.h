#pragma once
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_http_client.h"
#include "esp_http_server.h"
#include "esp_crt_bundle.h"
#include "app_context.h"
#include "wifi_interface.h"
#include "message_types.h"
#include "settings.h"
#include "log_record.h"

class NetworkManager {
    static constexpr BaseType_t kTaskCore_ = 1;
    TaskHandle_t task_network_manager_ = nullptr;
    QueueHandle_t system_in_queue_ = nullptr;
    QueueHandle_t network_in_queue_ = nullptr;
    WifiInterface wifi_interface_;
    NetworkState network_state_ {};
    TickType_t prev_reconnect_attempt_ = 0;
    TickType_t prev_api_fetch_ = 0;
    uint8_t reconnection_attempts_ = 0;
    uint8_t api_failures_ = 0;
    
    static constexpr uint32_t kUpdateInterval_ = 1000;
    static constexpr uint32_t kSetupPortalPollInterval_ = 100;
    static constexpr uint32_t kApiTiming_ = 10000;
    static constexpr uint32_t kReconnectTiming_ = 10000;
    static constexpr uint8_t kMaxRetries_ = 5;
    static constexpr uint8_t kMaxApiFailures_ = 6;
    static constexpr size_t kMaxApiBufferSize_ = 256 * 1024;
    static constexpr size_t kMaxJsonNesting_ = 16;
    static constexpr uint32_t kHealthInterval_ = 15 * 60 * 1000;
    TickType_t prev_health_ = 0;
    uint32_t last_body_size_ = 0;
    eventlog::FetchFailPayload last_fetch_fail_ {};
    static constexpr size_t kMaxApiUrlLength_ = 160;
    char* api_buffer = nullptr;
    char api_url_[kMaxApiUrlLength_] = {};
    DeviceSettings applied_settings_ {};
    httpd_handle_t setup_server_ = nullptr;

    esp_http_client_config_t http_cfg_ {};
    void setNetworkStatus(NetworkStatus new_status);
    bool handleWifiError(esp_err_t err, const char* action, NetworkStatus error_status);
    void handleWifiEvent(WifiLinkEvent event);
    void sendNetworkState();
    bool buildApiUrl();
    void startSetupMode();
    void startNormalMode(const DeviceSettings& settings);
    void processReconnect(TickType_t now);
    void fetchDepartures(TickType_t now);
    void recordHealth(TickType_t now);
public:
    NetworkManager(Queues* queues);
    void init();

private:
    static void networkTask(void* pvParameters);

    bool apiFetch();
    bool failFetch(esp_http_client_handle_t client, eventlog::FetchError error,
                   int http_status, esp_err_t err, uint32_t body_size);
    static esp_err_t httpEventHandler(esp_http_client_event_t* event);
    bool jsonParser(const char* buffer, Departures* departures);
};
