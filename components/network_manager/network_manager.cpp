#include "network_manager.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_heap_caps.h"
#include "esp_ota_ops.h"
#include "esp_tls_errors.h"
#include "setup_portal.h"
#include "utils.h"
#include "event_log.h"
#include "log_text.h"
#include "connection_policy.h"
#include "connection_machine.h"
#include "countdown.h"
#include "settings_storage.h"
#include <strings.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "network manager";

static bool reached(TickType_t now, TickType_t at) {
    return static_cast<int32_t>(now - at) >= 0;
}

static uint32_t elapsedMs(TickType_t now, TickType_t since) {
    return static_cast<uint32_t>(now - since) * portTICK_PERIOD_MS;
}

static uint32_t nowMs(TickType_t now) {
    return static_cast<uint32_t>(now) * portTICK_PERIOD_MS;
}

NetworkManager::NetworkManager(Queues* queues)
    : system_in_queue_(queues->system_in_queue),
      network_in_queue_(queues->network_in_queue),
      network_state_box_(queues->network_state_box),
      mode_request_box_(queues->mode_request_box),
      wifi_interface_(queues->network_in_queue) {
}

void NetworkManager::setMode(NetworkMode mode) {
    if (network_state_.mode == mode) {
        return;
    }
    network_state_.mode = mode;
    ESP_LOGI(TAG, "Mode -> %d", static_cast<int>(mode));
}

void NetworkManager::setLinkUp(bool up) {
    if (network_state_.link_up == up) {
        return;
    }
    network_state_.link_up = up;
    ESP_LOGI(TAG, "Link -> %s", up ? "up" : "down");
}

void NetworkManager::setProblem(uint8_t code) {
    if (network_state_.problem_code == code) {
        return;
    }

    network_state_.problem_code = code;
    ESP_LOGI(TAG, "Problem -> %u", code);

    // The setup page explains the last setup-related failure.
    if (policy::areaForCode(code) == policy::ProblemArea::SETUP_NEEDED) {
        saveStateValue(kStateKeySetupFailure, code);
        setup_failure_saved_ = true;
    }
}

// Departures arrive, so the Wi-Fi settings and the stop work: the setup page
// has nothing left to explain. Repeated restarts (53) are SystemManager's.
void NetworkManager::clearSetupFailure() {
    if (!setup_failure_saved_) {
        return;
    }
    setup_failure_saved_ = false;
    uint32_t code = 0;
    if (loadStateValue(kStateKeySetupFailure, &code) && code != 0 && code != policy::kCodeRepeatedRestarts) {
        saveStateValue(kStateKeySetupFailure, 0);
    }
}

// The state goes in a one-slot mailbox: SystemManager always finds the
// latest one, and it can't be full.
void NetworkManager::sendNetworkState() {
    network_state_.mode_id = mode_id_;
    xQueueOverwrite(network_state_box_, &network_state_);
}

// SystemManager's latest mode request, if there is a new one.
void NetworkManager::checkModeRequest() {
    static ModeRequest request;     // network task only; static to spare the stack
    if (xQueueReceive(mode_request_box_, &request, 0) != pdTRUE) {
        return;
    }
    mode_id_ = request.id;

    if (request.mode == NetworkMode::SETUP) {
        ESP_LOGI(TAG, "Request - setup mode");
        applied_settings_ = request.settings;
        startSetup();
    }
    else {
        ESP_LOGI(TAG, "Request - normal mode");
        startNormal(request.settings);
    }
    memset(static_cast<void*>(&request), 0, sizeof(request));
}

bool NetworkManager::buildApiUrl() {
    const char* transport_filter = toTransportModeApiString(applied_settings_.site.transport_filter);
    const char* transport_filter_log = transport_filter[0] != '\0' ? transport_filter : "ANY";

    ESP_LOGI(
        TAG,
        "Fetch config - site_id: %lu, transport: %s",
        static_cast<unsigned long>(applied_settings_.site.site_id),
        transport_filter_log
    );

    // SL filters by transport when the settings name one.
    int written = snprintf(
        api_url_,
        sizeof(api_url_),
        "https://transport.integration.sl.se/v1/sites/%lu/departures?forecast=500%s%s",
        static_cast<unsigned long>(applied_settings_.site.site_id),
        transport_filter[0] != '\0' ? "&transport=" : "",
        transport_filter
    );

    return written > 0 && written < static_cast<int>(sizeof(api_url_));
}

