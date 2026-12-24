// Setup mode of the network task: the setup network, the page's jobs (scan,
// Wi-Fi test, stop list, departure preview), lockout and factory reset.
#include "network_manager.h"

#include "bootloader_random.h"
#include "connection_policy.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "event_log.h"
#include "portal_http.h"
#include "settings_storage.h"
#include "setup_api.h"
#include "setup_jobs.h"
#include "setup_portal.h"
#include "stop_store.h"
#include <stdio.h>
#include <string.h>

static const char* TAG = "network setup";

static constexpr uint32_t kWifiTestTimeoutMs = 20 * 1000;
static constexpr uint32_t kScanTimeoutMs = 15 * 1000;
static constexpr uint32_t kProgressPingMs = 30 * 1000;
static constexpr int64_t kDownloadBudgetUs = 50 * 1000;   // per loop, DNS is served in between
static constexpr const char* kStopListUrl = "https://transport.integration.sl.se/v1/sites?expand=false";

static uint32_t elapsedMs(TickType_t now, TickType_t since) {
    return static_cast<uint32_t>(now - since) * portTICK_PERIOD_MS;
}

void NetworkManager::startSetupMode() {
    // Already running. After SETUP_ERROR a new button press tries again.
    if (mode_ == Mode::SETUP && network_state_.status != NetworkStatus::SETUP_ERROR) {
        return;
    }
    mode_ = Mode::SETUP;

    connection_ = policy::ConnectionMachine {};
    fetch_now_ = false;
    api_failures_ = 0;
    stopSetupPortal(&setup_server_);
    cancelSetupJobs();
    setupjobs::reset();

    // The download buffer isn't needed in setup; give the memory back.
    heap_caps_free(api_buffer);
    api_buffer = nullptr;

    network_state_.departures = {};
    setProblem(0);
    setNetworkStatus(NetworkStatus::SETUP);
    sendNetworkState();

    if (!wifi_ready_) {
        return;   // ensureWifi() starts setup once Wi-Fi works
    }

    esp_err_t err = wifi_interface_.stop();
    makeSetupSecrets();
    wifi_interface_.resetWrongCodes();
    phone_joined_ = false;

    // The setup network plus a station, so the page can scan and test Wi-Fi.
    if (err == ESP_OK) err = wifi_interface_.setApStaMode();
    if (err == ESP_OK) err = wifi_interface_.setApConfig(setup_ssid_, setup_code_);
    if (err == ESP_OK) err = wifi_interface_.start();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Starting setup network failed: %s", esp_err_to_name(err));
        setNetworkStatus(NetworkStatus::SETUP_ERROR);
        sendNetworkState();
        return;
    }

    // The code goes to the display only (RAM, never logged).
    SystemEvent event {};
    event.type = SystemEventType::SHOW_SETUP_CODE;
    memcpy(event.setup_code, setup_code_, sizeof(event.setup_code));
    if (xQueueSend(system_in_queue_, &event, pdMS_TO_TICKS(100)) != pdTRUE) {
        ESP_LOGW(TAG, "Failed to queue the setup code");
    }
    memset(&event, 0, sizeof(event));

    // A first list of networks, ready when the page opens.
    setupjobs::State* jobs = setupjobs::lock();
    jobs->scan_requested = true;
    jobs->stops_count = stopstore::storedCount();
    setupjobs::unlock();
}

// A new network name, code and page token at every setup (SETUP_FINDINGS.md):
// no phone ever rejoins by itself with an old code. The radio is off here,
// so the ADC noise source makes esp_random() truly random.
void NetworkManager::makeSetupSecrets() {
    uint8_t token[setupapi::kTokenBytes];

    bootloader_random_enable();
    uint16_t suffix = static_cast<uint16_t>(portal::randomBelow(0x10000, esp_random));
    uint32_t code = portal::randomBelow(100000000u, esp_random);
    esp_fill_random(token, sizeof(token));
    bootloader_random_disable();

    portal::formatSetupSsid(suffix, setup_ssid_, sizeof(setup_ssid_));
    setupapi::formatSetupCode(code, setup_code_);
    setupapi::formatToken(token, setup_token_);
    memset(token, 0, sizeof(token));
    code = 0;
    ESP_LOGI(TAG, "Setup network: %s", setup_ssid_);
}

