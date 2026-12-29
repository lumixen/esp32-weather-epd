/* Display wrapper that can hash a drawing pass for esp32-weather-epd.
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

#include "hash_utils.h"

/* Adds a "hash only" mode to a GxEPD2 display class (GxEPD2_BW, GxEPD2_3C,
 * GxEPD2_7C). Between beginContentHash() and endContentHash(), nothing is
 * rendered: every pixel the drawing code sets is folded into a hash instead.
 * Two passes that draw the same pixels in the same order give the same hash,
 * so the hash tells whether a screen differs from the one on the panel
 * without powering the panel or keeping a copy of its frame buffer.
 *
 * All Adafruit GFX drawing (text, bitmaps, lines, rectangles) ends in
 * drawPixel(), so the hash covers whatever the drawing code produces. It is
 * taken before the paged frame buffer clips the pixel, hence one pass covers
 * the whole screen on paged displays too.
 */
template<class Base> class ContentHashingDisplay : public Base {
 public:
  using Base::Base;

  /* Start a hash-only drawing pass. */
  void beginContentHash() {
    contentHash_ = FNV1A_OFFSET_BASIS;
    contentHashing_ = true;
  }

  /* End the pass started by beginContentHash() and return its hash, which is
   * never 0.
   */
  uint32_t endContentHash() {
    contentHashing_ = false;
    return contentHash_ == 0 ? 1 : contentHash_;
  }

  bool isContentHashing() const { return contentHashing_; }

  /* Fold data into the running hash that affects the screen but is not drawn
   * during the pass. No effect outside a pass.
   */
  void addToContentHash(const void *data, size_t length) {
    if (contentHashing_) {
      contentHash_ = fnv1aHash(contentHash_, data, length);
    }
  }

  void drawPixel(int16_t x, int16_t y, uint16_t color) override {
    if (contentHashing_) {
      hashPixel(static_cast<uint16_t>(x), static_cast<uint16_t>(y), color);
      return;
    }
    Base::drawPixel(x, y, color);
  }

  void fillScreen(uint16_t color) override {
    if (contentHashing_) {
      hashPixel(0xFFFF, 0xFFFF, color);  // (-1, -1): a position off every screen stands for a fill
      return;
    }
    Base::fillScreen(color);
  }

 private:
  // The hash goes over the bytes of the record. A multiplication only carries
  // bits upwards, so every byte has to enter at the bottom of the hash:
  // mixing a whole (x << 16 | y) word instead leaves the lower half of the
  // hash blind to x, and a shape moved sideways can keep its hash.
  void hashPixel(uint16_t x, uint16_t y, uint16_t color) {
    const uint16_t record[] = {x, y, color};
    contentHash_ = fnv1aHash(contentHash_, record, sizeof(record));
  }

  bool contentHashing_ = false;
  uint32_t contentHash_ = FNV1A_OFFSET_BASIS;
};
