/* Unit tests for the sun and moon states cached across deep sleep.
 * Copyright (C) 2026  Igor Novgorodov
 *
 * GPL-3.0, see LICENSE.
 */

#include <cstdlib>
#include <ctime>
#include <unity.h>

#include "moon_tools.h"
#include "sun_tools.h"
#include "../test_harness.h"

namespace astro_cache_tests {

void setUp(void) {
  // The QEMU image does not ship IANA zoneinfo files; this POSIX TZ string is
  // the equivalent of Europe/London.
  setenv("TZ", "GMT0BST,M3.5.0/1,M10.5.0/2", 1);
  tzset();
}
void tearDown(void) {
  unsetenv("TZ");
  tzset();
}

static constexpr float kLondonLatitude = 51.5072f;
static constexpr float kLondonLongitude = -0.1276f;
static constexpr float kNewYorkLatitude = 40.7128f;
static constexpr float kNewYorkLongitude = -74.0060f;
static constexpr time_t kHour = 3600;
static constexpr time_t kDay = 86400;
// Dates the other suites do not use, so that no earlier test has filled the
// caches for them.
static constexpr time_t kSunNoon = 1789214400LL;     // 2026-09-12 12:00 UTC
static constexpr time_t kMoonWindow = 1791806400LL;  // 2026-10-12 12:00 UTC, start of an hour

static void assertSunEqual(const sun_state_t &expected, const sun_state_t &actual) {
  TEST_ASSERT_EQUAL_INT64(expected.sunrise, actual.sunrise);
  TEST_ASSERT_EQUAL_INT64(expected.sunset, actual.sunset);
}

static void assertMoonEqual(const moon_state_t &expected, const moon_state_t &actual) {
  TEST_ASSERT_EQUAL_INT64(expected.moonrise, actual.moonrise);
  TEST_ASSERT_EQUAL_INT64(expected.moonset, actual.moonset);
  TEST_ASSERT_EQUAL_FLOAT(expected.phase, actual.phase);
}

static void test_sun_cache_serves_the_whole_local_day(void) {
  const sun_state_t expected = getSunState(kLondonLatitude, kLondonLongitude, kSunNoon);
  TEST_ASSERT_TRUE(expected.sunrise != 0);

  // Early morning, afternoon and late evening of the same local day.
  assertSunEqual(expected, getSunStateCached(kLondonLatitude, kLondonLongitude, kSunNoon - 9 * kHour));
  assertSunEqual(expected, getSunStateCached(kLondonLatitude, kLondonLongitude, kSunNoon + 3 * kHour));
  assertSunEqual(expected, getSunStateCached(kLondonLatitude, kLondonLongitude, kSunNoon + 10 * kHour));
}

static void test_sun_cache_recomputes_on_the_next_day(void) {
  const sun_state_t today = getSunStateCached(kLondonLatitude, kLondonLongitude, kSunNoon);
  const sun_state_t tomorrow = getSunStateCached(kLondonLatitude, kLondonLongitude, kSunNoon + kDay);

  assertSunEqual(getSunState(kLondonLatitude, kLondonLongitude, kSunNoon + kDay), tomorrow);
  TEST_ASSERT_TRUE(tomorrow.sunrise > today.sunrise + 23 * kHour);
}

static void test_sun_cache_recomputes_for_other_coordinates(void) {
  const sun_state_t london = getSunStateCached(kLondonLatitude, kLondonLongitude, kSunNoon);
  const sun_state_t newYork = getSunStateCached(kNewYorkLatitude, kNewYorkLongitude, kSunNoon);

  assertSunEqual(getSunState(kNewYorkLatitude, kNewYorkLongitude, kSunNoon), newYork);
  TEST_ASSERT_TRUE(newYork.sunrise != london.sunrise);
}

static bool moonDiffers(const moon_state_t &a, const moon_state_t &b) {
  return a.moonrise != b.moonrise || a.moonset != b.moonset || a.phase != b.phase;
}

static void test_moon_cache_serves_the_whole_window(void) {
  const time_t early = kMoonWindow + 60;
  const time_t late = kMoonWindow + MOON_STATE_CACHE_SECONDS - 60;
  const moon_state_t first = getMoonStateCached(kLondonLatitude, kLondonLongitude, early);
  assertMoonEqual(getMoonState(kLondonLatitude, kLondonLongitude, early), first);

  // The uncached state at the end of the window differs from the one at its
  // start (the rise and set times it finds shift by seconds with the query
  // time), so returning the first result shows that the cache served it. If
  // this precondition ever fails, pick other times: it says nothing about the
  // cache.
  TEST_ASSERT_TRUE(moonDiffers(first, getMoonState(kLondonLatitude, kLondonLongitude, late)));
  assertMoonEqual(first, getMoonStateCached(kLondonLatitude, kLondonLongitude, late));
}

static void test_moon_cache_recomputes_in_the_next_window(void) {
  const moon_state_t first = getMoonStateCached(kLondonLatitude, kLondonLongitude, kMoonWindow + 60);
  const time_t nextWindow = kMoonWindow + MOON_STATE_CACHE_SECONDS + 60;
  const moon_state_t fresh = getMoonState(kLondonLatitude, kLondonLongitude, nextWindow);

  // Same precondition as above: only a state that differs from the cached one
  // can show that the next window was computed anew.
  TEST_ASSERT_TRUE(moonDiffers(first, fresh));
  assertMoonEqual(fresh, getMoonStateCached(kLondonLatitude, kLondonLongitude, nextWindow));
}

static void test_moon_cache_recomputes_for_other_coordinates(void) {
  const time_t now = kMoonWindow + 120;
  getMoonStateCached(kLondonLatitude, kLondonLongitude, now);
  const moon_state_t newYork = getMoonStateCached(kNewYorkLatitude, kNewYorkLongitude, now);

  assertMoonEqual(getMoonState(kNewYorkLatitude, kNewYorkLongitude, now), newYork);
}

void registerTests() {
  test_harness::selectCallbacks(setUp, tearDown);
  RUN_TEST(astro_cache_tests::test_sun_cache_serves_the_whole_local_day);
  RUN_TEST(astro_cache_tests::test_sun_cache_recomputes_on_the_next_day);
  RUN_TEST(astro_cache_tests::test_sun_cache_recomputes_for_other_coordinates);
  RUN_TEST(astro_cache_tests::test_moon_cache_serves_the_whole_window);
  RUN_TEST(astro_cache_tests::test_moon_cache_recomputes_in_the_next_window);
  RUN_TEST(astro_cache_tests::test_moon_cache_recomputes_for_other_coordinates);
}

}  // namespace astro_cache_tests