// Wi-Fi init runs in the network task and is retried until it works, so a
// failed init can never leave the box without a task to recover it.
bool NetworkManager::ensureWifi(TickType_t now) {
    if (wifi_ready_) {
        return true;
    }
    if (!reached(now, next_wifi_init_)) {
        return false;
    }

    esp_err_t err = wifi_interface_.init();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Wi-Fi init failed: %s, retrying", esp_err_to_name(err));
        next_wifi_init_ = now + pdMS_TO_TICKS(kWifiInitRetryMs_);
        if (mode_ == Mode::NORMAL) {
            setProblem(policy::kCodeWifiFailed);
            sendNetworkState();
        }
        return false;
    }

    wifi_ready_ = true;
    if (mode_ == Mode::NORMAL) {
        startConnection(now);
    }
    else if (mode_ == Mode::SETUP) {
        // Re-run setup start now that Wi-Fi works.
        mode_ = Mode::NONE;
        startSetup();
    }
    return true;
}

void NetworkManager::startNormal(const DeviceSettings& settings) {
    stopSetup();
    mode_ = Mode::NORMAL;
    applied_settings_ = settings;

    fetch_now_ = false;
    api_failures_ = 0;
    stop_rejections_ = 0;
    normal_since_ = xTaskGetTickCount();
    problem_shown_ = false;
    rejoin_timer_.reached();

    // "Ever connected" is a hash of the Wi-Fi settings. No value at all is an
    // upgraded box that worked before, which counts as connected (no false `!`).
    settings_hash_ = policy::settingsHash(settings.wifi.ssid, settings.wifi.password);
    uint32_t saved_hash = 0;
    ever_connected_ = !loadStateValue(kStateKeyEverConnected, &saved_hash) || saved_hash == settings_hash_;

    network_state_.departures = {};
    network_state_.has_fetched = false;
    network_state_.last_fetch_ok_tick = 0;
    network_state_.sl_time_s = 0;
    network_state_.consecutive_ok = 0;
    network_state_.empty_replies = 0;
    setProblem(0);

    if (!buildApiUrl()) {
        ESP_LOGW(TAG, "Failed to build API URL from settings");
    }

    http_.close();
    next_fetch_ = xTaskGetTickCount();

    setMode(NetworkMode::NORMAL);
    setLinkUp(false);
    sendNetworkState();

    if (wifi_ready_) {
        startConnection(xTaskGetTickCount());
    }
}

// A full Wi-Fi start with the applied settings. Drops the driver counted
// before now (the setup page's Wi-Fi tests) are not this connection's.
void NetworkManager::startConnection(TickType_t now) {
    last_drops_ = wifi_interface_.linkStatus().drops;
    runWifiAction(connection_.start(nowMs(now), ever_connected_, last_drops_), now);
    publishConnection(now);
}

// Leaving normal mode: no connection is kept and nothing is fetched. The
// station itself goes when the next mode sets up Wi-Fi its own way.
void NetworkManager::stopNormal() {
    connection_ = policy::ConnectionMachine {};
    fetch_now_ = false;
    api_failures_ = 0;
    http_.close();
}

void NetworkManager::tickNormal(TickType_t now) {
    processConnection(now);
    rejoinIfUnreached(now);
    fetchDepartures(now);
}

// Wi-Fi looks fine but SL has not answered for minutes: leave the router and
// join again. That also picks the strongest access point anew.
void NetworkManager::rejoinIfUnreached(TickType_t now) {
    if (!connection_.linkUp() || !rejoin_timer_.due(nowMs(now))) {
        return;
    }
    eventlog::WifiRejoinPayload payload {};
    payload.unreached_s = rejoin_timer_.unreachedMs(nowMs(now)) / 1000;
    ESP_LOGI(TAG, "SL not reached for %lu s, joining Wi-Fi again", static_cast<unsigned long>(payload.unreached_s));
    eventLogRecordPayload(eventlog::RecordType::WIFI_REJOIN, payload);

    // A link that went away by itself starts the count again; this one doesn't.
    policy::RejoinTimer timer = rejoin_timer_;
    http_.close();
    runWifiAction(connection_.rejoin(nowMs(now)), now);
    publishConnection(now);
    rejoin_timer_ = timer;
    rejoin_timer_.rejoined(nowMs(now));
}

