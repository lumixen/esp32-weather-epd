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

#pragma once

#include <cstddef>
#include <cstdint>

/* Serialized TLS sessions, one per server, kept in RTC memory so that the next
 * wake can resume them instead of repeating the full handshake (certificate
 * chain verification and key exchange). RTC memory survives deep sleep and is
 * cleared by a reset or power cycle; nothing is written to flash.
 *
 * A stale or rejected session is harmless: the server answers with a full
 * handshake on the same connection.
 */

// Largest serialized session that is kept. Without the peer certificate
// (CONFIG_MBEDTLS_SSL_KEEP_PEER_CERTIFICATE=n) a TLS 1.2 session takes about
// 140 bytes plus the session ticket; the tickets of the supported providers
// are 144-240 bytes.
inline constexpr size_t TLS_SESSION_CACHE_MAX_BYTES = 640;

// One slot per HTTPS host a configuration talks to (at most four today: two
// MeteoSwiss hosts, air quality and alerts).
inline constexpr size_t TLS_SESSION_CACHE_SLOTS = 4;

/* Cache key of a server. `verified` is part of the key so that a session
 * negotiated without certificate verification is never offered to a
 * connection that verifies the server. Never returns 0.
 */
uint32_t tlsSessionCacheKey(const char *host, int port, bool verified);

/* Copy the session stored under `key` into `buffer`. Returns its length, or 0
 * when there is none or it does not fit `capacity`. `generation`, if given,
 * receives a value that identifies this entry until the next store under
 * `key` (see tlsSessionCacheForget()), or 0 when nothing is returned.
 */
size_t tlsSessionCacheLoad(uint32_t key, uint8_t *buffer, size_t capacity, uint32_t *generation = nullptr);

/* Store a session under `key`, replacing the previous one. When all slots are
 * taken, the one last stored longest ago is replaced. Returns false (and forgets
 * any previous session of `key`) if `length` is 0 or exceeds
 * TLS_SESSION_CACHE_MAX_BYTES.
 */
bool tlsSessionCacheStore(uint32_t key, const uint8_t *data, size_t length);

/* Drop the session stored under `key` if it is still the entry that
 * tlsSessionCacheLoad() reported as `generation`. A session that another task
 * stored since then, or confirmed by storing it again, stays: the fetch
 * workers connect to one server at the same time. Generation 0 drops nothing.
 */
void tlsSessionCacheForget(uint32_t key, uint32_t generation);

/* Drop every session. */
void tlsSessionCacheClear();