void NetworkManager::clearSetupSecrets() {
    memset(setup_code_, 0, sizeof(setup_code_));
    memset(setup_token_, 0, sizeof(setup_token_));
}

// Stops what's running; outstanding requests are dropped (cancel, lockout,
// timeout, reset).
void NetworkManager::cancelSetupJobs() {
    if (stops_client_ != nullptr) {
        esp_http_client_close(stops_client_);
        esp_http_client_cleanup(stops_client_);
        stops_client_ = nullptr;
        stopstore::abort();
    }
    test_running_ = false;
    test_ignore_disconnect_ = false;
    sta_connected_ = false;
    scan_running_ = false;
}

void NetworkManager::handleSetupWifiEvent(WifiLinkEvent event, uint8_t reason, TickType_t now) {
    switch (event) {
        case WifiLinkEvent::LINK_AP_ACTIVE: {
            PortalContext context { system_in_queue_, network_in_queue_, setup_token_ };
            if (!startSetupPortal(&setup_server_, context, applied_settings_)) {
                setNetworkStatus(NetworkStatus::SETUP_ERROR);
                sendNetworkState();
            }
            break;
        }

        case WifiLinkEvent::LINK_AP_PHONE_JOINED:
            phone_joined_ = true;
            phone_joined_tick_ = now;
            break;

        case WifiLinkEvent::LINK_AP_PHONE_LEFT:
            phone_joined_ = false;
            break;

        case WifiLinkEvent::LINK_SCAN_DONE:
            finishScan();
            break;

        case WifiLinkEvent::LINK_CONNECTED_STA:
            sta_connected_ = true;
            if (test_running_) {
                finishWifiTest(setupjobs::WifiTest::CONNECTED);
            }
            break;

        case WifiLinkEvent::LINK_DISCONNECTED:
            sta_connected_ = false;
            if (test_ignore_disconnect_) {
                test_ignore_disconnect_ = false;
                break;
            }
            if (test_running_) {
                switch (policy::wifiTestOutcome(reason)) {
                    case policy::WifiTestOutcome::WRONG_PASSWORD:
                        finishWifiTest(setupjobs::WifiTest::WRONG_PASSWORD);
                        break;
                    case policy::WifiTestOutcome::NOT_FOUND:
                        finishWifiTest(setupjobs::WifiTest::NOT_FOUND);
                        break;
                    case policy::WifiTestOutcome::NO_ANSWER:
                        finishWifiTest(setupjobs::WifiTest::NO_ANSWER);
                        break;
                }
            }
            break;

        case WifiLinkEvent::LINK_LOST_IP:
            sta_connected_ = false;
            break;

        default:
            // LINK_AP_LOCKOUT: processSetup() reads the counter itself.
            break;
    }
}

// Runs every loop in setup: the lockout (counted in the Wi-Fi event handler),
// phones that never open the page, and the page's jobs.
void NetworkManager::processSetup(TickType_t now) {
    if (mode_ != Mode::SETUP || !wifi_ready_) {
        return;
    }

    if (wifi_interface_.wrongCodeCount() >= kMaxWrongSetupCodes) {
        ESP_LOGW(TAG, "Setup closed after %u wrong codes", kMaxWrongSetupCodes);
        stopSetupPortal(&setup_server_);
        cancelSetupJobs();
        setupjobs::reset();
        wifi_interface_.stop();
        clearSetupSecrets();
        phone_joined_ = false;
        mode_ = Mode::NONE;   // a new button press starts a new setup
        setNetworkStatus(NetworkStatus::SETUP_LOCKED);
        sendNetworkState();
        return;
    }

    TickType_t last_request = setupPortalLastRequestTick();

    // The single slot can't be held by a phone that isn't doing setup.
    if (phone_joined_ &&
        static_cast<int32_t>(last_request - phone_joined_tick_) < 0 &&   // no request since joining
        elapsedMs(now, phone_joined_tick_) >= kIdlePhoneMs_) {
        ESP_LOGI(TAG, "Dropping a phone that never opened the page");
        wifi_interface_.deauthPhones();
        phone_joined_ = false;
    }

    // Someone is using the page: SystemManager restarts its setup timeout.
    if (last_request != last_progress_request_ && elapsedMs(now, last_progress_sent_) >= kProgressPingMs) {
        last_progress_request_ = last_request;
        last_progress_sent_ = now;
        SystemEvent event {};
        event.type = SystemEventType::SETUP_PROGRESS;
        xQueueSend(system_in_queue_, &event, 0);
    }

    processSetupJobs(now);
}