// Carries out what the connection machine asks for. A synchronous error is
// reported back as a failed attempt; it never parks the box.
void NetworkManager::runWifiAction(policy::WifiAction action, TickType_t now) {
    using policy::WifiAction;
    esp_err_t err = ESP_OK;

    switch (action) {
        case WifiAction::NONE:
            return;

        case WifiAction::RESTART:
            ESP_LOGI(TAG, "Wi-Fi start (failures so far: %lu)",
                     static_cast<unsigned long>(connection_.failures()));
            err = wifi_interface_.stop();
            if (err == ESP_OK) err = wifi_interface_.setStaMode();
            if (err == ESP_OK) err = wifi_interface_.setStaConfig(applied_settings_.wifi);
            if (err == ESP_OK) err = wifi_interface_.start();
            if (err == ESP_OK) err = wifi_interface_.connect();
            break;

        case WifiAction::CONNECT:
            ESP_LOGI(TAG, "Wi-Fi attempt %lu", static_cast<unsigned long>(connection_.failures() + 1));
            err = wifi_interface_.connect();
            break;

        case WifiAction::DISCONNECT:
            err = wifi_interface_.disconnect();
            break;
    }

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Wi-Fi action %d failed: %s", static_cast<int>(action), esp_err_to_name(err));
        connection_.onActionFailed(action, nowMs(now));
    }
}

// Publishes connection changes: link up (save "ever connected", fetch now)
// or the Wi-Fi problem while it's down.
void NetworkManager::publishConnection(TickType_t now) {
    if (connection_.takeLinkCameUp()) {
        uint32_t saved_hash = 0;
        if (!loadStateValue(kStateKeyEverConnected, &saved_hash) || saved_hash != settings_hash_) {
            saveStateValue(kStateKeyEverConnected, settings_hash_);
        }
        // Wi-Fi works, so Wi-Fi and Wi-Fi settings problems are over.
        if (policy::areaForCode(network_state_.problem_code) == policy::ProblemArea::WIFI ||
            network_state_.problem_code == policy::kCodePasswordRejected ||
            network_state_.problem_code == policy::kCodeNetworkNeverFound) {
            setProblem(0);
        }
        fetch_now_ = true;
        failing_since_ = now;       // a new link: failures before it don't slow down the tries
        setLinkUp(true);
        sendNetworkState();
        connection_.takeChanged();
        return;
    }

    if (!connection_.takeChanged()) {
        return;
    }

    if (!connection_.linkUp()) {
        ESP_LOGI(TAG, "Wi-Fi down: failures %lu, reason %u",
                 static_cast<unsigned long>(connection_.failures()), connection_.lastReason());
        // The kept connection to SL is gone with the link.
        http_.close();
        // Lowest layer wins: while Wi-Fi is down, SL problems aren't shown.
        uint8_t code = connection_.problemCode(nowMs(now));
        if (code != 0) {
            setProblem(code);
        }
        if (network_state_.link_up) {
            rejoin_timer_.reached();    // the link itself was lost: a new one is on its way
        }
        setLinkUp(false);
    }
    sendNetworkState();
}

// Wi-Fi events matter in setup (the setup network, phones, the scan, the
// Wi-Fi test). In normal mode an event only woke the task: the connection is
// followed by reading the link each loop (tickNormal()).
void NetworkManager::handleWifiEvent(WifiLinkEvent event, uint8_t reason, TickType_t now) {
    if (mode_ == Mode::SETUP) {
        handleSetupWifiEvent(event, reason, now);
    }
}

// Runs every loop: shows the connection machine the link as it is now and
// carries out what it asks for.
void NetworkManager::processConnection(TickType_t now) {
    LinkStatus status = wifi_interface_.linkStatus();
    policy::Link link;
    link.joined = status.associated;
    link.has_ip = status.has_ip;
    link.drops = status.drops;
    link.drop_reason = status.drop_reason;

    bool was_up = connection_.linkUp();
    bool driver_said_so = status.drops != last_drops_;
    last_drops_ = status.drops;
    policy::WifiAction action = connection_.tick(nowMs(now), link);
    if (was_up && !connection_.linkUp() && !driver_said_so) {
        // Lost without a word from the driver (which logs its own
        // disconnects): the log gets its line here.
        ESP_LOGW(TAG, "Link check: associated %d, up %d, IP %d",
                 status.associated, status.interface_up, status.has_ip);
        eventlog::WifiDisconnectPayload payload {};
        payload.rssi = status.rssi;
        eventLogRecordPayload(eventlog::RecordType::WIFI_DISCONNECT, payload);
    }
    runWifiAction(action, now);
    publishConnection(now);
}

