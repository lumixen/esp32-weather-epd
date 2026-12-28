/* Main program for esp32-weather-epd.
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

#include "config.h"
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <soc/soc_caps.h>
#if SOC_USB_SERIAL_JTAG_SUPPORTED
#include <hal/usb_serial_jtag_ll.h>
#endif

#include "_locale.h"
#include "time_utils.h"
#include "client_utils.h"
#include "config.h"
#include "data_models.h"
#include "weather_report.h"
#include "display_utils.h"
#include "icons/icons_196x196.h"
#include "logger.h"
#include "provider_factory.h"
#include "provider_result.h"
#include "fetch_executor.h"
#include "environment_sensor_fetch_operation.h"
#include "hash_utils.h"
#include "renderer.h"
#include "moon_tools.h"
#include "sun_tools.h"
#include "tls_session_transport.h"
#if defined(HOME_ASSISTANT_MQTT_ENABLED) && HOME_ASSISTANT_MQTT_ENABLED
#include "home_assistant_mqtt_client.h"
#endif

// too large to allocate locally on stack
static weather_report_t environment_data;

Preferences prefs;

// The HTTPS requests are dominated by CPU-bound TLS handshakes, so they run at
// a higher clock to shorten the time WiFi stays on. 160 MHz is derived from the
// same PLL as the 80 MHz baseline on every supported target, so switching does
// not disturb WiFi or peripheral clocks.
static constexpr uint32_t CPU_FREQ_FETCH_MHZ = 160;

// Hash of the error screen currently on the panel (0 = none), kept across deep
// sleep so a repeated failure does not refresh the panel with the same screen.
// RTC memory is re-initialized on reset, so a power cycle always redraws.
RTC_DATA_ATTR static uint32_t shownErrorScreenHash = 0;

// Content hash of the weather screen currently on the panel (0 = none, or not
// known to be complete), kept across deep sleep so that an unchanged screen is
// not refreshed again (display.maxScreenAgeMinutes).
RTC_DATA_ATTR static uint32_t shownWeatherScreenHash = 0;

// Phase durations of one wake in milliseconds, kept across deep sleep and
// logged during the next wake. The serial port of boards with a native USB
// console drops during the panel's light sleep, so the end of a wake cannot
// be observed while it happens.
struct wake_stats_t {
  uint32_t magic;  // WAKE_STATS_MAGIC once the wake reached beginDeepSleep()
  uint32_t wifiMs;
  uint32_t timeSyncMs;
  uint32_t fetchMs;
  uint32_t mqttMs;
  uint32_t drawMs;   // sun/moon state and the content-hash pass
  uint32_t panelMs;  // rendering, transfer and refresh; 0 if the panel was not refreshed
  uint32_t awakeMs;
  uint32_t tlsHandshakes;
  uint32_t tlsResumed;
};
static constexpr uint32_t WAKE_STATS_MAGIC = 0x57414B45;  // "WAKE"
RTC_DATA_ATTR static wake_stats_t wakeStats = {};

// What the previous wake recorded, set aside at boot until
// logPreviousWakeStats() reports it.
static wake_stats_t previousWakeStats = {};

/* Log the phase durations of the previous wake once, if it reached deep sleep.
 * Called right before the panel is driven, for the weather screen and for an
 * error screen alike: boards with a native USB serial port (ESP32-C6) lose the
 * port while the panel refreshes and need up to a second to get it back after
 * a wake, so a host sees little of what is logged before that second is over
 * and nothing of what is logged once the refresh has started.
 */
static void logPreviousWakeStats() {
  if (previousWakeStats.magic != WAKE_STATS_MAGIC) {
    return;  // already logged, first wake after a reset, or that wake ended in a low-battery sleep
  }
  LOG_INFO("Previous wake: awake %lu ms (WiFi %lu, time sync %lu, fetch %lu, MQTT %lu, draw %lu, panel %lu), "
           "TLS sessions resumed: %lu of %lu",
           static_cast<unsigned long>(previousWakeStats.awakeMs), static_cast<unsigned long>(previousWakeStats.wifiMs),
           static_cast<unsigned long>(previousWakeStats.timeSyncMs),
           static_cast<unsigned long>(previousWakeStats.fetchMs), static_cast<unsigned long>(previousWakeStats.mqttMs),
           static_cast<unsigned long>(previousWakeStats.drawMs), static_cast<unsigned long>(previousWakeStats.panelMs),
           static_cast<unsigned long>(previousWakeStats.tlsResumed),
           static_cast<unsigned long>(previousWakeStats.tlsHandshakes));
  previousWakeStats.magic = 0;
}

