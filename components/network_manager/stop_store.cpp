#include "stop_store.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include <atomic>
#include <string.h>

namespace stopstore {

static const char* TAG = "stop list";
static constexpr size_t kSectorSize = 4096;

static const esp_partition_t* s_partition = nullptr;
static std::atomic<bool> s_writing {false};
static uint8_t* s_stage = nullptr;      // one sector, PSRAM
static size_t s_stage_length = 0;
static size_t s_write_offset = 0;
static uint32_t s_count = 0;
static uint32_t s_crc = 0;
static uint32_t s_data_length = 0;

static const esp_partition_t* partition() {
    if (s_partition == nullptr) {
        s_partition = esp_partition_find_first(static_cast<esp_partition_type_t>(0x40),
                                               static_cast<esp_partition_subtype_t>(0x01), "stoplist");
    }
    return s_partition;
}

static bool readHeader(stops::ListHeader* header) {
    const esp_partition_t* part = partition();
    return part != nullptr &&
           esp_partition_read(part, 0, header, sizeof(*header)) == ESP_OK &&
           stops::headerIsValid(*header, part->size);
}

// Checks the records against the header's CRC (a few ms).
static bool dataIsValid(const stops::ListHeader& header) {
    const void* data = nullptr;
    esp_partition_mmap_handle_t handle = 0;
    if (esp_partition_mmap(partition(), stops::kDataOffset, header.data_length,
                           ESP_PARTITION_MMAP_DATA, &data, &handle) != ESP_OK) {
        return false;
    }
    bool valid = stops::crc32(0, static_cast<const uint8_t*>(data), header.data_length) == header.data_crc;
    esp_partition_munmap(handle);
    return valid;
}

uint32_t storedCount() {
    if (s_writing.load()) {
        return 0;
    }
    stops::ListHeader header {};
    if (!readHeader(&header) || !dataIsValid(header)) {
        return 0;
    }
    return header.count;
}

bool begin() {
    const esp_partition_t* part = partition();
    if (part == nullptr) {
        ESP_LOGW(TAG, "No stoplist partition");
        return false;
    }
    if (s_stage == nullptr) {
        s_stage = static_cast<uint8_t*>(heap_caps_malloc(kSectorSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (s_stage == nullptr) {
            return false;
        }
    }
    s_writing.store(true);
    if (esp_partition_erase_range(part, 0, kSectorSize) != ESP_OK) {
        abort();
        return false;
    }
    s_stage_length = 0;
    s_write_offset = stops::kDataOffset;
    s_count = 0;
    s_crc = 0;
    s_data_length = 0;
    return true;
}

static bool flushStage() {
    const esp_partition_t* part = partition();
    if (s_stage_length == 0) {
        return true;
    }
    if (s_write_offset + kSectorSize > part->size) {
        ESP_LOGW(TAG, "Stop list doesn't fit");
        return false;
    }
    if (esp_partition_erase_range(part, s_write_offset, kSectorSize) != ESP_OK ||
        esp_partition_write(part, s_write_offset, s_stage, s_stage_length) != ESP_OK) {
        return false;
    }
    s_write_offset += kSectorSize;
    s_stage_length = 0;
    return true;
}

bool append(const stops::Stop& stop) {
    if (!s_writing.load() || s_stage == nullptr) {
        return false;
    }
    uint8_t record[stops::kMaxRecordSize];
    size_t size = stops::encodeRecord(stop, record, sizeof(record));
    if (size == 0) {
        return false;
    }
    s_crc = stops::crc32(s_crc, record, size);
    s_data_length += size;
    s_count++;

    // Records run on across sector borders.
    size_t copied = 0;
    while (copied < size) {
        size_t room = kSectorSize - s_stage_length;
        size_t piece = size - copied < room ? size - copied : room;
        memcpy(s_stage + s_stage_length, record + copied, piece);
        s_stage_length += piece;
        copied += piece;
        if (s_stage_length == kSectorSize && !flushStage()) {
            return false;
        }
    }
    return true;
}

bool finish(uint32_t* count) {
    if (!s_writing.load() || s_count == 0 || !flushStage()) {
        abort();
        return false;
    }
    stops::ListHeader header = stops::makeHeader(s_count, s_data_length, s_crc);
    bool ok = esp_partition_write(partition(), 0, &header, sizeof(header)) == ESP_OK;
    if (count != nullptr) {
        *count = ok ? s_count : 0;
    }
    ESP_LOGI(TAG, "Stored %lu stops (%lu bytes)", static_cast<unsigned long>(s_count),
             static_cast<unsigned long>(s_data_length));
    abort();    // frees the stage and ends writing
    return ok;
}

void abort() {
    heap_caps_free(s_stage);
    s_stage = nullptr;
    s_stage_length = 0;
    s_writing.store(false);
}

size_t search(const char* query, stops::SearchResult* results, size_t max_results) {
    if (s_writing.load()) {
        return 0;
    }
    stops::ListHeader header {};
    if (!readHeader(&header)) {
        return 0;
    }

    const void* data = nullptr;
    esp_partition_mmap_handle_t handle = 0;
    if (esp_partition_mmap(partition(), stops::kDataOffset, header.data_length,
                           ESP_PARTITION_MMAP_DATA, &data, &handle) != ESP_OK) {
        return 0;
    }
    size_t count = stops::search(static_cast<const uint8_t*>(data), header.data_length,
                                 query, results, max_results);
    esp_partition_munmap(handle);
    return count;
}

}  // namespace stopstore
