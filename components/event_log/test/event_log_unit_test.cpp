#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <vector>

#include "log_queue.h"
#include "log_record.h"
#include "log_ring.h"
#include "log_text.h"
#include "unity.h"

using namespace eventlog;

// RAM flash with NOR semantics: erase sets 0xFF, writes can only clear bits.
class FakeFlash : public LogFlash {
public:
    explicit FakeFlash(uint32_t sectors, uint8_t fill = 0xFF)
        : data(sectors * kSectorSize, fill), sectors_(sectors) {}

    bool read(uint32_t offset, void* dst, size_t len) override {
        if (offset + len > data.size()) return false;
        memcpy(dst, &data[offset], len);
        return true;
    }
    bool write(uint32_t offset, const void* src, size_t len) override {
        if (offset + len > data.size()) return false;
        const uint8_t* bytes = static_cast<const uint8_t*>(src);
        for (size_t i = 0; i < len; i++) data[offset + i] &= bytes[i];
        return true;
    }
    bool eraseSector(uint32_t sector) override {
        if (sector >= sectors_) return false;
        memset(&data[sector * kSectorSize], 0xFF, kSectorSize);
        erases++;
        return true;
    }
    bool eraseAll() override {
        std::fill(data.begin(), data.end(), 0xFF);
        return true;
    }
    uint32_t sectorCount() const override { return sectors_; }

    std::vector<uint8_t> data;
    uint32_t erases = 0;

private:
    uint32_t sectors_;
};

struct Collected {
    std::vector<uint32_t> seqs;
    std::vector<uint32_t> values;
};

static bool collect(const Record& record, void* context) {
    auto* c = static_cast<Collected*>(context);
    c->seqs.push_back(record.header.seq);
    uint32_t value = 0;
    memcpy(&value, record.payload, sizeof(value));
    c->values.push_back(value);
    return true;
}

static bool appendValue(LogRing& ring, uint32_t value) {
    Record record {};
    makeRecord(&record, RecordType::HEALTH, &value, sizeof(value));
    return ring.append(&record);
}

void test_ring_formats_garbage_flash_and_reads_back(void)
{
    FakeFlash flash(4, 0x5A);   // old data, nothing valid
    LogRing ring(&flash);

    TEST_ASSERT_TRUE(ring.init());
    TEST_ASSERT_TRUE(appendValue(ring, 11));
    TEST_ASSERT_TRUE(appendValue(ring, 22));

    Collected c;
    ring.forEach(collect, &c);
    TEST_ASSERT_EQUAL_UINT(2, c.values.size());
    TEST_ASSERT_EQUAL_UINT32(11, c.values[0]);
    TEST_ASSERT_EQUAL_UINT32(22, c.values[1]);
    TEST_ASSERT_EQUAL_UINT32(1, c.seqs[0]);
}

void test_ring_wraps_and_keeps_newest_in_order(void)
{
    FakeFlash flash(4);
    LogRing ring(&flash);
    TEST_ASSERT_TRUE(ring.init());

    // 20-byte records: ~204 per sector, so 2000 wraps the 4-sector ring.
    for (uint32_t i = 1; i <= 2000; i++) {
        TEST_ASSERT_TRUE(appendValue(ring, i));
    }

    Collected c;
    ring.forEach(collect, &c);
    TEST_ASSERT_TRUE(c.values.size() > 400);
    TEST_ASSERT_TRUE(c.values.size() < 1000);
    TEST_ASSERT_EQUAL_UINT32(2000, c.values.back());
    for (size_t i = 1; i < c.values.size(); i++) {
        TEST_ASSERT_EQUAL_UINT32(c.values[i - 1] + 1, c.values[i]);
        TEST_ASSERT_EQUAL_UINT32(c.seqs[i - 1] + 1, c.seqs[i]);
    }
}

void test_ring_visits_sector_by_sector_same_as_forEach(void)
{
    FakeFlash flash(4);
    LogRing ring(&flash);
    TEST_ASSERT_TRUE(ring.init());

    // Part of the first round (1 sector), the ring just full, and wrapped.
    uint32_t written = 0;
    for (uint32_t total : { 100u, 800u, 2000u }) {
        while (written < total) {
            TEST_ASSERT_TRUE(appendValue(ring, ++written));
        }
        Collected all;
        ring.forEach(collect, &all);
        Collected pieces;
        uint32_t next = 0;
        uint32_t calls = 0;
        while (ring.visitNextSector(&next, collect, &pieces)) {
            calls++;
        }
        TEST_ASSERT_TRUE(calls <= 4);
        TEST_ASSERT_TRUE(all.values == pieces.values);
        TEST_ASSERT_EQUAL_UINT32(total, pieces.values.back());
    }
}