// One job at a time (scan, test and download all use the station).
void NetworkManager::processSetupJobs(TickType_t now) {
    if (stops_client_ != nullptr) {
        continueStopListDownload();
        return;
    }

    if (test_running_) {
        if (elapsedMs(now, test_started_) >= kWifiTestTimeoutMs) {
            // No ignore flag here: the driver may send no event at all, and
            // once the test has ended a late disconnect changes nothing.
            wifi_interface_.disconnect();
            finishWifiTest(setupjobs::WifiTest::NO_ANSWER);
        }
        return;
    }
    if (scan_running_) {
        // The scan-done event can be lost: read what the driver has.
        if (elapsedMs(now, scan_started_) >= kScanTimeoutMs) {
            ESP_LOGW(TAG, "No scan-done event, reading the results anyway");
            finishScan();
        }
        return;
    }

    setupjobs::State* jobs = setupjobs::lock();
    bool scan = jobs->scan_requested;
    bool test = jobs->test_requested;
    bool stops = jobs->stops_requested;
    bool preview = jobs->preview_requested;
    WifiSettings test_wifi = jobs->test_wifi;
    uint32_t preview_site = jobs->preview_site_id;
    jobs->scan_requested = false;
    jobs->test_requested = false;
    jobs->stops_requested = false;
    jobs->preview_requested = false;
    memset(&jobs->test_wifi, 0, sizeof(jobs->test_wifi));
    if (scan) jobs->scan = setupjobs::JobState::RUNNING;
    if (test) jobs->test = setupjobs::WifiTest::RUNNING;
    if (stops) { jobs->stops = setupjobs::JobState::RUNNING; jobs->stops_percent = 0; }
    if (preview) jobs->preview = setupjobs::JobState::RUNNING;
    setupjobs::unlock();

    // Requests that came together run one after the other; the rest wait
    // in their RUNNING state for the next loop.
    if (test) {
        startWifiTest(test_wifi, now);
        memset(&test_wifi, 0, sizeof(test_wifi));
        requeue(scan, stops, preview, preview_site);
        return;
    }
    memset(&test_wifi, 0, sizeof(test_wifi));
    if (scan) {
        startScan();
        requeue(false, stops, preview, preview_site);
        return;
    }
    if (stops) {
        startStopListDownload();
        requeue(false, false, preview, preview_site);
        return;
    }
    if (preview) {
        runDeparturePreview(preview_site);
    }
}

void NetworkManager::requeue(bool scan, bool stops, bool preview, uint32_t preview_site) {
    if (!scan && !stops && !preview) {
        return;
    }
    setupjobs::State* jobs = setupjobs::lock();
    jobs->scan_requested |= scan;
    jobs->stops_requested |= stops;
    if (preview && !jobs->preview_requested) {
        jobs->preview_requested = true;
        jobs->preview_site_id = preview_site;
    }
    setupjobs::unlock();
}

void NetworkManager::startScan() {
    if (wifi_interface_.startScan() != ESP_OK) {
        setupjobs::State* jobs = setupjobs::lock();
        jobs->scan = setupjobs::JobState::FAILED;
        setupjobs::unlock();
        return;
    }
    scan_running_ = true;
    scan_started_ = xTaskGetTickCount();
}

// Nearby networks for the page: one entry per name (the strongest), best first.
void NetworkManager::finishScan() {
    scan_running_ = false;
    static wifi_ap_record_t records[32];
    uint16_t count = wifi_interface_.scanRecords(records, 32);

    setupjobs::State* jobs = setupjobs::lock();
    jobs->network_count = 0;
    for (uint16_t i = 0; i < count; i++) {
        const char* ssid = reinterpret_cast<const char*>(records[i].ssid);
        if (ssid[0] == '\0') {
            continue;   // hidden network
        }
        uint8_t slot = 0;
        while (slot < jobs->network_count && strcmp(jobs->networks[slot].ssid, ssid) != 0) {
            slot++;
        }
        if (slot == jobs->network_count) {
            if (jobs->network_count == setupjobs::kMaxNetworks) {
                continue;
            }
            jobs->network_count++;
            snprintf(jobs->networks[slot].ssid, sizeof(jobs->networks[slot].ssid), "%s", ssid);
            jobs->networks[slot].rssi = records[i].rssi;
        }
        else if (records[i].rssi <= jobs->networks[slot].rssi) {
            continue;
        }
        jobs->networks[slot].rssi = records[i].rssi;
        jobs->networks[slot].secure = records[i].authmode != WIFI_AUTH_OPEN;
    }
    // Strongest first (the driver sorts by signal already; keep it simple).
    for (uint8_t i = 1; i < jobs->network_count; i++) {
        setupjobs::Network entry = jobs->networks[i];
        uint8_t j = i;
        while (j > 0 && jobs->networks[j - 1].rssi < entry.rssi) {
            jobs->networks[j] = jobs->networks[j - 1];
            j--;
        }
        jobs->networks[j] = entry;
    }
    jobs->scan = setupjobs::JobState::DONE;
    setupjobs::unlock();
}