/* Draw an error screen unless the same screen is already displayed.
 */
void showErrorScreen(const uint8_t *bitmap_196x196, const String &errMsgLn1, const String &errMsgLn2 = "") {
  logPreviousWakeStats();
  uint32_t hash = FNV1A_OFFSET_BASIS;
  hash = fnv1aHash(hash, &bitmap_196x196, sizeof(bitmap_196x196));
  hash = fnv1aHash(hash, errMsgLn1.c_str(), errMsgLn1.length() + 1);
  hash = fnv1aHash(hash, errMsgLn2.c_str(), errMsgLn2.length() + 1);
  if (hash == 0) {
    hash = 1;  // 0 means that no error screen is displayed
  }
  if (hash == shownErrorScreenHash) {
    LOG_INFO("Error screen already displayed, skipping refresh");
    return;
  }
  shownWeatherScreenHash = 0;  // the panel is about to show something else
  initDisplay();
  do {
    drawError(bitmap_196x196, errMsgLn1, errMsgLn2);
  } while (display.nextPage());
  // GxEPD2 only logs a BUSY timeout. If any BUSY wait of this render failed,
  // the screen may be incomplete, so do not remember it as displayed.
  const bool refreshCompleted = epdRefreshCompleted();
  powerOffDisplay();
  shownErrorScreenHash = refreshCompleted ? hash : 0;
}

/* Put esp32 into ultra low-power deep sleep (<11μA).
 * Aligns wake time to the minute. Sleep times defined in config.
 */
void beginDeepSleep(unsigned long startTime, tm *timeInfo) {
  // Snapshot the clock without waiting: WiFi is already off, so a clock that is
  // not set now will not become set. getLocalTime() would wait 5 s, and with a
  // 0 ms timeout it can return without reading the clock at all.
  time_t now = time(nullptr);
  localtime_r(&now, timeInfo);
  if (timeInfo->tm_year <= (2016 - 1900)) {  // same validity check as getLocalTime()
    LOG_WARNING("%s", TXT_REFERENCING_OLDER_TIME_NOTICE);
  }

  // To simplify sleep time calculations, the current time stored by timeInfo
  // will be converted to time relative to the WAKE_TIME. This way if a
  // SLEEP_DURATION is not a multiple of 60 minutes it can be more trivially,
  // aligned and it can easily be deterimined whether we must sleep for
  // additional time due to bedtime.
  // i.e. when curHour == 0, then timeInfo->tm_hour == WAKE_TIME
  int bedtimeHour = INT_MAX;
  if (BED_TIME != WAKE_TIME) {
    bedtimeHour = (BED_TIME - WAKE_TIME + 24) % 24;
  }

  // time is relative to wake time
  int curHour = (timeInfo->tm_hour - WAKE_TIME + 24) % 24;
  const int curMinute = curHour * 60 + timeInfo->tm_min;
  const int curSecond = curHour * 3600 + timeInfo->tm_min * 60 + timeInfo->tm_sec;
  const int desiredSleepSeconds = SLEEP_DURATION * 60;
  const int offsetMinutes = curMinute % SLEEP_DURATION;
  const int offsetSeconds = curSecond % desiredSleepSeconds;

  // align wake time to nearest multiple of SLEEP_DURATION
  int sleepMinutes = SLEEP_DURATION - offsetMinutes;
  if (desiredSleepSeconds - offsetSeconds < 120 ||
      offsetSeconds / (float) desiredSleepSeconds >
          0.95f) {  // if we have a sleep time less than 2 minutes OR less 5% SLEEP_DURATION,
    // skip to next alignment
    sleepMinutes += SLEEP_DURATION;
  }

  // estimated wake time, if this falls in a sleep period then sleepDuration
  // must be adjusted
  const int predictedWakeHour = ((curMinute + sleepMinutes) / 60) % 24;

  uint64_t sleepDuration;
  if (predictedWakeHour < bedtimeHour) {
    sleepDuration = sleepMinutes * 60 - timeInfo->tm_sec;
  } else {
    const int hoursUntilWake = 24 - curHour;
    sleepDuration = hoursUntilWake * 3600ULL - (timeInfo->tm_min * 60ULL + timeInfo->tm_sec);
  }

  printHeapUsage();

  esp_sleep_enable_timer_wakeup(rtcDriftScaleSleepUs(sleepDuration * 1000000ULL));
  wakeStats.awakeMs = millis();
  wakeStats.magic = WAKE_STATS_MAGIC;
  LOG_INFO("%s %ss", TXT_AWAKE_FOR, String((millis() - startTime) / 1000.0, 3).c_str());
  LOG_INFO("%s %llus", TXT_ENTERING_DEEP_SLEEP_FOR, sleepDuration);
  esp_deep_sleep_start();
}  // end beginDeepSleep

