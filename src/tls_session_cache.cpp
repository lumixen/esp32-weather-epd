/* TLS session cache kept across deep sleep for esp32-weather-epd.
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

#include "tls_session_cache.h"

#include <cstring>
#include <mutex>

#include <esp_attr.h>

namespace {

struct tls_session_slot_t {
  uint32_t key;  // 0 = empty
  // Order of the last store, counted from 1: the slot with the lowest stamp is
  // replaced first, and the stamp is the entry's generation.
  uint32_t stamp;
  uint16_t length;
  uint8_t data[TLS_SESSION_CACHE_MAX_BYTES];
};

struct tls_session_cache_t {
  uint32_t magic;
  uint32_t nextStamp;
  tls_session_slot_t slots[TLS_SESSION_CACHE_SLOTS];
};

constexpr uint32_t TLS_SESSION_CACHE_MAGIC = 0x544C5343;  // "TLSC"

// RTC memory is zeroed on power-on and reset, so a cold boot starts empty.
RTC_DATA_ATTR tls_session_cache_t tlsSessionCache = {};

// The provider fetches run on concurrent worker tasks.
std::mutex tlsSessionCacheMutex;

/* Reset the cache unless it holds what this firmware stored. Call with the
 * mutex held.
 */
void ensureInitialized() {
  if (tlsSessionCache.magic != TLS_SESSION_CACHE_MAGIC) {
    memset(&tlsSessionCache, 0, sizeof(tlsSessionCache));
    tlsSessionCache.magic = TLS_SESSION_CACHE_MAGIC;
  }
}

tls_session_slot_t *findSlot(uint32_t key) {
  for (tls_session_slot_t &slot : tlsSessionCache.slots) {
    if (slot.key == key) {
      return &slot;
    }
  }
  return nullptr;
}

void clearSlot(tls_session_slot_t &slot) { memset(&slot, 0, sizeof(slot)); }

}  // namespace

uint32_t tlsSessionCacheKey(const char *host, int port, bool verified) {
  // FNV-1a over the host name, the port and the verification mode.
  uint32_t hash = 2166136261u;
  const auto mix = [&hash](uint8_t byte) {
    hash ^= byte;
    hash *= 16777619u;
  };
  if (host != nullptr) {
    for (const char *c = host; *c != '\0'; ++c) {
      mix(static_cast<uint8_t>(*c));
    }
  }
  mix(0);  // terminate the name so that it cannot run into the port
  mix(static_cast<uint8_t>(port & 0xFF));
  mix(static_cast<uint8_t>((port >> 8) & 0xFF));
  mix(verified ? 1 : 0);
  return hash == 0 ? 1 : hash;  // 0 marks an empty slot
}

size_t tlsSessionCacheLoad(uint32_t key, uint8_t *buffer, size_t capacity, uint32_t *generation) {
  if (generation != nullptr) {
    *generation = 0;
  }
  if (key == 0 || buffer == nullptr) {
    return 0;
  }
  std::lock_guard<std::mutex> lock(tlsSessionCacheMutex);
  ensureInitialized();
  tls_session_slot_t *slot = findSlot(key);
  if (slot == nullptr) {
    return 0;
  }
  if (slot->length == 0 || slot->length > TLS_SESSION_CACHE_MAX_BYTES) {
    clearSlot(*slot);  // corrupt entry
    return 0;
  }
  if (slot->length > capacity) {
    return 0;
  }
  memcpy(buffer, slot->data, slot->length);
  if (generation != nullptr) {
    *generation = slot->stamp;
  }
  return slot->length;
}

bool tlsSessionCacheStore(uint32_t key, const uint8_t *data, size_t length) {
  if (key == 0) {
    return false;
  }
  std::lock_guard<std::mutex> lock(tlsSessionCacheMutex);
  ensureInitialized();
  tls_session_slot_t *slot = findSlot(key);
  if (data == nullptr || length == 0 || length > TLS_SESSION_CACHE_MAX_BYTES) {
    if (slot != nullptr) {
      clearSlot(*slot);
    }
    return false;
  }
  if (slot != nullptr && slot->length == length && memcmp(slot->data, data, length) == 0) {
    slot->stamp = ++tlsSessionCache.nextStamp;  // still in use
    return true;
  }
  if (slot == nullptr) {
    // Take an empty slot, else the one stored longest ago.
    slot = &tlsSessionCache.slots[0];
    for (tls_session_slot_t &candidate : tlsSessionCache.slots) {
      if (candidate.key == 0) {
        slot = &candidate;
        break;
      }
      if (candidate.stamp < slot->stamp) {
        slot = &candidate;
      }
    }
  }
  clearSlot(*slot);
  slot->key = key;
  slot->stamp = ++tlsSessionCache.nextStamp;
  slot->length = static_cast<uint16_t>(length);
  memcpy(slot->data, data, length);
  return true;
}

void tlsSessionCacheForget(uint32_t key, uint32_t generation) {
  if (key == 0 || generation == 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(tlsSessionCacheMutex);
  ensureInitialized();
  tls_session_slot_t *slot = findSlot(key);
  if (slot != nullptr && slot->stamp == generation) {
    clearSlot(*slot);
  }
}

void tlsSessionCacheClear() {
  std::lock_guard<std::mutex> lock(tlsSessionCacheMutex);
  memset(&tlsSessionCache, 0, sizeof(tlsSessionCache));
  tlsSessionCache.magic = TLS_SESSION_CACHE_MAGIC;
}
