/* Client side utilities for esp32-weather-epd.
 * Copyright (C) 2022-2024  Luke Marzen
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

// built-in C++ libraries
#include <algorithm>
#include <cstring>

// arduino/esp32 libraries
#include <Arduino.h>
#include <time.h>
#include <WiFi.h>

// additional libraries

// header files
#include "_locale.h"
#include "client_utils.h"
#include "config.h"
#include "display_utils.h"
#include "logger.h"

#if !WIFI_SCAN
// Access point and channel of the last successful join, kept across deep sleep
// so that the next join can skip scanning every channel. RTC memory is cleared
// on power-on and reset, so a cold boot always joins with a normal scan.
struct wifi_join_cache_t {
  uint32_t magic;
  uint8_t bssid[6];
  int32_t channel;
};
static constexpr uint32_t WIFI_JOIN_CACHE_MAGIC = 0x57494649;  // "WIFI"
// A join with a known channel normally completes well within this time; after
// it, the cached access point is dropped and a scanning join takes over.
static constexpr unsigned long WIFI_CACHED_CONNECT_TIMEOUT_MS = 3000;
RTC_DATA_ATTR static wifi_join_cache_t wifiJoinCache = {};
#endif

/* Wait up to timeoutMs for the station to connect. Returns the WiFi status.
 */
static wl_status_t waitForWiFi(unsigned long timeoutMs) {
  unsigned long start = millis();
  wl_status_t connection_status = WiFi.status();
  while ((connection_status != WL_CONNECTED) && (millis() - start < timeoutMs)) {
    delay(50);
    connection_status = WiFi.status();
  }
  return connection_status;
}

/* Power-on and connect WiFi.
 * Takes int parameter to store WiFi RSSI, or “Received Signal Strength
 * Indicator"
 *
 * Returns WiFi status.
 */
wl_status_t startWiFi(int8_t &wifiRSSI) {
  const unsigned long startTime = millis();
  // Keep the station configuration in RAM: it is set on every boot, and storing
  // it would write NVS flash whenever the cached join parameters change.
  WiFi.persistent(false);

  // Set hostname with MAC address suffix
  String macAddress = WiFi.macAddress();
  macAddress.replace(":", "");
  macAddress.toLowerCase();
  String macSuffix = macAddress.substring(macAddress.length() - 6);
  String hostname = "esp32_weather_display_" + macSuffix;
  WiFi.setHostname(hostname.c_str());

  WiFi.mode(WIFI_STA);
  LOG_INFO("%s '%s'", TXT_CONNECTING_TO, WIFI_SSID);

#ifdef WIFI_STATIC_IP_ENABLED
  // Configure static IP before connecting
  IPAddress local_IP;
  IPAddress gateway;
  IPAddress subnet;
  IPAddress primaryDNS;
  IPAddress secondaryDNS;

  local_IP.fromString(WIFI_STATIC_IP_IP);
  gateway.fromString(WIFI_STATIC_IP_GATEWAY);
  subnet.fromString(WIFI_STATIC_IP_SUBNET);

  bool ok;
  if (strlen(WIFI_STATIC_IP_DNS1) > 0 && strlen(WIFI_STATIC_IP_DNS2) > 0) {
    primaryDNS.fromString(WIFI_STATIC_IP_DNS1);
    secondaryDNS.fromString(WIFI_STATIC_IP_DNS2);
    ok = WiFi.config(local_IP, gateway, subnet, primaryDNS, secondaryDNS);
  } else if (strlen(WIFI_STATIC_IP_DNS1) > 0) {
    primaryDNS.fromString(WIFI_STATIC_IP_DNS1);
    ok = WiFi.config(local_IP, gateway, subnet, primaryDNS);
  } else {
    ok = WiFi.config(local_IP, gateway, subnet);
  }
  if (!ok) {
    LOG_WARNING("Failed to configure static IP");
  } else {
    LOG_INFO("Static IP configured: %s", local_IP.toString().c_str());
  }
#endif

#if WIFI_SCAN
  // Scan for networks, if there are multiple with the same SSID, connect to the one
  // with the best RSSI.
  LOG_INFO("Scanning for WiFi networks...");
  int numNetworks = WiFi.scanNetworks();
  int bestRSSI = -100;
  uint8_t bestBSSID[6];
  bool foundNetwork = false;

  for (int i = 0; i < numNetworks; i++) {
    if (WiFi.SSID(i) == WIFI_SSID) {
      if (WiFi.RSSI(i) > bestRSSI) {
        bestRSSI = WiFi.RSSI(i);
        memcpy(bestBSSID, WiFi.BSSID(i), 6);
        LOG_DEBUG("Found SSID '%s', BSSID %02X:%02X:%02X:%02X:%02X:%02X with RSSI %d dBm", WIFI_SSID, bestBSSID[0],
                  bestBSSID[1], bestBSSID[2], bestBSSID[3], bestBSSID[4], bestBSSID[5], WiFi.RSSI(i));
        foundNetwork = true;
      }
    }
  }
  if (foundNetwork) {
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD, 0, bestBSSID);
  } else {
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }

  LOG_DEBUG("Waiting for WiFi connection (timeout %d ms)", WIFI_TIMEOUT);
  wl_status_t connection_status = waitForWiFi(WIFI_TIMEOUT);