// Tries the Wi-Fi details while the page stays open. Kept in RAM only
// (WIFI_STORAGE_RAM); nothing is saved, whatever the result.
void NetworkManager::startWifiTest(const WifiSettings& wifi, TickType_t now) {
    test_ignore_disconnect_ = false;
    if (sta_connected_) {
        test_ignore_disconnect_ = true;
        wifi_interface_.disconnect();
    }
    sta_connected_ = false;

    esp_err_t err = wifi_interface_.setStaConfig(wifi);
    if (err == ESP_OK) {
        err = wifi_interface_.connect();
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Wi-Fi test could not start: %s", esp_err_to_name(err));
        finishWifiTest(setupjobs::WifiTest::NO_ANSWER);
        return;
    }
    test_running_ = true;
    test_started_ = now;
}

void NetworkManager::finishWifiTest(setupjobs::WifiTest result) {
    test_running_ = false;
    ESP_LOGI(TAG, "Wi-Fi test result: %d", static_cast<int>(result));
    setupjobs::State* jobs = setupjobs::lock();
    jobs->test = result;
    setupjobs::unlock();
}

static bool storeStop(const stops::Stop& stop, void* context) {
    (void)context;
    return stopstore::append(stop);
}

void NetworkManager::failStopListDownload(const char* why) {
    ESP_LOGW(TAG, "Stop list download failed: %s", why);
    if (stops_client_ != nullptr) {
        esp_http_client_close(stops_client_);
        esp_http_client_cleanup(stops_client_);
        stops_client_ = nullptr;
    }
    stopstore::abort();
    setupjobs::State* jobs = setupjobs::lock();
    jobs->stops = setupjobs::JobState::FAILED;
    jobs->stops_count = 0;
    setupjobs::unlock();
}

// SL's full stop list, streamed into flash (never held in RAM).
void NetworkManager::startStopListDownload() {
    // A download first erases the stored list, so only fetch when there is
    // none (the page only offers it then, but a second tab could ask).
    uint32_t stored = stopstore::storedCount();
    if (stored > 0) {
        setupjobs::State* jobs = setupjobs::lock();
        jobs->stops = setupjobs::JobState::DONE;
        jobs->stops_percent = 100;
        jobs->stops_count = stored;
        setupjobs::unlock();
        return;
    }

    if (!sta_connected_) {
        failStopListDownload("no internet (test Wi-Fi first)");
        return;
    }

    esp_http_client_config_t config {};
    config.url = kStopListUrl;
    config.method = HTTP_METHOD_GET;
    config.timeout_ms = 5000;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.event_handler = httpEventHandler;
    stops_client_ = esp_http_client_init(&config);
    if (stops_client_ == nullptr) {
        failStopListDownload("client");
        return;
    }
    if (esp_http_client_open(stops_client_, 0) != ESP_OK) {
        failStopListDownload("connect");
        return;
    }
    int64_t length = esp_http_client_fetch_headers(stops_client_);
    int status = esp_http_client_get_status_code(stops_client_);
    if (length < 0 || status != 200) {
        failStopListDownload("HTTP status");
        return;
    }
    // Erasing the old list can take a few seconds.
    esp_task_wdt_reset();
    if (!stopstore::begin()) {
        failStopListDownload("flash");
        return;
    }
    stops_total_ = length;
    stops_read_ = 0;
    stops_parser_.reset();
    ESP_LOGI(TAG, "Downloading the stop list (%lld bytes)", static_cast<long long>(length));
}