void NetworkManager::init() {
    if (task_network_manager_ != nullptr) {
        return;
    }
    setupjobs::init();

    // The task is created first; Wi-Fi init happens (and is retried) inside it.
    xTaskCreatePinnedToCore(       // Network Task
        networkTask,               // Function to implement the task
        "networkTask",             // Name of the task
        8192,                      // Stack size in words
        this,                      // Task input parameter
        1,                         // Priority of the task
        &task_network_manager_,    // Task handle.
        kTaskCore_                 // Core where the task should run
    );
}

void NetworkManager::fetchDepartures(TickType_t now) {
    bool fetch_due = connection_.linkUp() && (fetch_now_ || reached(now, next_fetch_));

    if (!fetch_due) {
        return;
    }

    fetch_now_ = false;
    next_fetch_ = now + pdMS_TO_TICKS(kApiTiming_);

    departure_parser_.reset(applied_settings_.site.transport_filter);
    bool fetch_ok = apiFetch(api_url_, &departure_parser_);

    // An empty list isn't always true (SL sometimes sends one between two
    // full ones), and Z z must only show when there are no trains to come.
    if (fetch_ok && countdown::isEmpty(departure_parser_.result())) {
        uint8_t& empties = network_state_.empty_replies;
        switch (countdown::judgeEmptyReply(network_state_.departures, network_state_.sl_time_s,
                                           network_state_.has_fetched, empties, reply_time_s_)) {
            case countdown::EmptyReply::ASK_AGAIN:
                empties++;
                ESP_LOGI(TAG, "Empty list just after start (%u), asking again", empties);
                next_fetch_ = xTaskGetTickCount() + pdMS_TO_TICKS(countdown::kEmptyRetryMs);
                return;
            case countdown::EmptyReply::FAILED:
                // The display needs the count too: it goes to Z z by itself
                // when the last good reply gets too old (screen_policy.cpp).
                if (empties < 0xFF) {
                    empties++;
                }
                network_state_.last_empty_tick = reply_tick_;
                fetch_ok = failFetch(eventlog::FetchError::EMPTY_LIST, 200, ESP_OK, http_.received());
                break;
            case countdown::EmptyReply::ACCEPT:
                // The empty ones before it were right after all: they count
                // as good replies, so a `?` clears now.
                if (network_state_.has_fetched && empties + 1 >= countdown::kEmptyRepliesBelieved) {
                    network_state_.consecutive_ok = empties;
                }
                break;
        }
    }

    if (fetch_ok) {
        const Departures& latest_departures = departure_parser_.result();
        if (api_failures_ > 0 && fail_run_recorded_) {
            eventlog::FetchRecoveredPayload payload { api_failures_ };
            eventLogRecordPayload(eventlog::RecordType::FETCH_RECOVERED, payload);
        }
        api_failures_ = 0;
        stop_rejections_ = 0;
        rejoin_timer_.reached();
        // The same limit as the display's: after it a problem shows until
        // enough good fetches have come in a row.
        TickType_t fresh_since = network_state_.has_fetched ? network_state_.last_fetch_ok_tick : normal_since_;
        if (elapsedMs(xTaskGetTickCount(), fresh_since) >= kFreshDataMs) {
            problem_shown_ = true;
        }
        network_state_.departures = latest_departures;
        network_state_.has_fetched = true;
        network_state_.last_fetch_ok_tick = reply_tick_;
        network_state_.sl_time_s = reply_time_s_;
        network_state_.empty_replies = 0;
        if (network_state_.consecutive_ok < 0xFF) {
            network_state_.consecutive_ok++;
        }
        if (network_state_.consecutive_ok >= kRecoveryFetches) {
            problem_shown_ = false;
        }
        else if (problem_shown_) {
            next_fetch_ = xTaskGetTickCount() + pdMS_TO_TICKS(kConfirmMs_);
        }
        if (policy::areaForCode(network_state_.problem_code) != policy::ProblemArea::WIFI) {
            setProblem(0);
        }
        clearSetupFailure();

        // The new firmware works end to end: cancel a pending rollback.
        if (!app_marked_valid_) {
            app_marked_valid_ = true;
            esp_ota_mark_app_valid_cancel_rollback();
        }

        sendNetworkState();
        return;
    }

    if (api_failures_ < 0xFF) {
        api_failures_++;
    }
    TickType_t failed_at = xTaskGetTickCount();
    if (api_failures_ == 1) {
        fail_run_recorded_ = false;
        failing_since_ = failed_at;
    }
    // The next try comes sooner than the normal pace at first, later slower.
    next_fetch_ = failed_at + pdMS_TO_TICKS(
        policy::fetchRetryDelayMs(api_failures_, elapsedMs(failed_at, failing_since_)));
    if (last_fetch_fail_.http_status != 0) {
        rejoin_timer_.reached();
    }
    else {
        rejoin_timer_.notReached(nowMs(failed_at));
    }
    network_state_.consecutive_ok = 0;
    last_fetch_fail_.failures = api_failures_;
    last_fetch_fail_.free_internal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    if (policy::isSingleRefusal(last_fetch_fail_)) {
        eventlog::FetchRefusedPayload payload { last_fetch_fail_.free_internal };
        eventLogRecordPayload(eventlog::RecordType::FETCH_REFUSED, payload);
    }
    else if (policy::fetchFailIsNew(last_recorded_fail_, last_fetch_fail_, fail_run_recorded_)) {
        eventLogRecordPayload(eventlog::RecordType::FETCH_FAIL, last_fetch_fail_);
        last_recorded_fail_ = last_fetch_fail_;
        fail_run_recorded_ = true;
    }

    auto error = static_cast<eventlog::FetchError>(last_fetch_fail_.error);
    bool dns_failed = last_fetch_fail_.esp_err == ESP_ERR_ESP_TLS_CANNOT_RESOLVE_HOSTNAME;
    bool timed_out = last_fetch_fail_.esp_err == ESP_ERR_HTTP_EAGAIN;
    uint8_t code = policy::fetchProblemCode(error, last_fetch_fail_.http_status, dns_failed, timed_out);

    if (error == eventlog::FetchError::HTTP_STATUS &&
        policy::isStopRejectedStatus(last_fetch_fail_.http_status)) {
        if (stop_rejections_ < 0xFF) {
            stop_rejections_++;
        }
    }
    else {
        stop_rejections_ = 0;
    }
    if (stop_rejections_ >= policy::kStopRejectedCount && !network_state_.has_fetched) {
        code = policy::kCodeStopNotFound;
    }

    // Failures are published at once; the display decides from the data age.
    setProblem(code);
    sendNetworkState();
}