void test_ring_visit_goes_on_while_the_ring_wraps(void)
{
    FakeFlash flash(4);
    LogRing ring(&flash);
    TEST_ASSERT_TRUE(ring.init());
    uint32_t written = 0;
    while (written < 1000) {
        appendValue(ring, ++written);
    }

    // Records are written between the calls and overwrite the oldest sectors.
    Collected c;
    uint32_t next = 0;
    for (uint32_t call = 0; ring.visitNextSector(&next, collect, &c); call++) {
        if (call == 0) {
            while (written < 1700) {
                appendValue(ring, ++written);
            }
        }
    }
    TEST_ASSERT_EQUAL_UINT32(1700, c.values.back());
    for (size_t i = 1; i < c.values.size(); i++) {
        TEST_ASSERT_TRUE(c.values[i] > c.values[i - 1]);
    }
}

void test_ring_new_log_in_garbage_flash_survives_reboot_and_wrap(void)
{
    FakeFlash flash(4, 0x5A);
    {
        LogRing ring(&flash);
        TEST_ASSERT_TRUE(ring.init());
        TEST_ASSERT_EQUAL_UINT32(1, flash.erases);   // the rest is erased when used
        TEST_ASSERT_TRUE(appendValue(ring, 1));
    }
    LogRing ring(&flash);
    TEST_ASSERT_TRUE(ring.init());
    for (uint32_t i = 2; i <= 2000; i++) {
        TEST_ASSERT_TRUE(appendValue(ring, i));
    }
    Collected c;
    ring.forEach(collect, &c);
    TEST_ASSERT_TRUE(c.values.size() > 400);
    TEST_ASSERT_EQUAL_UINT32(2000, c.values.back());
}

void test_ring_survives_reboot_and_continues_sequence(void)
{
    FakeFlash flash(4);
    {
        LogRing ring(&flash);
        TEST_ASSERT_TRUE(ring.init());
        for (uint32_t i = 1; i <= 300; i++) {
            appendValue(ring, i);
        }
    }

    LogRing ring(&flash);
    TEST_ASSERT_TRUE(ring.init());
    TEST_ASSERT_EQUAL_UINT32(301, ring.nextSeq());
    TEST_ASSERT_TRUE(appendValue(ring, 301));

    Collected c;
    ring.forEach(collect, &c);
    TEST_ASSERT_EQUAL_UINT(301, c.values.size());
    TEST_ASSERT_EQUAL_UINT32(301, c.values.back());
    TEST_ASSERT_EQUAL_UINT32(301, c.seqs.back());
}

void test_ring_skips_torn_write_after_power_cut(void)
{
    FakeFlash flash(4);
    uint32_t torn_offset = 0;
    {
        LogRing ring(&flash);
        TEST_ASSERT_TRUE(ring.init());
        appendValue(ring, 1);
        appendValue(ring, 2);
        // Find the first free byte in sector 0 and leave half a record there.
        for (torn_offset = 16; flash.data[torn_offset] != 0xFF; torn_offset++) {
        }
        flash.data[torn_offset + 3] = 0x00;
        flash.data[torn_offset + 7] = 0x12;
    }

    LogRing ring(&flash);
    TEST_ASSERT_TRUE(ring.init());
    TEST_ASSERT_TRUE(appendValue(ring, 3));

    Collected c;
    ring.forEach(collect, &c);
    TEST_ASSERT_EQUAL_UINT(3, c.values.size());
    TEST_ASSERT_EQUAL_UINT32(1, c.values[0]);
    TEST_ASSERT_EQUAL_UINT32(2, c.values[1]);
    TEST_ASSERT_EQUAL_UINT32(3, c.values[2]);
}

