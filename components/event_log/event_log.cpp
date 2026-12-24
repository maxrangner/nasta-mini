#include "event_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "esp_attr.h"
#include "esp_core_dump.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "log_queue.h"
#include "log_text.h"
#include "settings_storage.h"

using namespace eventlog;

static const char* TAG = "event log";

// --- flash ring on the "eventlog" partition ----------------------------------

class PartitionFlash : public LogFlash {
public:
    explicit PartitionFlash(const esp_partition_t* partition)
        : partition_(partition),
          cache_(static_cast<uint8_t*>(heap_caps_malloc(kSectorSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT))) {}

    // Reads whole sectors: thousands of small flash reads would make the
    // scan at boot slow.
    bool read(uint32_t offset, void* dst, size_t len) override {
        uint32_t sector = offset / kSectorSize;
        uint32_t start = offset % kSectorSize;
        if (cache_ == nullptr || start + len > kSectorSize) {
            return esp_partition_read(partition_, offset, dst, len) == ESP_OK;
        }
        if (cached_sector_ != sector) {
            cached_sector_ = kNoSector;
            if (esp_partition_read(partition_, sector * kSectorSize, cache_, kSectorSize) != ESP_OK) {
                return false;
            }
            cached_sector_ = sector;
        }
        memcpy(dst, cache_ + start, len);
        return true;
    }
    bool write(uint32_t offset, const void* src, size_t len) override {
        cached_sector_ = kNoSector;
        return esp_partition_write(partition_, offset, src, len) == ESP_OK;
    }
    bool eraseSector(uint32_t sector) override {
        cached_sector_ = kNoSector;
        return esp_partition_erase_range(partition_, sector * kSectorSize, kSectorSize) == ESP_OK;
    }
    bool eraseAll() override {
        // One call: the driver then erases in larger, faster blocks.
        cached_sector_ = kNoSector;
        return esp_partition_erase_range(partition_, 0, partition_->size) == ESP_OK;
    }
    uint32_t sectorCount() const override {
        return partition_->size / kSectorSize;
    }

private:
    static constexpr uint32_t kNoSector = 0xFFFFFFFF;

    const esp_partition_t* partition_;
    uint8_t* cache_;
    uint32_t cached_sector_ = kNoSector;
};

static PartitionFlash* s_flash = nullptr;
static LogRing* s_ring = nullptr;
static SemaphoreHandle_t s_ring_mutex = nullptr;
static PendingQueue s_queue;
static portMUX_TYPE s_queue_lock = portMUX_INITIALIZER_UNLOCKED;
static uint32_t s_boot_count = 0;
static bool s_wall_clock_set = false;

static uint32_t uptimeSeconds() {
    return static_cast<uint32_t>(esp_timer_get_time() / 1000000);
}

static void stamp(Record* record) {
    record->header.boot = static_cast<uint16_t>(s_boot_count);
    record->header.uptime_s = uptimeSeconds();
}

// Writes straight to flash. Used at boot (before tasks run) and by flush.
static bool appendNow(Record* record) {
    if (s_ring == nullptr) {
        return false;
    }
    xSemaphoreTake(s_ring_mutex, portMAX_DELAY);
    bool ok = s_ring->append(record);
    xSemaphoreGive(s_ring_mutex);
    return ok;
}

// --- RAM text log (survives a software reset) --------------------------------

static constexpr uint32_t kRamLogMagic = 0x4C4D4152;   // "RAML"
static constexpr size_t kRamLogSize = 8 * 1024 - 12;

struct RamLog {
    uint32_t magic;
    uint32_t head;
    uint32_t used;
    char data[kRamLogSize];
};

static __NOINIT_ATTR RamLog s_ram_log;
static portMUX_TYPE s_ram_log_lock = portMUX_INITIALIZER_UNLOCKED;
static vprintf_like_t s_prev_vprintf = nullptr;
static char* s_prev_text = nullptr;
static size_t s_prev_text_len = 0;

static void ramLogReset() {
    s_ram_log.head = 0;
    s_ram_log.used = 0;
    s_ram_log.magic = kRamLogMagic;
}

static void ramLogAppend(const char* text, size_t len) {
    if (len > kRamLogSize) {
        text += len - kRamLogSize;
        len = kRamLogSize;
    }
    for (size_t i = 0; i < len; i++) {
        s_ram_log.data[s_ram_log.head] = text[i];
        s_ram_log.head = (s_ram_log.head + 1) % kRamLogSize;
    }
    s_ram_log.used = s_ram_log.used + len > kRamLogSize ? kRamLogSize : s_ram_log.used + len;
}

