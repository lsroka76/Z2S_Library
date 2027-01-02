# Z2S TFT display (S3 host + C6 NCP, ESP32-S3 N16R8 or N8R2)

Initial sketch of the touch display for the Gemini gateway. Everything lives in
`examples/Z2S_Gateway/src/tft/` and is compiled only with `-DUSE_TFT_DISPLAY=1`.
Every other build (C6 standalone, S3 8 MB) gets empty translation units and
needs neither LVGL nor LovyanGFX.

Status: the 16 MB build compiles in CI (devel_tft) and runs on a real N16R8
board with the display and touch (11 Dec 2026). The N8R2 no-OTA build and the
no-Zigbee display changes were checked in the host simulator (`sim/`) only.

## Hardware

Nettigo LCD-2322 (MSP3526), 3.5" ST7796 480x320, FT6336U touch.

**Power VCC from 3.3 V, not 5 V.** The module's touch lines (CTP_SDA, CTP_SCL,
CTP_INT, CTP_RST) go through its on-board level shifter (Q1-Q3) with pull-ups to
VCC. With VCC = 5 V the ESP32-S3 pins are pulled to 5 V (outside the S3's rating):
I2C reads fail ("ack wait") and touch is flaky. With VCC = 3.3 V touch works
reliably (confirmed on the first board, 11 Dec 2026).

| Signal | GPIO | Signal | GPIO |
|---|---|---|---|
| VCC | 3.3 V | GND | GND |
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
an 8 MB image. `full_release` builds both, `fast_no_logs` the no_logs one: the online
update downloads them from the latest release.

### ESP32-S3 N8R2 (8 MB flash, 2 MB quad PSRAM): no-OTA build

The TFT + Lua image (about 3.6 MB with logs) does not fit two OTA slots in 8 MB,
so N8R2 gets a single 5 MB app slot: board menu entry `z2s_s3_8MB_noota`,
table `partitions/z2s_s3_8MB_noota.csv`:

| Name | Type | Offset | Size |
|---|---|---|---|
| nvs | data/nvs | 0x9000 | 20 KB |
| otadata | data/ota | 0xE000 | 8 KB |
| app0 | app/ota_0 | 0x10000 | 5 MB |
| spiffs (LittleFS) | data/spiffs | 0x510000 | 2.9 MB |
| coredump | data/coredump | 0x7F0000 | 64 KB |

```
esp32:esp32:esp32s3:PartitionScheme=z2s_s3_8MB_noota,ZigbeeMode=zczr,FlashSize=8M,PSRAM=enabled
-DESPASYNCHTTPUPDATESERVER_MODE=1 -DUSE_GEMINI_PROTOCOL=1 -DCONFIG_ZB_ENABLED=1 -DUSE_TFT_DISPLAY=1
```

* `PSRAM=enabled` (QSPI), not `opi`: N8R2 has quad PSRAM. With `opi` it does not boot.
* Same wiring and same 3.3 V VCC as above (quad PSRAM leaves GPIO 33-37 free too).
* Updates over USB only. There is no second app partition, so the gateway reports
  "Hardware not capable of OTA" and the web panel hides cloud/online update
  (same runtime check as the S3 4 MB build); `/update` uploads will fail too.
* PSRAM budget: 2 MB. LVGL takes its fixed 256 KB pool; the display is skipped
  (gateway runs without it) if less than 300 KB PSRAM is free at start.
* CI: build mode **devel_tft** also builds `S3_Host_8MB_TFT_noOTA_logs` /
  `_no_logs` (`Z2S_Gateway.S3_Host.8MB_TFT.no_OTA.*`).
* Moving an existing 8 MB gateway: back up nvs (0x9000) and spiffs (0x670000 on
  default_8MB), flash the `full_version` image over USB, write nvs back at 0x9000
  and spiffs at **0x510000** (LittleFS grows to 2.9 MB on first mount).

`TFT_BRINGUP_TEST_MODE=1` shows the Drop 1 hardware test screen instead of the
dashboard.

Touch options (build flags):

* `TFT_TOUCH_USE_INT` (default 0): the FT6336U is read over I2C on every LVGL
  input poll (20 ms). With 1, it is read only while CTP_INT is low; many FT6336U
  stay in pulse-INT mode, and then most taps are missed.
* `TFT_SPI_WRITE_HZ` (default 40000000): display SPI clock. If touch reads fail
  while the screen redraws (SCK running next to SDA/SCL in a jumper bundle), try
  20000000.
* `TFT_TOUCH_I2C_FREQ` (default 100000): touch I2C clock.
* `TFT_TOUCH_KEEP_ACTIVE` (default 1): writes FT6336U register 0x86 = 0, so the chip
  never drops into low-power monitor mode (which NACKs the first reads after it).
* `TFT_TOUCH_THRESHOLD` (default 0 = chip value): FT6336U register 0x80. Lower is
  more sensitive (12..20 for light taps; too low gives ghost touches).

`tft_touch.h` (1.9.94) decides what of this reaches LVGL: one missed poll does not
end a press, a failed read is never a touch (LovyanGFX's own `getTouch()` repeats the
last place then), and a touch that rests in one place gives way to a second finger
after 1 s and is ignored after 10 s. A chip that is silent for 1 s is restarted over
its RST pin. Each dropped touch is logged with its place: `[TFT] touch at x,y dropped`.
Tests: `tools/touch_host_test/run.sh`, simulator argument `touch`.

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
| `tft_config.h/.cpp` | `TftConfigFile` (2568 B, all copies in PSRAM), sanitize, load / commit with CRC + .bak | any (copy in / out) |
| `tft_driver.h/.cpp`, `tft_lgfx.h` | LovyanGFX panel + touch, LVGL display, UI task, queues | UI task (core 1) |
| `tft_touch.h` | touch chip registers to one finger, false touches dropped | UI task |
| `tft_ui*.cpp`, `tft_power.cpp` | LVGL screens, modals, animations, backlight, night clock | UI task |
| `tft_scripts.h/.cpp` | script library: list, start / stop, back to the main script | writes: loopTask, reads: UI |
| `tft_lua.h/.cpp` | Lua page data: `z2s.tft_msg()` ring (PSRAM), script status, print() console | writes: Lua task, reads: UI |
| `tft_pages.h/.cpp` | store of the Lua-filled pages (`z2s.tft_page()`), taps on their way to the script, icon names | writes: Lua task, reads: UI |
| `tft_ui_controls.cpp` | knob, slider, gauge and blind, for panels and Lua pages | UI task |
| `tft_ui_panel.cpp`, `tft_ui_blinds.cpp` | the ready-made panels | UI task |
| `tft_ui_color.cpp` | colour of a light: its panel, the `Colour` overlay of a tile and the `color` block | UI task |
| `tft_ui_lpage.cpp` | draws the blocks of a Lua page, taps and swipes | UI task |
| `tft_ui_canvas.cpp` | canvas block: one object that draws its shapes and finds the tapped one | UI task |
| `tft_ui_lgrid.cpp` | table and calendar blocks: one object that draws all its cells | UI task |
| `tft_images.h/.cpp` | store of the uploaded pictures (LittleFS, loaded into PSRAM on demand) | files: loopTask, reads: any |
| `tft_ui_image.cpp` | draws a picture, scaled down to fit | UI task |
| `tft_icons.h/.cpp` | weather icons 24 / 40 / 64 px (generated, 455 KB of flash) | - |
| `tft_scenes.h/.cpp` | scenes: the file `tft_scenes_v1.z2s`, the runner | loopTask; names and progress from the UI and web tasks |
| `tft_ui_scenes.cpp` | the scenes panel, and what the scene tile shows | UI task |
| `tft_web.h/.cpp`, `tft_web_assets.h` | `/tft` editor, `/api/tft/*`, ESPUI tab | async_tcp |
| `tft_font_*.cpp`, `tft_fonts.h` | Montserrat + Font Awesome subsets with Polish letters | - |

Rules the code follows:

* The UI never includes Supla or Z2S headers. It reads plain snapshots from the bridge
  and sends 8-byte `TftUiCommand`s through a 12-slot queue.
* Text from Lua goes the other way through `tft_lua.cpp`: a 32 x 96 B ring in PSRAM
  (about 3.5 KB, allocated on the first message) under a spinlock, plus a change
  counter the UI reads every 250 ms. The Lua task never touches LVGL, and a script
  that posts in a loop only overwrites the oldest entries.
* Channels of other gateways: `tft_remote.cpp` (loopTask) asks for them over the gateway link
  (`../../z2s_share_core.h`) and keeps the last states in PSRAM; `tft_ui_pages.cpp` reads a tile
  from there when `TftSlotConfig::gateway` is 1-4. The other gateway runs `../../z2s_share.cpp`,
  which is in every build. Names of the gateways are in NVS (`z2s_tft`), not in the layout file.
  Taps go back as CONTROL commands; the other gateway carries them out with
  `../../z2s_channel_control.cpp`, like our own display, if its owner allows it.
* Lua pages work the same way: `../../z2s_lua_tft.cpp` checks the script's tables and
  copies them into `tft_pages.cpp` (34 KB PSRAM per page in use, plus 37 KB of work
  buffers, under a mutex); the UI polls a change counter and redraws only the block that
  changed. A tap is stored in an 8-slot ring and reaches the script as a gateway event.
  Controls are not redrawn for a new value, only moved, so a script that writes all the time doesn't
  take them out of the user's hand. A value the user sets goes into the store too
  (`tftLpUserValue()`): a later `tft_set` of another field doesn't bring the old one back.
* `tftGatewayLoop()` runs the commands on loopTask, next to `SuplaDevice.iterate()`
  and the Lua commands, with the same element calls as the Lua bridge
  (toggle, `setDimmerBrightness`, `setTargetPosition`, `applyNewRuntimeSettings`, ...).
* Channel reads take SuplaDevice's TimerAccessMutex, device reads take
  `Z2S_DevicesLock` with a 20 ms timeout, never both at once.
* Screens refresh by a 250 ms diff-poll of the channels on screen, so every
  source of change (Zigbee, Supla Cloud, Lua, local logic) shows without hooks.
* Pictures: loopTask writes them 8 KB and reads them 32 KB per `loop()` pass, so neither the
  gateway nor other file users wait for a 300 KB file. The UI asks for a picture
  (`tftImageGet()`) and gets it a few passes later. Loaded pictures are shared pointers: with
  2 MB of PSRAM free they stay loaded, otherwise the one asked for longest ago goes first and only the shown ones stay. Compressed
  pictures are unpacked 32 KB per pass (`tinfl_decompress` from the ROM of the S3). A picture is
  loaded or accepted only if 450 KB of PSRAM stay free, which saving a 64 KB Lua script needs.
* A layout uploaded from the web editor is stored by loopTask, never on the
  async_tcp task.

## Hooks in the gateway (all inside `#if defined(USE_TFT_DISPLAY)`)

`Z2S_Gateway.ino`

* include `src/tft/tft_gateway.h` (after `task_info.h`)
* `Z2S_onOpenNetwork()`: `tftGatewayOnNetworkOpen(permit_duration)` (first line)
* `setup()`: `tftGatewaySetup(_forced_config)` after the Lua engine start; true shows only the
  config mode screen
* `loop()`: `tftGatewayLoop()` after `Z2S_LuaBridge::instance().drainCommands()`

`z2s_lua_bindings.cpp`

* `z2s.tft_msg()` / `z2s.tft_clear()` are registered in every build. Only the call
  into `src/tft/tft_lua.h` is inside `#if defined(USE_TFT_DISPLAY)`, so without a
  display they do nothing and a script runs unchanged.

`z2s_web_gui.cpp`

* include `src/tft/tft_web.h` (after `z2s_lua_web_gui.h`)
* `Z2S_buildWebGUI()`: `tftWebBuildTab()` after `Z2S_buildLuaWebGUI()`
* `Z2S_startWebGUI()`: `tftWebRegisterRoutes()` after `Z2S_registerLuaHttpEndpoints()`

## Screens

No-Zigbee mode (web GUI: Zigbee coprocessor mode "none"): the top bar has no ZB
counter, Home has no C6 dot and offers "System" instead of "Pair Zigbee",
Devices opens on the Channels list (all local, virtual, GPIO, I2C channels and
gates), Permit Join (System / Actions and page tiles) shows "Zigbee off" and sends
nothing. Simulator: `z2s_tft_sim <dir> nozb`.

* **Top bar**: page title, PAIR countdown, Zigbee online/total, Wi-Fi RSSI, clock.
* **Home**: big clock, date, C6 / Supla / IP status, two pinned channels
  (or shortcuts to pairing and the channel list when none are pinned).
* **Pages**: up to 12 custom pages; the Pages button cycles through the enabled ones,
  holding it opens a list of all of them.
  Templates 2x2, 3x2, hero + 2, 4-row list, and "Lua page" (filled by a script on a
  4 x 4, 8 x 8 or 12 x 12 grid: value, list, cards, chart, text, icon, image, table and calendar blocks, and controls: knob, slider, gauge, button, blind, color). Tiles: switch, sensor, thermostat,
  slider, binary, clock, gateway action (permit join, reboot with double tap).
* **Panels** (`tft_ui_panel.cpp`): four more templates with a knob or gauges: controller (Calculated
  GPM with PI, PID or linear map), thermostat, level (dimmer, Local PWM, shutter) and gauges.
  The controls (`Ctl` in `tft_ui_controls.cpp`: knob, slider, gauge) are LVGL arcs and sliders with
  ticks and colour zones drawn on top. A value is sent once, when the finger is lifted, or 0.7 s after
  the last - / +, and the channel's own value doesn't move the knob while it is touched.
  The settings of the controller panel (time of MANUAL, range and step of the setpoint) are in the
  unused slot 5 of its page (`TftPanelSettings` in `tft_config.h`), so the layout file keeps its size
  and version. A layout with a panel, read by firmware older than 1.9.61, shows that page as disabled.
  Commands: `TFT_ACT_CTL_AUTO`, `_MANUAL`, `_SETPOINT`, carried out by `CalculatedGPM::setManual()`
  and `setSetpoint()`.
* **Colour of a light on a tile** (1.9.65): the `Colour` button of the slider overlay (`tft_ui_modals.cpp`) opens the
  same controls in an overlay, built when it opens and deleted when it closes. For another gateway's light the commands
  go as CTL_COLOR / CTL_WHITE, and STATE carries what the light can, its temperature and colour (`F_LIGHT`, at the end
  of the record, so older firmware skips it). Checked in the simulator only (26 Dec 2026).
* **Light panel** (1.9.63): `TFT_ACT_SET_COLOR`, `TFT_ACT_SET_WHITE` and `TFT_ACT_SET_VALUE`. The field is a picture made
  once per kind (360 x 140 and 360 x 184, 230 KB of PSRAM for both) and freed with the page; without PSRAM it stays empty.
* **Scenes** (1.9.98): up to 18, each a name, an icon and up to 32 of this gateway's own channels with the state they
  get. `Panel: scenes` has six buttons, the tile kind `Scene` has one; both only store the scene's number
  (`TftSlotConfig::param`), and a tap sends `TFT_ACT_SCENE`. `tft_scenes.cpp` sends one command every 150 ms, then waits up
  to 5 s: a Zigbee device counts as answering when anything was heard from it after its command. Thermostats (they sleep),
  LAN and local channels aren't waited for. Offline channels, deleted ones and those of another kind than when chosen are
  skipped, and the button names them (hold it for the list). Another scene replaces the one that runs. Gates, garage doors
  and door locks can't be in a scene (`TftChSnap::gate`), and the runner checks that again.
  Checked in the simulator only (1 Jan 2027).
* **Blinds panel** (1.9.62): roller shutters in slots 0..5 as windows, `TFT_ACT_SET_VALUE` and `TFT_ACT_STOP`.
  The window and the vertical slider are no LVGL sliders: one plain object draws itself
  (`uprightDrawCb()`), its touches end in the same code as the others. Firmware before 1.9.62 shows
  such a page as disabled.
* **Devices**: paged device list (battery, RSSI), channels of a device, all channels.
  Tapping a channel row controls it like a tile. *Gateways* (1.9.93, only when other gateways are
  set up) lists them, and a tap shows all channels of one. The list comes from the same request as
  the web editor's (`tftRemoteRequestList()`), the states from `tftRemoteBrowse()`: these channels
  are watched next to the layout's until the page is left. Checked in the simulator only (1 Jan 2027).
* **System**: two tabs. *Info*: network, Supla, Zigbee, uptime, firmware, memory. *Actions*: permit
  join with countdown and last joined device, firmware, *Config mode* and *Reboot Gateway* (both
  on the second tap). The *Pair Zigbee* card on Home opens *Actions*.
  *Rotate screen* turns the picture and the touch by 180 degrees at once, for cases with the panel
  mounted upside down. It is stored as *Rotation* in the layout, the same setting as in the web
  editor. An editor page opened earlier still holds the old value and writes it back on save.
  The button is on the config mode screen too: after a full flash that is the first screen.
  On boards with two app slots (16 MB) also the online update: installed and latest version,
  *Check*, and *Update* with a second tap. It installs everything newer, the C6 first, through
  the Update Center's own functions (`z2s_version_info.cpp`). A full-screen view shows progress
  or the error, also for an update started from the web page or Supla Cloud (a sleeping display
  stays asleep). The N8R2 build has one app slot, so the update part is hidden there.
* **Config mode** (`tft_ui_config.cpp`): the button sets `Z2S_FORCE_CONFIG_ON_START` and restarts, as
  the BOOT button does in the end. It is refused while the Supla identity is locked, because the
  flag can't be saved then. In config mode this screen is the whole UI, also on a first start:
  the access point's name, the page address, a QR code (first to join the Wi-Fi, then, once a phone
  is on it, to open the page) and *Exit (reboot)* with a second tap. The display does not dim there.
  The QR code needs `LV_USE_QRCODE` and `LV_USE_CANVAS` from `extras/tft/lv_conf.h`: after pulling this
  version, copy the file to the Arduino libraries folder again for a local build. With the old one
  everything works, but without the QR code.
