#include "unity.h"

void test_ring_formats_garbage_flash_and_reads_back(void);
void test_ring_wraps_and_keeps_newest_in_order(void);
void test_ring_visits_sector_by_sector_same_as_forEach(void);
void test_ring_visit_goes_on_while_the_ring_wraps(void);
void test_ring_new_log_in_garbage_flash_survives_reboot_and_wrap(void);
void test_ring_survives_reboot_and_continues_sequence(void);
void test_ring_skips_torn_write_after_power_cut(void);
void test_ring_ignores_record_with_bad_crc(void);
void test_ring_erase_all_starts_fresh(void);
void test_queue_folds_repeats_and_counts_drops(void);
void test_parseHttpDate_reads_sl_date_header(void);
void test_uptimeFromLogTail_uses_last_log_line(void);
void test_describeRecord_explains_disconnect_without_secrets(void);
void test_describeRecord_handles_long_crash_backtrace(void);
void test_describeRecord_refused_fetch(void);
void test_describeRecord_new_sl_connection(void);
void test_describeRecord_gzip_off(void);
void test_describeRecord_wifi_rejoin(void);
void test_describeRecord_night_mode(void);
void test_describeRecord_countdown_against_sl(void);
void test_formatRecordLine_adds_boot_uptime_clock_and_repeats(void);

void setUp(void)
{
}

void tearDown(void)
{
}

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_ring_formats_garbage_flash_and_reads_back);
    RUN_TEST(test_ring_wraps_and_keeps_newest_in_order);
    RUN_TEST(test_ring_visits_sector_by_sector_same_as_forEach);
    RUN_TEST(test_ring_visit_goes_on_while_the_ring_wraps);
    RUN_TEST(test_ring_new_log_in_garbage_flash_survives_reboot_and_wrap);
    RUN_TEST(test_ring_survives_reboot_and_continues_sequence);
    RUN_TEST(test_ring_skips_torn_write_after_power_cut);
    RUN_TEST(test_ring_ignores_record_with_bad_crc);
    RUN_TEST(test_ring_erase_all_starts_fresh);
    RUN_TEST(test_queue_folds_repeats_and_counts_drops);
    RUN_TEST(test_parseHttpDate_reads_sl_date_header);
    RUN_TEST(test_uptimeFromLogTail_uses_last_log_line);
    RUN_TEST(test_describeRecord_explains_disconnect_without_secrets);
    RUN_TEST(test_describeRecord_handles_long_crash_backtrace);
    RUN_TEST(test_describeRecord_refused_fetch);
    RUN_TEST(test_describeRecord_new_sl_connection);
    RUN_TEST(test_describeRecord_gzip_off);
    RUN_TEST(test_describeRecord_wifi_rejoin);
    RUN_TEST(test_describeRecord_night_mode);
    RUN_TEST(test_describeRecord_countdown_against_sl);
    RUN_TEST(test_formatRecordLine_adds_boot_uptime_clock_and_repeats);

    return UNITY_END();
}
