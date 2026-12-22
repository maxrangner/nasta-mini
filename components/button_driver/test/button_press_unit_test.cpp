#include "unity.h"
#include "button_driver.h"

void test_button_release_thresholds(void) {
    TEST_ASSERT_EQUAL(BTN_SHORT_PRESS, button_classify_release(0, 500, 3000));
    TEST_ASSERT_EQUAL(BTN_SHORT_PRESS, button_classify_release(499, 500, 3000));
    TEST_ASSERT_EQUAL(BTN_PRESS_CANCEL, button_classify_release(500, 500, 3000));
    TEST_ASSERT_EQUAL(BTN_PRESS_CANCEL, button_classify_release(2999, 500, 3000));
    TEST_ASSERT_EQUAL(BTN_LONG_PRESS, button_classify_release(3000, 500, 3000));
    TEST_ASSERT_EQUAL(BTN_LONG_PRESS, button_classify_release(60000, 500, 3000));
}