void NetworkManager::recordHealth(TickType_t now) {
    if (health_recorded_ && elapsedMs(now, prev_health_) < kHealthInterval_) {
        return;
    }
    health_recorded_ = true;
    prev_health_ = now;
    eventLogRecordHealth(wifi_interface_.linkStatus().rssi);
}

void NetworkManager::networkTask(void* pvParameters) {
    auto* self = static_cast<NetworkManager*>(pvParameters);
    NetworkCommand command {};

    // A hung loop restarts the device (task watchdog, 30 s, sdkconfig).
    // Long calls show progress: every HTTP event and read resets it (HttpFetch).
    esp_task_wdt_add(nullptr);

    while(true) {
        esp_task_wdt_reset();
        // In setup the DNS server needs quick turns; a stop list on its way
        // (which works in short pieces) waits one tick, so the idle task
        // still runs and the watchdog stays fed.
        TickType_t wait_ticks = pdMS_TO_TICKS(
            self->setup_server_ != nullptr ? self->kSetupPortalPollInterval_ : self->kUpdateInterval_
        );
        if (self->job_ == SetupJob::STOP_LIST_DOWNLOAD || self->job_ == SetupJob::STOP_LIST_WRITE) {
            wait_ticks = 1;
        }

        if (xQueueReceive(self->network_in_queue_, &command, wait_ticks)) {
            TickType_t now = xTaskGetTickCount();
            switch (command.type) {
                case NetworkCommandType::WIFI_LINK_EVENT:
                    ESP_LOGI(TAG, "Command - WIFI_LINK_EVENT: %d (reason %u)",
                             static_cast<int>(command.wifi_link_event), command.wifi_reason);
                    self->handleWifiEvent(command.wifi_link_event, command.wifi_reason, now);
                    break;

                case NetworkCommandType::MODE_REQUEST:
                    // Only a wake-up: the request itself is read below.
                    break;

                case NetworkCommandType::SAVE_RESULT:
                    self->handleSaveResult(command.request_id, command.ok);
                    break;

                case NetworkCommandType::FACTORY_RESET:
                    ESP_LOGI(TAG, "Command - FACTORY_RESET");
                    if (self->mode_ == Mode::SETUP) {
                        self->factoryReset();
                    }
                    break;
            }
        }

        self->checkModeRequest();
        pollSetupPortal();
        TickType_t now = xTaskGetTickCount();
        if (self->ensureWifi(now)) {
            switch (self->mode_) {
                case Mode::NORMAL: self->tickNormal(now); break;
                case Mode::SETUP:  self->tickSetup(now);  break;
                case Mode::NONE:   break;
            }
        }
        self->recordHealth(now);
        eventLogFlush();
    }
}