#else
#ifdef WIFI_HAS_BSSID
  const uint8_t *configuredBssid = WIFI_BSSID;
#else
  const uint8_t *configuredBssid = nullptr;
#endif

  // A stale cache must not make a join fail that a normal join would finish:
  // DHCP after a cached association keeps the deadline a normal join would
  // have, and a scanning join after a failed cached one gets WIFI_TIMEOUT anew.
  unsigned long joinStartTime = millis();
  wl_status_t connection_status = WL_DISCONNECTED;
  bool awaitingDhcp = false;
  if (wifiJoinCache.magic == WIFI_JOIN_CACHE_MAGIC) {
    // A configured BSSID takes precedence; the cache then supplies its channel.
    const uint8_t *bssid = (configuredBssid != nullptr) ? configuredBssid : wifiJoinCache.bssid;
    LOG_DEBUG("Joining the last access point on channel %d", static_cast<int>(wifiJoinCache.channel));
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD, wifiJoinCache.channel, bssid);
    connection_status = waitForWiFi(std::min(WIFI_CACHED_CONNECT_TIMEOUT_MS, WIFI_TIMEOUT));
    if (connection_status != WL_CONNECTED) {
      // WL_CONNECTED is only reported once DHCP has assigned an address. If the
      // access point is already associated, keep this join and give DHCP the
      // rest of the timeout rather than starting over with a scan.
      awaitingDhcp = WiFi.STA.connected();
      if (!awaitingDhcp) {
        LOG_INFO("Last access point not reachable, scanning");
        wifiJoinCache.magic = 0;
        WiFi.disconnect();  // stop the pending attempt before reconfiguring
        joinStartTime = millis();
      }
    }
  }

  if (connection_status != WL_CONNECTED) {
    unsigned long elapsed = millis() - joinStartTime;
    unsigned long remaining = (elapsed < WIFI_TIMEOUT) ? WIFI_TIMEOUT - elapsed : 0;
    if (!awaitingDhcp) {
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD, 0, configuredBssid);
    }
    LOG_DEBUG("Waiting for WiFi connection (timeout %lu ms)", remaining);
    connection_status = waitForWiFi(remaining);
  }
#endif

  if (connection_status == WL_CONNECTED) {
    wifiRSSI = WiFi.RSSI();  // get WiFi signal strength now, because the WiFi
                             // will be turned off to save power!
    LOG_INFO("IP: %s", WiFi.localIP().toString().c_str());
    LOG_INFO("WiFi connected in %lu ms", millis() - startTime);
#if !WIFI_SCAN
    const uint8_t *connectedBssid = WiFi.BSSID();
    if (connectedBssid != nullptr) {
      memcpy(wifiJoinCache.bssid, connectedBssid, sizeof(wifiJoinCache.bssid));
      wifiJoinCache.channel = WiFi.channel();
      wifiJoinCache.magic = WIFI_JOIN_CACHE_MAGIC;
    }
#endif
  } else {
    LOG_WARNING("%s '%s'", TXT_COULD_NOT_CONNECT_TO, WIFI_SSID);
#if !WIFI_SCAN
    // Scan on the next wake, e.g. when the cached access point associated but
    // never assigned an address while another access point could.
    wifiJoinCache.magic = 0;
#endif
  }
  return connection_status;
}  // startWiFi

/* Forget the access point remembered by startWiFi(), so the next wake joins
 * without it. Call after a network failure past the join (time sync or a
 * required request): the access point may have lost its upstream connection
 * while another one with the same SSID still works. A configured BSSID is
 * still used.
 */
void forgetWiFiAccessPoint() {
#if !WIFI_SCAN
  wifiJoinCache.magic = 0;
#endif
}  // forgetWiFiAccessPoint

/* Disconnect and power-off WiFi.
 */
void killWiFi() {
  WiFi.disconnect();
  WiFi.mode(WIFI_OFF);
}  // killWiFi

/* Prints debug information about heap usage.
 */
void printHeapUsage() {
  LOG_DEBUG("Heap Size: %u B, Available: %u B, Min Free: %u B, Max Allocatable: %u B", ESP.getHeapSize(),
            ESP.getFreeHeap(), ESP.getMinFreeHeap(), ESP.getMaxAllocHeap());
}