void test_ring_ignores_record_with_bad_crc(void)
{
    FakeFlash flash(4);
    LogRing ring(&flash);
    TEST_ASSERT_TRUE(ring.init());
    appendValue(ring, 1);
    appendValue(ring, 2);
    appendValue(ring, 3);

    // Clear a bit in the second record's payload (20-byte records from offset 16).
    flash.data[16 + 20 + 16] &= 0xFD;   // value 2 -> 0

    Collected c;
    ring.forEach(collect, &c);
    TEST_ASSERT_EQUAL_UINT(2, c.values.size());
    TEST_ASSERT_EQUAL_UINT32(1, c.values[0]);
    TEST_ASSERT_EQUAL_UINT32(3, c.values[1]);
}

void test_ring_erase_all_starts_fresh(void)
{
    FakeFlash flash(4);
    LogRing ring(&flash);
    TEST_ASSERT_TRUE(ring.init());
    appendValue(ring, 1);
    TEST_ASSERT_TRUE(ring.eraseAll());

    Collected c;
    ring.forEach(collect, &c);
    TEST_ASSERT_EQUAL_UINT(0, c.values.size());
    TEST_ASSERT_EQUAL_UINT32(1, ring.nextSeq());
}

void test_queue_folds_repeats_and_counts_drops(void)
{
    PendingQueue queue;
    Record a {};
    Record b {};
    uint8_t reason_a = 201;
    uint8_t reason_b = 15;
    makeRecord(&a, RecordType::WIFI_DISCONNECT, &reason_a, 1);
    makeRecord(&b, RecordType::WIFI_DISCONNECT, &reason_b, 1);

    TEST_ASSERT_TRUE(queue.push(a));
    TEST_ASSERT_TRUE(queue.push(a));
    TEST_ASSERT_TRUE(queue.push(a));
    TEST_ASSERT_TRUE(queue.push(b));
    TEST_ASSERT_EQUAL_UINT(2, queue.size());

    Record out {};
    TEST_ASSERT_TRUE(queue.pop(&out));
    TEST_ASSERT_EQUAL_UINT8(2, out.header.repeat);
    TEST_ASSERT_TRUE(queue.pop(&out));
    TEST_ASSERT_EQUAL_UINT8(0, out.header.repeat);

    for (uint32_t i = 0; i < PendingQueue::kCapacity + 3; i++) {
        Record r {};
        makeRecord(&r, RecordType::HEALTH, &i, sizeof(i));
        queue.push(r);
    }
    TEST_ASSERT_EQUAL_UINT(PendingQueue::kCapacity, queue.size());
    TEST_ASSERT_EQUAL_UINT32(3, queue.takeDropped());
    TEST_ASSERT_EQUAL_UINT32(0, queue.takeDropped());
}

void test_parseHttpDate_reads_sl_date_header(void)
{
    uint32_t epoch = 0;
    TEST_ASSERT_TRUE(parseHttpDate("Tue, 22 Dec 2026 21:30:00 GMT", &epoch));
    TEST_ASSERT_EQUAL_UINT32(1797975000u, epoch);
    TEST_ASSERT_TRUE(parseHttpDate("Thu, 29 Feb 2024 00:00:00 GMT", &epoch));
    TEST_ASSERT_EQUAL_UINT32(1709164800u, epoch);
    TEST_ASSERT_FALSE(parseHttpDate("Tue, 22 Foo 2026 21:30:00 GMT", &epoch));
    TEST_ASSERT_FALSE(parseHttpDate("garbage", &epoch));
    TEST_ASSERT_FALSE(parseHttpDate(nullptr, &epoch));
}

void test_uptimeFromLogTail_uses_last_log_line(void)
{
    const char* text = "I (1234) wifi: start\nW (65432) net: lost\nsome text (99) x\n";
    TEST_ASSERT_EQUAL_UINT32(65, uptimeFromLogTail(text, strlen(text)));
    TEST_ASSERT_EQUAL_UINT32(0, uptimeFromLogTail("no timestamps here", 18));
}

void test_describeRecord_explains_disconnect_without_secrets(void)
{
    WifiDisconnectPayload payload {};
    payload.reason = 201;
    payload.rssi = -71;
    Record record {};
    makeRecord(&record, RecordType::WIFI_DISCONNECT, &payload, sizeof(payload));

    char text[160];
    describeRecord(record, text, sizeof(text));
    TEST_ASSERT_NOT_NULL(strstr(text, "reason 201 (no AP found)"));
    TEST_ASSERT_NOT_NULL(strstr(text, "-71 dBm"));
}

