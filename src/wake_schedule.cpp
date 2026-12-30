/* Wake schedule for esp32-weather-epd.
 * Copyright (C) 2022-2025  Luke Marzen
 * Copyright (C) 2026  Max Bodaniuk
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "wake_schedule.h"

#include <climits>

uint64_t secondsUntilNextWake(const tm &now, int intervalMinutes, int bedHour, int wakeHour) {
  // To simplify sleep time calculations, the current time will be converted
  // to time relative to the wake hour. This way if the interval is not a
  // multiple of 60 minutes it can be more trivially aligned, and it can easily
  // be determined whether we must sleep for additional time due to bedtime.
  // i.e. when curHour == 0, then now.tm_hour == wakeHour
  int bedtimeHour = INT_MAX;
  if (bedHour != wakeHour) {
    bedtimeHour = (bedHour - wakeHour + 24) % 24;
  }

  // time is relative to wake time
  const int curHour = (now.tm_hour - wakeHour + 24) % 24;
  const int curMinute = curHour * 60 + now.tm_min;
  const int curSecond = curHour * 3600 + now.tm_min * 60 + now.tm_sec;
  const int desiredSleepSeconds = intervalMinutes * 60;
  const int offsetMinutes = curMinute % intervalMinutes;
  const int offsetSeconds = curSecond % desiredSleepSeconds;

  // align wake time to nearest multiple of the interval
  int sleepMinutes = intervalMinutes - offsetMinutes;
  if (desiredSleepSeconds - offsetSeconds < 120 ||
      offsetSeconds / (float) desiredSleepSeconds >
          0.95f) {  // if we have a sleep time less than 2 minutes OR less 5% of the interval,
    // skip to next alignment
    sleepMinutes += intervalMinutes;
  }

  // estimated wake time, if this falls in a sleep period then the sleep
  // duration must be adjusted
  const int predictedWakeHour = ((curMinute + sleepMinutes) / 60) % 24;

  if (predictedWakeHour < bedtimeHour) {
    return sleepMinutes * 60 - now.tm_sec;
  }
  const int hoursUntilWake = 24 - curHour;
  return hoursUntilWake * 3600ULL - (now.tm_min * 60ULL + now.tm_sec);
}  // end secondsUntilNextWake

uint64_t secondsUntilPlannedWake(time_t now, time_t plannedWake, uint64_t scheduledSeconds) {
  if (plannedWake > now) {
    return static_cast<uint64_t>(plannedWake - now);
  }
  return scheduledSeconds;
}  // end secondsUntilPlannedWake

bool screenFreshUntilNextWake(time_t shownAt, time_t now, uint64_t secondsUntilWake, int maxAgeMinutes) {
  if (now < shownAt) {
    return false;  // the clock was set back
  }
  const uint64_t ageAtNextWake = static_cast<uint64_t>(now - shownAt) + secondsUntilWake;
  return ageAtNextWake <= static_cast<uint64_t>(maxAgeMinutes) * 60;
}  // end screenFreshUntilNextWake
