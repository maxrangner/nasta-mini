#pragma once
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_http_server.h"
#include "app_context.h"
#include "wifi_interface.h"
#include "message_types.h"
#include "settings.h"
#include "log_record.h"
#include "connection_machine.h"
#include "connection_policy.h"
#include "setup_jobs.h"
#include "stop_list.h"
#include "departure_parser.h"
#include "gzip_stream.h"
#include "http_fetch.h"
#include "rom_inflater.h"

class NetworkManager {
    static constexpr BaseType_t kTaskCore_ = 1;
    TaskHandle_t task_network_manager_ = nullptr;
    QueueHandle_t system_in_queue_ = nullptr;
    QueueHandle_t network_in_queue_ = nullptr;
    QueueHandle_t network_state_box_ = nullptr;
    QueueHandle_t mode_request_box_ = nullptr;
    WifiInterface wifi_interface_;
    NetworkState network_state_ {};
    uint32_t mode_id_ = 0;              // the mode request being served

    static constexpr uint32_t kUpdateInterval_ = 1000;
    static constexpr uint32_t kSetupPortalPollInterval_ = 100;
    static constexpr uint32_t kApiTiming_ = 20000;
    static constexpr uint32_t kConfirmMs_ = 5000;             // to the next fetch while the display waits for a second good one
    static constexpr uint32_t kWifiInitRetryMs_ = 5000;
    static constexpr uint32_t kMaxBodySize_ = 1024 * 1024;    // guard against a reply that never ends
    static constexpr uint32_t kFetchDeadlineMs_ = 15 * 1000;  // for one whole reply
    static constexpr uint32_t kConnectionRecordMs_ = 10 * 60 * 1000;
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

    // The setup page's job (network_setup.cpp). One at a time: they all use
    // the station.
    enum class SetupJob : uint8_t {
        NONE,
        SCAN,
        WIFI_TEST,
        STOP_LIST_DOWNLOAD,     // SL's stop list arriving, collected in memory
        STOP_LIST_WRITE,        // the collected list going to flash
    };
    SetupJob job_ = SetupJob::NONE;
    TickType_t job_started_ = 0;
    bool test_ignore_disconnect_ = false;
    bool sta_connected_ = false;        // the station has an IP (after a good Wi-Fi test)
    bool stops_packed_ = false;         // the list is arriving as gzip
    stops::StopListParser stops_parser_ {};
    TickType_t last_progress_page_ = 0;
    TickType_t last_progress_sent_ = 0;

    // Wi-Fi connection in normal mode (never gives up, see connection_machine.h).
    policy::ConnectionMachine connection_ {};
    uint32_t last_drops_ = 0;           // the driver's drop count at the last look
    bool ever_connected_ = true;        // these exact settings have connected before
    uint32_t settings_hash_ = 0;
    bool setup_failure_saved_ = true;   // the setup page may have a failure to explain (after a restart: unknown)

    // SL fetches.
    bool fetch_now_ = false;
    TickType_t next_fetch_ = 0;
    uint8_t api_failures_ = 0;
    TickType_t failing_since_ = 0;      // the first of those failures, or when Wi-Fi came up after it
    TickType_t normal_since_ = 0;
    bool problem_shown_ = false;        // the data got too old: the display waits for kRecoveryFetches good fetches
    policy::RejoinTimer rejoin_timer_ {};
    TickType_t reply_tick_ = 0;         // when the last reply's headers arrived
    uint32_t reply_time_s_ = 0;         // SL's clock then (Unix seconds, UTC)
    uint8_t stop_rejections_ = 0;
    bool app_marked_valid_ = false;
    TickType_t prev_health_ = 0;
    bool health_recorded_ = false;
    eventlog::FetchFailPayload last_fetch_fail_ {};
    eventlog::FetchFailPayload last_recorded_fail_ {};   // the last FETCH_FAIL written to the log
    bool fail_run_recorded_ = false;    // the current run of failures has a FETCH_FAIL

    sl::DepartureParser departure_parser_ {};

    // One connection to SL, kept open between requests, and gzip replies.
    HttpFetch http_ {};
    RomInflater inflater_ {};
    gzip::Stream gzip_ {};
    bool gzip_enabled_ = true;          // off until restart once a reply didn't unpack
    uint8_t gzip_bad_data_ = 0;         // unpacked replies in a row that weren't SL's JSON
    char read_buffer_[2048] = {};
    bool connection_recorded_ = false;
    HttpFetch::OpenCause last_connection_cause_ = HttpFetch::OpenCause::FIRST;
    TickType_t last_connection_record_ = 0;
    uint16_t connections_unrecorded_ = 0;
    char api_url_[kMaxApiUrlLength_] = {};
    DeviceSettings applied_settings_ {};
    httpd_handle_t setup_server_ = nullptr;

    void setMode(NetworkMode mode);
    void setLinkUp(bool up);
    void checkModeRequest();
    void setProblem(uint8_t code);
    void clearSetupFailure();
    void sendNetworkState();
    bool buildApiUrl();
    bool ensureWifi(TickType_t now);
    void handleWifiEvent(WifiLinkEvent event, uint8_t reason, TickType_t now);

    // The two parts of the task. One runs at a time: start() first stops what
    // the other left running, tick() runs every loop.
    // Normal (network_manager.cpp): the Wi-Fi connection and the fetches.
    void startNormal(const DeviceSettings& settings);
    void stopNormal();
    void tickNormal(TickType_t now);
    // Setup (network_setup.cpp): the setup network, the page and its jobs.
    void startSetup();
    void stopSetup();
    void tickSetup(TickType_t now);

    void makeSetupSecrets();
    void clearSetupSecrets();
    void factoryReset();
    void handleSetupWifiEvent(WifiLinkEvent event, uint8_t reason, TickType_t now);
    void cancelSetupJob();
    void runSetupJob(TickType_t now);
    void startNextSetupJob(TickType_t now);
    void startScan(TickType_t now);
    void finishScan();
    void startWifiTest(const WifiSettings& wifi, TickType_t now);
    void finishWifiTest(setupjobs::WifiTest result);
    void startStopListDownload();
    void continueStopListDownload();
    void continueStopListWrite();
    void failStopList(const char* why);
    void runDeparturePreview(uint32_t site_id);
    void handleSaveResult(uint32_t request_id, bool ok);
    void startConnection(TickType_t now);
    void runWifiAction(policy::WifiAction action, TickType_t now);
    void publishConnection(TickType_t now);
    void processConnection(TickType_t now);
    void rejoinIfUnreached(TickType_t now);
    void fetchDepartures(TickType_t now);
    void recordHealth(TickType_t now);
public:
    NetworkManager(Queues* queues);
    void init();

private:
    static void networkTask(void* pvParameters);

    bool apiFetch(const char* url, sl::DepartureParser* parser);
    bool failFetch(eventlog::FetchError error, int http_status, esp_err_t err, uint32_t body_size);
    bool wantGzip();
    void turnGzipOff(eventlog::GzipOffReason reason, uint32_t body_size);
    void recordNewConnection();
    static bool storeStop(const stops::Stop& stop, void* context);
    static bool feedStopParser(const uint8_t* data, size_t length, void* context);
};
