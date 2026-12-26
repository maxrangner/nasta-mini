#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "esp_http_client.h"
#include "log_record.h"

// One HTTPS GET at a time, on a connection that stays open between requests.
// A new connection costs a TLS handshake (about 5 KB of traffic and a second
// or two), so it is only opened when there is none or the old one has died.
// The caller reads the body in pieces: begin(), read() until 0, end().
// Network task only.
class HttpFetch {
public:
    // Why the last new connection had to be opened.
    enum class OpenCause : uint8_t {
        FIRST = 0,          // no connection since start or since the mode changed
        AFTER_FAILURE = 1,  // the request before this one failed
        SERVER_CLOSED = 2,  // the kept connection had been closed by the server
        OTHER_HOST = 3,
    };

    // Sends the request and reads the reply's headers. False on failure
    // (error(), httpStatus(), espError() say why); nothing more to do then.
    bool begin(const char* url, bool accept_gzip);
    // The next piece of the body: bytes read, 0 when the body is complete,
    // below 0 on failure.
    int read(char* buffer, int size);
    // Ends the request. ok: the body was read to its end, so the connection
    // is kept for the next request.
    void end(bool ok);
    // Drops the connection (Wi-Fi went down, mode change).
    void close();

    eventlog::FetchError error() const { return error_; }
    int httpStatus() const { return http_status_; }
    esp_err_t espError() const { return esp_err_; }
    bool replyIsGzip() const { return gzip_; }
    int64_t contentLength() const { return content_length_; }
    uint32_t received() const { return received_; }
    // The server's clock when it made the reply (Unix seconds, UTC):
    // the Date header plus Age. 0 when the reply had no Date.
    uint32_t serverTime() const { return date_s_ != 0 ? date_s_ + age_s_ : 0; }

    // This request opened a new connection: why, and how the one before did.
    bool openedConnection() const { return opened_; }
    OpenCause openCause() const { return open_cause_; }
    uint32_t previousRequests() const { return previous_requests_; }
    uint32_t previousLifetimeS() const { return previous_lifetime_s_; }
    // How long opening it took: name lookup, TCP and TLS.
    uint32_t connectMs() const { return connect_ms_; }

private:
    static esp_err_t onEvent(esp_http_client_event_t* event);
    static esp_err_t attachCertificates(void* config);
    bool fail(eventlog::FetchError error, int http_status, esp_err_t err);
    bool sendAndReadHeaders(bool* connect_failed);

    esp_http_client_handle_t client_ = nullptr;
    bool connected_ = false;            // a connection is open and can take a request
    bool last_failed_ = false;
    uint32_t requests_ = 0;             // requests on the open connection
    int64_t connected_at_us_ = 0;
    int64_t connect_started_us_ = 0;
    uint32_t connect_ms_ = 0;

    // The current request.
    eventlog::FetchError error_ = eventlog::FetchError::NONE;
    int http_status_ = 0;
    esp_err_t esp_err_ = ESP_OK;
    bool gzip_ = false;
    bool server_closes_ = false;        // the reply said "Connection: close"
    int64_t content_length_ = 0;
    uint32_t received_ = 0;
    uint32_t date_s_ = 0;
    uint32_t age_s_ = 0;
    bool opened_ = false;
    OpenCause open_cause_ = OpenCause::FIRST;
    uint32_t previous_requests_ = 0;
    uint32_t previous_lifetime_s_ = 0;
};
