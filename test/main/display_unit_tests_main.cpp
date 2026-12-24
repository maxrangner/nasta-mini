#include "unity.h"

void test_display_boot_animation_runs_full_length_before_rendering_state(void);
void test_display_direction_animation_finishes_after_state_changes(void);
void test_display_shows_minutes_for_numeric_departure_text(void);
void test_display_shows_minutes_for_nu_departure_text(void);
void test_display_uses_white_for_departure_five_minutes_after_walk_time(void);
void test_display_moves_toward_green_one_minute_after_walk_time(void);
void test_display_uses_midpoint_color_two_minutes_after_walk_time(void);
void test_display_uses_green_four_minutes_after_walk_time(void);
void test_display_clamps_to_white_beyond_top_of_color_map(void);
void test_display_keeps_global_low_brightness_with_direct_color_map(void);
void test_display_shows_clock_for_clock_departure_text(void);
void test_display_shows_question_for_unknown_departure_text(void);
void test_display_shows_no_departures_for_empty_selected_direction(void);
void test_display_problem_sequence_symbol_5_s_then_words_1_s_each(void);
void test_display_problem_sequence_texts(void);
void test_display_question_is_yellow_words(void);
void test_display_new_message_starts_from_its_symbol(void);
void test_display_bang_sleeping_and_check(void);
void test_display_show_code_animation_lasts_3_s(void);
void test_display_hold_fill_covers_everything(void);
void test_display_setup_code_cycles_marker_then_pairs(void);
void test_display_lockout_shows_cross_for_3_s(void);
void test_text_glyphs_fit_and_look_as_agreed(void);

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_display_boot_animation_runs_full_length_before_rendering_state);
    RUN_TEST(test_display_direction_animation_finishes_after_state_changes);
    RUN_TEST(test_display_shows_minutes_for_numeric_departure_text);
    RUN_TEST(test_display_shows_minutes_for_nu_departure_text);
    RUN_TEST(test_display_uses_white_for_departure_five_minutes_after_walk_time);
    RUN_TEST(test_display_moves_toward_green_one_minute_after_walk_time);
    RUN_TEST(test_display_uses_midpoint_color_two_minutes_after_walk_time);
    RUN_TEST(test_display_uses_green_four_minutes_after_walk_time);
    RUN_TEST(test_display_clamps_to_white_beyond_top_of_color_map);
    RUN_TEST(test_display_keeps_global_low_brightness_with_direct_color_map);
    RUN_TEST(test_display_shows_clock_for_clock_departure_text);
    RUN_TEST(test_display_shows_question_for_unknown_departure_text);
    RUN_TEST(test_display_shows_no_departures_for_empty_selected_direction);
    RUN_TEST(test_display_problem_sequence_symbol_5_s_then_words_1_s_each);
    RUN_TEST(test_display_problem_sequence_texts);
    RUN_TEST(test_display_question_is_yellow_words);
    RUN_TEST(test_display_new_message_starts_from_its_symbol);
    RUN_TEST(test_display_bang_sleeping_and_check);
    RUN_TEST(test_display_show_code_animation_lasts_3_s);
    RUN_TEST(test_display_hold_fill_covers_everything);
    RUN_TEST(test_display_setup_code_cycles_marker_then_pairs);
    RUN_TEST(test_display_lockout_shows_cross_for_3_s);
    RUN_TEST(test_text_glyphs_fit_and_look_as_agreed);

    return UNITY_END();
}
