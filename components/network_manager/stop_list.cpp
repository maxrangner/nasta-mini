#include "stop_list.h"

#include <string.h>

namespace stops {

static constexpr int kTopArrayDepth = 1;
static constexpr int kStopDepth = 2;
static constexpr int kMaxDepth = 16;

void StopListParser::reset() {
    *this = StopListParser {};
}

void StopListParser::appendToString(char c) {
    if (text_length_ < kMaxText) {
        text_[text_length_++] = c;
    }
}

void StopListParser::appendCodePoint(uint32_t code_point) {
    // UTF-8, BMP only (SL sends plain UTF-8; escapes are a fallback).
    if (code_point < 0x80) {
        appendToString(static_cast<char>(code_point));
    } else if (code_point < 0x800) {
        appendToString(static_cast<char>(0xC0 | (code_point >> 6)));
        appendToString(static_cast<char>(0x80 | (code_point & 0x3F)));
    } else if (code_point >= 0xD800 && code_point <= 0xDFFF) {
        appendToString('?');
    } else {
        appendToString(static_cast<char>(0xE0 | (code_point >> 12)));
        appendToString(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
        appendToString(static_cast<char>(0x80 | (code_point & 0x3F)));
    }
}

// Cuts a trailing incomplete UTF-8 sequence left by the length limit.
static void trimUtf8(char* text, size_t* length) {
    size_t end = *length;
    size_t start = end;
    while (start > 0 && (static_cast<uint8_t>(text[start - 1]) & 0xC0) == 0x80) {
        start--;
    }
    if (start > 0) {
        uint8_t lead = static_cast<uint8_t>(text[start - 1]);
        size_t needed = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
        if (needed > 1 && end - (start - 1) < needed) {
            end = start - 1;
        }
    }
    *length = end;
    text[end] = '\0';
}

bool StopListParser::finishString() {
    text_[text_length_] = '\0';
    if (depth_ != kStopDepth) {
        return true;
    }
    if (string_is_key_) {
        strncpy(key_, text_, sizeof(key_) - 1);
        key_[sizeof(key_) - 1] = '\0';
        return true;
    }
    trimUtf8(text_, &text_length_);
    if (strcmp(key_, "name") == 0) {
        memcpy(stop_.name, text_, text_length_ + 1);
        has_name_ = true;
    } else if (strcmp(key_, "note") == 0) {
        memcpy(stop_.note, text_, text_length_ + 1);
    }
    after_colon_ = false;
    return true;
}

void StopListParser::finishNumber() {
    if (!in_number_) {
        return;
    }
    in_number_ = false;
    if (depth_ == kStopDepth && strcmp(key_, "id") == 0 && number_ok_) {
        stop_.id = number_;
        has_id_ = true;
    }
    after_colon_ = false;
}

bool StopListParser::endObject(Emit emit, void* context) {
    bool keep_going = true;
    if (has_id_ && has_name_ && stop_.id != 0) {
        keep_going = emit(stop_, context);
    }
    stop_ = Stop {};
    has_id_ = false;
    has_name_ = false;
    return keep_going;
}

static int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool StopListParser::feed(const char* data, size_t length, Emit emit, void* context) {
    for (size_t i = 0; i < length; i++) {
        const char c = data[i];

        if (in_string_) {
            if (unicode_left_ > 0) {
                int digit = hexDigit(c);
                if (digit < 0) {
                    return false;
                }
                unicode_value_ = (unicode_value_ << 4) | static_cast<uint32_t>(digit);
                if (--unicode_left_ == 0) {
                    appendCodePoint(unicode_value_);
                }
            } else if (escape_) {
                escape_ = false;
                switch (c) {
                    case 'u': unicode_left_ = 4; unicode_value_ = 0; break;
                    case 'n': case 't': case 'r': case 'b': case 'f': appendToString(' '); break;
                    default: appendToString(c); break;
                }
            } else if (c == '\\') {
                escape_ = true;
            } else if (c == '"') {
                in_string_ = false;
                if (!finishString()) {
                    return false;
                }
            } else {
                appendToString(c);
            }
            continue;
        }

        if (in_number_ && !((c >= '0' && c <= '9') || c == '-' || c == '.' || c == 'e' || c == 'E' || c == '+')) {
            finishNumber();
        }

        switch (c) {
            case '"':
                in_string_ = true;
                text_length_ = 0;
                string_is_key_ = depth_ == kStopDepth && !after_colon_;
                break;
            case ':':
                if (depth_ == kStopDepth) {
                    after_colon_ = true;
                }
                break;
            case ',':
                if (depth_ == kStopDepth) {
                    after_colon_ = false;
                }
                break;
            case '{':
            case '[':
                if (++depth_ > kMaxDepth) {
                    return false;
                }
                if (c == '{' && depth_ == kStopDepth) {
                    stop_ = Stop {};
                    has_id_ = false;
                    has_name_ = false;
                    after_colon_ = false;
                }
                break;
            case '}':
            case ']':
                if (c == '}' && depth_ == kStopDepth && !endObject(emit, context)) {
                    return false;
                }
                if (--depth_ < 0) {
                    return false;
                }
                if (depth_ == kStopDepth) {
                    after_colon_ = false;   // a nested value ended
                }
                break;
            default:
                if (((c >= '0' && c <= '9') || c == '-') && depth_ == kStopDepth && after_colon_ && !in_number_) {
                    in_number_ = true;
                    number_ok_ = c != '-';  // ids are plain positive integers
                    number_ = 0;
                }
                if (c >= '0' && c <= '9' && in_number_) {
                    uint64_t next = static_cast<uint64_t>(number_) * 10 + static_cast<uint32_t>(c - '0');
                    if (next > 0xFFFFFFFFull) {
                        number_ok_ = false;
                    } else {
                        number_ = static_cast<uint32_t>(next);
                    }
                } else if (in_number_ && (c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-')) {
                    number_ok_ = false;
                }
                break;
        }
    }
    return true;
}

size_t encodeRecord(const Stop& stop, uint8_t* out, size_t out_length) {
    size_t name_length = strnlen(stop.name, kMaxText);
    size_t note_length = strnlen(stop.note, kMaxText);
    size_t size = 4 + 1 + name_length + 1 + note_length;
    if (out == nullptr || size > out_length) {
        return 0;
    }
    out[0] = static_cast<uint8_t>(stop.id);
    out[1] = static_cast<uint8_t>(stop.id >> 8);
    out[2] = static_cast<uint8_t>(stop.id >> 16);
    out[3] = static_cast<uint8_t>(stop.id >> 24);
    out[4] = static_cast<uint8_t>(name_length);
    memcpy(out + 5, stop.name, name_length);
    out[5 + name_length] = static_cast<uint8_t>(note_length);
    memcpy(out + 6 + name_length, stop.note, note_length);
    return size;
}

size_t decodeRecord(const uint8_t* data, size_t length, Stop* out) {
    if (data == nullptr || length < 6) {
        return 0;
    }
    size_t name_length = data[4];
    if (name_length > kMaxText || 5 + name_length + 1 > length) {
        return 0;
    }
    size_t note_length = data[5 + name_length];
    size_t size = 6 + name_length + note_length;
    if (note_length > kMaxText || size > length) {
        return 0;
    }
    if (out != nullptr) {
        out->id = static_cast<uint32_t>(data[0]) | (static_cast<uint32_t>(data[1]) << 8) |
                  (static_cast<uint32_t>(data[2]) << 16) | (static_cast<uint32_t>(data[3]) << 24);
        memcpy(out->name, data + 5, name_length);
        out->name[name_length] = '\0';
        memcpy(out->note, data + 6 + name_length, note_length);
        out->note[note_length] = '\0';
    }
    return size;
}

uint32_t crc32(uint32_t crc, const uint8_t* data, size_t length) {
    crc = ~crc;
    for (size_t i = 0; i < length; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

ListHeader makeHeader(uint32_t count, uint32_t data_length, uint32_t data_crc) {
    ListHeader header {};
    memcpy(header.magic, "STOP", 4);
    header.version = kListVersion;
    header.count = count;
    header.data_length = data_length;
    header.data_crc = data_crc;
    header.header_crc = crc32(0, reinterpret_cast<const uint8_t*>(&header), offsetof(ListHeader, header_crc));
    return header;
}

bool headerIsValid(const ListHeader& header, size_t partition_size) {
    return memcmp(header.magic, "STOP", 4) == 0 &&
           header.version == kListVersion &&
           header.count > 0 &&
           header.data_length > 0 &&
           header.data_length <= partition_size - kDataOffset &&
           header.header_crc == crc32(0, reinterpret_cast<const uint8_t*>(&header), offsetof(ListHeader, header_crc));
}

// Lower case for ASCII and the Latin-1 letters (UTF-8 C3 80..9E), so
// "SLUSSEN" finds "Slussen" and "ÖSTRA" finds "Östra".
static size_t foldNext(const char* text, char out[2]) {
    uint8_t c = static_cast<uint8_t>(text[0]);
    if (c >= 'A' && c <= 'Z') {
        out[0] = static_cast<char>(c + 32);
        return 1;
    }
    if (c == 0xC3 && text[1] != '\0') {
        uint8_t next = static_cast<uint8_t>(text[1]);
        if (next >= 0x80 && next <= 0x9E && next != 0x97) {
            next += 0x20;
        }
        out[0] = static_cast<char>(c);
        out[1] = static_cast<char>(next);
        return 2;
    }
    out[0] = static_cast<char>(c);
    return 1;
}

static void foldText(const char* text, char* out, size_t out_length) {
    size_t written = 0;
    while (*text != '\0' && written + 2 < out_length) {
        char folded[2];
        size_t used = foldNext(text, folded);
        for (size_t i = 0; i < used; i++) {
            out[written++] = folded[i];
        }
        text += used;
    }
    out[written] = '\0';
}

int matchRank(const char* name, const char* query) {
    if (name == nullptr || query == nullptr || query[0] == '\0') {
        return 0;
    }
    char folded_name[kMaxText * 2 + 2];
    char folded_query[kMaxText * 2 + 2];
    foldText(name, folded_name, sizeof(folded_name));
    foldText(query, folded_query, sizeof(folded_query));

    if (strcmp(folded_name, folded_query) == 0) {
        return 4;
    }
    const char* found = strstr(folded_name, folded_query);
    if (found == nullptr) {
        return 0;
    }
    if (found == folded_name) {
        return 3;
    }
    for (const char* at = found; at != nullptr; at = strstr(at + 1, folded_query)) {
        char before = at[-1];
        if (before == ' ' || before == '-' || before == '/' || before == '(') {
            return 2;
        }
    }
    return 1;
}

static bool betterThan(const SearchResult& a, const SearchResult& b) {
    if (a.rank != b.rank) {
        return a.rank > b.rank;
    }
    int order = strcmp(a.stop.name, b.stop.name);
    if (order != 0) {
        return order < 0;
    }
    return a.stop.id < b.stop.id;
}

size_t search(const uint8_t* data, size_t length, const char* query,
              SearchResult* results, size_t max_results) {
    size_t count = 0;
    size_t offset = 0;
    while (offset < length && max_results > 0) {
        SearchResult candidate;
        size_t size = decodeRecord(data + offset, length - offset, &candidate.stop);
        if (size == 0) {
            break;
        }
        offset += size;

        candidate.rank = matchRank(candidate.stop.name, query);
        if (candidate.rank == 0) {
            continue;
        }
        if (count == max_results && !betterThan(candidate, results[count - 1])) {
            continue;
        }

        // Insert in order, dropping the worst when full.
        size_t position = count < max_results ? count : max_results - 1;
        while (position > 0 && betterThan(candidate, results[position - 1])) {
            if (position < max_results) {
                results[position] = results[position - 1];
            }
            position--;
        }
        results[position] = candidate;
        if (count < max_results) {
            count++;
        }
    }
    return count;
}

}  // namespace stops
