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
#include "connection_machine.h"

class NetworkManager {
    static constexpr BaseType_t kTaskCore_ = 1;
    TaskHandle_t task_network_manager_ = nullptr;
    QueueHandle_t system_in_queue_ = nullptr;
    QueueHandle_t network_in_queue_ = nullptr;
    WifiInterface wifi_interface_;
    NetworkState network_state_ {};

    static constexpr uint32_t kUpdateInterval_ = 1000;
    static constexpr uint32_t kSetupPortalPollInterval_ = 100;
    static constexpr uint32_t kApiTiming_ = 10000;
    static constexpr uint32_t kWifiInitRetryMs_ = 5000;
    static constexpr size_t kMaxApiBufferSize_ = 256 * 1024;
    static constexpr size_t kMaxJsonNesting_ = 16;
    static constexpr size_t kMaxApiUrlLength_ = 160;
    static constexpr uint32_t kHealthInterval_ = 15 * 60 * 1000;

    enum class Mode : uint8_t { NONE, NORMAL, SETUP };
    Mode mode_ = Mode::NONE;
    bool wifi_ready_ = false;
    TickType_t next_wifi_init_ = 0;
    // Setup network: new at every setup, RAM only.
    char setup_ssid_[33] = {};
    char setup_code_[kSetupCodeLength + 1] = {};
    char setup_token_[33] = {};         // session token for the setup page
    bool phone_joined_ = false;
    TickType_t phone_joined_tick_ = 0;
    static constexpr uint32_t kIdlePhoneMs_ = 30 * 1000;

    // Wi-Fi connection in normal mode (never gives up, see connection_machine.h).
    policy::ConnectionMachine connection_ {};
    bool ever_connected_ = true;        // these exact settings have connected before
    uint32_t settings_hash_ = 0;

    // SL fetches.
    bool fetch_now_ = false;
    TickType_t prev_api_fetch_ = 0;
    uint8_t api_failures_ = 0;
    uint8_t stop_rejections_ = 0;
    bool app_marked_valid_ = false;
    TickType_t prev_health_ = 0;
    bool health_recorded_ = false;
    uint32_t last_body_size_ = 0;
    eventlog::FetchFailPayload last_fetch_fail_ {};

    char* api_buffer = nullptr;
    char api_url_[kMaxApiUrlLength_] = {};
    DeviceSettings applied_settings_ {};
    httpd_handle_t setup_server_ = nullptr;
    esp_http_client_config_t http_cfg_ {};

    void setNetworkStatus(NetworkStatus new_status);
    void setProblem(uint8_t code);
    void sendNetworkState();
    bool buildApiUrl();
    bool ensureWifi(TickType_t now);
    void startSetupMode();
    void makeSetupSecrets();
    void clearSetupSecrets();
    void processSetup(TickType_t now);
    void factoryReset();
    void startNormalMode(const DeviceSettings& settings);
    void handleWifiEvent(WifiLinkEvent event, uint8_t reason, TickType_t now);
    void runWifiAction(policy::WifiAction action, TickType_t now);
    void publishConnection(TickType_t now);
    void processConnection(TickType_t now);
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
