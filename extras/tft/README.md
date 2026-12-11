# Z2S TFT display (S3 host + C6 NCP, ESP32-S3 N16R8)

Initial sketch of the touch display for the Gemini gateway. Everything lives in
`examples/Z2S_Gateway/src/tft/` and is compiled only with `-DUSE_TFT_DISPLAY=1`.
Every other build (C6 standalone, S3 8 MB) gets empty translation units and
needs neither LVGL nor LovyanGFX.

Status: compiles and runs in the host simulator (`sim/`). The ESP32-S3 target
build has **not** been compiled yet: the Arduino download hosts are blocked in
the environment this was written in. First target build will likely need small
fixes in `tft_z2s_bridge.cpp`, `tft_gateway.cpp` and `tft_web.cpp` (the files
that touch Supla / Z2S / ESPUI headers).

## Hardware

Nettigo LCD-2322 (MSP3526), 3.5" ST7796 480x320, FT6336U touch, 5 V VCC.

| Signal | GPIO | Signal | GPIO |
|---|---|---|---|
| SPI CS | 10 | Touch SDA | 4 |
| SPI MOSI | 11 | Touch SCL | 5 |
| SPI SCLK | 12 | Touch INT | 6 |
| DC | 9 | Touch RST | 7 |
| RST | 14 | Backlight (PWM) | 21 |

SPI2 (FSPI) at 40 MHz. Touch is on **I2C_NUM_1** (the gateway's local I2C
sensors keep `Wire` = I2C_NUM_0). The display pins are reserved with
`esp_gpio_reserve()` after init, so local GPIO channels cannot grab them.

## Build

New board menu entry `z2s_s3_16MB` (partitions/boards336.txt) and partition
table `partitions/z2s_s3_16MB.csv`:

| Name | Type | Offset | Size |
|---|---|---|---|
| nvs | data/nvs | 0x9000 | 20 KB |
| otadata | data/ota | 0xE000 | 8 KB |
| app0 | app/ota_0 | 0x10000 | 6 MB |
| app1 | app/ota_1 | 0x610000 | 6 MB |
| spiffs (LittleFS) | data/spiffs | 0xC10000 | 3.9 MB |
| coredump | data/coredump | 0xFF0000 | 64 KB |

nvs, otadata and app0 stay where the Arduino core expects them (boot_app0 at
0xE000, app at 0x10000), so USB upload and merged.bin work unchanged.

FQBN and flags:

```
esp32:esp32:esp32s3:PartitionScheme=z2s_s3_16MB,ZigbeeMode=zczr,FlashSize=16M,PSRAM=opi
-DESPASYNCHTTPUPDATESERVER_MODE=1 -DUSE_GEMINI_PROTOCOL=1 -DCONFIG_ZB_ENABLED=1 -DUSE_TFT_DISPLAY=1
```

Libraries (the CI step "Install TFT Libraries" does this):

```
arduino-cli lib install "lvgl@9.3.0"
arduino-cli lib install --git-url https://github.com/lovyan03/LovyanGFX.git#1.2.36
cp extras/tft/lv_conf.h "$(arduino-cli config get directories.user)/libraries/lv_conf.h"
```

CI: `unified.yml`, build mode **devel_tft** builds `S3_Host_16MB_logs` and
`S3_Host_16MB_no_logs` (`Z2S_Gateway.S3_Host.16MB.OTA.*`). The 16 MB build has
its own online-update asset prefix (`z2s_version_info.cpp`), so it never pulls
an 8 MB image. It is not in `full_release` yet.

`TFT_BRINGUP_TEST_MODE=1` shows the Drop 1 hardware test screen instead of the
dashboard.

Touch options (build flags):

* `TFT_TOUCH_USE_INT` (default 0): the FT6336U is read over I2C on every LVGL
  input poll (20 ms). With 1, it is read only while CTP_INT is low; many FT6336U
  stay in pulse-INT mode, and then most taps are missed.