* **Set up here** (`tft_ui_setup.cpp`), a button on the config mode screen: Wi-Fi, Supla e-mail and
  server without a phone. The Wi-Fi is picked from a scan or typed in. The gateway then tries to
  connect (two tries, 25 s at most) and says what went wrong. A network that was not found, or a
  router that gives no address, can be kept with *Use it anyway*; a refused password can't. Nothing is saved until
  *Save and restart*, which uses the same setters as the configuration page. The access point stays
  up during the test but moves to the router's channel, so a phone on it may drop off.
  loopTask scans, tests and saves (`tftBridgeConfigModeLoop()`); the saved Wi-Fi password is never
  shown. Not offered while the Supla identity is locked. Networks without a password don't work:
  the Supla library counts a missing password as "not set up".
  It needs `LV_USE_KEYBOARD`, `LV_USE_TEXTAREA` and `LV_USE_BUTTONMATRIX` from
  `extras/tft/lv_conf.h`: copy the file again for a local build. Without them the button is missing.
* **Lua**: three tabs.
  *Messages* lists what scripts post with `z2s.tft_msg()`, newest first, 4 per page.
  A tap on a row shows the whole text. *Console* shows the script state, Lua memory,
  events, the last error and the newest `print()` lines (the same 1 KB buffer as the
  web console). The bin button empties the tab you are on. *Scripts* (1.9.93) starts and stops scripts of
  the library: the buttons are commands to loopTask, which writes the files (`tft_scripts.cpp`).
  The same file goes back to the main script when nobody touches the display; the main script and
  the minutes are in NVS (`z2s_tft/lua_main`). Checked in the simulator only (1 Jan 2027).
  In Lua safe mode a card takes the place of all tabs. Its button clears safe mode and starts
  the script, like the one in the web GUI. Checked in the simulator only (24 Dec 2026).
  An `"alert"` message wakes the display (if "wake on alert" is set) and shows a red
  banner on every other view. A tap on the banner opens the page, and it hides after 20 s.
  Messages you have not seen yet show as a counter on the Lua button, coloured by
  the highest level.
