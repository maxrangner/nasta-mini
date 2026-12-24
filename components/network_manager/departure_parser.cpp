#include "departure_parser.h"

#include <string.h>
#include "sl_time.h"
#include "utils.h"

namespace sl {

// {"departures":[{...}]}: the list is one level in, a departure two, its
// fields three, and the fields of its "line" and "journey" four.
static constexpr int kListDepth = 1;
static constexpr int kDepartureDepth = 2;
static constexpr int kFieldDepth = 3;
static constexpr int kSubFieldDepth = 4;

void DepartureParser::reset(TransportMode transport_filter) {
    *this = DepartureParser {};
    transport_filter_ = transport_filter;
}

bool DepartureParser::feed(const char* data, size_t length) {
    if (complete_) {
        return true;
    }
    // The reader stops at the end of the list (onValue returns false then).
    return reader_.feed(data, length, onValue, this) || complete_;
}

bool DepartureParser::onValue(const json::Value& value, void* context) {
    auto* self = static_cast<DepartureParser*>(context);

    if (value.depth == kListDepth) {
        if (value.token == json::Token::ARRAY_START && strcmp(value.key, "departures") == 0) {
            self->in_list_ = true;
        } else if (value.token == json::Token::ARRAY_END && self->in_list_) {
            self->in_list_ = false;
            self->complete_ = true;
            return false;   // nothing after the list is needed
        }
        return true;
    }
    if (!self->in_list_) {
        return true;
    }

    if (value.depth == kDepartureDepth) {
        if (value.token == json::Token::OBJECT_START) {
            self->departure_ = Departure {};
            self->section_ = Section::NONE;
            self->has_destination_ = false;
            self->has_direction_ = false;
            self->has_display_ = false;
            self->has_line_id_ = false;
            self->has_transport_ = false;
            self->has_time_ = false;
            self->running_ = false;
        } else if (value.token == json::Token::OBJECT_END) {
            self->finishDeparture();
        }
        return true;
    }

    if (value.depth == kFieldDepth) {
        if (value.token == json::Token::OBJECT_START || value.token == json::Token::ARRAY_START) {
            self->section_ = strcmp(value.key, "line") == 0 ? Section::LINE
                           : strcmp(value.key, "journey") == 0 ? Section::JOURNEY
                           : Section::OTHER;
        } else if (value.token == json::Token::OBJECT_END || value.token == json::Token::ARRAY_END) {
            self->section_ = Section::NONE;
        } else {
            self->onField(value);
        }
        return true;
    }

    if (value.depth == kSubFieldDepth) {
        if (self->section_ == Section::LINE) {
            if (value.token == json::Token::NUMBER && strcmp(value.key, "id") == 0) {
                uint32_t id = 0;
                self->has_line_id_ = json::toUint32(value.text, &id);
                self->departure_.id = static_cast<uint16_t>(id);
            } else if (value.token == json::Token::STRING && strcmp(value.key, "transport_mode") == 0) {
                self->transport_ = toTransportMode(value.text);
                self->has_transport_ = true;
            }
        } else if (self->section_ == Section::JOURNEY) {
            if (value.token == json::Token::NUMBER && strcmp(value.key, "id") == 0) {
                json::toUint64(value.text, &self->departure_.journey_id);
            }
        }
    }
    return true;
}

void DepartureParser::onField(const json::Value& value) {
    if (value.token == json::Token::STRING) {
        if (strcmp(value.key, "destination") == 0) {
            json::copyText(departure_.destination, sizeof(departure_.destination), value.text);
            has_destination_ = true;
        } else if (strcmp(value.key, "display") == 0) {
            json::copyText(departure_.display, sizeof(departure_.display), value.text);
            has_display_ = true;
        } else if (strcmp(value.key, "expected") == 0) {
            int64_t local_s = 0;
            has_time_ = sl::parseLocalTime(value.text, &local_s) &&
                        sl::localToUtc(local_s, reply_s_, &departure_.expected_s);
        } else if (strcmp(value.key, "state") == 0) {
            // On its way, or standing at the stop. Cancelled and the like are left out.
            departure_.at_stop = strcmp(value.text, "ATSTOP") == 0;
            running_ = departure_.at_stop || strcmp(value.text, "EXPECTED") == 0;
        }
    } else if (value.token == json::Token::NUMBER && strcmp(value.key, "direction_code") == 0) {
        uint32_t direction = 0;
        if (json::toUint32(value.text, &direction) && direction >= 1 && direction <= kMaxDepartureDirections) {
            departure_.direction_code = static_cast<uint8_t>(direction);
            has_direction_ = true;
        }
    }
}

void DepartureParser::finishDeparture() {
    if (listed_ < UINT16_MAX) {
        listed_++;
    }
    if (!running_) {
        return;
    }
    if (!has_destination_ || !has_direction_ || !has_display_ || !has_line_id_ || !has_transport_ || !has_time_) {
        return;
    }
    if (transport_filter_ != TransportMode::UNKNOWN && transport_ != transport_filter_) {
        return;
    }

    DirectionDepartures& direction = result_.directions[departure_.direction_code - 1];
    if (direction.count >= kMaxDeparturesPerDirection) {
        return;
    }
    direction.departures[direction.count] = departure_;
    direction.count++;
}

}  // namespace sl
