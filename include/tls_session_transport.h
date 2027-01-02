/* TLS transport that resumes sessions across deep sleep for esp32-weather-epd.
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

#include <Arduino.h>
#include "esp_http_client.h"
#include "esp_transport.h"

/* Create a transport for an HTTPS request to `url` that offers the server the
 * TLS session cached for it (see tls_session_cache.h) and caches the session
 * the handshake ends with. Pass the result as esp_http_client_config_t::
 * transport and release it with esp_transport_destroy() after
 * esp_http_client_cleanup().
 *
 * Returns nullptr when the request should use the HTTP client's own
 * transport: the URL is not HTTPS, `config` uses a TLS option this transport
 * does not implement (anything but the certificate bundle or no verification),
 * the build lacks session-ticket or custom-transport support, or memory is
 * short.
 */
esp_transport_handle_t tlsSessionTransportCreate(const String &url, const esp_http_client_config_t &config);

/* TLS handshakes this transport completed since boot, and how many of them
 * resumed a cached session.
 */
void tlsSessionTransportCounts(uint32_t &handshakes, uint32_t &resumed);