* **Modals**: thermostat (arc, -/+ debounced 0.7 s, OFF / ON / AUTO; from 1.9.96 also the valve
  opening in %, for Zigbee thermostats that report it) and slider
  (dimmer %, RGB colour %, shutter position, quick buttons).
* **Invert colours** (web editor, off by default): for ST7796 panels without IPS, which show a
  negative. Stored as a display flag, sent to the panel (INVON / INVOFF) at the start and on save.
* **Animations** (`tft_ui_anim.cpp`): the bars of tiles, the slider and the thermostat arc glide
  to a new value (0.3 s), the alert banner slides in, icons of Lua blocks can pulse, blink or
  spin (`anim`), and weather images can show their weather (`anim = "weather"`: put together
  from parts of the same drawings, only what moved is sent). The UI task preempts Lua on
  core 1, so the endless ones are small, 20 frames a second and at most 10 at a time, of
  which 4 redraw the whole icon (`pulse`, `blink`, `spin`). They stop while the display is dimmed or asleep and under
  a full-screen view. *Animations* in the web editor switches them all off.
* **Power**: active, dimmed after `dim_timeout_s` (to another level between two hours, `dim2_*`), night clock (drifting, two pinned
  values) or blackout after `sleep_timeout_s`. With a *Screensaver* picture chosen in the web
  editor, that picture wanders over the black screen instead: 1 px every 0.1 s when small,
  slower when big (a step redraws all of it), and a full-screen one only drifts by a few px.
  With animations off it hops once a minute. If it can't be loaded, the night clock shows. The first tap only wakes, unless
  "Tap while asleep also acts" is set. A script can replace the three levels with
  `z2s.tft_brightness()` until it ends.