* `TFT_SPI_WRITE_HZ` (default 40000000): display SPI clock. If touch reads fail
  while the screen redraws (SCK running next to SDA/SCL in a jumper bundle), try
  20000000.
* `TFT_TOUCH_I2C_FREQ` (default 100000): touch I2C clock. 400 kHz gave sporadic
  "ack wait" errors on the first board.
* `TFT_TOUCH_KEEP_ACTIVE` (default 1): writes FT6336U register 0x86 = 0, so the chip
  never drops into low-power monitor mode (which NACKs the first reads after it).
* `TFT_TOUCH_OFFSET_ROTATION` (default 0): touch axis fix-up, 0..3 rotate by 90°,
  4..7 mirrored. Use it when the debug ring is not under the finger.
* `TFT_TOUCH_DEBUG_DOT` (default 1 for now): a pink ring with x,y where the UI
  sees the finger. Set 0 once touch is confirmed.
* `TFT_TOUCH_THRESHOLD` (default 0 = chip value): FT6336U register 0x80. Lower is
  more sensitive (12..20 for light taps; too low gives ghost touches).

System screen, line "Touch": `presses/passed gN thN mN`: finger-down edges
seen by the driver, how many reached the UI (the rest only woke the screen),
glitches (one failed read inside a press, bridged so the tap still counts), the
threshold register and the INT mode register (0 = held low, 1 = pulse). The boot
log prints the chip registers (`[TFT] touch FT64 ...`), and a verbose build logs
every touch-down with its coordinates.

## Moving an 8 MB S3 gateway to the 16 MB build

1. Back up `nvs` (0x9000) and `spiffs` (0x670000 on 8 MB) with the web backup or ESPConnect.
2. Flash the 16 MB `full_version` image over USB (it rewrites the whole chip).
3. Write the nvs dump back at 0x9000 and the spiffs dump at **0xC10000**.
   LittleFS grows to 3.9 MB on first mount (grow_on_mount).
4. Zigbee pairing data (`zb_storage`) lives on the C6 and is not touched.

## Code layout

| File | What it does | Task |
|---|---|---|
| `tft_gateway.h/.cpp` | the only API the sketch calls: setup, loop, network-open | loopTask |
| `tft_z2s_bridge.h/.cpp` | channel / device / system snapshots, command executor | reads: UI, writes: loopTask |
| `tft_config.h/.cpp` | `TftConfigFile` (1296 B), sanitize, load / commit with CRC + .bak | any (copy in / out) |
| `tft_driver.h/.cpp`, `tft_lgfx.h` | LovyanGFX panel + touch, LVGL display, UI task, queues | UI task (core 1) |
| `tft_ui*.cpp`, `tft_power.cpp` | LVGL screens, modals, backlight, night clock | UI task |
| `tft_web.h/.cpp`, `tft_web_assets.h` | `/tft` editor, `/api/tft/*`, ESPUI tab | async_tcp |
| `tft_font_*.cpp`, `tft_fonts.h` | Montserrat + Font Awesome subsets with Polish letters | - |

Rules the code follows:

* The UI never includes Supla or Z2S headers. It reads plain snapshots from the bridge
  and sends 8-byte `TftUiCommand`s through a 12-slot queue.
* `tftGatewayLoop()` runs the commands on loopTask, next to `SuplaDevice.iterate()`
  and the Lua commands, with the same element calls as the Lua bridge
  (toggle, `setDimmerBrightness`, `setTargetPosition`, `applyNewRuntimeSettings`, ...).
* Channel reads take SuplaDevice's TimerAccessMutex, device reads take
  `Z2S_DevicesLock` with a 20 ms timeout, never both at once.
* Screens refresh by a 250 ms diff-poll of the channels on screen, so every
  source of change (Zigbee, Supla Cloud, Lua, local logic) shows without hooks.