void NetworkManager::continueStopListDownload() {
    static char chunk[2048];
    const int64_t deadline = esp_timer_get_time() + kDownloadBudgetUs;

    while (esp_timer_get_time() < deadline) {
        int read = esp_http_client_read(stops_client_, chunk, sizeof(chunk));
        if (read < 0) {
            failStopListDownload("read");
            return;
        }
        if (read == 0) {
            if (!esp_http_client_is_complete_data_received(stops_client_)) {
                failStopListDownload("incomplete");
                return;
            }
            uint32_t count = 0;
            esp_http_client_close(stops_client_);
            esp_http_client_cleanup(stops_client_);
            stops_client_ = nullptr;
            bool ok = stopstore::finish(&count);
            setupjobs::State* jobs = setupjobs::lock();
            jobs->stops = ok ? setupjobs::JobState::DONE : setupjobs::JobState::FAILED;
            jobs->stops_percent = 100;
            jobs->stops_count = count;
            setupjobs::unlock();
            return;
        }
        if (!stops_parser_.feed(chunk, static_cast<size_t>(read), storeStop, nullptr)) {
            failStopListDownload("bad data");
            return;
        }
        stops_read_ += read;
    }

    uint8_t percent = stops_total_ > 0 ? static_cast<uint8_t>(stops_read_ * 99 / stops_total_) : 50;
    setupjobs::State* jobs = setupjobs::lock();
    jobs->stops_percent = percent;
    setupjobs::unlock();
}

// "Direction 1: towards X": the next departure each way at the chosen stop,
// so the page can name the directions. Blocks for one fetch (TLS).
void NetworkManager::runDeparturePreview(uint32_t site_id) {
    setupjobs::DirectionPreview directions[2] = {};
    bool ok = sta_connected_ && site_id != 0;

    if (ok && api_buffer == nullptr) {
        api_buffer = static_cast<char*>(heap_caps_malloc(kMaxApiBufferSize_, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        ok = api_buffer != nullptr;
    }
    if (ok) {
        snprintf(api_url_, sizeof(api_url_),
                 "https://transport.integration.sl.se/v1/sites/%lu/departures?forecast=500",
                 static_cast<unsigned long>(site_id));
        http_cfg_ = {};
        http_cfg_.url = api_url_;
        http_cfg_.method = HTTP_METHOD_GET;
        http_cfg_.timeout_ms = 5000;
        http_cfg_.crt_bundle_attach = esp_crt_bundle_attach;
        http_cfg_.event_handler = httpEventHandler;

        Departures departures {};
        ok = apiFetch() && jsonParser(api_buffer, &departures, TransportMode::UNKNOWN);
        for (uint8_t i = 0; ok && i < 2; i++) {
            const DirectionDepartures& direction = departures.directions[i];
            if (direction.count > 0) {
                memcpy(directions[i].destination, direction.departures[0].destination,
                       sizeof(directions[i].destination));
                memcpy(directions[i].display, direction.departures[0].display,
                       sizeof(directions[i].display));
            }
        }
    }

    setupjobs::State* jobs = setupjobs::lock();
    jobs->preview = ok ? setupjobs::JobState::DONE : setupjobs::JobState::FAILED;
    jobs->preview_for_site = site_id;
    memcpy(jobs->directions, directions, sizeof(directions));
    setupjobs::unlock();
}

void NetworkManager::handleSaveResult(uint32_t request_id, bool ok) {
    setupjobs::State* jobs = setupjobs::lock();
    if (jobs->save_id == request_id) {
        jobs->save = ok ? setupjobs::JobState::DONE : setupjobs::JobState::FAILED;
    }
    setupjobs::unlock();
}

// From the setup page (double confirmed there). Done here, in the network
// task, so nothing writes the log while it's erased.
void NetworkManager::factoryReset() {
    ESP_LOGW(TAG, "Factory reset");
    stopSetupPortal(&setup_server_);
    cancelSetupJobs();
    wifi_interface_.stop();
    clearSetupSecrets();

    // Erasing the whole log takes a while and the device restarts right after.
    esp_task_wdt_delete(nullptr);

    eraseDeviceSettings();
    eraseAllStateValues();
    wifi_interface_.restoreDriverConfig();
    eventLogEraseAll();
    eventLogRecord(eventlog::RecordType::FACTORY_RESET);
    eventLogFlush();

    esp_restart();
}
