# ESP32 E-Paper Weather Display

[![Build](https://github.com/lumixen/esp32-weather-epd/actions/workflows/build.yaml/badge.svg)](https://github.com/lumixen/esp32-weather-epd/actions/workflows/build.yaml)
[![Tests](https://github.com/lumixen/esp32-weather-epd/actions/workflows/test.yaml/badge.svg)](https://github.com/lumixen/esp32-weather-epd/actions/workflows/test.yaml)

Weather display firmware for the Lolin D32, DFRobot FireBeetle 2 ESP32-E,
DFRobot FireBeetle 2 ESP32-C6, and supported 7-inch e-paper panels. It combines weather forecasts, air
quality, alerts, optional local sensor measurements, and Home Assistant MQTT
discovery in a low-power display that periodically wakes, refreshes, and
sleeps.

## Contents

- [Features](#features)
- [Supported panels](#supported-panels)
- [Quick start](#quick-start)
- [Hardware and wiring](#hardware-and-wiring)
- [Everything is a provider](#everything-is-a-provider)
- [Configuration](#configuration)
- [Power consumption](#power-consumption)
- [Multiple devices](#multiple-devices)
- [Home Assistant integration](#home-assistant-integration)
- [QEMU unit tests](#qemu-unit-tests)
- [Troubleshooting](#troubleshooting)
- [Contributing and license](#contributing-and-license)

## Features

- Forecasts, air-quality data, and weather alerts from multiple providers.
- Optional local sensor measurements.
- Support for black-and-white, red/black/white, and 7-color e-paper panels.
- Home Assistant integration through MQTT auto-discovery.
- Independent configuration for multiple displays.

<p float="left">
  <img src="https://github.com/user-attachments/assets/15d49106-3b07-4fbe-b252-1a642cb1251c" width="49%" />
  <img src="https://github.com/user-attachments/assets/d7e9c4d2-8885-43cd-aa22-df5e04820dd2" width="49%" />
</p>

Enclosure files and assembly instructions are available on
[Printables](https://www.printables.com/model/1469770-75-e-paper-frame-for-lolin-d32-waveshare-driver).

## Supported panels

The default configuration is set up for a Lolin D32 connected to an e-paper
driver board. The firmware also supports the original FireBeetle 2 ESP32-E
wiring and the FireBeetle 2 ESP32-C6 through their dedicated device templates.
Select the panel and driver that match your hardware in the selected
configuration.

| Panel | Resolution | Colors | Status |
|---|---:|---|---|
| Waveshare 7.5-inch e-paper (v2) | 800x480 | Black/White | Supported |
| Good Display GDEY075T7, 7.5-inch | 800x480 | Black/White | Supported |
| Waveshare 7.5-inch e-Paper (B) | 800x480 | Red/Black/White | Supported |
| Good Display GDEY075Z08, 7.5-inch | 800x480 | Red/Black/White | Supported |
| Waveshare 7.3-inch ACeP e-Paper (F) | 800x480 | 7-color | Supported |
| Good Display GDEY073D46, 7.3-inch | 800x480 | 7-color | Supported |
| Waveshare 7.5-inch e-paper (v1) | 640x384 | Black/White | Limited support; some information is not displayed |
| Good Display GDEW075T8, 7.5-inch | 640x384 | Black/White | Limited support; some information is not displayed |
| DKE DEPG0750RWF86BF (86BF), 7.5-inch | 800x480 | Red/Black/White | Supported |

The 800x480 black/white panels (`GENERIC_BW_V2`) can use a fast full refresh:
add `fastRefresh: true` to the `display` section of the configuration to
refresh in about 1.2 s with one short flash instead of about 4.2 s with
several:

```yaml
display:
  panel: GENERIC_BW_V2
  fastRefresh: true
```

Fast refresh works on the Good Display GDEY075T7 and newer Waveshare v2
panels. It bypasses the panel's temperature compensation, so leave it off for
displays in cold locations. The color and 640x384 panels do not support it.

## Quick start

### Prerequisites

- A supported ESP32 board: Lolin D32, DFRobot FireBeetle 2 ESP32-E, or DFRobot
  FireBeetle 2 ESP32-C6.
- A supported e-paper panel and compatible driver board.
- A USB cable suitable for programming the board.
- [PlatformIO](https://platformio.org/), either through the PlatformIO IDE
  extension for VS Code or the PlatformIO CLI.
- Network access for the configured weather providers and, optionally, an MQTT
  broker.

Docker is additionally required only for the QEMU unit tests.

### Configure, build, and upload

1. Clone this repository and open it in VS Code, or change into the repository
   directory in a terminal.
2. Create the local configuration from the tracked example:

   ```sh
   cp config.example.yml config.yml
   ```

3. Edit `config.yml` for your panel, driver, WiFi network, location, timezone,
   providers, and display preferences. The file is ignored by Git because it
   can contain credentials.
4. Validate the configuration before building:

   ```sh
   ~/.platformio/penv/bin/python scripts/config.py --validate ./config.yml
   ```

5. Build the default PlatformIO environment:

   ```sh
   ~/.platformio/penv/bin/pio run -e lolin_d32
   ```

6. Connect the board over USB and upload the firmware:

   ```sh
   ~/.platformio/penv/bin/pio run -e lolin_d32 -t upload
   ```

   If `pio` is on your `PATH`, the `~/.platformio/penv/bin/` prefix is not
   needed. The same build and upload operations are available from the
   PlatformIO buttons in VS Code.

7. View serial output at 115200 baud when troubleshooting:

   ```sh
   ~/.platformio/penv/bin/pio device monitor -b 115200
   ```

The default environment is `lolin_d32`. For the original FireBeetle 2
ESP32-E wiring, use the `dfrobot_firebeetle2_esp32e` environment and the
separate [`devices/firebeetle2.example.yml`](devices/firebeetle2.example.yml)
template:

```sh
cp devices/firebeetle2.example.yml devices/firebeetle2.yml
./scripts/devices.sh validate firebeetle2
./scripts/devices.sh build firebeetle2 --env dfrobot_firebeetle2_esp32e
./scripts/devices.sh flash firebeetle2 --env dfrobot_firebeetle2_esp32e
```

For the FireBeetle 2 ESP32-C6, use the `dfrobot_firebeetle2_esp32c6`
environment and the
[`devices/firebeetle2-c6.example.yml`](devices/firebeetle2-c6.example.yml)
template:

```sh
cp devices/firebeetle2-c6.example.yml devices/firebeetle2-c6.yml
./scripts/devices.sh validate firebeetle2-c6
./scripts/devices.sh build firebeetle2-c6 --env dfrobot_firebeetle2_esp32c6
./scripts/devices.sh flash firebeetle2-c6 --env dfrobot_firebeetle2_esp32c6
```

The generated `include/config.h` is a build artifact; do not edit it manually.
Change the selected YAML configuration and build again instead.

## Hardware and wiring

The following wiring is specific to the Lolin D32 board. Verify the pinout and
voltage requirements of the selected driver board before connecting it.

<table>
  <tr>
    <td valign="middle">
      <img width="459" alt="Lolin D32 wiring schematic" src="https://github.com/user-attachments/assets/278b804c-fa89-4595-b60a-8fa0e6571931" />
    </td>
    <td valign="top">
      <table>
        <thead>
          <tr>
            <th>Connection</th>
            <th>Lolin D32 pin</th>
          </tr>
        </thead>
        <tbody>
          <tr><td>E-paper PWR</td><td>GPIO2</td></tr>
          <tr><td>E-paper BUSY</td><td>GPIO4</td></tr>
          <tr><td>E-paper RST</td><td>GPIO16</td></tr>
          <tr><td>E-paper DC</td><td>GPIO17</td></tr>
          <tr><td>E-paper CS</td><td>GPIO5</td></tr>
          <tr><td>E-paper CLK/SCK</td><td>GPIO18</td></tr>
          <tr><td>E-paper DIN/MOSI</td><td>GPIO23</td></tr>
          <tr><td>E-paper MISO</td><td>GPIO19</td></tr>
          <tr><td>E-paper VCC</td><td>3V3</td></tr>
        </tbody>
      </table>
    </td>
  </tr>
</table>

The pin assignments are configurable where supported by the hardware. The
full Lolin example includes the pin section and remains the reference for
Lolin D32 installations. FireBeetle users should use the dedicated device
templates rather than changing `config.example.yml`.

### FireBeetle 2 ESP32-E wiring

The following mapping is identical to the original
[`lmarzen/esp32-weather-epd`](https://github.com/lmarzen/esp32-weather-epd)
wiring, so existing FireBeetle installations do not need to be rewired.
<table>
  <tr>
    <td valign="middle">
      <img width="459" alt="FireBeetle 2 ESP32-E wiring schematic" src="https://github.com/user-attachments/assets/e4a8ee10-e90a-4d26-b30c-4723a2201905" />
    </td>
    <td valign="top">
      <table>
        <thead>
          <tr>
            <th>Connection</th>
            <th>FireBeetle 2 ESP32-E pin</th>
          </tr>
        </thead>
        <tbody>
          <tr><td>Battery ADC (<code>A2</code>)</td><td>GPIO34</td></tr>
          <tr><td>E-paper PWR</td><td>GPIO26</td></tr>
          <tr><td>E-paper BUSY</td><td>GPIO14</td></tr>
          <tr><td>E-paper RST</td><td>GPIO21</td></tr>
          <tr><td>E-paper DC</td><td>GPIO22</td></tr>
          <tr><td>E-paper CS</td><td>GPIO13</td></tr>
          <tr><td>E-paper CLK/SCK</td><td>GPIO18</td></tr>
          <tr><td>E-paper DIN/MOSI</td><td>GPIO23</td></tr>
          <tr><td>E-paper MISO</td><td>GPIO19</td></tr>
          <tr><td>E-paper VCC</td><td>3V3</td></tr>
          <tr><td>BME280 power</td><td>GPIO4</td></tr>
          <tr><td>BME280 SDA</td><td>GPIO17</td></tr>
          <tr><td>BME280 SCL</td><td>GPIO16</td></tr>
        </tbody>
      </table>
    </td>
  </tr>
</table>

The FireBeetle battery circuit uses a 1 MΩ + 1 MΩ divider; the firmware
applies the corresponding 2× correction. The BME280 address in the template is
`0x76`.

### FireBeetle 2 ESP32-C6 wiring

The ESP32-C6 has a different set of GPIOs from the ESP32-E, so this board uses
its own wiring. The SPI and I2C signals use the board's default `SCK`/`MOSI`/
`MISO` and `SDA`/`SCL` pins, and DC/RST/CS follow DFRobot's GDI display
connector convention. GPIO9 (BOOT), GPIO12/13 (USB), GPIO15 (onboard LED),
and GPIO16/17 (UART0) are left free.

| Connection | FireBeetle 2 ESP32-C6 pin |
|---|---|
| Battery ADC (onboard divider) | GPIO0 |
| E-paper PWR | GPIO18 (`D7`) |
| E-paper BUSY | GPIO7 (`D11`) |
| E-paper RST | GPIO14 (`D3`) |
| E-paper DC | GPIO8 (`D2`) |
| E-paper CS | GPIO1 (`D6`) |
| E-paper CLK/SCK | GPIO23 (`SCK`) |
| E-paper DIN/MOSI | GPIO22 (`MOSI`) |
| E-paper MISO | GPIO21 (`MISO`) |
| E-paper VCC | 3V3 |
| BME280 power | GPIO6 (`D12`) |
| BME280 SDA | GPIO19 (`SDA`) |
| BME280 SCL | GPIO20 (`SCL`) |

The board measures the battery through an onboard divider on GPIO0, and the
firmware applies the same 2× correction. Serial logs are sent over the board's
native USB port (USB CDC), so no USB-to-serial adapter is needed.

## Everything is a provider

The `providers` list is the central data-integration model. A provider is not
limited to a remote weather API: it is any component that supplies one or more
named data groups to the display's provider-agnostic weather report.

Each configured provider owns one or more capabilities:

| Capability | Meaning |
|---|---|
| `current_forecast` | Current weather conditions |
| `hourly_forecast` | Hourly forecast data |
| `daily_forecast` | Daily forecast data |
| `air_quality` | Air-quality measurements and index data |
| `alerts` | Weather alerts |
| `in_temperature` | Local indoor temperature |
| `in_humidity` | Local indoor humidity |
| `in_pressure` | Local indoor pressure |

Remote providers fetch and normalize data from an external service. Local
providers, such as `bme280`, use the same model even though they read a sensor
instead of making an HTTP request. The renderer consumes the normalized report
and does not need to know which API or sensor produced the data.

A provider may own multiple capabilities. For example, OpenWeatherMap One
Call provides forecast data and alerts. Providers may also create more than
one fetch operation when a service uses separate endpoints internally.

Each capability can have at most one owner. The current, hourly, and daily
forecast capabilities are required. Air quality is required when `AIR_QUALITY`
is present in `rendering.leftPanelLayout`, and the matching local sensor
capability is required for the indoor items `INTEMPERATURE`, `INHUMIDITY`, and
`INPRESSURE`. Otherwise alerts and local sensor capabilities are optional. The configuration validator rejects unknown providers, duplicate
capability ownership, missing required capabilities, and unsupported
precipitation settings.

Provider-specific settings stay on the provider entry. Depending on the
provider, these can include `transport`, `apiKey`, `alerts`, `country`,
`forecastPointId`, `stationId`, and BME280 pin and address settings.

For example, these entries combine into one report:

```yaml
providers:
  - provider: open_meteo_forecast       # current/hourly/daily forecast
    transport: HTTPS_VERIFY
  - provider: open_meteo_air_quality    # air quality
    transport: HTTPS_VERIFY
  - provider: meteoalarm_alert           # alerts
    country: netherlands
  - provider: bme280                     # indoor temperature/humidity/pressure
    pins:
      power: 27
      sda: 21
      scl: 22
    address: 0x76
```

Normally, combine complementary providers rather than configuring two
providers for the same capability. The authoritative capability declarations
are in [`scripts/provider_capabilities.py`](scripts/provider_capabilities.py).

### Available providers

| Provider | Data |
|---|---|
| [Open-Meteo](https://open-meteo.com/)<br>`open_meteo_forecast` | `current_forecast`, `hourly_forecast`, `daily_forecast` |
| [Google Weather API](https://developers.google.com/maps/documentation/weather)<br>`google_weather_forecast` | `current_forecast`, `hourly_forecast`, `daily_forecast` |
| [Open-Meteo Air Quality](https://open-meteo.com/en/docs/air-quality-api)<br>`open_meteo_air_quality` | `air_quality` |
| [NOAA/NWS](https://www.weather.gov/documentation/services-web-api)<br>`noaa_forecast` | `current_forecast`, `hourly_forecast`, `daily_forecast` |
| [MeteoSwiss](https://www.meteoswiss.admin.ch/)<br>`meteoswiss_forecast` | `current_forecast`, `hourly_forecast`, `daily_forecast` |
| [OpenWeatherMap One Call 3.0](https://openweathermap.org/api/one-call-3)<br>`openweathermap_onecall_v3` | `current_forecast`, `hourly_forecast`, `daily_forecast`, `alerts` (embedded alerts) |
| [OpenWeatherMap One Call 4.0](https://openweathermap.org/api/one-call-4)<br>`openweathermap_onecall_v4` | `current_forecast`, `hourly_forecast`, `daily_forecast` (current, hourly, and daily timelines); optional `alerts` with `alerts: true` |
| [OpenWeatherMap Air Pollution](https://openweathermap.org/api/air-pollution)<br>`openweathermap_air_quality` | `air_quality` |
| [MeteoAlarm](https://www.meteoalarm.org/)<br>`meteoalarm_alert` | `alerts` |
| [BME280](https://www.bosch-sensortec.com/products/environmental-sensors/humidity-sensors-bme280/)<br>`bme280` | `in_temperature`, `in_humidity`, `in_pressure` |

## Configuration

[`config.example.yml`](config.example.yml) is the canonical full Lolin D32
configuration example. Copy it to `config.yml` for a Lolin installation and
edit it rather than copying a large YAML snippet from this README. FireBeetle
installations use the separate
[`devices/firebeetle2.example.yml`](devices/firebeetle2.example.yml) (ESP32-E)
and [`devices/firebeetle2-c6.example.yml`](devices/firebeetle2-c6.example.yml)
(ESP32-C6) templates.
Per-device installations can also use the
[`devices/kitchen.example.yml`](devices/kitchen.example.yml) template.

The main configuration groups are:

| Group | Purpose |
|---|---|
| `display` | E-paper panel, driver board, display pins, fast refresh, and skipping unchanged refreshes |
| `providers` | Select forecast, air-quality, alert, and local sensor sources |
| `wifi` | WiFi credentials and optional network settings |
| `location` | Coordinates, city, and timezone |
| `ntp` | NTP servers, synchronization interval, and timeout |
| `rendering.units` | Temperature, speed, pressure, distance, and precipitation units |
| `rendering` | Fonts, formatting, layout, status-bar options, and colors |
| `battery` | Battery monitoring and ADC pin |
| `schedule` | Refresh and sleep behavior |
| `homeAssistantMqtt` | Optional Home Assistant MQTT integration |
| `logLevel` | Serial logging verbosity |

`rendering.leftPanelLayout` maps one-based display slots to items. Missing
slots are left empty, so sparse layouts are supported:

```yaml
rendering:
  leftPanelLayout:
    1: SUNRISE
    2: SUNSET
    5: HUMIDITY
    6: WIND
```

`location.timezone` takes a timezone database name or a POSIX TZ string:

```yaml
location:
  timezone: Europe/Zurich
  # or: timezone: CET-1CEST,M3.5.0,M10.5.0/3
```

The device has no timezone database, so the build looks the name up and gives
the firmware the zone's POSIX rule. The rule covers summer and winter time, so
the clock changes over on its own. Three limits follow from that:

- The rule is fixed when the firmware is built. If a country changes its rules,
  update the build machine's timezone database and rebuild.
- A POSIX rule holds one yearly pattern. Times before the zone's latest rule
  change, and exceptions such as Morocco's Ramadan shift, are not covered.
- On Windows, which has no timezone database, the build installs the `tzdata`
  Python package for the lookup.

The complete list of valid values and validation rules is defined in
[`scripts/schema.py`](scripts/schema.py).

## Power consumption

A battery-powered display spends almost all of its energy while it is awake
with WiFi on. Deep sleep between updates costs tens of microamps, mostly in
the board's voltage regulator, battery divider, and LEDs. Without the
measures below, most of the awake time goes to TLS handshakes, which are
CPU-bound on these chips.

The firmware keeps each wake short:

- It is built with optimization (`-O2`) and precomputed elliptic-curve tables.
- TLS prefers the P-256 key exchange, which the ESP32-C6 computes in hardware;
  X25519 is disabled.
- The CPU runs at 160 MHz only while the HTTPS requests run, and at 80 MHz
  otherwise.
- TLS sessions are resumed across deep sleep. The session each HTTPS server
  hands out is kept in RTC memory and offered on the next wake, which skips
  the certificate verification and the key exchange. A server that no longer
  accepts the session answers with a full handshake, so nothing fails. RTC
  memory is cleared by a reset or power cycle; the first wake after one does
  full handshakes. Nothing is written to flash. How long a session stays
  valid is up to the server: when tested with 10 and 30 minutes between
  connections, NOAA, Google Weather, MeteoAlarm, and MeteoSwiss observations
  resumed; the MeteoSwiss forecast server resumed some of the time; Open-Meteo
  and OpenWeatherMap did not, so their requests still do a full handshake
  after a sleep. Within one wake, later requests to the same server
  (OpenWeatherMap, NOAA) resume the session of the first.
- The WiFi access point and channel are remembered across deep sleep, so the
  next join skips the channel scan (not when `wifi` sets `scan: true`). A
  wake that fails after joining, such as a failed time sync or request,
  forgets the access point. NTP skips its random start-up delay.
- DHCP skips the client's address-conflict probe, which takes 1–2 s. Many
  DHCP servers, such as the dnsmasq in many home routers, check an address
  before offering it. If yours does not and another device has a static
  address inside the DHCP range, the two devices can end up with the same
  address. Keep static addresses outside the DHCP range, set `wifi.staticIp`,
  or delete `CONFIG_LWIP_DHCP_DOES_NOT_CHECK_OFFERED_IP=y` from
  `sdkconfig.defaults` to restore the probe.
- DHCP asks for the address of the previous wake straight away instead of
  discovering one first. The DHCP server still has to confirm it.
- The TCP receive window holds a server's whole first burst (10 segments), so
  responses up to about 14 KB need no extra round trip and large ones, such
  as some countries' MeteoAlarm feeds, download faster.
- Sunrise and sunset are computed once per day, and moonrise, moonset, and
  the moon phase once per hour.
- The board light-sleeps while the panel refreshes, and an error screen that
  is already displayed is not drawn again.

These settings have the largest effect:

| Setting | Effect |
|---|---|
| `schedule.refreshMinutes`, `bedTime`, `wakeTime` | Fewer wakes per day. One wake costs far more energy than an hour of deep sleep. |
| Provider `transport` | `HTTPS_VERIFY` checks the server's certificate chain. `HTTPS_NO_VERIFY` skips those checks but accepts any server. `HTTP` avoids TLS entirely but sends your coordinates and data unencrypted. MeteoAlarm always uses HTTPS. |
| `wifi.staticIp` | Skips DHCP. |
| `display.fastRefresh` | Shorter panel refresh on supported panels. |
| `display.maxScreenAgeMinutes` | Skips the panel refresh, and the flashing that comes with it, while the screen is unchanged. See below. |
| `wifi.precomputeKey` | Skips the WPA2 key derivation on every join. WPA2 networks only. See below. |
| `logLevel: info` or higher | Less serial output; on the ESP32 boards, serial logging blocks while it transmits. |

### Skipping unchanged refreshes

With a short `schedule.refreshMinutes`, most wakes fetch data that draws the
same screen as before. Set `display.maxScreenAgeMinutes` to leave the panel
alone on those wakes:

```yaml
display:
  maxScreenAgeMinutes: 60
schedule:
  refreshMinutes: 10
```

The device still wakes and fetches on schedule. It refreshes the panel when
anything on the screen would change, and otherwise when the shown screen
would be older than the limit by the next wake, so the refresh time in the
status bar is never older than that. The one exception is a sleep that is
itself longer than the limit: the last wake before such a night pause
(`schedule.bedTime`) refreshes the panel, and that screen stays until the
morning. The refresh time itself and the exact battery
percentage, voltage, and signal strength do not count as changes; the battery
and WiFi icons do. The value must be at least twice `refreshMinutes`. `0`, the
default, refreshes on every wake.

### Precomputed WiFi key

Joining a WPA2 network starts with deriving a key from the SSID and the
passphrase, 4096 rounds of hashing that the device repeats on every wake.
With `precomputeKey` the build does it once and the firmware carries the key
instead of the passphrase:

```yaml
wifi:
  ssid: your-wifi-ssid
  password: your-wifi-password
  precomputeKey: true
```

Use it only on WPA2 (WPA2-PSK) networks. WPA3 and WPA2/WPA3 mixed networks
authenticate with the passphrase itself, and the join fails with a derived
key. Rebuild after changing the SSID or the passphrase.

### Checking where the time goes

Every log line starts with the time since the wake began, in seconds. Every
wake also logs how long the phases of the previous wake took, in milliseconds
(the numbers below only show the format):

```text
[  3.412] [inf] [main.cpp:105] Previous wake: awake 5210 ms (WiFi 840, time sync 0, fetch 1320, MQTT 0, draw 410, panel 1650), TLS sessions resumed: 2 of 4
```

`panel` is 0 when the refresh was skipped. The line is logged one wake late,
right before the panel is refreshed, because boards with a native USB serial
port (ESP32-C6) lose the port while the panel refreshes and for up to a second
after waking. A wake that ends in the low-battery screen does not log it. At
`logLevel: debug`, each HTTPS connection also logs how long it took to set up
and whether the session was resumed:

```text
[  1.204] [dbg] [tls_session_transport.cpp:234] TLS feeds.meteoalarm.org: connected in 190 ms (session resumed)
```

Hardware also matters:

- A battery voltage divider draws current all the time: about 21 µA for
  100 kΩ + 100 kΩ and about 2 µA for 1 MΩ + 1 MΩ at 4.2 V.
- Power LEDs and voltage regulators with a high quiescent current often
  dominate deep-sleep current; check your board's schematic.
- With e-paper VCC wired to 3V3, the panel stays powered (in its hibernate
  mode) during deep sleep.

## Multiple devices

The firmware is compiled separately for each device. Every device can have an
independent panel, pinout, WiFi network, location, provider list, MQTT setup,
and display layout.

Device configurations live in `devices/<name>.yml`. They are ignored by Git
because they contain credentials; only `*.example.yml` templates are tracked.
Start with the template:

```sh
cp devices/kitchen.example.yml devices/kitchen.yml
./scripts/devices.sh validate kitchen
./scripts/devices.sh build kitchen
./scripts/devices.sh flash kitchen
```

The wrapper locates PlatformIO through `PIO_BIN`, `PATH`, or
`~/.platformio/penv/bin/pio` and supports these commands:

```sh
./scripts/devices.sh list
./scripts/devices.sh validate kitchen
./scripts/devices.sh build kitchen
./scripts/devices.sh flash kitchen
./scripts/devices.sh flash kitchen /dev/ttyUSB0
./scripts/devices.sh monitor kitchen
./scripts/devices.sh flash-monitor kitchen
./scripts/devices.sh build kitchen --env lolin_d32_qemu
./scripts/devices.sh build firebeetle2 --env dfrobot_firebeetle2_esp32e
./scripts/devices.sh build firebeetle2-c6 --env dfrobot_firebeetle2_esp32c6
./scripts/devices.sh list-envs
```

Without the wrapper, select a configuration with `ESP32_EPD_CONFIG`. A bare
name is resolved as `devices/<name>.yml`; a path containing a separator is used
as a path directly:

```sh
ESP32_EPD_CONFIG=kitchen ~/.platformio/penv/bin/pio run -e lolin_d32 -t upload
```

When `ESP32_EPD_CONFIG` is unset, the regular environment uses the root
`config.yml`. The `lolin_d32_qemu` environment instead uses the committed
configuration marked `default` in [`test/configs/index.yml`](test/configs/index.yml).

## Home Assistant integration

The optional MQTT integration publishes device information and sensor values
using Home Assistant's MQTT discovery protocol. Enable it in the selected
configuration:

```yaml
homeAssistantMqtt:
  enabled: true
  server: 192.168.1.10
  port: 1883
  username: esp32_weather
  password: your-mqtt-password
  deviceName: Kitchen weather display
  discoveryPrefix: homeassistant
```

The integration can publish:

- Battery level
- Battery voltage
- API activity duration
- WiFi signal strength
- Temperature
- Humidity
- Pressure

Battery values require battery monitoring. Temperature, humidity, and pressure
are published when the corresponding data is available from the configured
providers or local sensor. The default state-topic prefix is
`esp32_weather_epd/<clientId>/`; discovery topics use the configured
`discoveryPrefix`.

## QEMU unit tests

The unit tests run inside Docker using an ESP32 QEMU emulator and do not
require physical hardware. Test configurations are committed and pinned under
[`test/configs/`](test/configs/).

List available configurations:

```sh
bash test/run_tests_docker.sh --list
```

Run all registered configurations:

```sh
bash test/run_tests_docker.sh
```

Run one configuration while developing, or select a subset:

```sh
bash test/run_tests_docker.sh --config owm3 -v
bash test/run_tests_docker.sh --config openmeteo --config noaa
```

Each selected configuration gets its own compatible build and QEMU boot. A
new test configuration requires a pinned YAML file under `test/configs/`, a
matching `test/src/test_<id>/` suite, and an entry in the registry. The runner
and CI matrix discover registered configurations automatically.

## Troubleshooting

### Configuration validation fails

Run the validator directly and read the reported field or capability error:

```sh
~/.platformio/penv/bin/python scripts/config.py --validate ./config.yml
```

Check that exactly one provider owns the forecast capabilities and that a
provider for `air_quality` is configured when `AIR_QUALITY` is used in the
layout.

### PlatformIO is not found

Install PlatformIO through VS Code or the CLI. If it is installed in the
standard PlatformIO virtual environment, use
`~/.platformio/penv/bin/pio`, or set `PIO_BIN` when using `scripts/devices.sh`.

### Upload fails or the port is not detected

Confirm that the board is connected, select the correct USB serial port, and
pass it explicitly:

```sh
~/.platformio/penv/bin/pio run -e lolin_d32 -t upload --upload-port /dev/ttyUSB0
ESP32_EPD_CONFIG=firebeetle2 ~/.platformio/penv/bin/pio run -e dfrobot_firebeetle2_esp32e -t upload --upload-port /dev/ttyUSB0
ESP32_EPD_CONFIG=firebeetle2-c6 ~/.platformio/penv/bin/pio run -e dfrobot_firebeetle2_esp32c6 -t upload --upload-port /dev/ttyACM0
./scripts/devices.sh flash kitchen /dev/ttyUSB0
```

If a FireBeetle 2 ESP32-E upload reports `Wrong boot mode detected (0x13)!`,
unplug power, connect GPIO0 (labeled `0/D5`) to GND, power the board back up,
and retry the upload.

The FireBeetle 2 ESP32-C6 connects through the chip's native USB port, which
disappears while the board is in deep sleep and drops briefly during the
light sleep used while the panel refreshes. If an upload cannot find the board
or fails to connect, hold the BOOT button (GPIO9), press and release RST, then
release BOOT and retry the upload. Reopen the serial monitor after the board
wakes if the port reconnects.

The port therefore exists only for the few seconds the board is awake. After
the RST button is pressed, the firmware reconnects the port about a second
into the boot. A board still running firmware without this reconnect may not
show a port at all after RST on macOS while the cable is attached: unplug the
cable, press RST, then plug it back in.

The device wrapper also accepts the corresponding port for `monitor` and
`flash-monitor`.

### WiFi, NTP, or API data is unavailable

Verify the WiFi credentials, location, timezone, provider configuration, and
serial logs. Increase the NTP timeout if synchronization fails on a slow
network. For HTTPS failures, check the selected transport and the device time.

### MQTT is not discovered by Home Assistant

Confirm that the broker address, port, username, password, and
`discoveryPrefix` are correct. Check serial output for MQTT connection errors
and ensure the broker is reachable from the device's network.

### QEMU tests fail

Ensure Docker is running and retry the selected configuration with verbose
output:

```sh
bash test/run_tests_docker.sh --config openmeteo -v
```

The test runner saves QEMU diagnostics under `.pio/build/lolin_d32_qemu/`.

## Contributing and license

See [`AGENTS.md`](AGENTS.md) for repository build, testing, formatting, and
configuration conventions. The project is licensed under the
[GNU General Public License v3.0](LICENSE).