#if defined(HOME_ASSISTANT_MQTT_ENABLED) && HOME_ASSISTANT_MQTT_ENABLED
void publishMqtt(uint32_t batteryVoltage, uint8_t batteryPercent, int8_t wifiRSSI, unsigned long apiActivityDuration,
                 const sensor_readings &sensorReadings) {
  if (WiFi.status() == WL_CONNECTED) {
    const unsigned long mqttStartTime = millis();
    sendMQTTStatus({.batteryVoltage = batteryVoltage,
                    .batteryPercentage = batteryPercent,
                    .wifiRSSI = wifiRSSI,
                    .apiActivityDuration = apiActivityDuration,
                    .temperature = sensorReadings.temperature,
                    .humidity = sensorReadings.humidity,
                    .pressure = sensorReadings.pressure});
    wakeStats.mqttMs = millis() - mqttStartTime;
  }
}
#endif

void handleNetworkError(const unsigned char *icon, const String &statusStr, const String &tmpStr,
                        unsigned long startTime, tm *timeInfo, uint32_t batteryVoltage, uint8_t batteryPercent,
                        int8_t wifiRSSI, FetchExecution &sensorExecution, const sensor_readings &sensorReadings) {
  // close() waits for the local producer and releases the sensor before any
  // error status is published or the display enters its error path.
  sensorExecution.close();
#if defined(HOME_ASSISTANT_MQTT_ENABLED) && HOME_ASSISTANT_MQTT_ENABLED
  publishMqtt(batteryVoltage, batteryPercent, wifiRSSI, 0, sensorReadings);
#endif

  forgetWiFiAccessPoint();
  killWiFi();
  showErrorScreen(icon, statusStr, tmpStr);
  beginDeepSleep(startTime, timeInfo);
}

#if !defined(PIO_UNIT_TESTING)

// When the screen behind shownWeatherScreenHash was drawn.
RTC_DATA_ATTR static time_t shownWeatherScreenTime = 0;

/* Set the phase durations the previous wake recorded aside for
 * logPreviousWakeStats() and start recording this wake.
 */
static void takePreviousWakeStats() {
  previousWakeStats = wakeStats;
  wakeStats = {};
}

/* Returns true if the weather screen on the panel may stay: it shows what a
 * refresh would draw (`screenHash`, see ContentHashingDisplay) and is younger
 * than display.maxScreenAgeMinutes.
 */
static bool weatherScreenIsCurrent(uint32_t screenHash) {
  if (EPD_MAX_SCREEN_AGE_MINUTES <= 0 || screenHash == 0 || screenHash != shownWeatherScreenHash) {
    return false;
  }
  const time_t now = time(nullptr);
  if (now < shownWeatherScreenTime) {
    return false;  // the clock was set back
  }
  // Wakes are SLEEP_DURATION apart and a refresh lands a few seconds into its
  // wake, so count the screen's age in whole wake intervals rather than
  // seconds. The screen may stay only if it will still be within the limit at
  // the next wake, the next chance to refresh it.
  const long long interval = SLEEP_DURATION * 60LL;
  const long long wakesOld = (static_cast<long long>(now - shownWeatherScreenTime) + interval / 2) / interval;
  return (wakesOld + 1) * interval <= EPD_MAX_SCREEN_AGE_MINUTES * 60LL;
}

/* Draw the weather screen except for its status bar.
 */
static void drawWeatherContent(const String &dateStr, const tm &timeInfo) {
  drawCurrentConditions(environment_data);
  LOG_INFO("Drawing current conditions");
  drawOutlookGraph(environment_data, timeInfo);
  LOG_INFO("Drawing outlook graph");
  drawForecast(environment_data, timeInfo);
  LOG_INFO("Drawing forecast");
  drawLocationDate(CITY_STRING, dateStr);
  LOG_INFO("Drawing location and date");
  drawAlerts(environment_data, CITY_STRING, dateStr);
}

