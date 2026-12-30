/* Wake schedule declarations for esp32-weather-epd.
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

#pragma once

#include <time.h>
#include <cstdint>

/* Seconds from the local time `now` to the next scheduled wake.
 *
 * Wakes are aligned to multiples of `intervalMinutes`, counted from
 * `wakeHour`. An alignment less than 2 minutes away, or with more than 95% of
 * its interval gone, is skipped for the one after it. A wake that would fall
 * in the night pause, from `bedHour` to `wakeHour`, moves to `wakeHour`;
 * equal hours mean no pause.
 */
uint64_t secondsUntilNextWake(const tm &now, int intervalMinutes, int bedHour, int wakeHour);

/* Seconds to sleep at `now`. `plannedWake` is a wake that a decision earlier
 * in this wake already counts on, and the sleep ends at it: scheduling again
 * from a later reading of the clock could skip to the alignment after it.
 * Without a plan (0), or with one that is not ahead of `now`, the result is
 * `scheduledSeconds`, the schedule as of `now`.
 */
uint64_t secondsUntilPlannedWake(time_t now, time_t plannedWake, uint64_t scheduledSeconds);

/* Returns true if a screen drawn at `shownAt` may stay on the panel at `now`:
 * it will be no older than `maxAgeMinutes` at the next wake, `secondsUntilWake`
 * away, which is the next chance to replace it. A screen can therefore
 * outlive the limit only across a sleep that is itself longer than the limit,
 * such as the night pause.
 */
bool screenFreshUntilNextWake(time_t shownAt, time_t now, uint64_t secondsUntilWake, int maxAgeMinutes);