## Web editor

`http://<gateway>/tft`, also embedded in the "TFT Display" tab of the control panel.
The `Scenes` button opens the scenes: add channels, set what each gets, read the current values, test, save. Binary
layout as in `tft_scenes.h`: `GET` / `POST /api/tft/scenes`, one scene to try `POST /api/tft/scene_test`, progress and the
state of the save `GET /api/tft/scene_status`. `/api/tft/channels` says under `set` what a channel can do in a scene and
what it is now. Export / Import there is JSON. The icons come from `tools/gen_scene_icons.py`, same order as in
`tft_ui_scenes.cpp`.

It reads and writes the binary layout (`GET` / `POST /api/tft/config`) and lists
channels from `/api/tft/channels`. Export / Import save the layout as a .bin file (without the
pictures; the layout refers to the screensaver by its slot number).
*Images*: the browser scales a picture and converts it to RGB565 (plus a plane of opacity when it
has transparent parts), so the gateway needs no PNG or JPEG decoder, and compresses that with zlib
(`CompressionStream`; old browsers send it as it is). Up to 16, 1 MB of files in total
(2.5 MB when LittleFS has 3.5 MB or more, so with 16 MB of flash; 512 KB of it stay free then, otherwise 256 KB),
stored as `/z2s_gateway/tft_img_N.z2s`. Routes: `tft_web.h`.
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
./out/z2s_tft_sim out lua    # pages filled by Lua scripts
./out/z2s_tft_sim out full   # Lua pages without the bars, with checks
./out/z2s_tft_sim out grid   # tables and calendars, with checks
./out/z2s_tft_sim out canvas  # canvas blocks: shapes, touch, limits, with checks (SIM_SMALL_PSRAM=1 too)
./out/z2s_tft_sim out surface # page gap, tables of 24 x 18 cells, with checks (SIM_SMALL_PSRAM=1: 2 MB of PSRAM)
./out/z2s_tft_sim out look   # grid of 12, colours, fonts, texts, touch, z2s.after, with checks
./out/z2s_tft_sim out anim   # small animations, with checks
./out/z2s_tft_sim out weather  # moving weather images, with checks; "weather frames" saves them at 20 fps
./out/z2s_tft_sim out bright # dimming hours, z2s.tft_brightness(), with checks
./out/z2s_tft_sim out image  # uploaded pictures: screensaver, image blocks, with checks
./out/z2s_tft_sim out config # config mode button and screen, with checks
./out/z2s_tft_sim out setup  # Wi-Fi and Supla data entered on the display, with checks
./out/z2s_tft_sim out ota    # online update: every state and error
./out/z2s_tft_sim out remote # tiles and the list with channels of another gateway, with checks
./out/z2s_tft_sim out scripts # the script library on the Lua page, with checks
./out/z2s_tft_sim out color  # colour of a light: panel and Lua blocks, with checks
./out/z2s_tft_sim out scenes # scenes: panel, tile, runner, with checks
./out/z2s_tft_sim out blinds # roller shutters: panel and Lua blocks, tap to confirm, with checks
./out/z2s_tft_sim out controls # knob, slider, gauge, button of a Lua page, with checks
./out/z2s_tft_sim out panel  # ready-made panels, with checks
./out/z2s_tft_sim out noota  # System view of a board that can't update itself
```

The `lua` run uses the real Lua 5.5, the real `z2s_lua_tft.cpp` and the example scripts
in `extras/tft/lua/`; only the web answers, the clock and the channels are made up
(`sim/lua/host.lua`). `sim/lua/blocks.lua` holds more pages and wrong calls, `sim/lua/fonts.lua` the text sizes, `sim/lua/axes.lua` the chart axes, `sim/lua/style.lua` titles, fonts and gaps, `sim/lua/align.lua` alignment. It prints
the instructions every event used (limit on the S3: 100,000).

It compiles the real UI files with `-DTFT_HOST_SIM=1`, a fake gateway with a
dozen channels, scripted taps and a fake clock, and prints the commands the UI
sent. Use it to check layout changes without flashing.

## Fonts

Generated with lv_font_conv 1.5.3 from LVGL's Montserrat-Medium and Font Awesome 5:
ASCII, Latin-1, Latin Extended-A (Polish), en dash, bullet, LVGL symbols and the
extra icons of the first Lua pages. Sizes 14 / 16 / 22 / 28 full set, 48 digits and
units, 72 clock digits only. The 48 px one also has the comma (prices). Each file is wrapped in `#if defined(USE_TFT_DISPLAY)`.