* A layout uploaded from the web editor is stored by loopTask, never on the
  async_tcp task.

## Hooks in the gateway (all inside `#if defined(USE_TFT_DISPLAY)`)

`Z2S_Gateway.ino`

* include `src/tft/tft_gateway.h` (after `task_info.h`)
* `Z2S_onOpenNetwork()`: `tftGatewayOnNetworkOpen(permit_duration)` (first line)
* `setup()`: `tftGatewaySetup()` after the Lua engine start, skipped in forced config mode
* `loop()`: `tftGatewayLoop()` after `Z2S_LuaBridge::instance().drainCommands()`

`z2s_web_gui.cpp`

* include `src/tft/tft_web.h` (after `z2s_lua_web_gui.h`)
* `Z2S_buildWebGUI()`: `tftWebBuildTab()` after `Z2S_buildLuaWebGUI()`
* `Z2S_startWebGUI()`: `tftWebRegisterRoutes()` after `Z2S_registerLuaHttpEndpoints()`

## Screens

* **Top bar**: page title, PAIR countdown, Zigbee online/total, Wi-Fi RSSI, clock.
* **Home**: big clock, date, C6 / Supla / IP status, two pinned channels
  (or shortcuts to pairing and the channel list when none are pinned).
* **Pages**: up to 6 custom pages; the Pages button cycles through the enabled ones.
  Templates 2x2, 3x2, hero + 2, 4-row list. Tiles: switch, sensor, thermostat,
  slider, binary, clock, gateway action (permit join, reboot with double tap).
* **Devices**: paged device list (battery, RSSI), channels of a device, all channels.
  Tapping a channel row controls it like a tile.
* **System**: permit join with countdown and last joined device, two-tap reboot, diagnostics.
* **Modals**: thermostat (arc, -/+ debounced 0.7 s, OFF / ON / AUTO) and slider
  (dimmer %, RGB colour %, shutter position, quick buttons).
* **Power**: active, dimmed after `dim_timeout_s`, night clock (drifting, two pinned
  values) or blackout after `sleep_timeout_s`. The first tap only wakes, unless
  "Tap while asleep also acts" is set.

## Web editor

`http://<gateway>/tft`, also embedded in the "TFT Display" tab of the control panel.
It reads and writes the binary layout (`GET` / `POST /api/tft/config`) and lists
channels from `/api/tft/channels`. Export / Import save the layout as a .bin file.
Like the Lua editor routes, these have no authentication.

The page source is `web/tft_editor.html`. After editing it, regenerate the gzip header:

```
python3 extras/tft/tools/gen_web_assets.py
```

## Host simulator

```
git clone -b v9.3.0 --depth 1 https://github.com/lvgl/lvgl.git /tmp/lvgl
cd extras/tft/sim
make LVGL=/tmp/lvgl
./out/z2s_tft_sim out        # out/NN_name.ppm, 480x320
```

It compiles the real UI files with `-DTFT_HOST_SIM=1`, a fake gateway with a
dozen channels, scripted taps and a fake clock, and prints the commands the UI
sent. Use it to check layout changes without flashing.

## Fonts

Generated with lv_font_conv 1.5.3 from LVGL's Montserrat-Medium and Font Awesome 5:
ASCII, Latin-1, Latin Extended-A (Polish), en dash, bullet, LVGL symbols and the
extra icons in `tft_fonts.h`. Sizes 14 / 16 / 22 / 28 full set, 48 digits and
units, 72 clock digits only. Each file is wrapped in `#if defined(USE_TFT_DISPLAY)`.

## Not done yet

* Target compile and test on the hardware.
* Pushing changes from the gateway (`tftMarkChannelDirty()` is in place but no
  gateway code calls it; the 250 ms poll covers it for now).
* Icon override (`icon_id`) and themes (`theme_id`) are stored but not used.
* Alerts (flood, battery low) waking the display: `tftRequestWake()` exists,
  nothing calls it except pairing.