/* Hash what a refresh would draw, without touching the panel. The status bar
 * enters the hash coarsely (see addStatusBarToContentHash()).
 */
static uint32_t hashWeatherScreen(const String &dateStr, const tm &timeInfo, const String &statusStr, int8_t wifiRSSI,
                                  uint32_t batteryVoltage) {
  // drawAlerts() edits the alerts it draws. Give them back as fetched, so that
  // the render pass starts from the same data with or without this pass.
  const auto fetchedAlerts = environment_data.alerts;
  prepareDisplayCanvas();
  display.beginContentHash();
  drawWeatherContent(dateStr, timeInfo);
  addStatusBarToContentHash(statusStr, wifiRSSI, batteryVoltage);
  const uint32_t hash = display.endContentHash();
  environment_data.alerts = fetchedAlerts;
  return hash;
}

#if SOC_USB_SERIAL_JTAG_SUPPORTED
// How long the built-in USB serial port stays detached from the host after a
// power-on reset. Only resets pay for it; a wake from deep sleep does not.
static constexpr uint32_t USB_SERIAL_REATTACH_MS = 250;

/* Detach the built-in USB serial port from the host and attach it again after
 * a power-on reset (power applied, or the RST button).
 *
 * With the cable plugged in, the host starts enumerating the chip the moment
 * the reset is released. macOS then takes the ESP32-C6 for a low-speed device,
 * fails to address it and gives up until the device disconnects, so the port
 * never appears during that boot. The same port enumerates when the host
 * first sees it a moment later (cable plugged in after the reset, or a wake
 * from deep sleep, where the firmware starts sooner). Taking both data lines
 * low makes the host see a disconnect and detect the device again.
 */
static void reattachUsbSerialAfterPowerOn() {
  if (esp_reset_reason() != ESP_RST_POWERON) {
    return;
  }
  usb_serial_jtag_pull_override_vals_t pulls = {};
  pulls.dp_pd = true;
  pulls.dm_pd = true;
  usb_serial_jtag_ll_phy_enable_pull_override(&pulls);
  delay(USB_SERIAL_REATTACH_MS);
  // Restore the full-speed pull-up before handing the pulls back to the USB
  // controller, as the Arduino core does.
  pulls = {};
  pulls.dp_pu = true;
  usb_serial_jtag_ll_phy_enable_pull_override(&pulls);
  usb_serial_jtag_ll_phy_disable_pull_override();
}
#endif  // SOC_USB_SERIAL_JTAG_SUPPORTED

/* Program entry point.
 */
