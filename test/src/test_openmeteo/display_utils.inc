/* Unit tests for alert icon category selection (getAlertCategory).
 *
 * The terminology lists live in the locale includes; getAlertCategory maps
 * the event text to the icon category used by the renderer. Events reach
 * this function lowercased (drawAlerts runs filterAlerts first), so the
 * fixtures mirror that.
 *
 * Copyright (C) 2026  Max Bodaniuk
 *
 * GPL-3.0, see LICENSE.
 */

#include <unity.h>

#include "data_models.h"
#include "display_utils.h"
#include "../test_harness.h"

namespace display_utils_tests {

void setUp(void) {}
void tearDown(void) {}

static weather_alert_t makeAlert(const char *event) {
  weather_alert_t alert = {};
  alert.event = event;
  return alert;
}

static void test_encoded_event_falls_back_to_tag(void) {
  weather_alert_t alert = makeAlert("awareness_type=1, awareness_level=2");
  alert.tags = "wind";
  TEST_ASSERT_EQUAL_STRING("wind", getAlertDisplayLabel(alert).c_str());
}

static void test_readable_event_is_preferred_over_tag(void) {
  weather_alert_t alert = makeAlert("Yellow Wind Warning");
  alert.tags = "wind";
  TEST_ASSERT_EQUAL_STRING("Yellow Wind Warning", getAlertDisplayLabel(alert).c_str());
}

static void test_empty_event_falls_back_to_tag(void) {
  weather_alert_t alert = makeAlert("");
  alert.tags = "rain";
  TEST_ASSERT_EQUAL_STRING("rain", getAlertDisplayLabel(alert).c_str());
}

/* A squall is a wind hazard: it must resolve to the strong wind icon (the
 * MeteoAlarm feed titles these entries "Wind Warning"). */
static void test_squall_is_strong_wind(void) {
  weather_alert_t alert = makeAlert("yellow squall warning");
  alert.event.toLowerCase();
  TEST_ASSERT_EQUAL(alert_category::STRONG_WIND, getAlertCategory(alert));
}

static void test_wind_is_strong_wind(void) {
  weather_alert_t alert = makeAlert("yellow wind warning");
  alert.event.toLowerCase();
  TEST_ASSERT_EQUAL(alert_category::STRONG_WIND, getAlertCategory(alert));
}

/* A squall line is a line of thunderstorms: it must keep resolving to
 * LIGHTNING, which is checked before STRONG_WIND in getAlertCategory. */
static void test_squall_line_is_lightning(void) {
  weather_alert_t alert = makeAlert("yellow squall line warning");
  alert.event.toLowerCase();
  TEST_ASSERT_EQUAL(alert_category::LIGHTNING, getAlertCategory(alert));
}

/* Unmatched events fall back to the generic warning icon. */
static void test_unmatched_is_not_found(void) {
  weather_alert_t alert = makeAlert("yellow dangerous warning");
  alert.event.toLowerCase();
  TEST_ASSERT_EQUAL(alert_category::NOT_FOUND, getAlertCategory(alert));
}

void registerTests() {
  test_harness::selectCallbacks(setUp, tearDown);
  RUN_TEST(display_utils_tests::test_encoded_event_falls_back_to_tag);
  RUN_TEST(display_utils_tests::test_readable_event_is_preferred_over_tag);
  RUN_TEST(display_utils_tests::test_empty_event_falls_back_to_tag);
  RUN_TEST(display_utils_tests::test_squall_is_strong_wind);
  RUN_TEST(display_utils_tests::test_wind_is_strong_wind);
  RUN_TEST(display_utils_tests::test_squall_line_is_lightning);
  RUN_TEST(display_utils_tests::test_unmatched_is_not_found);
}

}  // namespace display_utils_tests
