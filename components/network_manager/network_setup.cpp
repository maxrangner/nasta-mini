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
#include <stdlib.h>
#include <string.h>

static const char* TAG = "network setup";

static constexpr uint32_t kWifiTestTimeoutMs = 20 * 1000;
static constexpr uint32_t kScanTimeoutMs = 15 * 1000;
static constexpr uint32_t kProgressPingMs = 30 * 1000;
static constexpr int64_t kDownloadBudgetUs = 50 * 1000;   // per loop, DNS is served in between
// SL's list has about 6,500 stops; the size isn't known in advance. A new
// list with far fewer is not SL's whole list, and doesn't replace the old one.
static constexpr uint32_t kExpectedStops = 6600;
static constexpr uint32_t kMinStops = 3000;
static constexpr const char* kStopListUrl = "https://transport.integration.sl.se/v1/sites?expand=false";

static uint32_t elapsedMs(TickType_t now, TickType_t since) {
    return static_cast<uint32_t>(now - since) * portTICK_PERIOD_MS;
}

void NetworkManager::startSetup() {
    // Already running. After SETUP_ERROR a new button press tries again.
    if (mode_ == Mode::SETUP && network_state_.mode != NetworkMode::SETUP_ERROR) {
        // The request still gets its answer (the same setup network and code).
        sendNetworkState();
        return;
    }
    stopNormal();
    stopSetup();
    mode_ = Mode::SETUP;

    // Nothing from normal mode travels on in the state: no departures, no clock.
    network_state_.departures = {};
    network_state_.has_fetched = false;
    network_state_.last_fetch_ok_tick = 0;
    network_state_.sl_time_s = 0;
    network_state_.consecutive_ok = 0;
    setProblem(0);
    setMode(NetworkMode::SETUP);
    setLinkUp(false);
    sendNetworkState();

    if (!wifi_ready_) {
        return;   // ensureWifi() starts setup once Wi-Fi works
    }

    esp_err_t err = wifi_interface_.stop();
    makeSetupSecrets();
    wifi_interface_.resetWrongCodes();

    // The setup network plus a station, so the page can scan and test Wi-Fi.
    if (err == ESP_OK) err = wifi_interface_.setApStaMode();
    if (err == ESP_OK) err = wifi_interface_.setApConfig(setup_ssid_, setup_code_);
    if (err == ESP_OK) err = wifi_interface_.start();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Starting setup network failed: %s", esp_err_to_name(err));
        setMode(NetworkMode::SETUP_ERROR);
        sendNetworkState();
        return;
    }

    // The code goes to the display with the state (RAM only, never logged).
    memcpy(network_state_.setup_code, setup_code_, sizeof(network_state_.setup_code));
    sendNetworkState();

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
    memset(network_state_.setup_code, 0, sizeof(network_state_.setup_code));
    memset(setup_token_, 0, sizeof(setup_token_));
}

// Leaving setup (saved, cancelled, timed out, locked, reset): the page, its
// job and what it asked for, and the code are gone. The setup network itself
// goes when Wi-Fi is next stopped or started another way.
void NetworkManager::stopSetup() {
    stopSetupPortal(&setup_server_);
    cancelSetupJob();
    setupjobs::reset();
    clearSetupSecrets();
    phone_joined_ = false;
}

// Stops the job that runs. A stop list that is being written is written to
// the end first (a few seconds): stopping there would leave no list at all.
void NetworkManager::cancelSetupJob() {
    if (job_ == SetupJob::STOP_LIST_DOWNLOAD) {
        http_.end(false);
        stopstore::abort();
    }
    while (job_ == SetupJob::STOP_LIST_WRITE) {
        esp_task_wdt_reset();
        continueStopListWrite();
    }
    job_ = SetupJob::NONE;
    test_ignore_disconnect_ = false;
    sta_connected_ = false;
}

