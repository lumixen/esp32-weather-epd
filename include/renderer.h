/* Renderer declarations for esp32-weather-epd.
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

#include "config.h"
#include <vector>
#include <Arduino.h>
#include <time.h>
#include "weather_report.h"
#include "content_hashing_display.h"
#ifdef EPD_PANEL_DKE_3C_86BF
#include <GxEPD2_750c_86BF.h>
#endif
#include "moon_tools.h"

#ifdef EPD_PANEL_GENERIC_BW_V2
#define DISP_WIDTH 800
#define DISP_HEIGHT 480
#define BUSY_LEVEL LOW
#include <GxEPD2_BW.h>
#if EPD_FAST_REFRESH
// The GDEY075T7 driver forces the panel's fast full-refresh waveform (~1.2 s,
// one short flash) instead of the temperature-compensated one (~4.2 s).
using EpdBwV2Driver = GxEPD2_750_GDEY075T7;
#else
using EpdBwV2Driver = GxEPD2_750_T7;
#endif
using EpdDisplay = ContentHashingDisplay<GxEPD2_BW<EpdBwV2Driver, EpdBwV2Driver::HEIGHT>>;
#endif
#ifdef EPD_PANEL_GENERIC_3C_B
#define DISP_WIDTH 800
#define DISP_HEIGHT 480
#define BUSY_LEVEL LOW
#include <GxEPD2_3C.h>
using EpdDisplay = ContentHashingDisplay<GxEPD2_3C<GxEPD2_750c_Z08, GxEPD2_750c_Z08::HEIGHT / 2>>;
#endif
#ifdef EPD_PANEL_DKE_3C_86BF
#define DISP_WIDTH 800
#define DISP_HEIGHT 480
#define BUSY_LEVEL LOW
#include <GxEPD2_3C.h>
using EpdDisplay = ContentHashingDisplay<GxEPD2_3C<GxEPD2_750c_86BF, GxEPD2_750c_86BF::HEIGHT / 2>>;
#endif
#ifdef EPD_PANEL_GENERIC_7C_F
#define DISP_WIDTH 800
#define DISP_HEIGHT 480
#define BUSY_LEVEL LOW
#include <GxEPD2_7C.h>
using EpdDisplay = ContentHashingDisplay<GxEPD2_7C<GxEPD2_730c_GDEY073D46, GxEPD2_730c_GDEY073D46::HEIGHT / 4>>;
#endif
#ifdef EPD_PANEL_GENERIC_BW_V1
#define DISP_WIDTH 640
#define DISP_HEIGHT 384
#define BUSY_LEVEL LOW
#include <GxEPD2_BW.h>
using EpdDisplay = ContentHashingDisplay<GxEPD2_BW<GxEPD2_750, GxEPD2_750::HEIGHT>>;
#endif

// The panel's GxEPD2 display, wrapped so that a drawing pass can be hashed
// instead of rendered (see content_hashing_display.h).
extern EpdDisplay display;

typedef enum alignment { LEFT, RIGHT, CENTER } alignment_t;

uint16_t getStringWidth(const String &text);
uint16_t getStringHeight(const String &text);
void drawString(int16_t x, int16_t y, const String &text, alignment_t alignment, uint16_t color = GxEPD_BLACK);
void drawMultiLnString(int16_t x, int16_t y, const String &text, alignment_t alignment, uint16_t max_width,
                       uint16_t max_lines, int16_t line_spacing, uint16_t color = GxEPD_BLACK);
void beginLightSleep(const void *);
void prepareDisplayCanvas();
void initDisplay();
void powerOffDisplay();
bool epdRefreshCompleted();
void drawCurrentConditions(const weather_report_t &report);
void drawForecast(const weather_report_t &report, tm timeInfo);
void drawAlerts(weather_report_t &report, const String &city, const String &date);
void drawLocationDate(const String &city, const String &date);
void drawOutlookGraph(const weather_report_t &report, tm timeInfo);
uint16_t statusBarBatteryColor(uint32_t batVoltage);
void drawStatusBar(const String &statusStr, const String &refreshTimeStr, int rssi, uint32_t batVoltage);
void addStatusBarToContentHash(const String &statusStr, int rssi, uint32_t batVoltage);
void drawError(const uint8_t *bitmap_196x196, const String &errMsgLn1, const String &errMsgLn2 = "");
void drawCurrentAirQuality(const air_quality_t &air_quality);
void drawCurrentHumidity(const current_t &current);
void drawCurrentMoonphase(const moon_state_t &moon);
void drawCurrentMoonrise(const moon_state_t &moon);
void drawCurrentMoonset(const moon_state_t &moon);
void drawCurrentPressure(const current_t &current);
void drawCurrentSunrise(const sun_state_t &sun);
void drawCurrentSunset(const sun_state_t &sun);
void drawCurrentUVI(const current_t &current);
void drawCurrentVisibility(const current_t &current);
void drawCurrentWind(const current_t &current);
void drawCurrentDewpoint(const current_t &current);
void drawCurrentInPressure(std::optional<float> inPressure);
void drawCurrentInTemperature(std::optional<float> inTemperature);
void drawCurrentInHumidity(std::optional<float> inHumidity);
