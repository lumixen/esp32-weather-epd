/* Unit tests for the wake schedule and the screen age limit.
 * Copyright (C) 2026  Igor Novgorodov
 *
 * GPL-3.0, see LICENSE.
 */

#include <cstdint>
#include <time.h>
#include <unity.h>

#include "wake_schedule.h"
#include "../test_harness.h"

namespace wake_schedule_tests {

void setUp(void) {}
void tearDown(void) {}

// The schedule every test states explicitly: a wake every 10 minutes, and a
// night pause from midnight to 6:00 unless a test says otherwise.
static constexpr int INTERVAL_MINUTES = 10;
static constexpr int BED_HOUR = 0;
static constexpr int WAKE_HOUR = 6;

static constexpr time_t MINUTE = 60;
static constexpr time_t HOUR = 3600;

// Seconds into the day, used both as a local time of day and as a clock value.
static time_t dayTime(int hour, int minute, int second) { return hour * HOUR + minute * MINUTE + second; }

static tm timeOfDay(time_t seconds) {
  tm t = {};
  t.tm_hour = static_cast<int>(seconds / HOUR % 24);
  t.tm_min = static_cast<int>(seconds / MINUTE % 60);
  t.tm_sec = static_cast<int>(seconds % MINUTE);
  return t;
}

static uint64_t untilWake(time_t now, int intervalMinutes = INTERVAL_MINUTES, int bedHour = BED_HOUR,
                          int wakeHour = WAKE_HOUR) {
  return secondsUntilNextWake(timeOfDay(now), intervalMinutes, bedHour, wakeHour);
}

// Whether a screen drawn at `shownAt` stays at the wake `now`, on the schedule
// above.
static bool screenStays(time_t shownAt, time_t now, int maxAgeMinutes) {
  return screenFreshUntilNextWake(shownAt, now, untilWake(now), maxAgeMinutes);
}

static void test_wake_is_aligned_to_the_interval(void) {
  TEST_ASSERT_EQUAL_UINT64(596, untilWake(dayTime(10, 0, 4)));  // 10:10:00
  TEST_ASSERT_EQUAL_UINT64(180, untilWake(dayTime(10, 7, 0)));  // 10:10:00
  TEST_ASSERT_EQUAL_UINT64(600, untilWake(dayTime(10, 0, 0)));  // 10:10:00
  // Alignments count from the wake hour: with 45 minutes, 6:00, 6:45, 7:30, ...
  TEST_ASSERT_EQUAL_UINT64(20 * MINUTE, untilWake(dayTime(7, 10, 0), 45));  // 7:30:00
}

static void test_alignment_too_close_is_skipped(void) {
  TEST_ASSERT_EQUAL_UINT64(120, untilWake(dayTime(10, 8, 0)));        // 2 minutes left: 10:10:00
  TEST_ASSERT_EQUAL_UINT64(119 + 600, untilWake(dayTime(10, 8, 1)));  // less: 10:20:00
  TEST_ASSERT_EQUAL_UINT64(2 + 600, untilWake(dayTime(10, 9, 58)));   // woke 2 s early: 10:20:00
  // With an hour between wakes the last 5% of it are more than 2 minutes.
  TEST_ASSERT_EQUAL_UINT64(180, untilWake(dayTime(10, 57, 0), 60));         // 95% gone: 11:00:00
  TEST_ASSERT_EQUAL_UINT64(179 + 3600, untilWake(dayTime(10, 57, 1), 60));  // more: 12:00:00
}

static void test_night_pause_moves_the_wake_to_the_wake_hour(void) {
  TEST_ASSERT_EQUAL_UINT64(596, untilWake(dayTime(23, 40, 4)));                         // 23:50:00
  TEST_ASSERT_EQUAL_UINT64(6 * HOUR + 10 * MINUTE - 4, untilWake(dayTime(23, 50, 4)));  // 6:00:00
  TEST_ASSERT_EQUAL_UINT64(3 * HOUR + 30 * MINUTE, untilWake(dayTime(2, 30, 0)));       // 6:00:00
  TEST_ASSERT_EQUAL_UINT64(596, untilWake(dayTime(6, 0, 4)));                           // 6:10:00
  // A pause within one day, and none at all.
  TEST_ASSERT_EQUAL_UINT64(2 * HOUR + 10 * MINUTE, untilWake(dayTime(12, 50, 0), 10, 13, 15));  // 15:00:00
  TEST_ASSERT_EQUAL_UINT64(596, untilWake(dayTime(23, 50, 4), 10, 6, 6));                       // 0:00:00
}

static void test_screen_stays_while_within_the_limit_at_the_next_wake(void) {
  // Drawn 6 s into the 10:00 wake, with a 20 minute limit.
  const time_t shownAt = dayTime(10, 0, 6);
  TEST_ASSERT_TRUE(screenStays(shownAt, dayTime(10, 10, 4), 20));   // 19:54 old at 10:20
  TEST_ASSERT_FALSE(screenStays(shownAt, dayTime(10, 20, 4), 20));  // would be 29:54 old at 10:30
  // With an hour's limit it is replaced at the sixth wake after it.
  TEST_ASSERT_TRUE(screenStays(shownAt, dayTime(10, 50, 4), 60));
  TEST_ASSERT_FALSE(screenStays(shownAt, dayTime(11, 0, 4), 60));
}

static void test_screen_age_limit_is_exact_at_the_boundary(void) {
  const time_t now = dayTime(10, 10, 4);                        // next wake at 10:20:00
  TEST_ASSERT_TRUE(screenStays(dayTime(10, 0, 0), now, 20));    // exactly 20 minutes old then
  TEST_ASSERT_FALSE(screenStays(dayTime(9, 59, 59), now, 20));  // one second over
}

static void test_screen_drawn_off_schedule_does_not_outlive_the_limit(void) {
  // Drawn at 10:07 after a reset: at 10:20 it is 13 minutes old, but it would
  // be 23 minutes old at 10:30, over a 20 minute limit.
  const time_t shownAt = dayTime(10, 7, 0);
  TEST_ASSERT_TRUE(screenStays(shownAt, dayTime(10, 10, 4), 20));
  TEST_ASSERT_FALSE(screenStays(shownAt, dayTime(10, 20, 4), 20));
  // Drawn at 10:08:30, when the 10:10 wake is skipped: 11:30 old at 10:20.
  TEST_ASSERT_FALSE(screenStays(dayTime(10, 8, 30), dayTime(10, 20, 4), 20));
}

static void test_last_wake_before_the_night_pause_replaces_the_screen(void) {
  // At 23:50 the next wake is at 6:00, when a screen drawn at 23:40 would be
  // over six hours old.
  const time_t shownAt = dayTime(23, 40, 6);
  TEST_ASSERT_FALSE(screenStays(shownAt, dayTime(23, 50, 4), 60));
  // The wake before that one is followed by a normal interval.
  TEST_ASSERT_TRUE(screenStays(dayTime(23, 30, 6), dayTime(23, 40, 4), 60));
  // A limit longer than the pause lets the screen stay over the night.
  TEST_ASSERT_TRUE(screenStays(shownAt, dayTime(23, 50, 4), 7 * 60));
  // Without a pause the 23:50 wake is like any other.
  TEST_ASSERT_TRUE(screenFreshUntilNextWake(shownAt, dayTime(23, 50, 4), untilWake(dayTime(23, 50, 4), 10, 6, 6), 60));
}

static void test_kept_screen_sleeps_until_the_wake_it_was_judged_against(void) {
  // Judged at 10:18:00, the last second in which the next wake is 10:20: a
  // screen from 10:00:06 stays within a 20 minute limit.
  const time_t judgedAt = dayTime(10, 18, 0);
  const time_t plannedWake = judgedAt + static_cast<time_t>(untilWake(judgedAt));
  TEST_ASSERT_EQUAL_INT64(dayTime(10, 20, 0), plannedWake);
  TEST_ASSERT_TRUE(screenStays(dayTime(10, 0, 6), judgedAt, 20));
  // A second later the schedule skips to 10:30, when the screen would be
  // 29:54 old. The sleep still ends at the planned wake.
  const time_t sleepAt = dayTime(10, 18, 1);
  TEST_ASSERT_EQUAL_UINT64(119 + 600, untilWake(sleepAt));
  TEST_ASSERT_EQUAL_UINT64(119, secondsUntilPlannedWake(sleepAt, plannedWake, untilWake(sleepAt)));
  // Without a plan, or with one that is not ahead, the schedule decides.
  TEST_ASSERT_EQUAL_UINT64(119 + 600, secondsUntilPlannedWake(sleepAt, 0, untilWake(sleepAt)));
  TEST_ASSERT_EQUAL_UINT64(119 + 600, secondsUntilPlannedWake(sleepAt, sleepAt, untilWake(sleepAt)));
  TEST_ASSERT_EQUAL_UINT64(119 + 600, secondsUntilPlannedWake(sleepAt, sleepAt - 30, untilWake(sleepAt)));
}

static void test_screen_is_replaced_when_the_clock_was_set_back(void) {
  TEST_ASSERT_FALSE(screenStays(dayTime(10, 0, 6), dayTime(9, 50, 4), 60));
}

void registerTests() {
  test_harness::selectCallbacks(setUp, tearDown);
  RUN_TEST(wake_schedule_tests::test_wake_is_aligned_to_the_interval);
  RUN_TEST(wake_schedule_tests::test_alignment_too_close_is_skipped);
  RUN_TEST(wake_schedule_tests::test_night_pause_moves_the_wake_to_the_wake_hour);
  RUN_TEST(wake_schedule_tests::test_screen_stays_while_within_the_limit_at_the_next_wake);
  RUN_TEST(wake_schedule_tests::test_screen_age_limit_is_exact_at_the_boundary);
  RUN_TEST(wake_schedule_tests::test_screen_drawn_off_schedule_does_not_outlive_the_limit);
  RUN_TEST(wake_schedule_tests::test_last_wake_before_the_night_pause_replaces_the_screen);
  RUN_TEST(wake_schedule_tests::test_kept_screen_sleeps_until_the_wake_it_was_judged_against);
  RUN_TEST(wake_schedule_tests::test_screen_is_replaced_when_the_clock_was_set_back);
}

}  // namespace wake_schedule_tests
