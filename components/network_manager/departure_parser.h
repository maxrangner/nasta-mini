#pragma once

#include <stddef.h>
#include <stdint.h>
#include "json_reader.h"
#include "message_types.h"
#include "types.h"

// Reads SL's departures reply piece by piece and keeps the next departures in
// each direction. The reply is never held in memory. Pure code, host-tested.
//
// The reply is {"departures":[...],"stop_deviations":[...]} with the
// departures sorted by time, so the first ones kept per direction are the next.
namespace sl {

class DepartureParser {
public:
    // transport_filter: only this kind of traffic, UNKNOWN for all.
    void reset(TransportMode transport_filter);
    // SL's clock when it made the reply (the Date header). Needed before the
    // body: the departure times are local and are turned into UTC with it.
    void setReplyTime(uint32_t utc_s) { reply_s_ = utc_s; }
    // False when the JSON is broken. After the departures list has ended the
    // rest of the reply is ignored.
    bool feed(const char* data, size_t length);
    // The whole departures list was read: result() is valid.
    bool complete() const { return complete_; }
    const Departures& result() const { return result_; }
    // Departures in the reply, before any were left out.
    uint16_t listed() const { return listed_; }

private:
    enum class Section : uint8_t { NONE, LINE, JOURNEY, OTHER };

    static bool onValue(const json::Value& value, void* context);
    void onField(const json::Value& value);
    void finishDeparture();

    json::Reader reader_ {};
    TransportMode transport_filter_ = TransportMode::UNKNOWN;
    Departures result_ {};
    bool in_list_ = false;
    bool complete_ = false;
    uint16_t listed_ = 0;

    // The departure being read.
    Departure departure_ {};
    Section section_ = Section::NONE;
    bool has_destination_ = false;
    bool has_direction_ = false;
    bool has_display_ = false;
    bool has_line_id_ = false;
    bool has_transport_ = false;
    bool has_time_ = false;
    bool running_ = false;      // SL's state is EXPECTED or ATSTOP
    uint32_t reply_s_ = 0;
    TransportMode transport_ = TransportMode::UNKNOWN;
};

}  // namespace sl
