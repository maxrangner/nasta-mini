#include "stop_list.h"

#include <string.h>

namespace stops {

// The list is an array of stop objects: a stop's fields are two levels in.
static constexpr int kStopDepth = 1;
static constexpr int kFieldDepth = 2;

void StopListParser::reset() {
    *this = StopListParser {};
}

bool StopListParser::onValue(const json::Value& value, void* context) {
    auto* self = static_cast<StopListParser*>(context);

    if (value.depth == kStopDepth) {
        if (value.token == json::Token::OBJECT_START) {
            self->stop_ = Stop {};
            self->has_id_ = false;
            self->has_name_ = false;
        } else if (value.token == json::Token::OBJECT_END) {
            if (self->has_id_ && self->has_name_ && self->stop_.id != 0) {
                return self->emit_(self->stop_, self->context_);
            }
        }
        return true;
    }

    if (value.depth != kFieldDepth) {
        return true;
    }
    if (value.token == json::Token::STRING) {
        if (strcmp(value.key, "name") == 0) {
            json::copyText(self->stop_.name, sizeof(self->stop_.name), value.text);
            self->has_name_ = true;
        } else if (strcmp(value.key, "note") == 0) {
            json::copyText(self->stop_.note, sizeof(self->stop_.note), value.text);
        }
    } else if (value.token == json::Token::NUMBER && strcmp(value.key, "id") == 0) {
        // Ids are plain positive integers.
        self->has_id_ = json::toUint32(value.text, &self->stop_.id);
    }
    return true;
}

bool StopListParser::feed(const char* data, size_t length, Emit emit, void* context) {
    emit_ = emit;
    context_ = context;
    return reader_.feed(data, length, onValue, this);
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
