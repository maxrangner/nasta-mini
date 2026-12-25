#include "unity.h"

void test_display_shows_the_same_frames_as_v1_1(void);
void test_display_shows_the_same_frames_when_updated_every_20_ms(void);
void test_display_goes_by_the_clock_not_by_the_number_of_updates(void);
void test_display_sends_the_frame_turned_when_rotated(void);
void test_display_boot_animation_runs_full_length_before_rendering_state(void);
void test_slide_moves_one_frame_out_and_the_other_in(void);
void test_display_direction_change_slides_the_arrows_way(void);
void test_display_direction_change_again_slides_out_what_shows(void);
void test_display_direction_change_slides_in_whatever_the_new_direction_shows(void);
void test_display_show_code_animation_lasts_3_s(void);
void test_display_lockout_shows_cross_for_3_s(void);
void test_display_hold_fill_covers_everything(void);
void test_display_ripple_goes_out_from_the_centre_in_four_rings(void);
void test_display_ripple_inverts_what_is_shown(void);
void test_display_ripple_shows_on_every_layer_and_at_low_brightness(void);
void test_display_ripple_starts_again_on_a_new_press(void);
void test_display_shows_minutes_for_numeric_departure_text(void);
void test_display_shows_minutes_for_nu_departure_text(void);
void test_display_colours_by_minutes_to_spare(void);
void test_display_shows_30_plus_above_30_minutes(void);
void test_display_colours_by_minutes_to_spare_at_low_brightness(void);
void test_display_low_brightness_is_led_value_2(void);
void test_display_shows_clock_for_clock_departure_text(void);
void test_display_shows_question_for_unknown_departure_text(void);
void test_display_shows_no_departures_for_empty_selected_direction(void);
void test_display_night_look_is_the_dimmest_and_numbers_are_red(void);
void test_display_night_look_never_goes_above_led_value_1(void);
void test_display_problem_sequence_symbol_5_s_then_words_1_s_each(void);
void test_display_problem_sequence_texts(void);
void test_display_question_is_yellow_words(void);
void test_display_new_message_starts_from_its_symbol(void);
void test_display_bang_sleeping_and_check(void);
void test_display_setup_code_cycles_marker_then_pairs(void);
void test_display_is_dark_before_boot(void);
void test_text_glyphs_fit_and_look_as_agreed(void);

int main(void)
{
    UNITY_BEGIN();

    RUN_TEST(test_display_shows_the_same_frames_as_v1_1);
    RUN_TEST(test_display_shows_the_same_frames_when_updated_every_20_ms);
    RUN_TEST(test_display_goes_by_the_clock_not_by_the_number_of_updates);
    RUN_TEST(test_display_sends_the_frame_turned_when_rotated);
    RUN_TEST(test_display_boot_animation_runs_full_length_before_rendering_state);
    RUN_TEST(test_slide_moves_one_frame_out_and_the_other_in);
    RUN_TEST(test_display_direction_change_slides_the_arrows_way);
    RUN_TEST(test_display_direction_change_again_slides_out_what_shows);
    RUN_TEST(test_display_direction_change_slides_in_whatever_the_new_direction_shows);
    RUN_TEST(test_display_show_code_animation_lasts_3_s);
    RUN_TEST(test_display_lockout_shows_cross_for_3_s);
    RUN_TEST(test_display_hold_fill_covers_everything);
    RUN_TEST(test_display_ripple_goes_out_from_the_centre_in_four_rings);
    RUN_TEST(test_display_ripple_inverts_what_is_shown);
    RUN_TEST(test_display_ripple_shows_on_every_layer_and_at_low_brightness);
    RUN_TEST(test_display_ripple_starts_again_on_a_new_press);
    RUN_TEST(test_display_shows_minutes_for_numeric_departure_text);
    RUN_TEST(test_display_shows_minutes_for_nu_departure_text);
    RUN_TEST(test_display_colours_by_minutes_to_spare);
    RUN_TEST(test_display_shows_30_plus_above_30_minutes);
    RUN_TEST(test_display_colours_by_minutes_to_spare_at_low_brightness);
    RUN_TEST(test_display_low_brightness_is_led_value_2);
    RUN_TEST(test_display_shows_clock_for_clock_departure_text);
    RUN_TEST(test_display_shows_question_for_unknown_departure_text);
    RUN_TEST(test_display_shows_no_departures_for_empty_selected_direction);
    RUN_TEST(test_display_night_look_is_the_dimmest_and_numbers_are_red);
    RUN_TEST(test_display_night_look_never_goes_above_led_value_1);
    RUN_TEST(test_display_problem_sequence_symbol_5_s_then_words_1_s_each);
    RUN_TEST(test_display_problem_sequence_texts);
    RUN_TEST(test_display_question_is_yellow_words);
    RUN_TEST(test_display_new_message_starts_from_its_symbol);
    RUN_TEST(test_display_bang_sleeping_and_check);
    RUN_TEST(test_display_setup_code_cycles_marker_then_pairs);
    RUN_TEST(test_display_is_dark_before_boot);
    RUN_TEST(test_text_glyphs_fit_and_look_as_agreed);

    return UNITY_END();
}