`tools/gen_fonts.py` makes the others: 12 px, the mono fonts (DejaVu Sans Mono) and the `sym` fonts
with arrows, stars, mathematical signs, 86 more icons, and 11 for the house (blind, gate, valve...) from
[Material Design Icons](https://github.com/Templarian/MaterialDesign) (Apache License 2.0, outlines in
`tools/mdi_icons.json`). LVGL looks into the `sym` font of the same
size for what a font doesn't have (`.fallback`), so all work in any text. The script also writes the
table of characters in the user guide and `tft_symbols.json`, the icon names for `gen_icons.mjs`.

## Weather icons

`tft_icons.cpp` is generated from [Meteocons](https://github.com/basmilius/meteocons)
(Bas Milius, MIT licence), npm package `@meteocons/svg-static` 0.1.0:

```
npm install @resvg/resvg-js @meteocons/svg-static@0.1.0      # in any folder
NODE_PATH=<that folder>/node_modules node extras/tft/tools/gen_icons.mjs
```

## Not done yet

* Online update from the display: checked in the simulator only.

* Panels (also blinds, light and scenes) and the controls of Lua pages: checked in the simulator only (25 Dec 2026).

* Pictures: display side checked in the simulator, the editor in a desktop browser against a
  fake gateway (23 Dec 2026). Page backgrounds and pictures over HTTP are not included.

* Lua pages: checked in the simulator only, not on hardware yet (21 Dec 2026).

* N8R2 build: first CI build and test on hardware.
* Pushing changes from the gateway (`tftMarkChannelDirty()` is in place but no
  gateway code calls it; the 250 ms poll covers it for now).
* Icon override (`icon_id`) is stored but not used.
* Alerts from the gateway itself (flood, battery low) waking the display. For now a
  Lua script can do it with `z2s.tft_msg(text, "alert")`.
