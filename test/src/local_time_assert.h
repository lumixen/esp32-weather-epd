/* Shared test helper: asserts what the local clock shows for a UTC instant.
 * Copyright (C) 2026  Igor Novgorodov
 *
 * GPL-3.0, see LICENSE.
 */

#pragma once

#include <unity.h>
#include <ctime>

inline void assertLocalTime(time_t utc, int hour, int minute, bool daylightSaving, int line) {
  tm local = {};
  UNITY_TEST_ASSERT_NOT_NULL(localtime_r(&utc, &local), line, "localtime_r failed");
  UNITY_TEST_ASSERT_EQUAL_INT(hour, local.tm_hour, line, "hour");
  UNITY_TEST_ASSERT_EQUAL_INT(minute, local.tm_min, line, "minute");
  UNITY_TEST_ASSERT_EQUAL_INT(daylightSaving ? 1 : 0, local.tm_isdst, line, "daylight saving flag");
}

/* The local time, as hour and minute, and whether daylight saving time is in
 * effect at the UTC instant. A failure is reported at the calling line.
 */
#define TEST_ASSERT_LOCAL_TIME(utc, hour, minute, daylightSaving) \
  assertLocalTime((utc), (hour), (minute), (daylightSaving), __LINE__)