bool NetworkManager::failFetch(eventlog::FetchError error, int http_status, esp_err_t err, uint32_t body_size) {
    last_fetch_fail_ = {};
    last_fetch_fail_.error = static_cast<uint8_t>(error);
    last_fetch_fail_.http_status = static_cast<uint16_t>(http_status < 0 ? 0 : http_status);
    last_fetch_fail_.esp_err = err;
    last_fetch_fail_.body_size = body_size;
    ESP_LOGW(TAG, "Fetch failed: %s (HTTP %d, %s)", eventlog::fetchErrorName(last_fetch_fail_.error),
             http_status, esp_err_to_name(err));
    return false;
}

// Compressed replies need the unpacker's memory (about 43 KB of PSRAM, taken
// once). Without it, or after a reply that didn't unpack, SL is asked for
// plain replies instead.
bool NetworkManager::wantGzip() {
    if (!gzip_enabled_) {
        return false;
    }
    if (!inflater_.init()) {
        turnGzipOff(eventlog::GzipOffReason::NO_MEMORY, 0);
        return false;
    }
    return true;
}

void NetworkManager::turnGzipOff(eventlog::GzipOffReason reason, uint32_t body_size) {
    if (!gzip_enabled_) {
        return;
    }
    gzip_enabled_ = false;
    ESP_LOGW(TAG, "Compressed replies off until restart (reason %d)", static_cast<int>(reason));
    eventlog::GzipOffPayload payload {};
    payload.reason = static_cast<uint8_t>(reason);
    payload.body_size = body_size;
    eventLogRecordPayload(eventlog::RecordType::GZIP_OFF, payload);
}

// A new connection is worth a log line: how long SL keeps one open isn't
// known. If SL closed every connection the log would fill up, so the same
// cause is noted at most every 10 minutes, with a count of the ones between.
void NetworkManager::recordNewConnection() {
    if (!http_.openedConnection()) {
        return;
    }
    TickType_t now = xTaskGetTickCount();
    ESP_LOGI(TAG, "New connection to SL in %lu ms (cause %d; old one: %lu requests, opened %lu s ago)",
             static_cast<unsigned long>(http_.connectMs()), static_cast<int>(http_.openCause()),
             static_cast<unsigned long>(http_.previousRequests()),
             static_cast<unsigned long>(http_.previousLifetimeS()));

    if (connection_recorded_ && http_.openCause() == last_connection_cause_ &&
        elapsedMs(now, last_connection_record_) < kConnectionRecordMs_) {
        if (connections_unrecorded_ < 0xFFFF) {
            connections_unrecorded_++;
        }
        return;
    }

    eventlog::SlConnectionPayload payload {};
    payload.cause = static_cast<uint8_t>(http_.openCause());
    uint32_t connect_tenths = (http_.connectMs() + 50) / 100;
    payload.connect_tenths = static_cast<uint8_t>(connect_tenths > 0xFF ? 0xFF : connect_tenths);
    payload.unrecorded = connections_unrecorded_;
    payload.previous_requests = http_.previousRequests();
    payload.previous_lifetime_s = http_.previousLifetimeS();
    payload.free_internal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    eventLogRecordPayload(eventlog::RecordType::SL_CONNECTION, payload);

    connection_recorded_ = true;
    last_connection_cause_ = http_.openCause();
    last_connection_record_ = now;
    connections_unrecorded_ = 0;
}

