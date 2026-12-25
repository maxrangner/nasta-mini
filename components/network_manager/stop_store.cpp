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
// The list being collected: the records, as they will lie in flash (PSRAM).
static uint8_t* s_records = nullptr;
static size_t s_capacity = 0;
static size_t s_length = 0;
static size_t s_written = 0;
static uint32_t s_count = 0;
static uint32_t s_crc = 0;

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
    if (part == nullptr || part->size <= stops::kDataOffset) {
        ESP_LOGW(TAG, "No stoplist partition");
        return false;
    }
    abort();
    s_capacity = part->size - stops::kDataOffset;
    s_records = static_cast<uint8_t*>(heap_caps_malloc(s_capacity, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (s_records == nullptr) {
        ESP_LOGW(TAG, "No memory for a new stop list");
        return false;
    }
    return true;
}

bool append(const stops::Stop& stop) {
    if (s_records == nullptr || s_writing.load()) {
        return false;
    }
    size_t size = stops::encodeRecord(stop, s_records + s_length, s_capacity - s_length);
    if (size == 0) {
        ESP_LOGW(TAG, "Stop list doesn't fit");
        return false;
    }
    s_crc = stops::crc32(s_crc, s_records + s_length, size);
    s_length += size;
    s_count++;
    return true;
}

uint32_t collectedCount() {
    return s_count;
}

bool startWrite() {
    if (s_records == nullptr || s_count == 0) {
        return false;
    }
    // From here there is no stored list until the last step.
    s_writing.store(true);
    s_written = 0;
    if (esp_partition_erase_range(partition(), 0, kSectorSize) != ESP_OK) {
        abort();
        return false;
    }
    return true;
}

WriteStep writeNext(uint32_t* count) {
    if (!s_writing.load() || s_records == nullptr) {
        return WriteStep::FAILED;
    }
    const esp_partition_t* part = partition();

    if (s_written < s_length) {
        size_t offset = stops::kDataOffset + s_written;
        size_t piece = s_length - s_written < kSectorSize ? s_length - s_written : kSectorSize;
        if (esp_partition_erase_range(part, offset, kSectorSize) != ESP_OK ||
            esp_partition_write(part, offset, s_records + s_written, piece) != ESP_OK) {
            abort();
            return WriteStep::FAILED;
        }
        s_written += piece;
        return WriteStep::MORE;
    }

    stops::ListHeader header = stops::makeHeader(s_count, s_length, s_crc);
    bool ok = esp_partition_write(part, 0, &header, sizeof(header)) == ESP_OK;
    if (count != nullptr) {
        *count = ok ? s_count : 0;
    }
    ESP_LOGI(TAG, "Stored %lu stops (%lu bytes)", static_cast<unsigned long>(s_count),
             static_cast<unsigned long>(s_length));
    abort();    // frees the memory and ends writing
    return ok ? WriteStep::DONE : WriteStep::FAILED;
}

void abort() {
    heap_caps_free(s_records);
    s_records = nullptr;
    s_capacity = 0;
    s_length = 0;
    s_written = 0;
    s_count = 0;
    s_crc = 0;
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
