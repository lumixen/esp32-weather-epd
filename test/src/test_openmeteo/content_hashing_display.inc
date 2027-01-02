/* Unit tests for the hash-only drawing pass of the display wrapper.
 * Copyright (C) 2026  Igor Novgorodov
 *
 * GPL-3.0, see LICENSE.
 */

#include <algorithm>
#include <cstdint>
#include <vector>
#include <unity.h>

#include "config.h"
#include "display_utils.h"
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

// Hash of a pass that draws only a black 12x12 box, which Adafruit GFX fills
// column by column.
static uint32_t hashBox(int16_t x, int16_t y) {
  display.beginContentHash();
  display.fillRect(x, y, 12, 12, GxEPD_BLACK);
  return display.endContentHash();
}

static void test_shape_moved_sideways_changes_the_hash(void) {
  // These two collided when x entered the hash in the upper half of a word.
  TEST_ASSERT_NOT_EQUAL(hashBox(114, 80), hashBox(194, 80));
  TEST_ASSERT_NOT_EQUAL(hashBox(114, 80), hashBox(114, 160));
  // No two positions of the box along a row share a hash.
  std::vector<uint32_t> hashes;
  for (int16_t x = 0; x + 12 <= DISP_WIDTH; ++x) {
    hashes.push_back(hashBox(x, 80));
  }
  std::sort(hashes.begin(), hashes.end());
  TEST_ASSERT_TRUE(std::adjacent_find(hashes.begin(), hashes.end()) == hashes.end());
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

static void test_status_bar_hash_follows_the_battery_color(void) {
#if BATTERY_MONITORING
  // Either side of the warning voltage the icon is the same, so the hash may
  // differ only where the panel draws the battery in another color.
  const uint32_t above = WARN_BATTERY_VOLTAGE + 1;
  const uint32_t below = WARN_BATTERY_VOLTAGE - 1;
  TEST_ASSERT_EQUAL_PTR(getBatBitmap24(calcBatPercent(above, MIN_BATTERY_VOLTAGE, MAX_BATTERY_VOLTAGE)),
                        getBatBitmap24(calcBatPercent(below, MIN_BATTERY_VOLTAGE, MAX_BATTERY_VOLTAGE)));
  const bool sameColor = statusBarBatteryColor(above) == statusBarBatteryColor(below);
  const bool sameHash = hashStatusBar("", -55, above) == hashStatusBar("", -55, below);
  TEST_ASSERT_EQUAL(sameColor, sameHash);
#if defined(EPD_PANEL_GENERIC_BW_V1) || defined(EPD_PANEL_GENERIC_BW_V2)
  TEST_ASSERT_TRUE(sameHash);  // one color to draw with: no refresh for crossing the warning voltage
#endif
#else
  TEST_IGNORE_MESSAGE("battery monitoring is off in this configuration");
#endif
}

void registerTests() {
  test_harness::selectCallbacks(setUp, tearDown);
  RUN_TEST(content_hashing_display_tests::test_same_drawing_gives_the_same_hash);
  RUN_TEST(content_hashing_display_tests::test_changed_text_changes_the_hash);
  RUN_TEST(content_hashing_display_tests::test_moved_shape_changes_the_hash);
  RUN_TEST(content_hashing_display_tests::test_shape_moved_sideways_changes_the_hash);
  RUN_TEST(content_hashing_display_tests::test_pixel_position_and_color_enter_the_hash);
  RUN_TEST(content_hashing_display_tests::test_fill_enters_the_hash);
  RUN_TEST(content_hashing_display_tests::test_pass_ends_with_end_content_hash);
  RUN_TEST(content_hashing_display_tests::test_status_bar_hash_ignores_small_reading_changes);
  RUN_TEST(content_hashing_display_tests::test_status_bar_hash_follows_what_the_icons_show);
  RUN_TEST(content_hashing_display_tests::test_status_bar_hash_follows_the_battery_color);
}

}  // namespace content_hashing_display_tests
