/* Hash helpers for esp32-weather-epd.
 * Copyright (C) 2026  Igor Novgorodov
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include <cstddef>
#include <cstdint>

// 32-bit FNV-1a parameters.
inline constexpr uint32_t FNV1A_OFFSET_BASIS = 2166136261u;
inline constexpr uint32_t FNV1A_PRIME = 16777619u;

/* Continue the FNV-1a hash `hash` (start from FNV1A_OFFSET_BASIS) over
 * `length` bytes at `data`.
 */
inline uint32_t fnv1aHash(uint32_t hash, const void *data, size_t length) {
  const uint8_t *bytes = static_cast<const uint8_t *>(data);
  for (size_t i = 0; i < length; ++i) {
    hash ^= bytes[i];
    hash *= FNV1A_PRIME;
  }
  return hash;
}
