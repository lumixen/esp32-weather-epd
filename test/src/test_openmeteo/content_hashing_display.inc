/* Unit tests for the hash-only drawing pass of the display wrapper.
 * Copyright (C) 2026  Igor Novgorodov
 *
 * GPL-3.0, see LICENSE.
 */

#include <unity.h>

#include "config.h"
#include "renderer.h"
#include "../test_harness.h"

namespace content_hashing_display_tests {

void setUp(void) {
  prepareDisplayCanvas();
  display.setFont(nullptr);  // built-in font; the tests do not depend on the configured one
}
void tearDown(void) {
  if (display.isContentHashing()) {
    display.endContentHash();
  }
}

// Hash of a pass that draws a small screen: a value, a rule and a filled box.
static uint32_t hashScreen(const char *value, int16_t boxX) {
  display.beginContentHash();
  drawString(20, 40, value, LEFT);
  display.drawLine(0, 60, 200, 60, GxEPD_BLACK);
  display.fillRect(boxX, 80, 12, 12, GxEPD_BLACK);
  return display.endContentHash();
}

static uint32_t hashStatusBar(const char *status, int rssi, uint32_t batteryVoltage) {
  display.beginContentHash();
  addStatusBarToContentHash(status, rssi, batteryVoltage);
  return display.endContentHash();
}

static void test_same_drawing_gives_the_same_hash(void) {
  const uint32_t first = hashScreen("21.5", 30);
  const uint32_t second = hashScreen("21.5", 30);
  TEST_ASSERT_NOT_EQUAL(0, first);
  TEST_ASSERT_EQUAL_UINT32(first, second);
}

static void test_changed_text_changes_the_hash(void) {
  TEST_ASSERT_NOT_EQUAL(hashScreen("21.5", 30), hashScreen("21.6", 30));
}

static void test_moved_shape_changes_the_hash(void) {
  TEST_ASSERT_NOT_EQUAL(hashScreen("21.5", 30), hashScreen("21.5", 31));
}

static void test_pixel_position_and_color_enter_the_hash(void) {
  display.beginContentHash();
  display.drawPixel(10, 20, GxEPD_BLACK);
  const uint32_t reference = display.endContentHash();

  display.beginContentHash();
  display.drawPixel(20, 10, GxEPD_BLACK);
  TEST_ASSERT_NOT_EQUAL(reference, display.endContentHash());

  display.beginContentHash();
  display.drawPixel(10, 20, GxEPD_WHITE);
  TEST_ASSERT_NOT_EQUAL(reference, display.endContentHash());

  // Pixels outside the visible area count as well: the pass hashes what the
  // drawing code asks for, before any clipping.
  display.beginContentHash();
  display.drawPixel(10, 20, GxEPD_BLACK);
  display.drawPixel(-1, DISP_HEIGHT + 5, GxEPD_BLACK);
  TEST_ASSERT_NOT_EQUAL(reference, display.endContentHash());
}

static void test_fill_enters_the_hash(void) {
  display.beginContentHash();
  const uint32_t empty = display.endContentHash();

  display.beginContentHash();
  display.fillScreen(GxEPD_WHITE);
  TEST_ASSERT_NOT_EQUAL(empty, display.endContentHash());
}

static void test_pass_ends_with_end_content_hash(void) {
  TEST_ASSERT_FALSE(display.isContentHashing());
  display.beginContentHash();
  TEST_ASSERT_TRUE(display.isContentHashing());
  const uint32_t empty = display.endContentHash();
  TEST_ASSERT_FALSE(display.isContentHashing());

  // Outside a pass nothing is added to the hash of the next one.
  const uint8_t data[] = {1, 2, 3};
  display.addToContentHash(data, sizeof(data));
  display.beginContentHash();
  TEST_ASSERT_EQUAL_UINT32(empty, display.endContentHash());
}

static void test_status_bar_hash_ignores_small_reading_changes(void) {
  // Same signal step (good: -60..-51 dBm) and the same battery icon.
  TEST_ASSERT_EQUAL_UINT32(hashStatusBar("", -55, 4000), hashStatusBar("", -58, 4004));
}

static void test_status_bar_hash_follows_what_the_icons_show(void) {
  const uint32_t reference = hashStatusBar("", -55, 4000);
  TEST_ASSERT_NOT_EQUAL(reference, hashStatusBar("", -75, 4000));            // weaker signal step
  TEST_ASSERT_NOT_EQUAL(reference, hashStatusBar("Time error", -55, 4000));  // status message
#if BATTERY_MONITORING
  TEST_ASSERT_NOT_EQUAL(reference, hashStatusBar("", -55, 3500));  // emptier battery icon
#endif
}

void registerTests() {
  test_harness::selectCallbacks(setUp, tearDown);
  RUN_TEST(content_hashing_display_tests::test_same_drawing_gives_the_same_hash);
  RUN_TEST(content_hashing_display_tests::test_changed_text_changes_the_hash);
  RUN_TEST(content_hashing_display_tests::test_moved_shape_changes_the_hash);
  RUN_TEST(content_hashing_display_tests::test_pixel_position_and_color_enter_the_hash);
  RUN_TEST(content_hashing_display_tests::test_fill_enters_the_hash);
  RUN_TEST(content_hashing_display_tests::test_pass_ends_with_end_content_hash);
  RUN_TEST(content_hashing_display_tests::test_status_bar_hash_ignores_small_reading_changes);
  RUN_TEST(content_hashing_display_tests::test_status_bar_hash_follows_what_the_icons_show);
}

}  // namespace content_hashing_display_tests
