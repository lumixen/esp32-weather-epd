/* Focused NOAA parser and dependency tests. Network access is deliberately
 * not used; all input is generated in memory. */

#include <unity.h>
#include <memory>
#include <vector>
#include "../string_stream.h"
#include "../local_time_assert.h"
#include "noaa_forecast_provider.h"
#include "fetch_operation.h"
#include "time_utils.h"

namespace test_noaa {

void setUp() {}
void tearDown() {}

static ProviderResult parse(const String &text, forecast_t &forecast,
                            ProviderResult (*parser)(Stream &, forecast_t &)) {
  StringStream stream(text);
  return parser(stream, forecast);
}

static String hourlyJson() {
  String json = "{\"properties\":{\"periods\":[";
  for (int i = 0; i < NUM_HOURLY; ++i) {
    if (i)
      json += ",";
    const int hour = (10 + i) % 24;
    const String hourText = (hour < 10 ? "0" : "") + String(hour);
    json += "{\"startTime\":\"2026-08-" + String(25 + (10 + i) / 24) + "T" + hourText +
            ":00:00-04:00\",\"isDaytime\":true,\"temperature\":" + String(20 + i) +
            ",\"dewpoint\":{\"value\":10},\"relativeHumidity\":{\"value\":50},";
    json += "\"probabilityOfPrecipitation\":{\"value\":40},\"windSpeed\":\"5 to 15 "
            "km/h\",\"windDirection\":\"NNE\",\"shortForecast\":\"Partly Cloudy\"}";
  }
  return json + "]}}";
}

static String dailyJson() {
  String json = "{\"properties\":{\"periods\":[";
  for (int i = 0; i < NUM_DAILY * 2; ++i) {
    if (i)
      json += ",";
    const int day = 25 + i / 2;
    json += "{\"startTime\":\"2026-08-" + String(day) + "T" + (i % 2 ? "22" : "10") +
            ":00:00-04:00\",\"isDaytime\":" + String(i % 2 == 0 ? "true" : "false") +
            ",\"temperature\":" + String(25 - i) + ",\"probabilityOfPrecipitation\":{\"value\":" + String(i * 5) +
            "},\"windSpeed\":\"10 km/h\",\"windDirection\":\"S\",\"shortForecast\":\"Sunny\"}";
  }
  return json + "]}}";
}

static void test_api_and_helpers() {
  NoaaForecastProvider provider;
  TEST_ASSERT_EQUAL_STRING("NOAA/NWS API", provider.getApiName());
  TEST_ASSERT_EQUAL(weather_condition::THUNDERSTORM,
                    NoaaForecastProvider::mapDescription("Chance Showers And Thunderstorms"));
  TEST_ASSERT_EQUAL(weather_condition::PARTLY_CLOUDY, NoaaForecastProvider::mapDescription("Partly Cloudy"));
  TEST_ASSERT_TRUE(NoaaForecastProvider::isValidApiUrl("https://api.weather.gov/gridpoints/BOX/1,2"));
  // NWS redirects HTTP to HTTPS; NOAA URLs are intentionally HTTPS-only.
  TEST_ASSERT_FALSE(NoaaForecastProvider::isValidApiUrl("http://api.weather.gov/gridpoints/BOX/1,2"));
  TEST_ASSERT_FALSE(NoaaForecastProvider::isValidApiUrl("https://example.com/weather"));
}

static void test_hourly_mapping() {
  forecast_t forecast{};
  ProviderResult result = parse(hourlyJson(), forecast, NoaaForecastProvider::deserializeHourly);
  TEST_ASSERT_TRUE(result.isOk());
  TEST_ASSERT_EQUAL_FLOAT(20.0f, forecast.hourly[0].temp);
  TEST_ASSERT_EQUAL_FLOAT(5.0f / 3.6f, forecast.hourly[0].wind_speed);
  TEST_ASSERT_EQUAL(40, forecast.hourly[0].pop);
  TEST_ASSERT_EQUAL(22, forecast.hourly[0].wind_deg);
}

static void test_daily_mapping() {
  forecast_t forecast{};
  ProviderResult result = parse(dailyJson(), forecast, NoaaForecastProvider::deserializeDaily);
  TEST_ASSERT_TRUE(result.isOk());
  TEST_ASSERT_EQUAL_FLOAT(25.0f, forecast.daily[0].temp.day);
  TEST_ASSERT_EQUAL_FLOAT(24.0f, forecast.daily[0].temp.night);
  TEST_ASSERT_EQUAL(5, forecast.daily[0].pop);

  String partialJson = "{\"properties\":{\"periods\":[{\"startTime\":\"2026-08-25T18:00:00-04:00\",\"isDaytime\":false,"
                       "\"temperature\":18,\"probabilityOfPrecipitation\":{\"value\":0},\"shortForecast\":\"Clear\"}";
  for (int i = 0; i < NUM_DAILY; ++i) {
    const int day = 26 + i;
    partialJson += ",{\"startTime\":\"2026-08-" + String(day) +
                   "T10:00:00-04:00\",\"isDaytime\":true,\"temperature\":" + String(20 + i) +
                   ",\"probabilityOfPrecipitation\":{\"value\":0},\"shortForecast\":\"Clear\"},"
                   "{\"startTime\":\"2026-08-" +
                   String(day) + "T22:00:00-04:00\",\"isDaytime\":false,\"temperature\":" + String(10 + i) +
                   ",\"probabilityOfPrecipitation\":{\"value\":0},\"shortForecast\":\"Clear\"}";
  }
  partialJson += "]}}";
  forecast_t partialForecast{};
  result = parse(partialJson, partialForecast, NoaaForecastProvider::deserializeDaily);
  TEST_ASSERT_TRUE(result.isOk());
  TEST_ASSERT_FALSE(partialForecast.daily[0].temp.max.has_value());
  TEST_ASSERT_EQUAL_FLOAT(18.0f, partialForecast.daily[0].temp.min.value());
  TEST_ASSERT_EQUAL(weather_condition::CLEAR, partialForecast.daily[0].weather.condition);
}

static void test_points_and_observation_mapping() {
  String urls[3];
  String points = "{\"properties\":{\"forecast\":\"https://api.weather.gov/gridpoints/BOX/1,2/"
                  "forecast\",\"forecastHourly\":\"https://api.weather.gov/gridpoints/BOX/1,2/forecast/"
                  "hourly\",\"observationStations\":\"https://api.weather.gov/gridpoints/BOX/1,2/"
                  "stations\",\"timeZone\":[\"America/New_York\"]}}";
  StringStream pointsStream(points);
  String timezone;
  ProviderResult result = NoaaForecastProvider::deserializePoints(pointsStream, urls[0], urls[1], urls[2], timezone);
  TEST_ASSERT_TRUE(result.isOk());
  TEST_ASSERT_EQUAL_STRING("America/New_York", timezone.c_str());
  TEST_ASSERT_TRUE(urls[0].endsWith("/forecast"));

  String observation =
      "{\"properties\":{\"timestamp\":\"2026-08-25T15:00:00-04:00\",\"textDescription\":\"Partly "
      "Cloudy\",\"temperature\":{\"value\":22,\"unitCode\":\"wmoUnit:degC\"},\"relativeHumidity\":{\"value\":55},"
      "\"seaLevelPressure\":{\"value\":101500,\"unitCode\":\"wmoUnit:Pa\"},\"windSpeed\":{\"value\":18,\"unitCode\":"
      "\"wmoUnit:km_h-1\"},\"precipitationLastHour\":{\"value\":0.2},\"cloudLayers\":[{\"amount\":\"FEW\"}]}}";
  current_t current{};
  StringStream observationStream(observation);
  result = NoaaForecastProvider::deserializeObservation(observationStream, current);
  TEST_ASSERT_TRUE(result.isOk());
  TEST_ASSERT_EQUAL_FLOAT(22.0f, current.temp);
  TEST_ASSERT_EQUAL(1015, current.pressure);
  TEST_ASSERT_EQUAL_FLOAT(5.0f, current.wind_speed);
  TEST_ASSERT_EQUAL(25, current.clouds);

  String missingHumidity =
      "{\"properties\":{\"timestamp\":\"2026-08-25T15:00:00-04:00\",\"temperature\":{\"value\":22}}}";
  current_t missingHumidityCurrent{};
  StringStream missingHumidityStream(missingHumidity);
  result = NoaaForecastProvider::deserializeObservation(missingHumidityStream, missingHumidityCurrent);
  TEST_ASSERT_TRUE(result.isOk());
  TEST_ASSERT_FALSE(missingHumidityCurrent.humidity.has_value());
}

static void test_dependency_graph() {
  NoaaForecastProvider provider;
  weather_report_t report;
  auto operations = provider.createFetchOperations(report);
  TEST_ASSERT_EQUAL(4, operations.size());
  TEST_ASSERT_EQUAL(0, operations[0]->dependencies().size());
  for (size_t i = 1; i < operations.size(); ++i) {
    TEST_ASSERT_EQUAL(1, operations[i]->dependencies().size());
    TEST_ASSERT_EQUAL(operations[0].get(), operations[i]->dependencies()[0]);
  }
}

/* test/configs/noaa.yml names the timezone America/New_York. The C library on
 * the device knows no names and falls back to UTC for one, so the build must
 * have resolved the name to its POSIX rule.
 */
static void test_configured_timezone_follows_daylight_saving() {
  TEST_ASSERT_EQUAL_STRING("America/New_York", TIMEZONE);
  applyTimezone();
  TEST_ASSERT_LOCAL_TIME(1768478400, 7, 0, false);  // 2026-01-15 12:00 UTC, EST
  TEST_ASSERT_LOCAL_TIME(1784116800, 8, 0, true);   // 2026-07-15 12:00 UTC, EDT
  // Clocks go forward on 2026-03-08 at 07:00 UTC, from 02:00 to 03:00.
  TEST_ASSERT_LOCAL_TIME(1772953200 - 1, 1, 59, false);
  TEST_ASSERT_LOCAL_TIME(1772953200, 3, 0, true);
  // Clocks go back on 2026-11-01 at 06:00 UTC, from 02:00 to 01:00.
  TEST_ASSERT_LOCAL_TIME(1793512800 - 1, 1, 59, true);
  TEST_ASSERT_LOCAL_TIME(1793512800, 1, 0, false);
  unsetenv("TZ");
  tzset();
}

/* The build hands a zone's rule to the C library as the timezone database has
 * it, and two rules there go beyond POSIX's changeover time of 0 to 24 hours.
 * scripts/posix_tz.py accepts them because the library reads them; this test
 * fails if a toolchain update changes that. Not every newlib release reads the
 * negative time: see _CHANGEOVER_HOURS_MAX there.
 */
static void test_c_library_reads_changeover_times_beyond_one_day() {
  // America/Nuuk: summer time starts an hour before the last Sunday of March.
  setenv("TZ", "<-02>2<-01>,M3.5.0/-1,M10.5.0/0", 1);
  tzset();
  TEST_ASSERT_LOCAL_TIME(1774744200, 22, 30, false);  // 2026-03-29 00:30 UTC
  TEST_ASSERT_LOCAL_TIME(1774747800, 0, 30, true);    // 2026-03-29 01:30 UTC
  TEST_ASSERT_LOCAL_TIME(1792888200, 23, 30, true);   // 2026-10-25 00:30 UTC
  TEST_ASSERT_LOCAL_TIME(1792891800, 23, 30, false);  // 2026-10-25 01:30 UTC
  // Asia/Jerusalem: summer time starts 26 hours into the fourth Thursday of
  // March, that is on the Friday at 02:00.
  setenv("TZ", "IST-2IDT,M3.4.4/26,M10.5.0", 1);
  tzset();
  TEST_ASSERT_LOCAL_TIME(1774567800, 1, 30, false);  // 2026-03-26 23:30 UTC
  TEST_ASSERT_LOCAL_TIME(1774571400, 3, 30, true);   // 2026-03-27 00:30 UTC
  unsetenv("TZ");
  tzset();
}

void registerTests() {
  RUN_TEST(test_api_and_helpers);
  RUN_TEST(test_hourly_mapping);
  RUN_TEST(test_daily_mapping);
  RUN_TEST(test_points_and_observation_mapping);
  RUN_TEST(test_dependency_graph);
  RUN_TEST(test_configured_timezone_follows_daylight_saving);
  RUN_TEST(test_c_library_reads_changeover_times_beyond_one_day);
}

}  // namespace test_noaa
