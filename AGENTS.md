# AGENTS.md

ESP32 e-paper weather display (PlatformIO, pioarduino platform 55.03.313: Arduino core 3.3.13 compiled as an ESP-IDF 5.5.6 component).

## Build

PlatformIO is NOT on `PATH`; use the project virtualenv binary:

```sh
~/.platformio/penv/bin/pio run -e lolin_d32
~/.platformio/penv/bin/pio run -e dfrobot_firebeetle2_esp32e
~/.platformio/penv/bin/pio run -e dfrobot_firebeetle2_esp32c6
```

- Supported hardware environments: `lolin_d32` (board `lolin_d32`),
  `dfrobot_firebeetle2_esp32e` (board `dfrobot_firebeetle2_esp32e`), and
  `dfrobot_firebeetle2_esp32c6` (board `dfrobot_firebeetle2_esp32c6`, a
  single-core RISC-V ESP32-C6); all use the `arduino, espidf` framework and run
  the CPU at 80 MHz. `main.cpp` raises it to 160 MHz (same PLL as 80 MHz on
  every target, so WiFi is not disturbed) only while the CPU-bound HTTPS
  fetches run.
- `lolin_d32` remains the default environment. FireBeetle 2 ESP32-E uses the
  original project's pinout through `devices/firebeetle2.example.yml`;
  FireBeetle 2 ESP32-C6 uses its own pinout through
  `devices/firebeetle2-c6.example.yml` (every pin set explicitly, since the
  schema's pin defaults are ESP32 pins).
- Keep chip-specific code target-portable with ESP-IDF capability macros rather
  than board names: the e-paper BUSY light-sleep wakeup uses EXT0 when
  `SOC_PM_SUPPORT_EXT0_WAKEUP` (ESP32) and the GPIO wakeup source otherwise
  (ESP32-C6); battery ADC calibration uses curve fitting when
  `ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED` and line fitting otherwise.
  ESP-IDF isolates GPIOs during light sleep on the ESP32-C6, so
  `initDisplay()` exempts the e-paper output pins with `gpio_sleep_sel_dis()`
  (a no-op on the ESP32); otherwise they float while the panel refreshes.
  On chips with a built-in USB serial port (`SOC_USB_SERIAL_JTAG_SUPPORTED`,
  the ESP32-C6), `setup()` detaches that port for 250 ms after a power-on
  reset (`reattachUsbSerialAfterPowerOn()` in `main.cpp`): with the cable
  attached, macOS takes the freshly reset chip for a low-speed device and
  gives up on it until it reconnects, so the port would not appear until the
  next wake from deep sleep.
- Verify: builds must end with `[SUCCESS]`. Typical footprint with the example configs: ESP32 boards RAM ~29% (94 KB / 320 KB), Flash ~55% (1.7 MB / 3 MB); ESP32-C6 RAM ~29% (96 KB / 320 KB), Flash ~61% (1.9 MB / 3 MB).
- Toolchain: PlatformIO Core 6.2 (SCons 4.11) needs pioarduino platform 55.03.312 or newer. Keep the `platform` URL in `platformio.ini` and the `platformio==` pins in `.github/workflows/build.yaml` and `test/docker/Dockerfile` in step. After changing the Dockerfile, run `docker rmi esp32-weather-epd-test` so `test/run_tests_docker.sh` rebuilds the image.
- Upload to device: `~/.platformio/penv/bin/pio run -e <environment> -t upload`; serial monitor: `-t monitor` (115200 baud). The ESP32-C6 board logs over native USB CDC: its board definition's `build.extra_flags` (`ARDUINO_USB_MODE=1`, `ARDUINO_USB_CDC_ON_BOOT=1`) reach the IDF-compiled Arduino core because PlatformIO applies board flags before building frameworks.

## ESP-IDF configuration

- The platform (`framework = arduino, espidf`) builds Arduino as an ESP-IDF component, so ESP-IDF options are configurable.
- `sdkconfig.defaults` is the source of truth for the ESP-IDF side (CPU frequency, flash size, partition table, mbedTLS options, Arduino autostart/variant); the full expanded config lands in the generated `sdkconfig.<env>` (build artifact).
- Change options in `sdkconfig.defaults`, or interactively with `~/.platformio/penv/bin/pio run -e lolin_d32 -t menuconfig`.
- Gotchas: `CONFIG_MBEDTLS_PSK_MODES=y` + `CONFIG_MBEDTLS_KEY_EXCHANGE_PSK=y` are required by Arduino 3.x `NetworkClientSecure` (its `ssl_client.cpp` compiles out otherwise → undefined references at link). `CONFIG_ARDUINO_VARIANT` is selected per environment (`"d32"` for Lolin, `"dfrobot_firebeetle2_esp32e"` for FireBeetle 2 ESP32-E, and `"dfrobot_firebeetle2_esp32c6"` for FireBeetle 2 ESP32-C6) to supply board-specific defines such as `LED_BUILTIN`. `sdkconfig.defaults` is shared by all targets; options a target lacks are ignored for that target.
- Power settings in `sdkconfig.defaults`: wake time is dominated by CPU-bound TLS handshakes, so the build uses `-O2` (`CONFIG_COMPILER_OPTIMIZATION_PERF`) and precomputed EC tables (`CONFIG_MBEDTLS_ECP_FIXED_POINT_OPTIM`). X25519 is disabled on purpose (`CONFIG_MBEDTLS_ECP_DP_CURVE25519_ENABLED=n`) so TLS negotiates P-256, which the ESP32-C6 computes in its ECC hardware (X25519 and P-384 are software there). DHCP skips the client ARP conflict check (1–2 s; this relies on the DHCP server not offering an address in use, see README "Power consumption") and SNTP skips its random startup delay. `platformio.ini` removes the unused `espressif/esp-modbus` component (`custom_component_remove` in `[env]`): its CMakeLists forces `-Werror`, and at `-O2` GCC raises `stringop-truncation` in it.
- TLS session resumption across deep sleep: HTTPS requests made through `espHttpGetWithRetry()` / `EspHttpClientSession` use the project's transport (`src/tls_session_transport.cpp`), which offers the server the session cached in RTC memory (`src/tls_session_cache.cpp`, 4 slots x 640 bytes) and caches the one the handshake ends with. This needs `CONFIG_ESP_TLS_CLIENT_SESSION_TICKETS=y`, `CONFIG_ESP_HTTP_CLIENT_ENABLE_CUSTOM_TRANSPORT=y`, and `CONFIG_MBEDTLS_SSL_KEEP_PEER_CERTIFICATE=n` (with the peer certificate a serialized session would not fit a slot); without the first two the code falls back to the HTTP client's own transport. The transport implements only what the providers use (certificate bundle or no verification); a request with any other TLS option falls back as well, so extend `supportsConfig()` together with `transportConnect()` when a provider needs more. TLS 1.3 is off; the "session resumed" check compares TLS 1.2 master secrets.
- Network settings in `sdkconfig.defaults`: `CONFIG_LWIP_DHCP_RESTORE_LAST_IP=y` (the DHCP client requests its previous address first; the address lives in NVS and is written only when it changes) and a 10-segment TCP receive window (`CONFIG_LWIP_TCP_WND_DEFAULT=14400`, with `CONFIG_LWIP_TCP_RECVMBOX_SIZE` = window / MSS + 2).
- State kept across deep sleep lives in `RTC_DATA_ATTR` variables (TLS sessions, WiFi join cache, sun/moon cache, shown-screen hashes, wake timings, RTC drift). The ESP32 has 8 KB of RTC slow memory (ESP32-C6: 16 KB) and about 2.8 KB is used; the linker fails the build if it overflows. RTC memory is zeroed by a reset, so every such cache must work from an empty state.

## Testing

Unit tests run on the ESP32 QEMU emulator inside Docker — no hardware needed:

```sh
bash test/run_tests_docker.sh
bash test/run_tests_docker.sh --config owm3 -v
bash test/run_tests_docker.sh --config openmeteo --config noaa
```

- One Unity env: `lolin_d32_qemu` (board `lolin_d32`), run one selected registry configuration at a time. QEMU tests cover the ESP32 target only (the image ships `qemu-system-xtensa`); the ESP32-C6 environment is verified by building it. The config is baked into the firmware at compile time, so `test/run_tests.sh` reuses the env once per selected config and selects exactly one compatible root suite with `-f`; the mapping comes from `test/configs/index.yml`. Each root has a single driver and feature-level `.inc` modules, so all cases for that config share one build, boot, and Unity session. The provider combinations intentionally differ; do not collect incompatible roots together. All selected runs execute; the script exits non-zero if any selected run failed. The run must end with all test cases succeeding.
- Test configs are **committed and pinned** (`test/configs/*.yml`); test builds must never depend on the untracked local `config.yml`. Adding a config variant = a new pinned `.yml`, a matching root under `test/src/`, and one entry in `test/configs/index.yml`; do not add another per-config shell or CI block.
- The env compiles `src/` together with the tests (`test_build_src = yes`); `main.cpp` is excluded via `#if !defined(PIO_UNIT_TESTING)`. Test suite discovery and mapping come from `test/configs/index.yml`; each compatible configuration root under `test/src/` contains its `test_<config>.cpp` driver plus feature-level `.inc` modules and fixtures. Add a new configuration variant as a new root and registry entry; do not collect incompatible roots together. `test_dir = test/src` keeps the test infrastructure outside the build. The shared read-only stream helper over a String lives in `test/src/string_stream.h` (include it as `"../string_stream.h"`).
- `PIO_UNIT_TESTING` is set via `build_src_flags` in the qemu env: pioarduino compiles `src/` through the IDF build, which does not receive the macro PlatformIO's test runner adds for libraries.
- The emulator hookup is the docs' multiline `test_testing_command` (each line = executable + args, `this.__env__` = env name): `python3 test/qemu_broker.py --qemu /opt/qemu/... --esptool ${sysenv.HOME}/.platformio/penv/bin/esptool --build-dir ${platformio.build_dir}/${this.__env__}`. The broker merges bootloader + partitions + app into a flash image (esptool `merge_bin`) and boots it with `qemu-system-xtensa`; serial output streams to stdout where PlatformIO's Unity runner parses it.
- Mechanics: repo bind-mounted read-write at `/project` → build artifacts land in `.pio/` on the host. PlatformIO toolchains are cached in the named Docker volume `esp32-weather-epd-pio` (`/root/.platformio` in-container; `docker volume rm esp32-weather-epd-pio` forces re-download). QEMU is baked into the image at `/opt/qemu`; the `esp32-weather-epd-test` image is rebuilt only when missing (`docker rmi` to force).
- The broker uses the PlatformIO venv's esptool (`~/.platformio/penv/bin/esptool`): the tool-esptoolpy package ships esptool v5, whose Python deps the container image does not provide.

## Configuration pipeline

- `config.yml` is the user configuration source of truth (WiFi, API keys, units, layout, colors, locale).
- `scripts/config.py` (registered as `extra_scripts`) validates `config.yml` against `scripts/schema.py` (pydantic) and generates `include/config.h` at build time. The header holds compile-time selection macros (`EPD_PANEL_*`, `UNITS_*`, `BME_TYPE_*`, `COLORS_*`, ...) plus typed constants (`inline constexpr` for numbers/strings, `inline const String` for Arduino Strings — C++17 `inline` keeps the header ODR-safe). The old hand-written `config.h` + `config.cpp` and the generated `defines.h` are merged into this one file; non-user-configurable values (endpoints, battery thresholds, HTTP timeout, `NVS_NAMESPACE`) are baked in by the generator.
- **Never edit `include/config.h` manually** — it is auto-generated (gitignored); change `config.yml` instead. Config changes take effect on the next build.
- Layout macros like `POS_MOONRISE` come from `leftPanelLayout` in `config.yml`.
- `location.timezone` is a timezone database name (`Europe/Zurich`) or a POSIX TZ string. newlib on the device has no timezone database and silently uses UTC for anything but a POSIX string, so `scripts/posix_tz.py` resolves a name at build time (the POSIX rule is the last line of the zone's TZif file; system database first, the `tzdata` package where there is none). It also rejects a POSIX string that newlib would not read as written (`rule_problem()`: out-of-range fields, an abbreviation over 10 characters), since newlib reports no error and uses UTC. The header gets `TIMEZONE` (as configured) and `TIMEZONE_POSIX`; only `TIMEZONE_POSIX` may go to `setenv("TZ", ...)` / `configTzTime()`, through `applyTimezone()` in `time_utils.cpp`.

### Multiple devices (`devices/`)

- Per-device configs live in `devices/<name>.yml` (gitignored, may contain credentials; only `*.example.yml` templates are tracked). Each is a fully independent config (panel, pins, WiFi, location, MQTT) validated against the same schema. `config.yml` remains the default for plain `pio run`; the QEMU test env defaults to the committed configuration marked `default` in `test/configs/index.yml` instead.
- The build picks the config via the `ESP32_EPD_CONFIG` env var: a bare name → `devices/<name>.yml`; anything with a path separator → used as a path; unset → `config.yml`. `scripts/config.py` resolves this, fails fast on missing/invalid files, and emits `CONFIG_SOURCE`/`CONFIG_DEVICE_NAME` into the header.
- `scripts/devices.sh` wraps pio (finds it via `PIO_BIN` → `PATH` → `~/.platformio/penv/bin/pio`): `./scripts/devices.sh flash <name>` (also `build`, `monitor`, `validate`, `list`, `list-envs`; `--env <name>` selects the platformio.ini env, default `lolin_d32`).
- `scripts/config.py` can run standalone for validation without building: `python scripts/config.py --validate <name|path>`.

## Source layout

- `src/` — implementation (`main.cpp`, `renderer.cpp`, `display_utils.cpp`, weather/air-quality/alert providers, `moon_tools.cpp`, `time_utils.cpp`).
- `include/` — headers and data models (`data_models.h` = provider-agnostic forecast models, `config.h` = generated config, `renderer.h`, `display_utils.h`, `moon_tools.h`, `time_utils.h`).
- `lib/` — custom local libraries.
- `icons/`, `fonts/` — asset generation tooling (SVG → header pipelines), not part of the build.
- `display` is an `EpdDisplay`: the panel's GxEPD2 class wrapped in `ContentHashingDisplay` (`include/content_hashing_display.h`). With `display.maxScreenAgeMinutes` set, `main.cpp` first runs the draw functions in a hash-only pass (no panel, no frame buffer) and skips the refresh when the hash matches the screen on the panel. Draw functions therefore must draw the same pixels for the same inputs and must not depend on having run exactly once; the status bar enters the hash through `addStatusBarToContentHash()`, which leaves out the readings that change on every wake. An unchanged screen stays only if it will still be within the limit at the next wake: `secondsUntilNextWake()` in `wake_schedule.cpp` is the one schedule calculation, shared by that check (`screenFreshUntilNextWake()`) and `beginDeepSleep()`. The age counts from the refresh time in the status bar, and a kept screen passes the wake it was checked against on to `beginDeepSleep()`, so both use one plan.
- Moon rise/set/phase are computed locally (`moon_tools.cpp`, libs `MoonRise` + `moonPhase-esp32`) and passed to the renderer as a standalone `moon_state_t`; providers do not supply moon data. `main.cpp` calls the cached wrappers (`getSunStateCached()` once per local day, `getMoonStateCached()` once per hour), which keep their result in RTC memory.

## Conventions

- Files carry the GPL-3.0 header (see existing files). Match the existing code style when editing.
- Constants use `UPPER_SNAKE_CASE` (e.g. `NTP_SYNC_INTERVAL_WAKEUPS`, `RTC_DRIFT_LEARN_ALPHA`); types, functions and variables use camelCase. Prefer a domain prefix (`RTC_DRIFT_*`, `HTTP_CLIENT_*`) over bare generic names.

## Copyright and formatting

- Determine the actual author(s) and copyright holder(s) for new work from the file provenance and project policy; do not assume attribution based on the current user or agent.
- A file created entirely from one contributor's original work may list that contributor, subject to project policy. A new filename, file move, reformat, wrapper, translation, or other derived work is not automatically original.
- Inherited or derived files must retain all existing copyright holders and applicable third-party copyright, license, and embedded-content notices. Add a contributor only for substantive original contributions supported by the file's provenance.
- Formatting-only changes do not justify changing copyright ownership. Copyright years identify contribution years and must not be rewritten to erase historical authorship. Check file provenance before adding or changing a copyright claim.
- Generated assets, `managed_components/`, `.pio/`, raw API/feed fixtures, and external-license text are excluded from routine header and formatting changes. Preserve fixture-specific and third-party rights verbatim.
- Use the checked-in `.clang-format` for selected C/C++ sources, headers, tests, and C/C++ feature `.inc` files. Run `./scripts/format.sh` to format through the pinned Docker image, or `./scripts/format.sh --check` for verification. Python, shell, and Markdown files use their native formatting; Python and shell files may still receive language-native copyright comments.

## Tooling

- `default.bash` timeout is `120000 ms` by default — too short for PlatformIO/QEMU. Always use `timeout: 600000` (10 min) for `pio run` / `pio test` / `test/run_tests_docker.sh`.
