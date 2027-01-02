/* Sun rise and set helpers for esp32-weather-epd.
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

typedef struct sun_state {
  time_t sunrise;
  time_t sunset;
} sun_state_t;

sun_state_t getSunState(float latitude, float longitude);
sun_state_t getSunState(float latitude, float longitude, time_t now);

/* Same result as getSunState(latitude, longitude, now), computed once per
 * local day: the previous result is kept in RTC memory, across deep sleep, and
 * reused while `now` falls on the day it was computed for.
 */
sun_state_t getSunStateCached(float latitude, float longitude, time_t now);