void setup() {
  unsigned long startTime = millis();
#if SOC_USB_SERIAL_JTAG_SUPPORTED
  reattachUsbSerialAfterPowerOn();
#endif
  Serial.begin(115200);

  printHeapUsage();
  takePreviousWakeStats();

  // Correct the wall clock for the slow-clock drift accumulated during the
  // previous deep sleep. Must run before any path (low battery, WiFi
  // failure, ...) can enter deep sleep again, or the recorded sleep duration
  // is replaced without its interval ever being corrected.
  rtcDriftApplyWakeupCorrection();

  // Open namespace for read/write to non-volatile storage
  prefs.begin(NVS_NAMESPACE, false);

#if BATTERY_MONITORING
  uint32_t batteryVoltage = 0;
  bool batteryVoltageValid = readBatteryVoltage(batteryVoltage);
  uint8_t batteryPercent;
  if (batteryVoltageValid) {
    batteryPercent = calcBatPercent(batteryVoltage, MIN_BATTERY_VOLTAGE, MAX_BATTERY_VOLTAGE);
    LOG_INFO("%s: %umv", TXT_BATTERY_VOLTAGE, batteryVoltage);

    // When the battery is low, the display should be updated to reflect that, but
    // only the first time we detect low voltage. The next time the display will
    // refresh is when voltage is no longer low. To keep track of that we will
    // make use of non-volatile storage.
    bool lowBat = prefs.getBool("lowBat", false);

    // low battery, deep sleep now
    if (batteryVoltage <= LOW_BATTERY_VOLTAGE) {
      if (lowBat == false) {  // battery is now low for the first time
        prefs.putBool("lowBat", true);
        prefs.end();
        initDisplay();
        do {
          drawError(battery_alert_0deg_196x196, TXT_LOW_BATTERY);
        } while (display.nextPage());
        powerOffDisplay();
        shownErrorScreenHash = 0;    // the panel no longer shows a network error
        shownWeatherScreenHash = 0;  // nor the weather screen
      }

      if (batteryVoltage <= CRIT_LOW_BATTERY_VOLTAGE) {  // critically low battery
        // don't set esp_sleep_enable_timer_wakeup();
        // We won't wake up again until someone manually presses the RST button.
        LOG_CRITICAL("%s", TXT_CRIT_LOW_BATTERY_VOLTAGE);
        LOG_CRITICAL("%s", TXT_HIBERNATING_INDEFINITELY_NOTICE);
      } else if (batteryVoltage <= VERY_LOW_BATTERY_VOLTAGE) {  // very low battery
        esp_sleep_enable_timer_wakeup(rtcDriftScaleSleepUs(VERY_LOW_BATTERY_SLEEP_INTERVAL * 60ULL * 1000000ULL));
        LOG_WARNING("%s", TXT_VERY_LOW_BATTERY_VOLTAGE);
        LOG_WARNING("%s %umin", TXT_ENTERING_DEEP_SLEEP_FOR, VERY_LOW_BATTERY_SLEEP_INTERVAL);
      } else {  // low battery
        esp_sleep_enable_timer_wakeup(rtcDriftScaleSleepUs(LOW_BATTERY_SLEEP_INTERVAL * 60ULL * 1000000ULL));
        LOG_WARNING("%s", TXT_LOW_BATTERY_VOLTAGE);
        LOG_WARNING("%s %umin", TXT_ENTERING_DEEP_SLEEP_FOR, LOW_BATTERY_SLEEP_INTERVAL);
      }
      esp_deep_sleep_start();
    }
    // battery is no longer low, reset variable in non-volatile storage
    if (lowBat == true) {
      prefs.putBool("lowBat", false);
    }
  } else {
    // No valid reading: a transient ADC failure must not trigger the low-
    // battery shutdown, which would hibernate a charged device indefinitely.
    LOG_ERROR("Failed to read battery voltage, skipping low-battery check");
    batteryVoltage = UINT32_MAX;
    batteryPercent = UINT8_MAX;
  }
#else
  uint32_t batteryVoltage = UINT32_MAX;
  uint8_t batteryPercent = UINT8_MAX;
#endif

  // All data should have been loaded from NVS. Close filesystem.
  prefs.end();

  String statusStr = {};
  String tmpStr = {};
  tm timeInfo = {};

  // Start local data collection independently of the network phase. The
  // execution handle owns the operation and sensor until the explicit wait
  // before MQTT/rendering.
  auto sensorExecution = executeParallelAsync(createEnvironmentSensorOperations(environment_data));

  // START TIMING FOR WIFI + TIME SYNC + API
  unsigned long networkStartTime = millis();

  // START WIFI
  int8_t wifiRSSI = 0;  // “Received Signal Strength Indicator"
  wl_status_t wifiStatus = startWiFi(wifiRSSI);
  wakeStats.wifiMs = millis() - networkStartTime;
  if (wifiStatus != WL_CONNECTED) {  // WiFi Connection Failed
    sensorExecution.close();
    killWiFi();
    if (wifiStatus == WL_NO_SSID_AVAIL) {
      LOG_WARNING("%s", TXT_NETWORK_NOT_AVAILABLE);
      showErrorScreen(wifi_x_196x196, TXT_NETWORK_NOT_AVAILABLE);
    } else {
      LOG_WARNING("%s", TXT_WIFI_CONNECTION_FAILED);
      showErrorScreen(wifi_x_196x196, TXT_WIFI_CONNECTION_FAILED);
    }
    beginDeepSleep(startTime, &timeInfo);
  }

  const unsigned long timeSyncStartTime = millis();
  bool timeConfigured = configureTime(&timeInfo);
  wakeStats.timeSyncMs = millis() - timeSyncStartTime;

  if (!timeConfigured) {
    LOG_WARNING("%s", TXT_TIME_SYNCHRONIZATION_FAILED);
    handleNetworkError(wi_time_4_196x196, TXT_TIME_SYNCHRONIZATION_FAILED, "", startTime, &timeInfo, batteryVoltage,
                       batteryPercent, wifiRSSI, sensorExecution, environment_data.sensor);
  }

  unsigned long apiRequestsStartTime = millis();
  // The requests below are dominated by CPU-bound TLS handshakes. Drop back
  // as soon as they finish, before any error handling (MQTT, error screen).
  setCpuFrequencyMhz(CPU_FREQ_FETCH_MHZ);
  // MAKE API REQUESTS — parallel with bounded pool (max 2 concurrent)
  auto fetchBundle = createFetchBundle(environment_data);
  auto results = executeParallel(fetchBundle.ops);
  setCpuFrequencyMhz(CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ);
  wakeStats.fetchMs = millis() - apiRequestsStartTime;
  tlsSessionTransportCounts(wakeStats.tlsHandshakes, wakeStats.tlsResumed);
  for (size_t i = 0; i < fetchBundle.ops.size(); ++i) {
    if (!results[i].isOk() && fetchBundle.ops[i]->shouldAbortOnFailure()) {
      statusStr = fetchBundle.ops[i]->name();
      tmpStr = results[i].detail();
      handleNetworkError(wi_cloud_down_196x196, statusStr, tmpStr, startTime, &timeInfo, batteryVoltage, batteryPercent,
                         wifiRSSI, sensorExecution, environment_data.sensor);
    }
    // Optional failures are logged and their provider operation has already
    // disengaged its report group; rendering continues.
    if (!results[i].isOk() && !fetchBundle.ops[i]->shouldAbortOnFailure()) {
      LOG_WARNING("Optional provider operation %s failed: %s", fetchBundle.ops[i]->name(), results[i].detail().c_str());
    }
  }
  // Synchronize and release the local producer once, immediately before
  // consumers use the report. The report owns the copied readings after this.
  sensorExecution.close();

// SEND MQTT STATUS (success case)
#if defined(HOME_ASSISTANT_MQTT_ENABLED) && HOME_ASSISTANT_MQTT_ENABLED
  publishMqtt(batteryVoltage, batteryPercent, wifiRSSI, millis() - apiRequestsStartTime, environment_data.sensor);
#endif

  killWiFi();  // WiFi no longer needed
  long networkDuration = millis() - networkStartTime;
  LOG_INFO("Network operations took %ss", String(networkDuration / 1000.0, 3).c_str());

  const unsigned long drawStartTime = millis();
  // Sun and moon states change slowly and cost a few hundred milliseconds of
  // software floating point, so they are reused across wakes.
  const time_t now = time(nullptr);
  environment_data.sun = getSunStateCached(LAT.toDouble(), LON.toDouble(), now);
  environment_data.moon = getMoonStateCached(LAT.toDouble(), LON.toDouble(), now);

  String refreshTimeStr;
  getRefreshTimeStr(refreshTimeStr, timeConfigured, &timeInfo);
  String dateStr;
  getDateStr(dateStr, &timeInfo);

  // With display.maxScreenAgeMinutes set, leave the panel alone while it
  // already shows this screen.
  uint32_t screenHash = 0;
  if (EPD_MAX_SCREEN_AGE_MINUTES > 0) {
    screenHash = hashWeatherScreen(dateStr, timeInfo, statusStr, wifiRSSI, batteryVoltage);
  }
  wakeStats.drawMs = millis() - drawStartTime;
  logPreviousWakeStats();

  if (weatherScreenIsCurrent(screenHash)) {
    LOG_INFO("Screen content unchanged, skipping the panel refresh");
  } else {
    // RENDER FULL REFRESH
    const unsigned long panelStartTime = millis();
    shownWeatherScreenHash = 0;  // not known to be complete until the refresh ends
    initDisplay();
    do {
      drawWeatherContent(dateStr, timeInfo);
      drawStatusBar(statusStr, refreshTimeStr, wifiRSSI, batteryVoltage);
    } while (display.nextPage());
    // GxEPD2 only logs a BUSY timeout; remember the screen as displayed only
    // if every BUSY wait of this render completed.
    const bool refreshCompleted = epdRefreshCompleted();
    powerOffDisplay();
    shownErrorScreenHash = 0;  // the weather screen replaced any error screen
    if (refreshCompleted) {
      shownWeatherScreenHash = screenHash;
      shownWeatherScreenTime = time(nullptr);
    }
    wakeStats.panelMs = millis() - panelStartTime;
  }

  // DEEP SLEEP
  beginDeepSleep(startTime, &timeInfo);
}  // end setup

/* This will never run
 */
void loop() {}  // end loop

#endif  // !PIO_UNIT_TESTING
