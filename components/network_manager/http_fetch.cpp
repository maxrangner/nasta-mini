#include "http_fetch.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "log_text.h"

static const char* TAG = "http fetch";
static constexpr int kTimeoutMs = 5000;         // per write or read
// Opening a connection gets longer: over a weak signal a handshake can stall
// for many seconds and still work. The limit is for each step (TCP, then each
// wait in the TLS handshake), so two of them must fit in the task watchdog's
// 30 s. lwIP sends its fourth try to connect after 10.5 s.
static constexpr int kConnectTimeoutMs = 12000;
static constexpr int64_t kMaxDrainBytes = 4096; // an error reply this small is read so the connection can stay
static constexpr int64_t kMaxDrainUs = 2 * 1000 * 1000;

// esp_http_client hands errors back as negative lengths.
static esp_err_t errorFromLength(int64_t length) {
    return length == ESP_FAIL ? ESP_FAIL : static_cast<esp_err_t>(-length);
}

// Called when TCP is connected and TLS starts: progress for the task watchdog.
esp_err_t HttpFetch::attachCertificates(void* config) {
    esp_task_wdt_reset();
    return esp_crt_bundle_attach(config);
}

// Headers of the reply. Every event is also progress for the task watchdog,
// so a slow connect isn't taken for a hung task.
esp_err_t HttpFetch::onEvent(esp_http_client_event_t* event) {
    esp_task_wdt_reset();
    auto* self = static_cast<HttpFetch*>(event->user_data);

    if (event->event_id == HTTP_EVENT_ON_CONNECTED) {
        self->opened_ = true;
        self->connected_at_us_ = esp_timer_get_time();
        self->connect_ms_ = static_cast<uint32_t>((self->connected_at_us_ - self->connect_started_us_) / 1000);
        self->requests_ = 0;
        esp_http_client_set_timeout_ms(event->client, kTimeoutMs);
        return ESP_OK;
    }
    if (event->event_id != HTTP_EVENT_ON_HEADER || event->header_key == nullptr || event->header_value == nullptr) {
        return ESP_OK;
    }

    if (strcasecmp(event->header_key, "Date") == 0) {
        uint32_t epoch_s = 0;
        if (eventlog::parseHttpDate(event->header_value, &epoch_s)) {
            self->date_s_ = epoch_s;
        }
    } else if (strcasecmp(event->header_key, "Age") == 0) {
        // Seconds the reply waited in a cache on the way.
        long age = strtol(event->header_value, nullptr, 10);
        self->age_s_ = age > 0 ? static_cast<uint32_t>(age) : 0;
    } else if (strcasecmp(event->header_key, "Content-Encoding") == 0) {
        self->gzip_ = strcasecmp(event->header_value, "gzip") == 0;
    } else if (strcasecmp(event->header_key, "Connection") == 0) {
        self->server_closes_ = strcasecmp(event->header_value, "close") == 0;
    }
    return ESP_OK;
}

bool HttpFetch::fail(eventlog::FetchError error, int http_status, esp_err_t err) {
    error_ = error;
    http_status_ = http_status < 0 ? 0 : http_status;
    esp_err_ = err;
    last_failed_ = true;
    return false;
}

void HttpFetch::close() {
    if (client_ != nullptr) {
        esp_http_client_close(client_);
        // Body bytes that came with the headers and were never read would
        // otherwise be handed out as the start of the next reply.
        esp_http_client_clear_response_buffer(client_);
    }
    connected_ = false;
}

// On an open connection esp_http_client_open() only sends the request.
bool HttpFetch::sendAndReadHeaders(bool* connect_failed) {
    *connect_failed = false;
    gzip_ = false;
    server_closes_ = false;
    content_length_ = 0;
    date_s_ = 0;
    age_s_ = 0;
    esp_task_wdt_reset();   // a new connection can take many seconds (DNS, TCP, TLS)
    connect_started_us_ = esp_timer_get_time();
    esp_http_client_set_timeout_ms(client_, connected_ ? kTimeoutMs : kConnectTimeoutMs);
    esp_err_t err = esp_http_client_open(client_, 0);
    if (err != ESP_OK) {
        // The TLS layer's last error tells DNS, TCP and TLS failures apart.
        int tls_code = 0;
        int tls_flags = 0;
        esp_err_t tls_err = esp_http_client_get_and_clear_last_tls_error(client_, &tls_code, &tls_flags);
        esp_err_ = tls_err != ESP_OK ? tls_err : err;
        *connect_failed = true;
        return false;
    }
    int64_t length = esp_http_client_fetch_headers(client_);
    if (length < 0) {
        esp_err_ = errorFromLength(length);
        return false;
    }
    content_length_ = length;
    return true;
}