static bool feedDepartureParser(const uint8_t* data, size_t length, void* context) {
    return static_cast<sl::DepartureParser*>(context)->feed(reinterpret_cast<const char*>(data), length);
}

// One fetch on the kept connection. The reply is handed to the parser piece
// by piece as it arrives (unpacked first if SL sent it compressed), so it is
// never held in memory.
bool NetworkManager::apiFetch(const char* url, sl::DepartureParser* parser) {
    using eventlog::FetchError;

    ESP_LOGD(TAG, "Fetching API");
    TickType_t started = xTaskGetTickCount();

    bool ask_gzip = wantGzip();
    bool begun = http_.begin(url, ask_gzip);
    recordNewConnection();
    if (!begun) {
        return failFetch(http_.error(), http_.httpStatus(), http_.espError(), 0);
    }

    int status = http_.httpStatus();

    // SL's clock (the Date header) anchors the log's times and is what the
    // departures are counted down against. A reply without one is no use.
    if (http_.serverTime() == 0) {
        http_.end(false);
        return failFetch(FetchError::HEADERS, status, ESP_OK, 0);
    }
    reply_time_s_ = http_.serverTime();
    reply_tick_ = xTaskGetTickCount();
    eventLogSetWallClock(reply_time_s_);
    parser->setReplyTime(reply_time_s_);

    bool packed = http_.replyIsGzip();
    if (packed && !ask_gzip) {
        // Compressed although not asked for: there is nothing to unpack it with.
        http_.end(false);
        return failFetch(FetchError::BAD_GZIP, status, ESP_OK, 0);
    }
    if (packed) {
        gzip_.begin(&inflater_, feedDepartureParser, parser);
    }

    while (true) {
        if (elapsedMs(xTaskGetTickCount(), started) > kFetchDeadlineMs_) {
            http_.end(false);
            return failFetch(FetchError::TIMEOUT, status, ESP_ERR_TIMEOUT, http_.received());
        }

        int read = http_.read(read_buffer_, sizeof(read_buffer_));
        if (read < 0) {
            http_.end(false);
            return failFetch(http_.error(), status, http_.espError(), http_.received());
        }
        if (read == 0) {
            break;
        }
        if (http_.received() > kMaxBodySize_) {
            http_.end(false);
            return failFetch(FetchError::TOO_LARGE, status, ESP_OK, http_.received());
        }

        bool ok = packed
            ? gzip_.feed(reinterpret_cast<const uint8_t*>(read_buffer_), static_cast<size_t>(read))
            : parser->feed(read_buffer_, static_cast<size_t>(read));
        if (!ok) {
            http_.end(false);
            if (packed && gzip_.outputAccepted()) {
                turnGzipOff(eventlog::GzipOffReason::UNPACK_FAILED, http_.received());
                return failFetch(FetchError::BAD_GZIP, status, ESP_OK, http_.received());
            }
            if (packed && ++gzip_bad_data_ >= 2) {
                turnGzipOff(eventlog::GzipOffReason::BAD_DATA, http_.received());
            }
            return failFetch(FetchError::BAD_JSON, status, ESP_OK, http_.received());
        }
    }

    // The whole reply was read, so the connection stays open for the next fetch.
    http_.end(true);

    if (http_.received() == 0) {
        return failFetch(FetchError::EMPTY, status, ESP_OK, 0);
    }
    if (packed && !gzip_.finish()) {
        turnGzipOff(eventlog::GzipOffReason::CHECK_FAILED, http_.received());
        return failFetch(FetchError::BAD_GZIP, status, ESP_OK, http_.received());
    }

    // The whole reply arrived but the departures list never ended (or never
    // started): not SL's format.
    if (!parser->complete()) {
        if (packed && ++gzip_bad_data_ >= 2) {
            turnGzipOff(eventlog::GzipOffReason::BAD_DATA, http_.received());
        }
        return failFetch(FetchError::BAD_JSON, status, ESP_OK, http_.received());
    }

    gzip_bad_data_ = 0;
    ESP_LOGD(TAG, "Departures in the reply: %u (%lu bytes%s)", parser->listed(),
             static_cast<unsigned long>(http_.received()), packed ? ", gzip" : "");
    return true;
}