void test_describeRecord_handles_long_crash_backtrace(void)
{
    CrashPayload payload {};
    payload.pc = 0x42001234;
    payload.depth = 16;
    memcpy(payload.task, "networkTas", 10);
    for (int i = 0; i < 16; i++) payload.backtrace[i] = 0x40370000 + i;
    Record record {};
    makeRecord(&record, RecordType::CRASH, &payload, sizeof(payload));

    char text[64];   // deliberately short: must truncate, not overflow
    describeRecord(record, text, sizeof(text));
    TEST_ASSERT_TRUE(strlen(text) < sizeof(text));
    TEST_ASSERT_NOT_NULL(strstr(text, "networkTas"));
}

void test_formatRecordLine_adds_boot_uptime_clock_and_repeats(void)
{
    ClockAnchor clock;
    char text[256];

    // Before the clock is known: boot and uptime only.
    WifiDisconnectPayload lost {};
    lost.reason = 200;
    Record early {};
    makeRecord(&early, RecordType::WIFI_DISCONNECT, &lost, sizeof(lost));
    early.header.boot = 12;
    early.header.uptime_s = 50;
    formatRecordLine(early, &clock, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING_LEN("boot 12  up 0:00:50  Wi-Fi lost", text, 31);
    TEST_ASSERT_NULL(strstr(text, "UTC"));

    // The clock from SL: 2026-12-22 21:30:00 UTC at uptime 100 s.
    TimeAnchorPayload anchor { 1797975000u };
    Record clock_record {};
    makeRecord(&clock_record, RecordType::TIME_ANCHOR, &anchor, sizeof(anchor));
    clock_record.header.boot = 12;
    clock_record.header.uptime_s = 100;
    formatRecordLine(clock_record, &clock, text, sizeof(text));
    TEST_ASSERT_NOT_NULL(strstr(text, "2026-12-22 21:30:00 UTC"));

    // An hour later, five identical drops folded into one record.
    Record later = early;
    later.header.uptime_s = 3700;
    later.header.repeat = 4;
    formatRecordLine(later, &clock, text, sizeof(text));
    TEST_ASSERT_NOT_NULL(strstr(text, "boot 12  up 1:01:40  2026-12-22 22:30:00 UTC  Wi-Fi lost"));
    TEST_ASSERT_NOT_NULL(strstr(text, "(x5)"));

    // The next boot has no clock until its own anchor.
    Record next_boot = early;
    next_boot.header.boot = 13;
    formatRecordLine(next_boot, &clock, text, sizeof(text));
    TEST_ASSERT_NULL(strstr(text, "UTC"));

    // Short buffers truncate, never overflow.
    char tiny[20];
    formatRecordLine(later, &clock, tiny, sizeof(tiny));
    TEST_ASSERT_TRUE(strlen(tiny) < sizeof(tiny));
}

void test_describeRecord_refused_fetch(void)
{
    FetchRefusedPayload payload { 123456 };
    Record record {};
    makeRecord(&record, RecordType::FETCH_REFUSED, &payload, sizeof(payload));
    TEST_ASSERT_EQUAL_UINT(20, recordFlashSize(sizeof(payload)));

    char text[160];
    describeRecord(record, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("SL refused a fetch: HTTP 429, free RAM 123456", text);
}

void test_describeRecord_new_sl_connection(void)
{
    SlConnectionPayload payload {};
    payload.cause = 2;
    payload.previous_requests = 41;
    payload.previous_lifetime_s = 815;
    payload.free_internal = 201000;
    Record record {};
    makeRecord(&record, RecordType::SL_CONNECTION, &payload, sizeof(payload));
    TEST_ASSERT_EQUAL_STRING("sl-connection", recordTypeName(RecordType::SL_CONNECTION));

    char text[160];
    describeRecord(record, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING(
        "new connection to SL: SL had closed the old one (old one: 41 requests, opened 815 s ago), free RAM 201000", text);

    // The first one after start has no connection before it.
    payload = {};
    payload.free_internal = 190000;
    makeRecord(&record, RecordType::SL_CONNECTION, &payload, sizeof(payload));
    describeRecord(record, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("new connection to SL: the first one, free RAM 190000", text);

    payload.connect_tenths = 64;
    makeRecord(&record, RecordType::SL_CONNECTION, &payload, sizeof(payload));
    describeRecord(record, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("new connection to SL: the first one, took 6.4 s, free RAM 190000", text);
    payload.connect_tenths = 0;

    // Many in a row share one record.
    payload.cause = 1;
    payload.unrecorded = 12;
    makeRecord(&record, RecordType::SL_CONNECTION, &payload, sizeof(payload));
    describeRecord(record, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING(
        "new connection to SL: after a failed fetch, free RAM 190000, 12 more since the last note", text);

    char tiny[24];
    describeRecord(record, tiny, sizeof(tiny));
    TEST_ASSERT_TRUE(strlen(tiny) < sizeof(tiny));
}

void test_describeRecord_wifi_rejoin(void)
{
    WifiRejoinPayload payload { 312 };
    Record record {};
    makeRecord(&record, RecordType::WIFI_REJOIN, &payload, sizeof(payload));
    TEST_ASSERT_EQUAL_STRING("wifi-rejoin", recordTypeName(RecordType::WIFI_REJOIN));

    char text[160];
    describeRecord(record, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("joining Wi-Fi again: SL not reached for 312 s", text);
}

void test_describeRecord_night_mode(void)
{
    NightModePayload payload { 1 };
    Record record {};
    makeRecord(&record, RecordType::NIGHT_MODE, &payload, sizeof(payload));
    TEST_ASSERT_EQUAL_STRING("night-mode", recordTypeName(RecordType::NIGHT_MODE));

    char text[160];
    describeRecord(record, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("night mode on: the sun is down in Stockholm", text);

    payload.on = 0;
    makeRecord(&record, RecordType::NIGHT_MODE, &payload, sizeof(payload));
    describeRecord(record, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("night mode off", text);
}

void test_describeRecord_gzip_off(void)
{
    GzipOffPayload payload {};
    payload.reason = static_cast<uint8_t>(GzipOffReason::CHECK_FAILED);
    payload.body_size = 10108;
    Record record {};
    makeRecord(&record, RecordType::GZIP_OFF, &payload, sizeof(payload));
    TEST_ASSERT_EQUAL_STRING("gzip-off", recordTypeName(RecordType::GZIP_OFF));

    char text[160];
    describeRecord(record, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING("compressed replies off until restart: length or CRC didn't match (10108 bytes)", text);
    TEST_ASSERT_EQUAL_STRING("bad compressed data", fetchErrorName(static_cast<uint8_t>(FetchError::BAD_GZIP)));
}

void test_describeRecord_countdown_against_sl(void)
{
    CountdownDiffPayload diff {};
    diff.direction = 2;
    diff.at_stop = 1;
    diff.line = 19;
    diff.seconds_left = 187;
    diff.minutes_apart = 3;
    memcpy(diff.sl_text, "Nu", 3);
    Record record {};
    makeRecord(&record, RecordType::COUNTDOWN_DIFF, &diff, sizeof(diff));
    TEST_ASSERT_EQUAL_UINT(20, sizeof(diff));

    char text[200];
    describeRecord(record, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING(
        "countdown +3 min from SL: direction 2 line 19 (at the stop), 187 s left, SL said \"Nu\"", text);

    // SL's text fills its field: still cut off cleanly.
    memcpy(diff.sl_text, "0123456789", 10);
    diff.minutes_apart = -2;
    diff.at_stop = 0;
    makeRecord(&record, RecordType::COUNTDOWN_DIFF, &diff, sizeof(diff));
    describeRecord(record, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING(
        "countdown -2 min from SL: direction 2 line 19, 187 s left, SL said \"0123456789\"", text);

    CountdownTallyPayload tally { 180, 540, 470, 66, 3, 1 };
    makeRecord(&record, RecordType::COUNTDOWN_TALLY, &tally, sizeof(tally));
    describeRecord(record, text, sizeof(text));
    TEST_ASSERT_EQUAL_STRING(
        "countdown against SL, last hour: 180 replies, 540 compared, 470 same, "
        "66 one lower, 3 one higher, 1 two or more apart", text);
    TEST_ASSERT_EQUAL_STRING("countdown-diff", recordTypeName(RecordType::COUNTDOWN_DIFF));
    TEST_ASSERT_EQUAL_STRING("countdown-tally", recordTypeName(RecordType::COUNTDOWN_TALLY));
    TEST_ASSERT_EQUAL_STRING("empty list while a train is still to come",
                             fetchErrorName(static_cast<uint8_t>(FetchError::EMPTY_LIST)));
}