void NetworkManager::handleSetupWifiEvent(WifiLinkEvent event, uint8_t reason, TickType_t now) {
    switch (event) {
        case WifiLinkEvent::LINK_AP_ACTIVE: {
            PortalContext context { system_in_queue_, network_in_queue_, setup_token_ };
            if (!startSetupPortal(&setup_server_, context, applied_settings_)) {
                setMode(NetworkMode::SETUP_ERROR);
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
            if (job_ == SetupJob::WIFI_TEST) {
                finishWifiTest(setupjobs::WifiTest::CONNECTED);
            }
            break;

        case WifiLinkEvent::LINK_DISCONNECTED:
            sta_connected_ = false;
            if (test_ignore_disconnect_) {
                test_ignore_disconnect_ = false;
                break;
            }
            if (job_ == SetupJob::WIFI_TEST) {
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
            // LINK_AP_LOCKOUT: tickSetup() reads the counter itself.
            break;
    }
}

// Runs every loop in setup: the lockout (counted in the Wi-Fi event handler),
// phones that never open the page, and the page's jobs.
void NetworkManager::tickSetup(TickType_t now) {
    if (wifi_interface_.wrongCodeCount() >= kMaxWrongSetupCodes) {
        ESP_LOGW(TAG, "Setup closed after %u wrong codes", kMaxWrongSetupCodes);
        stopSetup();
        wifi_interface_.stop();
        mode_ = Mode::NONE;   // a new button press starts a new setup
        setMode(NetworkMode::SETUP_LOCKED);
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
    TickType_t last_page = setupPortalLastPageTick();
    if (last_page != 0 && last_page != last_progress_page_ &&
        elapsedMs(now, last_progress_sent_) >= kProgressPingMs) {
        last_progress_page_ = last_page;
        last_progress_sent_ = now;
        SystemEvent event {};
        event.type = SystemEventType::SETUP_PROGRESS;
        xQueueSend(system_in_queue_, &event, 0);
    }

    runSetupJob(now);
}

// The job that runs, or the next one the page asked for.
void NetworkManager::runSetupJob(TickType_t now) {
    switch (job_) {
        case SetupJob::STOP_LIST_DOWNLOAD:
            continueStopListDownload();
            return;

        case SetupJob::STOP_LIST_WRITE:
            continueStopListWrite();
            return;

        case SetupJob::WIFI_TEST:
            if (elapsedMs(now, job_started_) >= kWifiTestTimeoutMs) {
                // No ignore flag here: the driver may send no event at all, and
                // once the test has ended a late disconnect changes nothing.
                wifi_interface_.disconnect();
                finishWifiTest(setupjobs::WifiTest::NO_ANSWER);
            }
            return;

        case SetupJob::SCAN:
            // The scan-done event can be lost: read what the driver has.
            if (elapsedMs(now, job_started_) >= kScanTimeoutMs) {
                ESP_LOGW(TAG, "No scan-done event, reading the results anyway");
                finishScan();
            }
            return;

        case SetupJob::NONE:
            startNextSetupJob(now);
            return;
    }
}

// Takes one request from the page; the others wait their turn. A Wi-Fi test
// goes first: the stop list and the preview need its connection.
void NetworkManager::startNextSetupJob(TickType_t now) {
    enum class Request : uint8_t { NONE, TEST, SCAN, STOPS, PREVIEW };
    Request request = Request::NONE;
    WifiSettings test_wifi {};
    uint32_t preview_site = 0;

    setupjobs::State* jobs = setupjobs::lock();
    if (jobs->test_requested) {
        request = Request::TEST;
        jobs->test_requested = false;
        jobs->test = setupjobs::WifiTest::RUNNING;
        test_wifi = jobs->test_wifi;
        memset(&jobs->test_wifi, 0, sizeof(jobs->test_wifi));
    }
    else if (jobs->scan_requested) {
        request = Request::SCAN;
        jobs->scan_requested = false;
        jobs->scan = setupjobs::JobState::RUNNING;
    }
    else if (jobs->stops_requested) {
        request = Request::STOPS;
        jobs->stops_requested = false;
        jobs->stops = setupjobs::JobState::RUNNING;
        jobs->stops_percent = 0;
    }
    else if (jobs->preview_requested) {
        request = Request::PREVIEW;
        jobs->preview_requested = false;
        jobs->preview = setupjobs::JobState::RUNNING;
        preview_site = jobs->preview_site_id;
    }
    setupjobs::unlock();

    switch (request) {
        case Request::TEST:    startWifiTest(test_wifi, now);          break;
        case Request::SCAN:    startScan(now);                         break;
        case Request::STOPS:   startStopListDownload();                break;
        case Request::PREVIEW: runDeparturePreview(preview_site);      break;
        case Request::NONE:    break;
    }
    memset(&test_wifi, 0, sizeof(test_wifi));
}

void NetworkManager::startScan(TickType_t now) {
    if (wifi_interface_.startScan() != ESP_OK) {
        setupjobs::State* jobs = setupjobs::lock();
        if (!jobs->scan_requested) {
            jobs->scan = setupjobs::JobState::FAILED;
        }
        setupjobs::unlock();
        return;
    }
    job_ = SetupJob::SCAN;
    job_started_ = now;
}

// Nearby networks for the page: one entry per name (the strongest), best first.
void NetworkManager::finishScan() {
    if (job_ == SetupJob::SCAN) {
        job_ = SetupJob::NONE;
    }
    // The driver's list, held only while it is read.
    static constexpr uint16_t kMaxRecords = 32;
    auto* records = static_cast<wifi_ap_record_t*>(calloc(kMaxRecords, sizeof(wifi_ap_record_t)));
    uint16_t count = records != nullptr ? wifi_interface_.scanRecords(records, kMaxRecords) : 0;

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
    // The page asked again meanwhile: that request is still running.
    if (!jobs->scan_requested) {
        jobs->scan = records != nullptr ? setupjobs::JobState::DONE : setupjobs::JobState::FAILED;
    }
    setupjobs::unlock();
    free(records);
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
    http_.close();      // the kept connection to SL went with the old link

    esp_err_t err = wifi_interface_.setStaConfig(wifi);
    if (err == ESP_OK) {
        err = wifi_interface_.connect();
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Wi-Fi test could not start: %s", esp_err_to_name(err));
        finishWifiTest(setupjobs::WifiTest::NO_ANSWER);
        return;
    }
    job_ = SetupJob::WIFI_TEST;
    job_started_ = now;
}

void NetworkManager::finishWifiTest(setupjobs::WifiTest result) {
    if (job_ == SetupJob::WIFI_TEST) {
        job_ = SetupJob::NONE;
    }
    ESP_LOGI(TAG, "Wi-Fi test result: %d", static_cast<int>(result));
    setupjobs::State* jobs = setupjobs::lock();
    if (!jobs->test_requested) {    // a newer test is waiting: still running
        jobs->test = result;
    }
    setupjobs::unlock();
}

bool NetworkManager::storeStop(const stops::Stop& stop, void* context) {
    (void)context;
    return stopstore::append(stop);
}

bool NetworkManager::feedStopParser(const uint8_t* data, size_t length, void* context) {
    auto* self = static_cast<NetworkManager*>(context);
    return self->stops_parser_.feed(reinterpret_cast<const char*>(data), length, storeStop, self);
}

// The stored list is as it was, unless the write had begun.
void NetworkManager::failStopList(const char* why) {
    ESP_LOGW(TAG, "Getting the stop list failed: %s", why);
    if (job_ == SetupJob::STOP_LIST_DOWNLOAD) {
        http_.end(false);
    }
    job_ = SetupJob::NONE;
    stopstore::abort();
    uint32_t stored = stopstore::storedCount();
    setupjobs::State* jobs = setupjobs::lock();
    jobs->stops = setupjobs::JobState::FAILED;
    jobs->stops_count = stored;
    setupjobs::unlock();
}

// SL's full stop list: the first one, or a newer one when the page asks for a
// refresh. It is collected in memory as it arrives (never as SL's JSON, only
// the small records), and written to flash once all of it is there.
void NetworkManager::startStopListDownload() {
    if (!sta_connected_) {
        failStopList("no internet (test Wi-Fi first)");
        return;
    }

    bool ask_gzip = wantGzip();
    bool begun = http_.begin(kStopListUrl, ask_gzip);
    recordNewConnection();
    if (!begun) {
        failStopList("connect or HTTP status");
        return;
    }
    stops_packed_ = http_.replyIsGzip();
    if (stops_packed_ && !ask_gzip) {
        http_.end(false);
        failStopList("compressed without asking");
        return;
    }

    if (!stopstore::begin()) {
        http_.end(false);
        failStopList("no memory");
        return;
    }
    job_ = SetupJob::STOP_LIST_DOWNLOAD;
    stops_parser_.reset();
    if (stops_packed_) {
        gzip_.begin(&inflater_, feedStopParser, this);
    }
    ESP_LOGI(TAG, "Downloading the stop list%s", stops_packed_ ? " (gzip)" : "");
}

void NetworkManager::continueStopListDownload() {
    const int64_t deadline = esp_timer_get_time() + kDownloadBudgetUs;

    while (esp_timer_get_time() < deadline) {
        int read = http_.read(read_buffer_, sizeof(read_buffer_));
        if (read < 0) {
            failStopList("read");
            return;
        }
        if (read == 0) {
            http_.end(true);
            job_ = SetupJob::NONE;      // the download is over, whatever comes of it
            if (stops_packed_ && !gzip_.finish()) {
                turnGzipOff(eventlog::GzipOffReason::CHECK_FAILED, http_.received());
                failStopList("compressed data didn't check out");
                return;
            }
            // All of it arrived. Only now does the stored list go.
            if (stopstore::collectedCount() < kMinStops) {
                failStopList("too few stops to be SL's list");
                return;
            }
            if (!stopstore::startWrite()) {
                failStopList("flash");
                return;
            }
            job_ = SetupJob::STOP_LIST_WRITE;
            setupjobs::State* jobs = setupjobs::lock();
            jobs->stops_percent = 95;
            setupjobs::unlock();
            return;
        }

        bool ok = stops_packed_
            ? gzip_.feed(reinterpret_cast<const uint8_t*>(read_buffer_), static_cast<size_t>(read))
            : stops_parser_.feed(read_buffer_, static_cast<size_t>(read), storeStop, this);
        if (!ok) {
            if (stops_packed_ && gzip_.outputAccepted()) {
                turnGzipOff(eventlog::GzipOffReason::UNPACK_FAILED, http_.received());
            }
            failStopList("bad data");
            return;
        }
    }

    uint32_t percent = stopstore::collectedCount() * 90 / kExpectedStops;
    setupjobs::State* jobs = setupjobs::lock();
    jobs->stops_percent = static_cast<uint8_t>(percent > 90 ? 90 : percent);
    setupjobs::unlock();
}

// One flash sector each loop, so the page and DNS are served in between.
void NetworkManager::continueStopListWrite() {
    uint32_t count = 0;
    switch (stopstore::writeNext(&count)) {
        case stopstore::WriteStep::MORE:
            return;

        case stopstore::WriteStep::DONE: {
            job_ = SetupJob::NONE;
            setupjobs::State* jobs = setupjobs::lock();
            jobs->stops = setupjobs::JobState::DONE;
            jobs->stops_percent = 100;
            jobs->stops_count = count;
            setupjobs::unlock();
            return;
        }

        case stopstore::WriteStep::FAILED:
            failStopList("flash");
            return;
    }
}

// "Direction 1: towards X": the next departure each way at the chosen stop,
// so the page can name the directions. Blocks for one fetch (TLS).
void NetworkManager::runDeparturePreview(uint32_t site_id) {
    setupjobs::DirectionPreview directions[2] = {};
    bool ok = sta_connected_ && site_id != 0;

    if (ok) {
        snprintf(api_url_, sizeof(api_url_),
                 "https://transport.integration.sl.se/v1/sites/%lu/departures?forecast=500",
                 static_cast<unsigned long>(site_id));

        departure_parser_.reset(TransportMode::UNKNOWN);
        ok = apiFetch(api_url_, &departure_parser_);
        const Departures& departures = departure_parser_.result();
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
    if (!jobs->preview_requested) {     // another stop was picked meanwhile: still running
        jobs->preview = ok ? setupjobs::JobState::DONE : setupjobs::JobState::FAILED;
    }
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
    stopSetup();
    http_.close();
    wifi_interface_.stop();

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