// Keeps the previous boot's text (if it survived) and starts a fresh one.
static void ramLogTakePrevious() {
    bool valid = s_ram_log.magic == kRamLogMagic &&
                 s_ram_log.head < kRamLogSize &&
                 s_ram_log.used <= kRamLogSize;
    if (valid && s_ram_log.used > 0) {
        s_prev_text = static_cast<char*>(heap_caps_malloc(kRamLogSize + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (s_prev_text != nullptr) {
            size_t start = s_ram_log.used < kRamLogSize ? 0 : s_ram_log.head;
            size_t out = 0;
            for (size_t i = 0; i < s_ram_log.used; i++) {
                char c = s_ram_log.data[(start + i) % kRamLogSize];
                // Keep plain text only; drop colour codes and anything garbled.
                if (c == '\n' || c == '\t' || (c >= 0x20 && c < 0x7F)) {
                    s_prev_text[out++] = c;
                }
            }
            s_prev_text[out] = '\0';
            s_prev_text_len = out;
        }
    }
    ramLogReset();
}

static int logHook(const char* format, va_list args) {
    // Format outside the lock; only the copy into the ring is locked.
    char line[128];
    va_list copy;
    va_copy(copy, args);
    int n = vsnprintf(line, sizeof(line), format, copy);
    va_end(copy);

    if (n > 0) {
        size_t len = static_cast<size_t>(n) < sizeof(line) ? static_cast<size_t>(n) : sizeof(line) - 1;
        portENTER_CRITICAL_SAFE(&s_ram_log_lock);
        ramLogAppend(line, len);
        portEXIT_CRITICAL_SAFE(&s_ram_log_lock);
    }

    return s_prev_vprintf != nullptr ? s_prev_vprintf(format, args) : vprintf(format, args);
}

// --- boot ------------------------------------------------------------------------

static bool recordCrashFromCoredump() {
    esp_err_t err = esp_core_dump_image_check();
    if (err == ESP_OK) {
        static esp_core_dump_summary_t summary;
        bool have_summary = esp_core_dump_get_summary(&summary) == ESP_OK;
        if (have_summary) {
            CrashPayload payload {};
            payload.pc = summary.exc_pc;
            uint32_t depth = summary.exc_bt_info.depth;
            payload.depth = static_cast<uint8_t>(depth > 16 ? 16 : depth);
            payload.corrupted = summary.exc_bt_info.corrupted ? 1 : 0;
            memcpy(payload.task, summary.exc_task, sizeof(payload.task));
            memcpy(payload.elf_sha, summary.app_elf_sha256, sizeof(payload.elf_sha));
            for (uint8_t i = 0; i < payload.depth; i++) {
                payload.backtrace[i] = summary.exc_bt_info.bt[i];
            }

            Record record {};
            makeRecord(&record, RecordType::CRASH, &payload, sizeof(payload));
            stamp(&record);
            // The summary is in the log before the dump is erased.
            if (!appendNow(&record)) {
                ESP_LOGW(TAG, "Crash summary not saved; keeping the dump");
                return true;
            }
        }
        esp_core_dump_image_erase();
        return true;
    }

    // Blank area reads as 0xFFFFFFFF. Anything else that isn't a valid dump
    // (old flash data, a torn dump) is erased so it isn't read as a crash.
    const esp_partition_t* part = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, nullptr);
    uint32_t first_word = 0xFFFFFFFF;
    if (part != nullptr &&
        esp_partition_read(part, 0, &first_word, sizeof(first_word)) == ESP_OK &&
        first_word != 0xFFFFFFFF) {
        ESP_LOGW(TAG, "Coredump area holds invalid data (%s), erasing", esp_err_to_name(err));
        esp_core_dump_image_erase();
    }
    return false;
}

bool eventLogInit(const char* firmware_version, bool nvs_was_erased) {
    ramLogTakePrevious();
    s_prev_vprintf = esp_log_set_vprintf(&logHook);

    uint32_t boot_count = 0;
    loadStateValue(kStateKeyBootCount, &boot_count);
    s_boot_count = boot_count + 1;
    saveStateValue(kStateKeyBootCount, s_boot_count);

    s_ring_mutex = xSemaphoreCreateMutex();
    const esp_partition_t* partition = esp_partition_find_first(
        static_cast<esp_partition_type_t>(0x40), static_cast<esp_partition_subtype_t>(0x00), "eventlog");
    if (partition == nullptr || s_ring_mutex == nullptr) {
        ESP_LOGE(TAG, "No eventlog partition; flash log disabled");
        return false;
    }

    s_flash = new PartitionFlash(partition);
    s_ring = new LogRing(s_flash);
    if (!s_ring->init()) {
        ESP_LOGE(TAG, "Event log init failed");
        delete s_ring;
        s_ring = nullptr;
        return false;
    }

    bool crashed = recordCrashFromCoredump();

    BootPayload boot {};
    boot.boot_count = s_boot_count;
    boot.prev_uptime_s = s_prev_text != nullptr ? uptimeFromLogTail(s_prev_text, s_prev_text_len) : 0;
    boot.reset_reason = static_cast<uint8_t>(esp_reset_reason());
    boot.coredump_present = crashed ? 1 : 0;
    if (firmware_version != nullptr) {
        strncpy(boot.version, firmware_version, sizeof(boot.version));
    }

    Record record {};
    makeRecord(&record, RecordType::BOOT, &boot, sizeof(boot));
    stamp(&record);
    appendNow(&record);

    if (nvs_was_erased) {
        makeRecord(&record, RecordType::NVS_ERASED, nullptr, 0);
        stamp(&record);
        appendNow(&record);
    }

    ESP_LOGI(TAG, "Boot #%lu, reset reason %s, previous uptime %lus",
             static_cast<unsigned long>(s_boot_count), resetReasonName(boot.reset_reason),
             static_cast<unsigned long>(boot.prev_uptime_s));
    return true;
}

// --- runtime ----------------------------------------------------------------------

void eventLogRecord(RecordType type, const void* payload, size_t payload_len) {
    Record record {};
    makeRecord(&record, type, payload, payload_len);
    stamp(&record);

    portENTER_CRITICAL(&s_queue_lock);
    s_queue.push(record);
    portEXIT_CRITICAL(&s_queue_lock);
}

void eventLogFlush() {
    if (s_ring == nullptr) {
        return;
    }

    Record record {};
    while (true) {
        portENTER_CRITICAL(&s_queue_lock);
        bool have = s_queue.pop(&record);
        portEXIT_CRITICAL(&s_queue_lock);
        if (!have) {
            break;
        }
        appendNow(&record);
    }

    portENTER_CRITICAL(&s_queue_lock);
    uint32_t dropped = s_queue.takeDropped();
    portEXIT_CRITICAL(&s_queue_lock);
    if (dropped > 0) {
        CountPayload payload { static_cast<uint8_t>(dropped > 255 ? 255 : dropped) };
        makeRecord(&record, RecordType::LOG_DROPPED, &payload, sizeof(payload));
        stamp(&record);
        appendNow(&record);
    }
}

void eventLogSetWallClock(uint32_t epoch_s) {
    if (s_wall_clock_set) {
        return;
    }
    s_wall_clock_set = true;
    TimeAnchorPayload payload { epoch_s };
    eventLogRecordPayload(RecordType::TIME_ANCHOR, payload);
}

void eventLogRecordHealth(int8_t rssi) {
    HealthPayload payload {};
    payload.rssi = rssi;
    payload.free_internal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    payload.min_free_internal = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
    payload.largest_internal = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    payload.free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    eventLogRecordPayload(RecordType::HEALTH, payload);
}

uint32_t eventLogBootCount() {
    return s_boot_count;
}

bool eventLogEraseAll() {
    esp_core_dump_image_erase();

    portENTER_CRITICAL_SAFE(&s_ram_log_lock);
    ramLogReset();
    portEXIT_CRITICAL_SAFE(&s_ram_log_lock);

    heap_caps_free(s_prev_text);
    s_prev_text = nullptr;
    s_prev_text_len = 0;

    portENTER_CRITICAL(&s_queue_lock);
    Record discard {};
    while (s_queue.pop(&discard)) {
    }
    s_queue.takeDropped();
    portEXIT_CRITICAL(&s_queue_lock);

    if (s_ring == nullptr) {
        return false;
    }
    xSemaphoreTake(s_ring_mutex, portMAX_DELAY);
    bool ok = s_ring->eraseAll();
    xSemaphoreGive(s_ring_mutex);
    return ok;
}

void eventLogForEach(LogRing::Visitor visitor, void* context) {
    if (s_ring == nullptr) {
        return;
    }
    xSemaphoreTake(s_ring_mutex, portMAX_DELAY);
    s_ring->forEach(visitor, context);
    xSemaphoreGive(s_ring_mutex);
}

bool eventLogVisitNextSector(uint32_t* next_sector_seq, LogRing::Visitor visitor, void* context) {
    if (s_ring == nullptr) {
        return false;
    }
    xSemaphoreTake(s_ring_mutex, portMAX_DELAY);
    bool visited = s_ring->visitNextSector(next_sector_seq, visitor, context);
    xSemaphoreGive(s_ring_mutex);
    return visited;
}

const char* eventLogPreviousText(size_t* len) {
    if (len != nullptr) {
        *len = s_prev_text_len;
    }
    return s_prev_text;
}

struct RecentBoots {
    BootSummary* out;
    size_t max;
    size_t count;     // entries filled (oldest first, ring style)
    size_t total;
};

static bool collectBoot(const Record& record, void* context) {
    auto* boots = static_cast<RecentBoots*>(context);
    if (static_cast<RecordType>(record.header.type) != RecordType::BOOT) {
        return true;
    }
    BootPayload payload {};
    if (record.header.payload_len < sizeof(payload)) {
        return true;
    }
    memcpy(&payload, record.payload, sizeof(payload));
    // Keep the last `max` boots in a small ring.
    BootSummary summary { payload.reset_reason, payload.prev_uptime_s };
    boots->out[boots->total % boots->max] = summary;
    boots->total++;
    return true;
}

size_t eventLogRecentBoots(BootSummary* out, size_t max) {
    if (out == nullptr || max == 0) {
        return 0;
    }

    BootSummary ring[8] {};
    size_t ring_max = max < 8 ? max : 8;
    RecentBoots boots { ring, ring_max, 0, 0 };
    eventLogForEach(collectBoot, &boots);

    size_t count = boots.total < ring_max ? boots.total : ring_max;
    for (size_t i = 0; i < count; i++) {
        // Newest first.
        out[i] = ring[(boots.total - 1 - i) % ring_max];
    }
    return count;
}