bool HttpFetch::begin(const char* url, bool accept_gzip) {
    error_ = eventlog::FetchError::NONE;
    http_status_ = 0;
    esp_err_ = ESP_OK;
    received_ = 0;
    opened_ = false;

    bool had_connection = connected_;
    bool previous_failed = last_failed_;
    uint32_t requests_before = requests_;
    int64_t connected_before_us = connected_at_us_;
    last_failed_ = false;

    if (client_ == nullptr) {
        esp_http_client_config_t config {};
        config.url = url;
        config.method = HTTP_METHOD_GET;
        config.timeout_ms = kTimeoutMs;
        config.crt_bundle_attach = attachCertificates;
        config.event_handler = onEvent;
        config.user_data = this;
        config.keep_alive_enable = true;
        client_ = esp_http_client_init(&config);
        if (client_ == nullptr) {
            return fail(eventlog::FetchError::CLIENT_INIT, 0, ESP_FAIL);
        }
    } else if (esp_http_client_set_url(client_, url) != ESP_OK) {
        close();
        return fail(eventlog::FetchError::CLIENT_INIT, 0, ESP_FAIL);
    }

    if (accept_gzip) {
        esp_http_client_set_header(client_, "Accept-Encoding", "gzip");
    } else {
        esp_http_client_delete_header(client_, "Accept-Encoding");
    }

    bool connect_failed = false;
    bool ok = sendAndReadHeaders(&connect_failed);
    bool server_had_closed = false;
    if (!ok && had_connection && !opened_ && esp_err_ != ESP_ERR_HTTP_EAGAIN) {
        // The kept connection was dead (the server closes idle ones without
        // telling). Open a new one and ask again, once. Not after a timeout:
        // the server may just be slow, and asking twice costs quota.
        ESP_LOGI(TAG, "The kept connection was closed, connecting again");
        close();
        server_had_closed = true;
        ok = sendAndReadHeaders(&connect_failed);
    }
    if (opened_) {
        open_cause_ = server_had_closed ? OpenCause::SERVER_CLOSED
                    : previous_failed ? OpenCause::AFTER_FAILURE
                    : had_connection ? OpenCause::OTHER_HOST
                    : OpenCause::FIRST;
        previous_requests_ = requests_before;
        previous_lifetime_s_ = connected_before_us != 0
            ? static_cast<uint32_t>((esp_timer_get_time() - connected_before_us) / 1000000)
            : 0;
    }
    if (!ok) {
        close();
        return fail(connect_failed ? eventlog::FetchError::CONNECT : eventlog::FetchError::HEADERS, 0, esp_err_);
    }

    connected_ = true;
    requests_++;

    int status = esp_http_client_get_status_code(client_);
    if (status < 200 || status >= 300) {
        // SL's "429 Quota has been exceeded" is a tiny reply: read it away so
        // the connection can be used again instead of paying a new handshake.
        bool drained = false;
        if (!server_closes_ &&
            (esp_http_client_is_chunked_response(client_) || content_length_ <= kMaxDrainBytes)) {
            char scrap[64];
            int read = 0;
            int64_t total = 0;
            const int64_t deadline = esp_timer_get_time() + kMaxDrainUs;
            while (total <= kMaxDrainBytes && esp_timer_get_time() < deadline &&
                   (read = esp_http_client_read(client_, scrap, sizeof(scrap))) > 0) {
                total += read;
                esp_task_wdt_reset();
            }
            drained = read == 0 && esp_http_client_is_complete_data_received(client_);
        }
        if (!drained) {
            close();
        }
        fail(eventlog::FetchError::HTTP_STATUS, status, ESP_OK);
        last_failed_ = !drained;    // with the connection kept, the next request needs no new one
        return false;
    }
    http_status_ = status;
    return true;
}

int HttpFetch::read(char* buffer, int size) {
    esp_task_wdt_reset();
    int read = esp_http_client_read(client_, buffer, size);
    if (read < 0) {
        bool timed_out = read == -ESP_ERR_HTTP_EAGAIN;
        fail(timed_out ? eventlog::FetchError::TIMEOUT : eventlog::FetchError::READ, http_status_,
             errorFromLength(read));
        return -1;
    }
    if (read == 0 && !esp_http_client_is_complete_data_received(client_)) {
        // Nothing came within the timeout, or the server closed early.
        fail(eventlog::FetchError::INCOMPLETE, http_status_, ESP_OK);
        return -1;
    }
    received_ += static_cast<uint32_t>(read);
    return read;
}

void HttpFetch::end(bool ok) {
    if (!ok) {
        last_failed_ = true;
    }
    if (!ok || server_closes_) {
        close();
    }
}
