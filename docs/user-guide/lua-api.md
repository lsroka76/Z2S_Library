# Lua API reference

Everything the gateway adds to Lua lives in the `z2s` table. Channel numbers (`ch`) are Supla channel numbers from the `Supla channels` tab, 0–254.

| Function | Returns |
| --- | --- |
| [`z2s.on(ch, [evt,] fn [, name])`](lua-scheduling.md#z2son-react-to-events) | — |
| [`z2s.window(target, start, stop [, opts])`](lua-scheduling.md#z2swindow-keep-a-state-during-a-period) | — |
| [`z2s.at(time, [opts,] fn)`](lua-scheduling.md#z2sat-once-a-day) | — |
| [`z2s.get(ch [, field [, phase]])`](#reading-channels) | `boolean`, `integer`, `number` or `nil` |
| [`z2s.action(ch, action)`](#actions) | `true` if queued |
| [`z2s.set_brightness(ch, pct)`](#setting-values) | `true` if queued |
| [`z2s.set_rgb(ch, r, g, b [, pct])`](#lights) | `true` if queued |
| [`z2s.set_color_brightness(ch, pct)`](#lights) | `true` if queued |
| [`z2s.set_cct(ch, pct)`](#lights) | `true` if queued |
| [`z2s.set_position(ch, pct)`](#setting-values) | `true` if queued |
| [`z2s.set_setpoint(ch, heat_c [, cool_c [, keep_off]])`](#setting-values) | `true` if queued |
| [`z2s.set_manual(ch [, minutes])`](#setting-values) | `true` if queued |
| [`z2s.set_temperature(ch, temp_c)`](#setting-values) | `true` if queued |
| [`z2s.set_value(ch, value)`](#setting-values) | `true` if queued |
| [`z2s.set_humidity(ch, pct)`](#setting-values) | `true` if queued |
| [`z2s.get_pin(ch, pin)`, `z2s.set_pin(ch, pin [, state])`](#logic-gate-pins) | `boolean`/`nil`; `true` if queued |
| [`z2s.watch(ch [, evt])`](#low-level-events) | `true` if subscribed |
| [`z2s.time([field])`](#time-and-sun) | table, integer or `nil` |
| [`z2s.sun([field])`](#time-and-sun) | table, value or `nil` |
| [`z2s.set_location(lat, lon [, tz_h [, eu_dst]])`](#time-and-sun) | `true` if valid |
| [`z2s.location(["gateway"])`](#time-and-sun) | `lat, lon, tz_h, eu_dst` or `nil` |
| [`z2s.uptime_s()`, `z2s.tick_ms()`, `z2s.elapsed_ms(ref)`](#timers) | integer |
| [`z2s.status([field])`](#gateway-state) | table or value |
| [`z2s.emit(n)`](#user-events) | `true` if queued |
| [`z2s.tft_page(page, {...})`, `z2s.tft_set(page, id, {...})`](#pages-on-the-tft-display) | `true`, or `false, error` |
| [`z2s.tft_show(page [, wake])`](#pages-on-the-tft-display) | `true`, or `false, error` |
| [`z2s.tft_title(page, title [, color])`](#pages-on-the-tft-display) | `true`, or `false, error` |
| [`z2s.tft_text_width(text [, size [, "mono"]])`](#text-styles) | pixels |
| [`z2s.tft_size(page [, id])`](#full-screen) | width, height in pixels, or `false, error` |
| [`z2s.tft_brightness({...})`](#display-brightness) | `true`, or `false, error` |
| [`z2s.on_tap([page,] fn)`, `z2s.on_double_tap([page,] fn)`, `z2s.on_swipe([page,] fn)`](#taps-and-swipes) | `true`, or `false, error` |
| [`z2s.on_set([page, [id,]] fn)`](#controls) | `true`, or `false, error` |
| [`z2s.after(ms, fn)`, `z2s.cancel(id)`](#timers) | timer id, or `nil, error`; `boolean` |
| [`z2s.http(request [, callback])`](#http-requests) | request id, or `nil, error` |
| [`z2s.urlencode(text)`](#http-requests) | string |
| [`z2s.storage.get(key [, default])`, `z2s.storage.set(key, value)`, `z2s.storage.save()`](#stored-values) (S3) | value; `true`, or `false, error`; `true` |
| [`z2s.settings({...})`, `z2s.on_setting(fn)`](#script-settings) | table with the values; — |
| [`z2s.json.decode(text)`, `z2s.json.encode(value)`, `z2s.json.array([table])`](#json) (S3) | value, or `nil, error`; text, or `nil, error`; table |
| [`z2s.send(to, name, value [, callback])`](#messages-between-gateways) | `true`, or `nil, error` |
| [`z2s.send_fast(to, name, value)`](#fast-messages) | `true`, or `nil, error` |
| [`z2s.on_message([name,] fn)`](#messages-between-gateways) | `true`, or `false, error` |
| `print(...)` | Writes to the `Lua Console Output` and the gateway log |
| `z2s.GATEWAY` | The gateway's own events channel (254) |

## Events

Events for `z2s.on()` and `z2s.watch()`, by name:

| Group | Events |
| --- | --- |
| State | `"change"`, `"on"`, `"off"`, `"open"`, `"close"` |
| Buttons | `"press"`, `"release"`, `"hold"`, `"hold_release"`, `"click1"` … `"click5"` |
| Device | `"online"`, `"offline"` |
| Thermostat | `"hvac_heating"`, `"hvac_cooling"`, `"hvac_standby"` |
| Gateway, cyclic (`z2s.GATEWAY`) | `"tick1"`, `"tick5"`, `"tick30"`, `"tick60"` (every 1, 5, 30, 60 s) and `"tick24h"` |
| Gateway, clock and sun (`z2s.GATEWAY`) | `"minute"` (every full minute), `"hour"` (HH:00), `"midnight"`, `"sunrise"`, `"sunset"`, `"time_synced"` (once, when the clock first becomes valid) |
| Gateway, state (`z2s.GATEWAY`) | `"script_started"`, `"network_ready"`, `"network_lost"`, `"supla_ready"`, `"supla_lost"`, `"zigbee_started"`, `"pairing_on"`, `"pairing_off"`, `"gui_started"` |
| Gateway button (`z2s.GATEWAY`) | `"click2"`, `"click3"`, `"click4"`: clicks of the gateway's own button |
| User events (`z2s.GATEWAY`) | `"user1"` … `"user8"`, see [User events](#user-events) |

Notes:

- Binary sensors (motion, door, flood) send `"on"` and `"off"` along with `"change"`.
- Subscribing to a `tick*` event starts the gateway's cyclic timer if it isn't running. That timer is shared with local actions.
- `"tick1"` runs your handler every second, so keep it short. On the C6 the garbage collector also runs more often.
- `"script_started"` is the first event after every start or reload of the script. It needs no subscription to arrive at `on_event()`, and `z2s.on(z2s.GATEWAY, "script_started", fn)` works as usual.
- `"network_ready"` comes when the gateway has joined the Wi-Fi and has an address, also after a break; `"network_lost"` when the Wi-Fi is gone. The state is checked once a second. `"network_ready"` doesn't promise that a server on the internet answers, so still check `r.ok` after a request.
- `"supla_ready"` comes after every registration with the Supla server, so also after a reconnect. `"supla_lost"` comes when a registered gateway loses the server (network or server down), but not on a planned restart.
- `"zigbee_started"`, `"network_ready"` and `"supla_ready"` often come before the script has started. Read [`z2s.status()`](#gateway-state) in `"script_started"` to learn the state at start, and use the events for later changes.
- On the gateway's button, 1 click opens or closes Zigbee pairing, 5 clicks start the web GUI and 10 clicks enter config mode, so only 2, 3 and 4 clicks are free.
- Clock and sun events need a synchronised clock (and, for sun events, a location). A sun event that already passed when the gateway started is not sent that day.
- Z2S's own numeric event IDs can be used too: `0x4000`–`0xFFFF`, except `0x6000`–`0x6063`. A callback receives an event by its name when it has one, otherwise as a number.

## Reading channels

```lua
z2s.get(ch [, field [, phase]])
```

Reads a channel's current state. It returns `nil` when the channel doesn't exist or has no valid reading yet.

The `Download channels list (CSV)` link on the `Supla channels` tab lists every channel with its number, type and the current result of `z2s.get(ch)` (see [Writing scripts with an AI assistant](lua-ai-assistant.md#your-channel-list)).

| Channel | Default value | Other fields |
| --- | --- | --- |
| Any channel | (below) | `"online"` (boolean), `"battery"` (0–100 %), `"rssi"` (dBm, Zigbee devices) |
| Relay, virtual relay, binary sensor | `true` / `false` | |
| Roller shutter | Position 0–100 (0 = open, 100 = closed) | |
| Valve | `true` = open | `"closed"`: `true` = closed |
| Thermometer | Temperature, °C | |
| Temperature and humidity | Temperature, °C | `"humidity"` (or `"humi"`), % |
| Pressure | Pressure | |
| General-purpose measurement or meter (incl. Calculated GPM) | Value | Calculated GPM controllers (since 1.9.61): `"enabled"` (`false` = switched off or MANUAL), `"setpoint"` (PI and PID, °C) |
| Dimmer, Local PWM | Brightness 0–100 | `"cct"`: colour temperature (dimmers) |
| RGB | Colour brightness | `"r"`, `"g"`, `"b"`, `"hue"` (0–359), `"sat"` (0–100), `"mode"` |
| Dimmer + RGB (RGBCCT) | Brightness | `"color"`, `"cct"`, `"r"`, `"g"`, `"b"`, `"hue"` (0–359), `"sat"` (0–100), `"mode"` |
| Thermostat | Heating setpoint, °C | `"temperature"` (or `"temp"`): measured room temperature (since 1.9.62; older versions return the setpoint); `"cool"`: cooling setpoint; `"mode"`: mode number; `"heating"`, `"cooling"`: `true` while it heats or cools (since 1.9.55); `"valve"`: valve opening 0–100 % (since 1.9.56) |
| Electricity meter | Power, W | `"voltage"` (V), `"current"` (A), `"freq"` (Hz), `"energy"` or `"fwd_energy"` (kWh), `"rvr_energy"` (kWh, returned) |
| Remote SUPLA channel (since 1.9.70) | As the same kind of channel above; see [its limits](suplan.md#remote-supla-channel) | |
| Logic gate | Output, boolean | `"mask"` or `"value"`: input bits; `"pins"`: number of inputs |

`"mode"` of a light: `0` = off, `1` = white on, `2` = colour on (white and colour are never on together).

`"heating"` and `"cooling"` of a thermostat are `nil` after a restart until the state is known. A local thermostat needs about 30 seconds. A Zigbee thermostat has to report its state first, which can take longer: the gateway asks Sonoff, Bosch, Eurotronic, Danfoss and Aqara W500 ones for it once, right after their first message. One that never reports it stays `nil` (unless it is switched off, then both are `false`). Check for `nil` before you use the value: `if z2s.get(ch, "heating") == nil then return end`. Up to 1.9.54 these two fields return the heating setpoint.

Since 1.9.56, the last known state of a Zigbee thermostat is also kept over a planned restart, for at most 10 minutes, so these fields work right after it.

`"valve"` works with the Zigbee thermostats that report a percentage: Bosch, Eurotronic, Danfoss, the Sonoff TRV-ZBT with its firmware 1.1.6 or newer (since 1.9.82), and Tuya TRV602Z, Moes and most ME167 versions. For every other thermostat it's `nil`, and it's also `nil` until the state is known.

For electricity meters, `phase` selects 1–3. Without it, power and energy are the sum of all phases, and voltage, current and frequency come from phase 1.

## Actions

```lua
z2s.action(ch, action)
```

Sends an action to a channel, the same way a local action would.

| Group | Actions |
| --- | --- |
| Switching | `"on"`, `"off"`, `"toggle"`, `"set"`, `"clear"`, `"enable"`, `"disable"`, `"reset"` |
| Roller shutters, gates | `"open"`, `"close"`, `"stop"`, `"open_or_stop"`, `"close_or_stop"` |
| Dimmers, white part of lights | `"brighten"`, `"dim"`, `"on_w"`, `"off_w"`, `"toggle_w"` |
| Colour part of lights | `"on_rgb"`, `"off_rgb"`, `"toggle_rgb"`, `"brighten_rgb"`, `"dim_rgb"` |
| Lights, whichever part is on | `"brighten_all"`, `"dim_all"` |
| Lights, Z2S | `"switch_white_rgb"`, `"set_red"`, `"set_green"`, `"set_blue"`, `"next_cct"` |
| Tuya LED controllers (GL-SPI-206P) | `"next_scene"`, `"prev_scene"`, `"next_music"`, `"prev_music"` (music not playing: starts it with the last programme; playing: next / previous programme) |
| Thermostats | `"temp_up"`, `"temp_down"`, `"manual"`, `"heat"`, `"cool"`, `"heat_cool"`, `"schedule"` |

Z2S's own actions can be given by number: `0x4000`–`0xFFFF`, except `0x6000`–`0x6065`.

Light actions with a step are given as the first ID plus the step:

| Action | First ID | Step |
| --- | --- | --- |
| Brighten / dim white | `0x5500` / `0x5565` | 0–100 % |
| Brighten / dim colour | `0x56CA` / `0x572F` | 0–100 % |
| Brighten / dim white or colour (whichever is on) | `0x59CE` / `0x5A33` | 0–100 % |
| Hue up / down | `0x5794` / `0x5849` | 0–180° |
| Saturation up / down | `0x58FE` / `0x5963` | 0–100 % |
| Warmer / cooler white | `0x5A98` / `0x5AFD` | 0–100 % |
| Set colour temperature | `0x5B62` | value 0–100 (0 = warmest) |
| Set white brightness (from 1.9.72) | `0x5C08` | value 0–100 |
| Set shutter position (from 1.9.72) | `0x5C6D` | value 0–100 (100 = closed) |
| Music mode (Tuya LED controllers) | `0x59C8` | 0–5: rock, jazz, classic, rolling, energy, spectrum |

```lua
z2s.action(5, 0x5794 + 30)   -- hue up by 30°
z2s.action(5, 0x5A98 + 10)   -- white 10 % warmer
z2s.action(5, 0x5B62 + 50)   -- neutral white
```

To send a **Pushover** message set up on the `Pushover` tab, use `z2s.action(z2s.GATEWAY, 0x8000 + n)`, where `n` is the message number (0–255).

## Notifications

```lua
z2s.notify(text [, title [, priority]]) -> bool
```

Sends a Pushover notification with your own text. It needs the API and user tokens from the `Pushover` tab, and it returns `true` if the notification was queued (up to 8 can wait).

- `title`: optional; a `&` in it is replaced by a space.
- `priority`: optional, `-2`…`2`. `2` (emergency) also needs `&retry=` and `&expire=` in the text.
- The text can carry other Pushover fields and channel values, the same way as messages on the `Pushover` tab (see [Pushover notifications](local-actions.md#pushover-notifications)).

```lua
z2s.notify(string.format("Bathroom humidity %.0f %%", z2s.get(21, "humi")), "Bathroom")
z2s.notify("Kitchen {12|1} °C at {time}&sound=siren", "Kitchen", 1)
```

## TFT display messages

```lua
z2s.tft_msg(text [, level [, ttl_s]]) -> bool
z2s.tft_clear()
```

On a gateway with the 3.5" TFT display (S3 N16R8 build), `z2s.tft_msg()` adds a line to the **Lua** page of the display. It returns `true` if the message was added. Without a display it does nothing and returns `false`, so the same script runs on every gateway.

- `text`: up to 95 bytes (longer text is cut). New lines and tabs become spaces.
- `level`: `"info"` (default), `"warn"` or `"alert"`, or `0`, `1` or `2`. An alert wakes the display (if "wake on alert" is set in the TFT settings) and shows a red banner on every screen. Tap the banner to open the Lua page.
- `ttl_s`: optional. The message disappears after this many seconds. `0` (default) keeps it until it is cleared or pushed out.

The page keeps the newest 32 messages. `z2s.tft_clear()` removes them all. The page's **Console** tab shows the script state, memory, the last error and the newest `print()` output.

```lua
z2s.tft_msg("Heating on")
z2s.tft_msg(string.format("Bathroom humidity %.0f %%", z2s.get(21, "humi")), "warn", 600)
z2s.tft_msg("Water leak in the bathroom!", "alert")
```

## Pages on the TFT display

A script can fill whole pages of the 3.5" TFT display: weather, energy prices, stock quotes, news, or your own channels. The script sends only the data; the gateway draws it.

First give the page to the script: open `TFT Display` in the web GUI (or `http://<gateway>/tft`), choose a page and set its layout to **Lua page**. Page numbers in Lua are the page numbers in that editor, 1–12. Any of them can also be the start page. On the display, tap **Pages** for the next page or hold it for a list of all pages.

```lua
z2s.tft_page(page, {title = "...", title_color = "blue", blocks = {block, ...}}) -> true | false, error
z2s.tft_page(page)                          -- clears the page
z2s.tft_set(page, id, {field = value, ...}) -> true | false, error
z2s.tft_title(page, title [, color])        -> true | false, error
z2s.tft_show(page [, wake])                 -> true | false, error
z2s.on_tap([page,] fn)                      -> true | false, error
```

- `z2s.tft_page()` describes the page: a title (`title_color` is optional: its colour in the top bar) and up to 12 blocks. Call it once, at the top of the script.
- `z2s.tft_set()` changes one block. Only the fields you give change; `false` clears a field. Lists (`rows`, `cards`, `items`, `series`, `x`, `icons`, `columns`, `holidays`, `marks`, `shapes`) are always replaced as a whole.
- `z2s.tft_title()` (from 1.9.58) changes only the title in the top bar; the blocks are not drawn again. Without `color` the colour stays.
- `z2s.tft_show()` opens a page on the display. With `wake = true` it also wakes a dimmed or sleeping display, if "wake on alert" is set in the TFT settings.
- Without a display, all of them return `false, "no display"`, so one script runs on every gateway. For a page that isn't set to **Lua page** they return `false` and a hint; the data is kept and shows up when you change the layout.
- A wrong field, colour or icon name stops with an error that names it.
- The pages are emptied when a new script starts.
- With [several scripts](lua.md#running-several-scripts-together), a page belongs to the script that filled it first, and so do its taps. Another script gets `false, "page 1 is used by Weather"`. `z2s.tft_page(page)` without a description gives a page back.

```lua
z2s.tft_page(1, {title = "Home", blocks = {
  {id = "out",  type = "value", at = {1, 1, 2, 2}, title = "Outside", icon = "thermometer"},
  {id = "list", type = "list",  at = {3, 1, 2, 2}, title = "Rooms"},
}})

z2s.on(10, "change", function()
  z2s.tft_set(1, "out", {value = string.format("%.1f°C", z2s.get(10) or 0)})
end)
```

### Blocks

Every block has:

| Field | Meaning |
| --- | --- |
| `id` | Your name for the block, up to 15 characters |
| `type` | `"value"`, `"list"`, `"cards"`, `"chart"`, `"text"`, `"icon"`, `"image"`, `"table"` or `"calendar"`; from 1.9.61 also `"knob"`, `"slider"`, `"gauge"` or `"button"`, from 1.9.62 `"blind"`, from 1.9.63 `"color"`, from 1.9.84 `"canvas"` |
| `at` | `{column, row, width, height}` on a 4 × 4 grid. `{1, 1, 4, 4}` is the whole page, `{3, 1, 2, 2}` the top right quarter. Blocks can't overlap. For a finer grid see [Grid and colours](#grid-and-colours). |
| `title` | Optional small heading |
| `title_color`, `title_font` | Optional: colour of the heading, and its size `12`, `14` (default), `16` or `22` |
| `stale` | Optional: the block turns grey when it wasn't updated for this many seconds |

And the fields of its type (all optional):

| Type | Fields |
| --- | --- |
| `value` | `value`, `change` (`"+1.2%"` is green with an arrow up, `"-3"` red with an arrow down), `sub` and `sub2` (small lines), `icon`, `anim`, `color` |
| `list` | `rows = {{"label", "value", color = "green"}, ...}`, up to 8 |
| `cards` | `cards = {{title=, value=, value2=, sub=, icon=, anim=, color=}, ...}`, up to 8 side by side |
| `chart` | `series = {{data = {...}, kind = "line" or "bar", name=, color=, colors = {...}, min=, max=, axis_step=, axis_decimals=, axis_labels=}, ...}` (1 or 2 series, 96 points each), `x = {"00", "01", ...}`, `icons = {...}` (up to 48, drawn above the chart), `mark` (point to highlight), `note` (text on the right) |
| `text` | `items = {"text", {text=, time=, color=}, ...}`, up to 6; long texts wrap. `time_color`: colour of `time` (grey by default). `font`: text size `12`, `14`, `16` (default), `22` or `28`. `gap`: pixels between items, 0–20 (default 6) |
| `icon` | `icon`, `anim`, `sub`, `color` |
| `image` | `src` (name of a picture, see [Images](#images)), `sub` |
| `table` | `columns`, `rows`, `lines`, see [Tables](#tables) |
| `calendar` | `months`, `month`, `holidays`, `marks` and more, see [Calendars](#calendars) |
| `canvas` | `shapes`: lines, circles, texts and more at any place, see [Canvas](#canvas) |
| `knob`, `slider`, `gauge`, `button`, `blind`, `color` | `value`, `min`, `max`, `ch` and more, see [Controls](#controls) |

- Texts and numbers are both fine as values. Format numbers yourself: `string.format("%.1f°C", t)`.
- `font` also works in other blocks: in a `list` it sets the size of the values (`12`, `14`, `16` (default), `22` or `28`; labels are one size smaller), in `cards` a size to use when all values fit (`12` to `28`), in a `value` block the largest size allowed (`12` to `28` or `48`). Size `12` needs 1.9.58.
- Without `font`, a `value` block uses the largest font that fits. Rows that don't fit are left out. A list in a 2 × 2 block shows 4 rows (3 with a title).
- In a chart, each series has its own scale: the first one on the left, the second on the right (in blocks at least 3 columns wide), in the colour of the series. The right labels stand on the same grid lines. Bars on the right show only their highest value, unless you set `axis_step`.
- The axis labels are automatic. `axis_step` sets the distance between them (labels that don't fit are left out), `axis_decimals` the decimals (0–4), `axis_labels = false` hides them. The lines keep scaling themselves; use `min` and `max` only for a fixed scale.
- `false` in `data` leaves a gap. `colors` gives single bars their own colour.
- **Colours:** `"blue"`, `"green"`, `"amber"`, `"red"`, `"violet"`, `"pink"`, `"teal"`, `"white"`, `"orange"`, `"grey"` or `"#RRGGBB"`.
- **Weather icons:** `"sun"`, `"moon"`, `"partly"`, `"partly-night"`, `"cloudy"`, `"fog"`, `"drizzle"`, `"rain"`, `"sleet"`, `"snow"`, `"showers"`, `"showers-night"`, `"snow-showers"`, `"snow-showers-night"`, `"thunder"`, `"hail"`, `"wind"`, `"sunrise"`, `"sunset"`, `"humidity"`, `"thermometer"`, `"umbrella"`. Instead of a name you can give a WMO weather code (what Open-Meteo sends in `weather_code`); add 100 for the night version.
- **Moving icons:** `anim = "pulse"` (fades out and in), `"blink"` or `"spin"`, for example `icon = "bell", anim = "pulse"`; `false` stops it. `anim = "weather"` (from 1.9.48) lets a weather icon show its weather: rain and snow fall, the bolt flashes, the sun turns slowly, clouds, fog and wind drift. It works with any weather icon, also WMO codes, so a script can set it once; `sunrise`, `sunset`, `humidity`, `thermometer`, `umbrella`, wind arrows and symbols stay still. On one page up to 10 icons move, at most 4 of them with `pulse`, `blink` or `spin` (up to 1.9.49: 4 in all); any others stay still. Icons also rest while the display is dimmed or asleep, and when **Animations** is off in the TFT settings.
- **Wind direction:** `"wind:230"`, the direction in degrees the wind comes from. The arrow points where it blows.
- **Symbols, drawn in `color`:** `"bolt"`, `"bulb"`, `"fire"`, `"water"`, `"plug"`, `"clock"`, `"walk"`, `"door-open"`, `"door-closed"`, `"chip"`, `"home"`, `"bell"`, `"warning"`, `"ok"`, `"close"`, `"wifi"`, `"battery"`, `"up"`, `"down"`, `"refresh"`, `"envelope"`, `"trash"`, `"list"`, `"power"`, `"charge"`. From 1.9.58 there are 86 more, such as `"calendar"`, `"lock"`, `"car"` or `"solar-panel"`, and from 1.9.62 11 more for the house: `"fan"`, `"gate"`, `"blind"`, `"window-open"`, `"valve"`...: see [Characters and symbols](lua-tft-characters.md).

### Tables

From 1.9.58. Up to 24 columns, 18 rows and 432 cells, and 1,500 bytes of text together. Before 1.9.83, and on boards with 2 MB of PSRAM, up to 12 columns and 14 rows, but at most 112 cells.

```lua
z2s.tft_page(1, {title = "Rates", blocks = {
  {id = "fx", type = "table", at = {1, 1, 4, 4},
   columns = {{title = "Currency"}, {title = "Rate", align = "right"}, {title = "Change", align = "right"}},
   rows = {
     {"EUR", 4.2731, {"+0.4%", color = "green"}},
     {"USD", 3.6420, {"-0.2%", color = "red"}},
     {"Total", "", "", bg = "#1E3A5F"},
   }},
}})
```

| Field | Meaning |
| --- | --- |
| `columns` | Optional: `{title=, width=, align=, color=}` for each column. `width` is a share (1–100): widths 3 and 1 give three quarters and one quarter. Without `width`, columns are as wide as their texts need. Without any `title` there is no heading row. |
| `rows` | One list per row. A cell is a text, a number, or `{text, color=, bg=, align=}`; `false` or `""` leaves it empty. `color` and `bg` next to the cells apply to the whole row. |
| `lines` | `"rows"` (default), `"all"` or `"none"` |
| `font`, `align`, `valign` | Size of the cells; alignment of all cells without their own, and of the rows in the block |

- Without `font` the table takes 16, 14 or 12, the largest size at which everything fits. A text that is still too long ends in `...`; rows that don't fit are left out.
- A tap gives the handler the row as `item` and the column as the fifth argument. The heading row has no `item`.
- A row with text needs about 14 pixels, so 18 rows fit only in a table without texts and headings (from 1.9.83), made of coloured cells.

**A surface made of cells**, for a plan, a heat map or a game (from 1.9.83): with `pad = 0` a table without texts fills its block to the last pixel, and with `gap = 0` for the page neighbouring blocks touch:

```lua
local rows = {}
for y = 1, 18 do
  rows[y] = {}
  for x = 1, 24 do rows[y][x] = {"", bg = (x + y) % 2 == 0 and "#1E3A5F" or "#172933"} end
end
z2s.tft_page(1, {title = "Surface", grid = 12, gap = 0, blocks = {
  {id = "s", type = "table", at = {1, 1, 12, 12}, rows = rows,
   lines = "none", pad = 0, border = false, radius = 0},
}})
```

Each `z2s.tft_set()` draws the whole table again, so send it only when something changed. The display draws up to 10 changes per second (4 before 1.9.83); when a script sends more, it skips the ones in between. One page holds several such tables, but not twelve of the largest size: when the display runs short of memory, a table shows *no room for the table*.

### Calendars

From 1.9.58. The gateway draws the month by itself, marks today and moves on at midnight. The script only adds the special days.

```lua
z2s.tft_page(2, {title = "Calendar", blocks = {
  {id = "cal", type = "calendar", at = {1, 1, 4, 4}, week_numbers = true,
   holidays = {"01-01", "12-25", "12-26", "2027-03-28"},
   marks = {"2026-12-31", {"02-14", color = "pink"}}},
}})
```

| Field | Meaning |
| --- | --- |
| `months` | How many months to show, 1 (default) to 4. They are arranged so that the numbers get the most room. |
| `month` | First month, `"2026-12"`. Default: the current one. |
| `lang` | `"en"` (default) or `"pl"` |
| `week_numbers` | `true` shows ISO week numbers, if there is room |
| `nav` | `false` removes the arrows. By default the arrows and a swipe to the left or right change the month, without any code; a tap on the month's name goes back, and so does the calendar itself after 2 minutes. |
| `holidays` | Up to 32 dates, `"MM-DD"` (every year) or `"YYYY-MM-DD"`, drawn in the holiday colour |
| `marks` | Up to 32 dates with a ring around them: a date or `{date, color=}` |
| `today_color`, `sunday_color`, `saturday_color`, `holiday_color` | Colours |
| `font` | Largest size of the numbers, `12` to `28` |

- Weeks start on Monday. One month fits in a 2 × 2 block (without its name), or with everything in 2 × 3; four months need the whole page.
- A tap on a day gives the handler the day as `item` and the date (`"2026-12-25"`) as the fifth argument.
- A [calendar with the Polish holidays](lua-examples.md#calendar-with-holidays) is among the examples.

### Canvas

From 1.9.84. A `canvas` block shows lines, circles, texts and icons exactly where the script puts them: a room plan, a diagram of an installation, your own gauge.

```lua
local on = z2s.get(5)
z2s.tft_page(1, {title = "Boiler room", blocks = {
  {id = "c", type = "canvas", at = {1, 1, 4, 4}, shapes = {
    {"rect", 20, 60, 90, 120, color = "grey", width = 3, radius = 8},
    {"text", 65, 80, "Boiler", align = "center"},
    {"line", 110, 100, 200, 100, 200, 60, 300, 60, color = on and "red" or "blue", width = 4},
    {"circle", 160, 100, 18, color = on and "green" or "grey", id = "pump"},
    {"icon", 160, 100, "refresh", size = 16, color = "white"},
  }},
}})
z2s.on_tap(1, function(page, id, item, hold, x, y)
  if item == "pump" then z2s.action(5, "toggle") end
end)
```

| Shape | Its place, in pixels |
| --- | --- |
| `{"line", x1, y1, x2, y2, ...}` | Through 2 or more points |
| `{"rect", x, y, width, height}` | Top left corner and size |
| `{"circle", x, y, r}` | Centre and radius |
| `{"arc", x, y, r, from, to}` | Centre, radius, and degrees: 0 is at the top, 90 on the right, -90 on the left. Goes clockwise from `from` to the greater `to`. |
| `{"triangle", x1, y1, x2, y2, x3, y3}` | Three corners, always filled |
| `{"text", x, y, "text"}` | One line. `x`, `y` is its top left corner; `align = "center"` or `"right"` and `valign = "center"` or `"bottom"` change that. |
| `{"icon", x, y, "bulb"}` | Centre. Any icon of the other blocks, but it doesn't move. |

| Field of a shape | Meaning |
| --- | --- |
| `color` | White by default |
| `opacity` | 0–100 % |
| `width` | Of a line (1 by default) or an arc (4). A `rect` or `circle` with `width` is an outline, without it it's filled. |
| `radius` | Of the corners of a `rect` |
| `font`, `font_family` | Of a `text`: `12`, `14`, `16` (default), `22`, `28` or `48`. The same fields of the block apply to all texts without their own. |
| `size` | Of an `icon`, 12–64 (default 24). Symbols are at most 28 pixels, weather icons 24, 40 or 64: the next smaller size is used. |
| `id` | Up to 15 characters: a tap on the shape gives it to the handler |

- `0, 0` is the top left corner of the block. A block of the whole page has 464 × 228 pixels, with `gap = 0` for the page 480 × 244, and more in [full screen](#full-screen): `z2s.tft_size()` tells. What stands outside isn't drawn.
- Shapes are drawn in the order of the list, later ones on top. `false` in the list is left out, so `on and {"circle", ...}` works.
- To change something, send the whole list again with `z2s.tft_set(1, "c", {shapes = {...}})`. It's easiest to build it in a function. The display draws up to 10 times a second and skips the changes in between.
- Up to 180 shapes (80 on boards with 2 MB of PSRAM); every part of a longer line counts as one. All texts and ids together: 1,151 bytes.
- `on_tap` gets the `id` of the shape as `item` (`nil` when there is none) and the place as `x` and `y`. A tap up to 12 pixels beside a shape counts too. When shapes with an `id` lie on top of each other, the upper one gets the tap. A `rect` with `opacity = 0` and an `id` is an invisible button, for example a whole room.
- For a drawn plan upload it as a [picture](#images), set it as the `background` of the page, and give the canvas `opacity = 0` and `border = false`.

### Grid and colours

From 1.9.58 a page can have a finer grid and its own background:

```lua
z2s.tft_page(1, {title = "Home", grid = 12, background = "photo", background_color = "#101830", blocks = {
  {id = "t1", type = "value", at = {1, 1, 4, 2}, title = "Kitchen", value = "21.5°C"},
  {id = "t2", type = "value", at = {5, 1, 4, 2}, title = "Bedroom", value = "19.0°C", opacity = 40, border = false},
}})
```

| Field of the page | Meaning |
| --- | --- |
| `grid` | `4` (default), `8` or `12` columns and rows. In a grid of 12, `{1, 1, 12, 12}` is the whole page and one cell is 31 × 11 pixels, so a line of text needs two rows. |
| `gap` | From 1.9.83: pixels between the blocks and around them, 0–16 (default 8). A block that would be lower than 8 pixels gives an error. |
| `background_color` | Colour behind the blocks |
| `background` | Name of an uploaded [picture](#images) behind the blocks. It isn't scaled; 480 × 244 pixels fill the page, 480 × 320 in [full screen](#full-screen). Changing it means calling `z2s.tft_page()` again. |

| Field of a block | Meaning |
| --- | --- |
| `bg` | Colour of the panel |
| `opacity` | Of the panel, 0–100 %. With `0` the text stands right on the background. |
| `border` | A colour, or `false` for none |
| `radius` | Of the corners, 0–30 pixels (default 10) |
| `pad` | Margin at the left and right, 4–30 pixels (default 10); above and below it is about half of that. Not for `cards`, `image` and `canvas`. For a `table` 0–30 (from 1.9.83): with `0` it fills the block, inside its border. |

- For `cards` these fields change every card.
- A block lower than 44 pixels (two rows of 12) shows one line: icon, heading and value side by side, without `sub` and `change`.
- A picture behind the page makes every redraw slower. It is fine for pages that change every few seconds.

### Full screen

From 1.9.95 a page can do without the bars of the display:

```lua
z2s.tft_page(1, {fullscreen = true, gap = 0, blocks = {
  {id = "plan", type = "canvas", at = {1, 1, 4, 4}, border = false, radius = 0},
}})
local w, h = z2s.tft_size(1, "plan")        -- 480, 320
z2s.tft_set(1, "plan", {shapes = {
  {"circle", w / 2, h / 2, 40, color = "amber"},
  {"text", w - 10, h - 10, "Ground floor", align = "right", valign = "bottom"},
}})
```

| Field of the page | Meaning |
| --- | --- |
| `fullscreen` | `true` hides both bars: the page has 480 × 320 pixels |
| `hide_top` | `true` hides only the title bar: 480 × 276 |
| `hide_bottom` | `true` hides only the menu: 480 × 288 |

- **Back to the menu:** swipe from the top or bottom edge of the screen. The swipe may begin up to 30 pixels from the edge (20 before 1.9.97, and on sliders and colour fields). The bars lie over the page for 5 seconds after the last touch on them; a tap beside them closes them. This swipe and this tap don't reach the script. All other taps and swipes do, also near the edge.
- The bars come back by themselves on every other page, and when the page is empty.
- `z2s.tft_size(page)` returns the width and height of the page in pixels, `z2s.tft_size(page, id)` those of a block. Call it after `z2s.tft_page()`; for a page without blocks it returns 480, 244. Without a display it returns 0, 0. A `canvas` uses exactly this size. Other blocks have their margin inside it.
- Shapes with fixed coordinates stay where they are and keep their size: calculate them from `w` and `h` when a script should fit both sizes.

### Text styles

All from 1.9.58:

| Field | Blocks | Meaning |
| --- | --- | --- |
| `font_family = "mono"` | all but `image` pictures | A font with equally wide characters, for columns of numbers. `48` stays as it is. |
| `sub_font` | `value`, `icon`, `image`, `cards` | Size of the small lines: `12`, `14`, `16` or `22` |
| `label_font` | `list` | Size of the labels: `12`, `14`, `16` or `22` |
| `fit = true` | `text`, `list` | Takes the largest font at which everything fits, down to 12; `font` is then the upper limit |

- **Line breaks:** `\n` in a `text` block starts a new line.
- **Several colours** in a `text` block: give a list of pieces instead of the text.

```lua
z2s.tft_set(1, "news", {items = {
  {time = "8:00", text = {"Tomorrow ", {"rain", color = "blue"}, ", then ", {"sun", color = "amber"}}},
  "First line\nsecond line",
}})
```

- One text holds up to 195 bytes; every coloured piece takes 14 of them.
- `z2s.tft_text_width(text [, size [, "mono"]])` returns the width of a text in pixels, for size `12`, `14`, `16` (default), `22`, `28` or `48`. For several lines it is the longest one. Without a display it returns 0.
- Arrows, stars, mathematical signs, `€` and more: see [Characters and symbols](lua-tft-characters.md).

### Alignment

From 1.9.58 a script can say where the texts of a block stand. All fields are optional; without them a block looks as before, and `false` goes back to that.

```lua
z2s.tft_page(1, {title = "Calendar", blocks = {
  {id = "day",  type = "value", at = {1, 1, 4, 2}, align = "center", title = "Friday", value = "25.12", sub = "Christmas Day"},
  {id = "note", type = "text",  at = {1, 3, 4, 2}, align = "center", valign = "center", items = {"Shops are closed today"}},
}})
```

| Field | Values | What it moves |
| --- | --- | --- |
| `align` | `"left"`, `"center"`, `"right"` | Every text of the block that has no field of its own below |
| `title_align` | `"left"`, `"center"`, `"right"` | The heading |
| `value_align` | `"left"`, `"center"`, `"right"` | The value |
| `sub_align`, `sub2_align` | `"left"`, `"center"`, `"right"` | The small lines |
| `valign` | `"top"`, `"center"`, `"bottom"` | Everything below the heading, up or down together |

| Block | Fields it takes |
| --- | --- |
| `value` | all of them |
| `text` | `align` (the texts; `time` stays on the left), `title_align`, `valign` |
| `list` | `title_align`, `valign` |
| `cards` | `align` (inside every card), `title_align` |
| `icon`, `image` | `align` (also moves the icon or picture), `title_align`, `sub_align`, `valign` |
| `table` | `align` (all cells), `title_align`, `valign` |
| `calendar`, `knob`, `slider`, `gauge`, `button` | `title_align` |
| `chart` | none |

- In a `value` block with an icon, the texts are aligned in the space beside it. When the value and its lines go to the same side, the icon goes with them.
- A `value` block one row high and at least two columns wide keeps its value on the right of the texts. A value on its own there, without title and lines, can stand anywhere.
- `align` in a `text` block also applies to every line of a wrapped text.

### Images

Upload pictures (a logo, a photo, a floor plan) in the TFT editor: open `TFT Display` in the web GUI, then **Images** > **Add image...**. Give the picture a name and a size; the browser scales it. A script shows it by that name:

```lua
z2s.tft_page(1, {title = "Home", blocks = {
  {id = "logo", type = "image", at = {1, 1, 2, 2}, src = "logo"},
  {id = "out",  type = "value", at = {3, 1, 2, 2}, title = "Outside", value = "21.4°C"},
}})

z2s.tft_set(1, "logo", {src = "photo"})   -- another picture, false = none
```

- The picture is centred in the block, and made smaller when it doesn't fit, never bigger. It looks best at the size of the block: one cell is 110 × 51 pixels, 2 × 2 cells 228 × 110, the whole page 464 × 228.
- Transparent areas stay transparent. Without `title` and `sub` the block has no panel around it.
- Up to 16 pictures (8 before firmware 1.9.99), 1 MB of flash together, or 2.5 MB on a board with 16 MB of flash. The browser compresses them without loss (untick `Compress` to store one as it is): a full-screen floor plan (480 × 320) takes about 80–130 KB, a photo more. Pictures stored by older firmware have a `Compress` button in the editor.
- While it is loaded, a picture takes 2 bytes of memory (PSRAM) per pixel, or 3 with transparency, compressed or not: 100 × 100 is 20 or 30 KB, a full screen 300 KB. When memory runs short, the gateway unloads the pictures used longest ago and loads them again when they are shown. On a board with 2 MB of PSRAM, large pictures may not fit in memory; the editor shows the current limit.
- If there is no picture of that name, the block says so. The script goes on, and the picture appears once you upload it.

The same pictures work as a **screensaver**: choose one under **Display** > **Screensaver** in the TFT editor. It wanders slowly over the black screen instead of the night clock. The night clock brightness (3 % by default) applies to it too; 10–20 % suits most logos.

### Display brightness

From 1.9.101 the display can dim to another brightness between two hours, for example at night. No script is needed: in the TFT editor, under **Display**, set `Other dimmed brightness from` and `until`, in steps of 15 minutes, and `Dimmed brightness % in these hours`. The hours may go over midnight. The same time twice switches this off.

For anything else, such as a light sensor or sunset, a script sets the brightness:

```lua
z2s.tft_brightness({dimmed = 5})                            -- only this one changes
z2s.tft_brightness({active = 60, dimmed = 10, clock = 2})
z2s.tft_brightness({dimmed = false})                        -- as in the settings again
z2s.tft_brightness()                                        -- all three as in the settings
```

| Field | Brightness in % | Range |
| --- | --- | --- |
| `active` | While the display is in use | 10–100 |
| `dimmed` | After `Dim after` seconds without a touch | 0–100 |
| `clock` | Of the night clock or screensaver; 0 = black | 0–100 |

- A number outside the range is set to the nearest limit, so a value computed from a sensor needs no check.
- The script's brightness goes before the settings, also before the hours. It isn't saved and ends with the script. With several scripts, the last call counts.
- It doesn't wake the display and doesn't change when it dims. A display that is dimmed at the moment follows at once.
- Without a display the function returns `false, "no display"`.

Example: [Display brightness by a light sensor](lua-examples.md#display-brightness-by-a-light-sensor).

### Taps and swipes

```lua
z2s.on_tap(function(page, id, item, hold, extra) ... end)   -- every Lua page
z2s.on_tap(2, function(page, id, item, hold) ... end)       -- only page 2, wins over the general one
z2s.on_double_tap([page,] function(page, id, item, extra) ... end)
z2s.on_swipe([page,] function(page, dir, id) ... end)       -- dir: "left", "right", "up", "down"
```

The handler gets the page, the `id` of the block, `item` (number of the row, card or news item under the finger, or `nil`), `hold` (`true` for a long press) and, from 1.9.58, `extra` (the column of a table, the date of a calendar). In a [canvas](#canvas) `item` is the `id` of the shape, and `x` and `y` come instead of `extra`. What happens next is up to the script: refresh, open another page, switch a channel. `z2s.on_tap(nil)` removes the handler.

`z2s.on_double_tap()` and `z2s.on_swipe()` came with 1.9.58. On a page with a double tap handler a single tap arrives about a third of a second later, because the gateway waits for the second one. A swipe is a move of at least 50 pixels; `id` is the block under the finger, or `nil`. On a calendar with arrows, swipes to the left and right change the month and don't reach the script.

```lua
z2s.on_swipe(function(page, dir)
  if dir == "left" then z2s.tft_show(page % 3 + 1) end      -- pages 1, 2, 3, 1...
end)
```

See the [weather forecast](lua-examples.md#weather-forecast) and [own channels](lua-examples.md#power-chart-and-a-switch-by-touch) examples.

### Controls

From 1.9.61, a page can have controls: a rotary `knob`, a `slider`, a `gauge` that only shows a value, and a `button`. 1.9.62 adds a `blind`: a window with a roller shutter to pull. 1.9.63 adds a `color` field for a light. They work in two ways.

**With `ch`**, the display does everything itself: it shows the state of the channel and sets it. The script only describes the page.

```lua
z2s.tft_page(1, {title = "Greenhouse", grid = 8, blocks = {
  {id = "set",  type = "knob",   at = {1, 1, 4, 6}, title = "Temperature", ch = 22, min = 10, max = 30},
  {id = "mode", type = "button", at = {1, 7, 4, 2}, ch = 22},
  {id = "out",  type = "gauge",  at = {5, 1, 4, 4}, title = "Heater", ch = 21,
   zones = {{60, "green"}, {85, "amber"}, {100, "red"}}},
}})
```

| Block | Channels it works with |
| --- | --- |
| `knob`, `slider` | Dimmer, light, Local PWM and roller shutter: the level. Thermostat, and Calculated GPM with a PI or PID controller: the setpoint. The range, step and unit come from the channel, but you can give your own. |
| `blind` | Roller shutter: the position, 0 % = open, 100 % = closed, and stop. |
| `color` | Zigbee light: colour, brightness, white with its temperature, on and off. What the light can't do is left out. |
| `gauge` | Any channel with a number. `field` picks another value of it: `"humidity"`, `"setpoint"`, `"cool"`, `"current"`, `"voltage"` or `"energy"`. |
| `button` | Relay, valve, light, thermostat: on and off. Calculated GPM controller: `AUTO` and `MANUAL`, see [Taking over by hand](local-channels.md#taking-over-by-hand-manual); `minutes` is how long MANUAL lasts (120 by default, 0 = until AUTO is tapped). |

**Without `ch`**, the script gives the `value`, and `z2s.on_set()` tells it about a new one:

```lua
z2s.tft_page(2, {title = "Fan", blocks = {
  {id = "limit", type = "slider", at = {1, 1, 4, 1}, title = "Fan above", min = 20, max = 35, step = 0.5, unit = "°", value = 26},
  {id = "mode",  type = "button", at = {1, 2, 4, 1}, options = {"OFF", "AUTO", "FULL"}, value = "AUTO"},
}})

z2s.on_set(2, "limit", function(value) limit = value end)     -- one block
z2s.on_set(2, function(value, id, page) ... end)              -- the other blocks of page 2
z2s.on_set(function(value, id, page) ... end)                 -- all other pages
```

The handler runs once, when the finger is lifted, or 0.7 seconds after the last tap on `-` or `+`. Only one handler runs: the one for the block, else the one for the page, else the general one. With `ch` it runs too, after the channel was told. `z2s.on_set(2, "limit", nil)` removes a handler.

| Field | Blocks | Meaning |
| --- | --- | --- |
| `value` | all | Number; `false` = unknown. `button`: `true` or `false`, or one of `options`. A `button` without `value` is a push button. |
| `min`, `max` | knob, slider, gauge | Ends of the scale, 0 and 100 by default |
| `step` | knob, slider, blind | Smallest change. The range should be a multiple of it; it has at most 1000 steps. |
| `decimals` | knob, slider, gauge | 0–3, automatic by default |
| `vertical` | slider | `true`: upright, the greatest value at the top (from 1.9.62) |
| `unit` | knob, slider, gauge, blind | Text right after the number, such as `"°"` or `" kW"`, up to 11 bytes |
| `buttons` | knob, slider, blind | `true` or `false`: the `-` and `+` buttons, or up, stop and down below a blind. By default they are there when there is room. |
| `zones` | knob, slider, gauge | Up to 4 colour ranges: `{{up to, colour}, ...}`, rising. The value takes the colour of its range. |
| `mark` | knob, gauge | A dot on the scale, for example the measured temperature |
| `sub` | knob, gauge | Small text under the number |
| `text` | button | Text of a single button. Without it, a button with `ch` says `ON` or `OFF`. |
| `options` | button | 2 to 4 texts side by side, one of them chosen. With `ch`: the first is off (or AUTO), the second on (or MANUAL). |
| `confirm` | button | `true`: only a second tap within 4 seconds counts; until then the button is red and says `Tap again`. Or your own text, up to 23 bytes: `confirm = "Sure?"`. From 1.9.62. |
| `white` | color | `true`: only the white of the light in `ch`: left to right from warm to cool, up and down the brightness |
| `enabled` | knob, slider, button, blind, color | `false`: grey, can't be touched |
| `color` | all | Colour of the value, or of the chosen button |

What the handler gets as `value`:

- `knob`, `slider`: a number, an integer when it is whole, so `z2s.set_brightness(ch, value)` works.
- `blind`: a number too, or the text `"stop"` from its stop button. Without `ch` your script has to move and stop the shutter.
- `color`: the colour picked, as text such as `"#FF8000"`, always at full brightness. It comes once, when the finger is lifted. A change of brightness, of white, and on / off of a light in `ch` don't call the function.
- `button`: the new state, `true` or `false`; always `true` from a push button; with `options`, the text of the chosen one.

Good to know:

- The display shows the new value at once and keeps it. The script doesn't have to send it back. To correct it, send another `value` from the handler.
- A script can update a control at any time with `z2s.tft_set()`. While a finger is on it, the new value is ignored.
- A Calculated GPM controller that is on sets its Local PWM again and again. A knob with the channel of that PWM works only in MANUAL.
- `z2s.on_tap()` doesn't get touches on a knob, slider or button, only those next to it.
- A dial needs about 48 pixels of height without its title, so at least 2 rows of the 4 × 4 grid. A slider with a title fits in one row. A blind and a vertical slider need 2 rows, a blind with its three buttons 3. A `color` block shows what fits: from about 200 pixels of width and 80 of height the on / off button and the *Colour* / *White* switch, from 100 pixels of height the brightness, from 180 the ready colours. A low one is a strip with the colours only.
- A new setpoint is saved in the flash memory of the gateway. Don't change a setpoint from a script every few seconds.

A page for a gate and two roller shutters, without any code for the shutters:

```lua
z2s.tft_page(3, {title = "Entrance", blocks = {
  {id = "left",  type = "blind", at = {1, 1, 1, 3}, title = "Left", ch = 30},
  {id = "right", type = "blind", at = {2, 1, 1, 3}, title = "Right", ch = 31},
  {id = "gate",  type = "button", at = {1, 4, 2, 1}, text = "\u{E101} Gate", confirm = "Sure?"},
}})
z2s.on_set(3, "gate", function()            -- a short pulse for the gate drive
  z2s.action(12, "on")
  z2s.after(500, function() z2s.action(12, "off") end)
end)
```

A light, and a colour for something the gateway has no channel for:

```lua
z2s.tft_page(6, {title = "Light", grid = 8, blocks = {
  {id = "lamp", type = "color", at = {1, 1, 8, 6}, ch = 12},            -- does it all by itself
  {id = "wled", type = "color", at = {1, 7, 8, 2}, value = "#FF8000"},  -- only the script hears of it
}})
z2s.on_set(6, "wled", function(color)
  print("picked", color)                                                -- "#00FF80"
end)
```

The complete [control page](lua-examples.md#control-page-with-a-knob-and-a-slider) is among the examples. If you don't need a script, the TFT editor has [ready-made panels](local-channels.md#control-panels-on-the-tft-display).

## HTTP requests

```lua
z2s.http(url | request [, callback]) -> id | nil, error
z2s.urlencode(text) -> string
```

Sends an HTTP or HTTPS request and returns at once with the request's id. When the answer arrives, `callback(r)` runs like any other event handler. The request itself runs in its own task, so a slow server never blocks the script or the gateway.

`request` is a URL string (a `GET`) or a table:

| Field | Meaning |
| --- | --- |
| `url` | `http://` or `https://` URL, required. Up to 383 characters, no spaces (use `z2s.urlencode()` for values). |
| `method` | `"GET"` (default), `"POST"` (default when `body` is set), `"PUT"`, `"PATCH"`, `"DELETE"` or `"HEAD"`. |
| `headers` | Table of `name = value`, e.g. `{Authorization = "Bearer abc"}`. Up to 768 bytes. `Host`, `Content-Length`, `Connection` and similar are set by the gateway. |
| `body` | String sent as the request body. Up to 2 KB (C6) or 8 KB (S3). Set `Content-Type` in `headers` yourself. |
| `json` | A path or a list of up to 64 paths (16 on an S3 with 2 MB of PSRAM and before firmware 1.9.76, 8 on a C6) to read from a JSON answer, e.g. `{"main.temp", "weather.0.main"}`. A number in a path is an array index, counted from 0. A `*` takes every element: `"news.*.title"` is the list of all titles. One `*` per path. |
| `keep_body` | With `json`: also return the raw body. |
| `max_body` | S3 with 8 MB of PSRAM: accept a bigger answer, in bytes. With `json` up to 786432 (768 KB, default 48 KB), for `r.body` up to 65536 (64 KB, default 16 KB). See [Big answers](#big-answers). From 1.9.75. |
| `json_null` | S3, with `json`: `true` puts [`z2s.json.null`](#json) instead of `false` into a list where a value is missing, so that you can tell it from a real `false`. See [False or no data](#false-or-no-data). From 1.9.76. |
| `timeout` | Seconds for the whole request, 1–30 (default 10, with `save` 30). |
| `save` | S3: store texts of a JSON answer as [stored keys](#tokens-that-change-oauth), without showing them to the script, e.g. `{access_token = "se_access"}`. From 1.9.87. |
| `verify` | `true`: check the server's certificate and host name, see [Checking the server's certificate](#checking-the-servers-certificate). Default `false`. From 1.9.67; older firmware ignores it and checks nothing. |

The callback gets one table:

| Field | Meaning |
| --- | --- |
| `r.ok` | `true` for an HTTP 2xx answer with no error. |
| `r.status` | HTTP status code, `0` if there was no answer. |
| `r.err` | Error text, or `nil`: `"timeout"`, `"no Wi-Fi"`, `"connect to host:port failed"`, `"TLS handshake with host failed"`, `"TLS handshake with host timed out (N s)"`, `"low memory (...)"`, `"json: ..."`, `"bad response: ..."`, `"verify: ..."`, `"key: ..."`, `"save: ..."`. |
| `r.saved` | Only with `save`: `true` when all the keys are in the flash (the gateway has read them back), otherwise `false`. |
| `r.values` | With `json`: table of path → value (number, string, boolean, or a list). A missing value, `null` or an object gives `nil`. A path to an array gives a Lua list, counted from 1: `r.values["hourly.temperature_2m"][1]`. A `null`, object or array inside the list, and a field an element does not have, becomes `false` (or `z2s.json.null` with `json_null`), so the positions stay right. Longer lists are cut at 1024 elements (S3 with 8 MB of PSRAM; 384 with 2 MB and before firmware 1.9.75) or 64 (C6), texts at 512 bytes (S3) or 256 (C6). |
| `r.body` | The body (not with `json` unless `keep_body`). Up to 2 KB (C6) or 16 KB (S3, more with `max_body`). If the Lua memory has no free block that big (C6 with a full arena), `r.body` is `nil`, `r.ok` is `false` and `r.err` says "low Lua memory: body (N B) dropped". On C6 prefer `json` paths: their values are small. |
| `r.truncated` | `true` if the body was longer than that. |
| `r.body_total` | S3: size of the whole answer in bytes, also when it was cut, longer than `max_body` or only read with `json`. `0` without an answer. From 1.9.76. |
| `r.ms`, `r.tls`, `r.id` | Duration, `true` for HTTPS, the request's id. |

```lua
-- Outdoor temperature from a weather service into a virtual GPM (channel 40)
local URL = "https://api.open-meteo.com/v1/forecast?latitude=50.06&longitude=19.94&current=temperature_2m"

z2s.on(z2s.GATEWAY, "minute", function()
  if (z2s.time("minute") or 0) % 15 ~= 0 then return end   -- every 15 min
  z2s.http({url = URL, json = "current.temperature_2m"}, function(r)
    if r.ok then
      z2s.set_value(40, r.values["current.temperature_2m"])
    else
      print("weather: " .. (r.err or r.status))
    end
  end)
end)

-- A Shelly plug on the LAN, and a webhook
z2s.http("http://192.168.1.50/rpc/Switch.Set?id=0&on=true")
z2s.http({url = "https://example.com/hook", body = '{"event":"door"}',
          headers = {["Content-Type"] = "application/json"}})

-- News: one field of every array element. The lists match by position
-- (false where an element has no such field).
local function news()
  z2s.http({url = "https://example.com/news.json", json = {"news.*.title", "news.*.published"}}, function(r)
    local titles, times = r.values and r.values["news.*.title"], r.values and r.values["news.*.published"]
    if not (r.ok and titles) then return end
    for i, title in ipairs(titles) do print(times and times[i], title) end
  end)
end
-- at once when the network is already up, otherwise when it comes
z2s.on(z2s.GATEWAY, "network_ready", news)
z2s.on(z2s.GATEWAY, "script_started", function()
  if z2s.status("network") then news() end
end)
```

Good to know:

- **Up to 8 requests** (4 on a C6 gateway) can be queued, running or waiting for their callback. Beyond that `z2s.http()` returns `nil, "busy"`. `z2s.status("http_free")` tells how many more fit. Requests run one at a time.
- **HTTPS checks the server's certificate only with `verify = true`.** Without it the connection is encrypted, but a device that takes over your network could read it. Use `verify` whenever you send a token or an API key, and [store the key outside the script](#keys-and-tokens-outside-the-script).
- Redirects are followed up to 3 times for `GET` and `HEAD` (and after `303`). Your `headers` are only sent to the same host and port, not to a redirect target elsewhere.
- **Memory (C6):** HTTPS uses a 1 KB TLS buffer when the server supports small TLS records (Pushover, Supla, most home servers) and 16 KB for servers that don't (many big clouds); the gateway remembers which. A request is refused with `"low memory"` rather than starve the gateway or trip the Lua memory guard. A JSON answer can be up to 8 KB on the C6 (48 KB on the S3); prefer APIs that let you pick fields. With `json`, only the values you ask for enter the script's memory.
- Lua numbers on the gateway are 32-bit: about 7 significant digits, integers up to ±2147483647.
- An argument error (bad URL, unknown method, bad header) stops the script with an error, like any other wrong call. Network problems never do: they come back in `r.err`.
- The gateway log shows each request with its host and path, without the query string (it often holds API keys), e.g. `HTTP #3 GET api.open-meteo.com/v1/forecast -> 200 (412 B, 820 ms, tls 1024, stack min 2900)`.

### False or no data

A list from a path with `*` has `false` where an element has no such field. For fields that are `true` or `false` themselves, such as the state of a relay, ask for `json_null` (S3, from 1.9.76):

```lua
z2s.http({url = "https://svr1.supla.org/api/v3/channels?include=state", timeout = 30,
          headers = {Authorization = "Bearer {{supla}}"},
          json = {"*.id", "*.state.on"}, json_null = true, max_body = 700000}, function(r)
  if not r.ok then print(r.err or r.status) return end
  local ids, on = r.values["*.id"], r.values["*.state.on"]
  for i, id in ipairs(ids) do
    if on[i] == true then print(id .. " on")
    elseif on[i] == false then print(id .. " off")
    end                                   -- z2s.json.null: not a relay, or no data
  end
end)
```

`z2s.json.null` counts as true in an `if`, so compare with `== true`, `== false` or `== z2s.json.null`. A single value (a path without a list) is still `nil` when it is missing.

### Big answers

On an S3 with 8 MB of PSRAM a request can accept an answer of up to 768 KB, for example the channel list of a big Supla account. Set `max_body` to a bit more than the answer needs:

```lua
-- id and state of all channels of the account (up to 1024)
z2s.http({url = "https://svr1.supla.org/api/v3/channels?include=state", timeout = 30,
          headers = {Authorization = "Bearer {{supla}}"},
          json = {"*.id", "*.state.connected"}, max_body = 700000}, function(r)
  if not r.ok then print(r.err or r.status) return end
  local ids, connected = r.values["*.id"], r.values["*.state.connected"]
  for i, id in ipairs(ids) do
    if not connected[i] then print("offline: " .. id) end
  end
end)
```

- Without `max_body` a longer answer ends with `r.err` `"json: response larger than 49152 B, set max_body"`.
- The gateway takes this memory before it sends the request. If there isn't enough, `r.err` is `"low memory (max_body ...)"`. Only one request runs at a time, so it is needed once.
- Set `timeout` to 30: a big answer takes several seconds, and other requests wait until it is there.
- A board has its own limit: a higher `max_body` is cut to it. On an S3 with 2 MB of PSRAM that is still 48 KB with `json` and 16 KB for `r.body`. A C6 ignores `max_body`.

### Checking the server's certificate

```lua
z2s.http({url = "https://api.example.com/v1/state", verify = true,
          headers = {Authorization = "Bearer abc"}, json = "state"}, function(r)
  if r.ok then print(r.values["state"]) else print(r.err or r.status) end
end)
```

With `verify = true` the gateway sends nothing until it has checked that the certificate comes from a trusted CA, is valid today and belongs to the host in the URL. If not, the request ends with `r.status` `0` and one of these errors in `r.err`. It never continues without the check.

| `r.err` | Meaning |
| --- | --- |
| `verify: certificate not from a trusted CA` | Self-signed, or signed by a CA the gateway doesn't know. |
| `verify: certificate is for another host name` | The name in the URL is not in the certificate. An IP address in the URL gives this error too: use the name. |
| `verify: certificate expired or not valid yet` | Check the server, or the gateway's date. |
| `verify: the gateway's clock is not set yet` | The date comes from the Supla server. Wait for the connection after a start. |
| `verify: redirect to http:// not followed` | The server wanted to continue without encryption. |
| `verify: can't read the own CA file` | Save your CA certificate again (below). |

- **Trusted CAs:** the common public ones are built in (Let's Encrypt, DigiCert, Google, GlobalSign, Amazon, Sectigo, GoDaddy, Microsoft, SSL.com, Certum).
- **Your own CA**, for example for a server at home: open `HTTPS: your own CA certificate` at the bottom of the `Lua` tab, paste the CA certificate (PEM text, up to 4 KB, more than one is fine) and click `Save CA`. It is used from the next request on, together with the built-in ones. Save the CA's certificate, not the server's.
- **Memory:** a checked request needs about 3 KB more RAM while it runs (up to 6 KB more with your own CA file). Scripts that don't use `verify` need nothing extra.

### Keys and tokens outside the script

Keep tokens and API keys out of the script. At the bottom of the `Lua` tab open `HTTPS: stored keys and tokens`, enter a name, the host the key is for and the key itself, and click `Save key`. In the script write the name in double braces, in a header, in the URL or (S3, from 1.9.87) in the body:

```lua
z2s.http({url = "https://svr1.supla.org/api/v3/channels/123?include=state",
          headers = {Authorization = "Bearer {{supla}}"}, json = "state.temperature"}, function(r)
  if r.ok then print(r.values["state.temperature"]) else print(r.err or r.status) end
end)
```

- The gateway puts the key in when it sends the request. The script can't read it, and the GUI and the log never show it.
- A key is only sent to its own host, and always with the certificate check, also without `verify = true`. An `http://` URL raises an error.
- In a URL the key is percent-encoded for you.
- **In `body`** (S3, from 1.9.87, `https://` only) the gateway needs the header `Content-Type`: with `application/json` it writes the key as a part of a JSON text, with `application/x-www-form-urlencoded` percent-encoded. With another type or none, `z2s.http()` raises an error. On a C6, in older firmware and with an `http://` URL, `{{name}}` in `body` is sent as it is.
- Errors: `key: supla is not stored`, `key: supla is for another host`, `key: can't read the stored keys`, `key: body too long` (10 KB with the keys in it).
- Up to 8 keys of up to 512 characters, 4 KB together (S3 from 1.9.87: 5 KB, enough for 8 keys of any length). To change a key or its host, save it again under the same name.
- **The file with the keys is not encrypted.** A partition backup contains it, and so does the gateway's flash. Don't share a backup, use a token with only the rights the script needs, and delete the token at the service if the gateway gets lost.
- Set a [gateway password](web-gui.md) too: without one, anyone in your network can change the script.
- From 1.9.67. Older firmware would send the text `{{supla}}` itself.

### Tokens that change (OAuth)

Services with OAuth 2.0 give an access token for an hour or two, and a refresh token to get the next one. Often the refresh token works only once, and the answer has a new one. With `save` the gateway stores both without showing them to the script. S3 only, from 1.9.87.

First store four keys on the `Lua` tab, all for the host of the token address: the client ID, the client secret, the first refresh token, and the access token (any text will do for now, e.g. `-`). Then:

```lua
z2s.http({url = "https://api.example.com/oauth2/token",
          headers = {["Content-Type"] = "application/json"},
          body = z2s.json.encode({grant_type = "refresh_token", client_id = "{{se_id}}",
                                  client_secret = "{{se_secret}}", refresh_token = "{{se_refresh}}"}),
          save = {access_token = "se_access", refresh_token = "se_refresh"},
          json = {"expires_in", "error"}}, function(r)
  if r.saved then print("new tokens for " .. r.values["expires_in"] .. " s")
  else print("no new tokens: " .. (r.err or r.values and r.values["error"] or r.status)) end
end)
```

In `save` the left side is the field of the answer (a path like in `json`, without `*`), the right side the name of the key. Up to 4 fields. A complete script is in the [examples](lua-examples.md#a-service-with-oauth-tokens).

- **All or nothing.** The gateway writes one new file and puts it in the place of the old one in a single step. After a power cut there are either all the old keys or all the new ones.
- **The keys stay as they are** when the status is not 2xx, when the answer is cut off or not JSON, or when one of the fields is missing, not a text, empty, or longer than 512 characters. `r.saved` is then `false`. So name only fields that the service always sends.
- **The script never gets the tokens.** `r.body` is always `nil` with `save`, and a token is `nil` in `r.values` (`false` in a list), whatever the status is. The log doesn't show them either. Other fields can be read with `json` as usual. This guards against tokens in the log, on a page or in a script you share. It doesn't stop a script that asks for the tokens without `save`, so don't run scripts you don't trust.
- **Only existing keys** get a new value, and only from their own host. A script can't add a key or give it another host.
- **Checked before sending:** the keys, the memory and the space in the file system. If something is missing, `r.status` is `0`, and the old refresh token still works.
- **If the flash refuses the new tokens,** `r.saved` is `false` and `r.err` says `save: the file system refused, the new keys are only in RAM`. Requests already use the new tokens, and the gateway tries to write them again when a key is needed (at most once a minute) and before a planned restart. Don't ask for new tokens because of this error.
- The tokens are stored before the callback runs, also when the script is reloaded in the meantime.
- **What can still go wrong:** if the connection breaks after the server has replaced the token but before the answer arrives, nobody has the new one. If the old one is then refused, authorise again and store the new refresh token on the `Lua` tab. The same goes for a partition backup: it has the refresh token of that day.
- One script on one gateway should renew a token. Two would take it from each other.
- `save` needs an `https://` URL, always checks the certificate and doesn't follow redirects.

## Stored values

```lua
z2s.storage.get(key [, default]) -> value
z2s.storage.set(key, value) -> true | false, error
z2s.storage.save() -> true
```

Variables of a script are lost with every reload and restart. Values in `z2s.storage` stay. S3 only, from firmware 1.9.75.

```lua
local limit = z2s.storage.get("limit", 20)      -- 20 when nothing is stored yet

-- the highest temperature of today, also after a restart
z2s.on(12, "change", function()
  local t = z2s.get(12)
  local day = z2s.time("day")
  if not t or not day then return end
  local max = z2s.storage.get("max", {})
  if max.day ~= day or t > max.t then
    z2s.storage.set("max", {day = day, t = t})
  end
end)
```

- `key` is a text of 1–32 bytes.
- `value` is a number, a text, `true`, `false` or a table. `nil` deletes the key.
- **Tables** follow the rules of [JSON](#json): a list `{1, 2, 3}` or named fields `{a = 1}`, not both in one table. `get()` returns a copy. After you change it, store it again with `set()`.
- **When it is written:** `set()` changes the value at once, but the gateway writes to its flash 10 seconds after the last change, or after 1 minute if the values keep changing. It writes at most once a minute. Storing the same value again costs nothing. This way the flash lasts, also for a script that changes a value every second.
- **What can get lost:** nothing with a reload, `Stop VM`, a restart from the GUI or the app, or a firmware update. A power cut or a crash can lose about the last minute. `z2s.storage.save()` shortens that for an important value: the gateway then writes as soon as the handler ends, but not more often than every 10 seconds.
- **Limits:** 64 keys and 8 KB per script, keys included. When it is full, `set()` returns `false` and an error text, and the old value stays.
- **Every script has its own values.** Another script can't read them, also when both run together, and a copy of a script starts without them. Saving or renaming the script keeps them, deleting it deletes them.
- The `Lua` tab shows how much a script has stored. `Clear data` deletes it. A running script still has its variables, so click `Restart` to start it without the old values.
- The values are not encrypted, so don't store passwords in them. For keys and tokens use [this](#keys-and-tokens-outside-the-script).

On a C6 `z2s.storage` and `z2s.json` are `nil`. A script for both can check with `if z2s.storage then`.

## Script settings

```lua
z2s.settings({ {id = ..., type = ..., label = ..., ...}, ... }) -> table with the values
z2s.on_setting(function(id, value) ... end)
```

A script can have a form in the `Lua` tab. Whoever uses it picks the channels and temperatures there and doesn't edit the code. On an S3 from firmware 1.9.100, on a C6 from 1.9.101 with [some differences](#script-settings-on-a-c6).

```lua
local set = z2s.settings({
  {id = "relay",       type = "channel",  label = "Holiday mode relay", kind = "relay"},
  {id = "thermostats", type = "channels", label = "Thermostats", kind = "thermostat"},
  {id = "temp",        type = "number",   label = "Temperature (°C)", min = 5, max = 30, step = 0.5, default = 16, tft = true},
  {id = "from",        type = "time",     label = "Start at", default = "22:00"},
  {id = "keep",        type = "switch",   label = "Undo manual changes", default = true},
})

z2s.on(set.relay, "on", function()
  for _, ch in ipairs(set.thermostats) do
    z2s.action(ch, "manual")
    z2s.set_setpoint(ch, set.temp)
  end
end)
```

Save the script in the library, click `Settings` next to it, fill in the form and click `Save settings`. Then click `Run`.

| Type | In the form | Value in the script | Empty field without a `default` |
| --- | --- | --- | --- |
| `"channel"` | One channel from a list | channel number | The script doesn't start |
| `"channels"` | Several channels to tick, up to 64 | list of channel numbers | The script doesn't start |
| `"number"` | A number | number | The script doesn't start |
| `"time"` | A time of day | text `"HH:MM"`, as for `z2s.at` | The script doesn't start |
| `"switch"` | A tick box | `true` or `false` | `false` |
| `"text"` | A line of text, up to 128 bytes | text | `""` |

Every field needs an `id` (1 to 24 letters, digits or `_`, not starting with a digit) and a `type`. The rest is optional:

- `label`: the text in the form. Without it the form shows the `id`.
- `default`: the value until the user saves another one.
- `min`, `max`, `step`: for numbers.
- `kind`: shows only some channels, one name or a list such as `{"light", "dimmer"}`. The names are `relay`, `light`, `valve`, `sensor`, `thermometer`, `humidity`, `pressure`, `measurement`, `dimmer`, `rgb`, `shutter`, `thermostat` and `energy`. It only filters the list of the form.
- `optional = true`: the field may stay empty. The value is then `nil`, or an empty list for `"channels"`.
- `tft = true`: the field is also on the [TFT display](lua.md#settings-on-the-tft-display), for the types `number`, `switch` and `time`. Other types are only in the web form.

**Rules:**

- **Write plain values in the list**: texts, numbers, `true`, `false` and lists. The form is made from the saved text of the script, without running it, so variables and calculations don't work there. The form then shows the line with the mistake.
- Call `z2s.settings` once, near the top of the script, with 1 to 32 fields.
- **If something required is missing**, the script stops and the list shows what to set, for example `click Settings and set: Holiday mode relay`.
- **The values are kept apart from the code.** Paste a newer version of the script over the old one and they stay. A new field starts with its `default`. A value that no longer fits, for example above a new `max`, is replaced by the `default`, with a line in the console.
- Each script has its own values, also when several run together. A copy of a script takes its values along. Deleting the script deletes them.
- The values are not encrypted. For keys and tokens use [this](#keys-and-tokens-outside-the-script).
- Only a script in the library has a form.

**Changes while the script runs.** Without `z2s.on_setting`, `Save settings` starts the script again, and with it all scripts merged with it. With `z2s.on_setting` the script goes on: the table from `z2s.settings` gets all new values first, and then the function runs once for each one that changed.

```lua
z2s.on_setting(function(id, value)
  if id == "temp" and z2s.get(set.relay) then
    for _, ch in ipairs(set.thermostats) do z2s.set_setpoint(ch, value) end
  end
end)
```

Rules made with `z2s.on(set.relay, ...)` or `z2s.at(set.from, ...)` keep the channel or time they started with. If your script has such rules for a field, leave `z2s.on_setting` out. If you have changed the script in the library since it started, `Save settings` starts the new version.

### Script settings on a C6

From firmware 1.9.101 the same script works on a C6. To save memory, the browser writes the values into the script's text: the field list becomes a comment, and a plain table with the values follows it.

```lua
local set = --[==[z2s.settings({ ...your fields... })]==]{["relay"]=50, ["temp"]=18.5}
```

The line numbers stay the same, and the form still reads the fields and the values from this text. What is different from an S3:

- **Save the form once before the first `Run`**, also when every field has a `default`. Until then the script stops with `click Settings, fill in the form and save it`.
- **`Save settings` always starts a running script again**, with all scripts merged with it. `z2s.on_setting` may be in the script, but its function never runs. Saving the settings of a script that isn't running also starts the running ones again, as saving its text does.
- **The values are part of the script.** If you paste a newer version over it, fill in the form again.
- The field list counts towards the 12 KB a script may have, but doesn't use Lua memory once the form was saved.
- The field list can't contain `]==]`.
- To move a script to an S3, take its original text, not the one with saved values: the form of an S3 can't read those.
- A script that was saved with firmware older than 1.9.101 gets the `Settings` button when you save it again.

## JSON

```lua
z2s.json.decode(text) -> value | nil, error
z2s.json.encode(value) -> text | nil, error
z2s.json.array([table]) -> table
z2s.json.null
```

Turns JSON text into Lua values and back. S3 only, from firmware 1.9.75.

```lua
z2s.http("http://192.168.1.50/rpc/Shelly.GetStatus", function(r)
  local t, err = z2s.json.decode(r.body)
  if not t then print(r.err or err) return end
  print(t["switch:0"].output, t["switch:0"].apower)
end)

local body = z2s.json.encode({cmd = "on", channels = {5, 6}})   -- {"cmd":"on","channels":[5,6]}
```

| Case | What happens |
| --- | --- |
| `null` in an object | The field is missing, so it reads as `nil`. |
| `null` in a list | `z2s.json.null`, so that the positions stay right. Compare with `v == z2s.json.null`: in an `if` it counts as true. |
| Table with the keys 1, 2, 3… | A list: `[...]` |
| Table with text keys | An object: `{...}`. The order of the fields is not fixed. |
| Empty table | `{}`. For `[]` use `z2s.json.array()`. A list from `decode()` stays a list, also when it is empty. |
| List with gaps, or list items and named fields in one table | Error. If the keys are channel numbers, use texts: `t[tostring(ch)]`. |
| Function, table inside itself, infinite number | Error |

- Tables can be nested up to 16 levels.
- Numbers are 32-bit, as everywhere in the gateway's Lua: decimals keep about 7 digits. A whole number above 2147483647, for example a time in milliseconds, becomes a decimal and loses its last digits.
- `encode()` gives up to 64 KB of text. `decode()` needs the whole text, so for a big answer from the internet the `json` paths of [`z2s.http`](#http-requests) are better: they use less memory and time.
- `decode(nil)` returns `nil, "json: no text"`, so you can give it the `r.body` of a request that failed.

## Messages between gateways

Scripts on two or more Z2S gateways in the same local network can send each other values. The messages go directly from gateway to gateway, without the Supla server or the internet. Every gateway needs firmware 1.9.52 or newer.

**Set it up once:** on the `Gateway` tab of every gateway (the `Lua` tab in firmware 1.9.52), enter the same key in the `Gateway Link` panel (12–63 characters) and click `Save key`. It works at once. Give each gateway its own name too (`Gateway` tab, mDNS name), so you can use names instead of addresses.

```lua
z2s.send(to, name, value [, callback]) -> true | nil, error
z2s.on_message([name,] function(from, name, value, ip) ... end) -> true | false, error
```

- `to` is the other gateway's IP address or mDNS name (`"upstairs"` or `"upstairs.local"`).
- `name` is any name you choose for the message, 1–31 bytes.
- `value` is a number, a text (up to 128 bytes), `true`, `false` or `nil`.
- `callback(ok, err)` tells whether the message was delivered. `ok` means the other script's queue has it.
- `z2s.on_message(fn)` gets every message, `z2s.on_message("light", fn)` only those called `light`. A handler with a name goes before the one without. Setting a handler again replaces it, `nil` removes it.
- `from` is the name of the sending gateway and `ip` its address. To answer, use `z2s.send(ip, ...)`.

A light sensor on one gateway that moves roller shutters on another:

```lua
-- gateway with the sensor (channel 12)
z2s.on(12, "change", function()
  local lux = z2s.get(12)
  if lux then z2s.send("upstairs", "light", lux) end
end)
```

```lua
-- gateway "upstairs" with the roller shutters (channels 5 and 6)
local shaded = false
z2s.on_message("light", function(from, name, lux)
  if type(lux) ~= "number" then return end
  local want = shaded
  if lux > 30000 then want = true elseif lux < 15000 then want = false end
  if want ~= shaded then
    shaded = want
    z2s.set_position(5, want and 70 or 0)
    z2s.set_position(6, want and 70 or 0)
  end
end)
```

Good to know:

- A message that gets no answer is sent again, 5 times in about 5 seconds. Then the callback gets `false` and `"no answer"`: the other gateway is off or has another key. `"no script receives messages there"` means that its script has no `z2s.on_message()` or isn't running, or that Lua is switched off there.
- Messages are not kept for later. If a value matters, send it again now and then, for example every minute.
- Up to 8 messages can wait for an answer. Beyond that `z2s.send()` returns `nil, "busy"`. Without a key it returns `nil, "no link key"`.
- Messages to the same address arrive in the order you sent them, and normally only once. After a restart of the receiving gateway one can come twice, so send states (`"light", 21000`) rather than steps (`"add", 1`).
- Messages are **signed, not encrypted**: without the key nobody can send or repeat one, but someone in your network can read them. Don't send passwords. Use a long, random key; the web GUI never shows a saved key again.
- The gateways must be in the same network and able to reach each other on UDP port 1235. Guest networks and "client isolation" in the router block that. mDNS names don't work between separate networks (VLANs), IP addresses can.
- Don't answer every message with a message that is answered again: two scripts can keep each other busy forever.

### Fast messages

```lua
z2s.send_fast(to, name, value) -> true | nil, error
```

From 1.9.85, on both gateways. For values that change many times a second and where only the newest one matters: a position in a game for two players, a knob that is being turned. `to`, `name` and `value` are the same as for `z2s.send()`, and the other script gets the message with the same `z2s.on_message()`.

| | `z2s.send()` | `z2s.send_fast()` |
| --- | --- | --- |
| Lost message | Sent again for about 5 seconds | Stays lost, the next one replaces it |
| Several waiting | All arrive, in order | Only the newest of each `name` arrives, older ones are dropped |
| Result | `callback(ok, err)` | None: `true` only means that it will be sent |

```lua
-- 10 times a second: position and direction in 6 bytes
z2s.send_fast("upstairs", "ship", string.pack("<HHh", x, y, angle))
```

```lua
z2s.on_message("ship", function(from, name, data, ip)
  local x, y, angle = string.unpack("<HHh", data)
end)
```

- **Send the whole state every time**, not only what changed: any message can get lost. The first one after a start is lost more often, because the two gateways have to agree on a session first.
- For anything that must arrive, such as switching a light, use `z2s.send()`.
- Use at most 4 different names at a time, otherwise it returns `nil, "busy"`. Up to 20 messages a second is a sensible limit (`z2s.after()` waits at least 50 ms).
- An answer to the `ip` of a received message is better than a name, which has to be looked up again now and then.
- `nil, "gateway name not found"` comes for 5 seconds after a failed lookup. Nothing tells you that a gateway with an IP address is off: let the other script send something back, and look at when it last came.
- On an S3 the Wi-Fi power saving is off while fast messages are used, and for 10 seconds after. It would delay them by 100 ms and more. The gateway needs a little more power meanwhile. A C6 without an S3 keeps the power saving, because its Wi-Fi shares the radio with the devices, so messages to it take longer.

## Setting values

| Function | What it does |
| --- | --- |
| `z2s.set_brightness(ch, pct)` | Sets the brightness or PWM level, 0–100 %, of a dimmer, an RGBCCT light or a [Local PWM](local-channels.md#local-pwm) |
| `z2s.set_position(ch, pct)` | Moves a roller shutter to a position, 0–100 % (100 = closed) |
| `z2s.set_setpoint(ch, heat_c [, cool_c [, keep_off]])` | Sets a thermostat's setpoint in °C. From 1.9.61 also the setpoint of a Calculated GPM with a PI or PID controller: `z2s.set_setpoint(ch, 21.5)` |
| `z2s.set_manual(ch [, minutes])` | From 1.9.61: a [Calculated GPM controller](local-channels.md#taking-over-by-hand-manual) lets go of its output for so many minutes (120 by default, 0 = no limit). `z2s.action(ch, "on")` gives control back at once, `z2s.action(ch, "off")` switches the controller and its output off. |
| `z2s.set_temperature(ch, temp_c)` | Sets the temperature, °C, of a virtual thermhygrometer without a source |
| `z2s.set_value(ch, value)` | Sets the value of a [Local virtual GPM](local-channels.md); `nil` clears it (no value) |
| `z2s.set_humidity(ch, pct)` | Sets the humidity, 0–100 %, of a virtual thermhygrometer without a source; `nil` = not available |

From 1.9.72, brightness, position and setpoint can also be set on a [remote SUPLA channel](suplan.md#switch-a-channel-of-another-device) with the source `LAN: read and control`.

`z2s.set_setpoint()` works like changing the temperature in the Supla app:

- **Weekly schedule:** the new temperature overrides the current program until the next one starts. If the thermostat is set to switch to manual on a temperature change, it switches to manual instead.
- **Manual mode:** the setpoint changes and the mode stays.
- **Off (no schedule):** the thermostat switches on in its last manual mode. With `keep_off = true`, a thermostat that is off (by hand, or by an OFF program of its schedule) is left alone and nothing is stored.
- `heat_c` may be `nil` to change only the cooling setpoint: `z2s.set_setpoint(ch, nil, 24)`. Temperatures must be between -100 and 100, and the thermostat clamps them to its own range.
- It does nothing when the channel follows a master thermostat.
- Until 1.9.9 this function was called `z2s.set_temperature()`. Old scripts keep working: `z2s.set_temperature()` on a thermostat still sets the setpoint, and the gateway log shows once that it is deprecated. Use `z2s.set_setpoint()` in new scripts.

`z2s.set_value()` lets a script publish a value it has computed, for example pressure reduced to sea level or a running average:

- It works only on a `Local virtual GPM` channel (`Add virtual GPM`). Zigbee and calculated GPMs are left alone, because their own readings would replace the value. The gateway log shows `set_value ignored` then.
- The value is sent as it is. Set the unit and the number of decimal places in the channel's settings in Supla Cloud.
- The value is kept as a `float`, about 7 significant digits. Numbers above 1e9 (or below -1e9), `inf` and `nan` are refused with an error.
- The value is kept over a planned restart, like other virtual GPM values. It was added after 1.9.9.

```lua
z2s.set_value(12, 1013.2)   -- channel 12 shows 1013.2
z2s.set_value(12, nil)      -- no value
```

A **virtual thermhygrometer without a source** shows values set by a script as temperature and humidity in Supla:

- Add it with `Add virtual thermhygrometer`. A new one has no source (`PARAM(3)` = `255`). A channel added with older firmware shows `0` there: set it to `255`, or to any channel that is not a temperature and humidity channel. With a source it copies that channel, and `z2s.set_temperature()` and `z2s.set_humidity()` leave it alone (`ignored` in the gateway log).
- `z2s.set_temperature(ch, temp_c)` sets the temperature (-100 to 100 °C, 0.01 °C steps).
- `z2s.set_humidity(ch, pct)` sets the humidity. `nil` shows no humidity, which suits a channel used only as a thermometer.
- The new value is sent at once, and it is kept over a planned restart. Added after 1.9.9.

```lua
z2s.set_temperature(30, 21.5)   -- channel 30: 21.5 °C
z2s.set_humidity(30, 48)        --             48 %
```

## Lights

| Function | What it does |
| --- | --- |
| `z2s.set_rgb(ch, r, g, b [, pct])` | Sets the colour (0–255 each) and, optionally, the colour brightness (1–100 %). Without `pct`: a colour part that is on keeps its brightness, one that is off turns on at its last brightness. Turns white off if it was on. |
| `z2s.set_color_brightness(ch, pct)` | Colour brightness 0–100 %; `0` turns the colour part off. Turning it on uses the last colour. |
| `z2s.set_cct(ch, pct)` | Colour temperature 0–100 (0 = warmest, 100 = coolest), like *Set colour temperature*: applied at once when white is on, otherwise stored for the next time white is turned on. Follows the channel's *Invert colour temperature* option. |

They work on Zigbee lights (RGB, RGBCCT; `set_cct` also on dimmer channels with colour temperature) and, from 1.9.72, on lights of other devices over SupLAN. `z2s.set_brightness()` sets the white part.

```lua
z2s.set_rgb(5, 255, 80, 0)         -- orange, brightness unchanged
z2s.set_rgb(5, 0, 0, 255, 20)      -- dim blue
z2s.set_cct(7, 0)                  -- warmest white
if z2s.get(5, "mode") == 2 then z2s.action(5, "switch_white_rgb") end
```

## Logic gate pins

- `z2s.get_pin(ch, pin)` returns the state of input `pin` (0–31) of logic gate `ch`, or `nil` when the pin isn't used.
- `z2s.set_pin(ch, pin [, state])` sets it. `state` can be:
    - `true`, `1`, `"set"` or `"on"`;
    - `false`, `0`, `"clear"` or `"off"`;
    - `"toggle"`, which is also the default.

## Time and sun

`z2s.time()` returns the gateway's local time as a table, or `nil` before the clock is synchronised:

```lua
{ hour, minute, second, weekday, day, month, year, unix }   -- weekday: 1 = Monday … 7 = Sunday
```

Every field is local time except `unix`, which is the real Unix time (UTC, seconds since 1970), so it can be compared directly with timestamps from web APIs, in summer and in winter. The gateway works it out from the time zone of your Supla account.

!!! note "Changed in 1.9.39"
    Up to 1.9.38 `unix` was shifted by the UTC offset (+3600 s in Poland in winter, +7200 s in summer). Remove any correction for this from your scripts.

`z2s.time("hour")` (or any other field name) returns just that number. It's cheaper than building the table, which matters for code that runs every few seconds.

`z2s.sun()` returns today's sun times, or `nil` without a location or synchronised clock:

| Field | Value |
| --- | --- |
| `sunrise` (or `rise`), `sunset` (or `set`) | Minutes after midnight, 0–1439 |
| `rise_str`, `set_str` | `"HH:MM"` |
| `is_day` | `true` between sunrise and sunset |

`z2s.sun("is_day")` (or any other field) returns a single value. On days without sunrise or sunset, only `is_day` is set.

`z2s.set_location(lat, lon [, tz_h [, eu_dst]])` uses another location for this script only; the gateway's setting doesn't change. `z2s.set_location()` without arguments goes back to the gateway's location.

- With only `lat` and `lon`, the time zone is 1 with EU summer time.
- If you give `tz_h`, also give `eu_dst` as **`true` or `false`**. Without it, summer time is off.
- Don't write `1` or `0` for `eu_dst`: in Lua, `0` counts as true.

`z2s.location()` returns the location this script uses: `lat, lon, tz_h, eu_dst` (degrees, standard UTC offset in hours, EU summer time on/off), or `nil` when no location is set. That's the `z2s.set_location()` override if the script set one, else the gateway's location (Gateway tab). `z2s.location("gateway")` always returns the gateway's.

```lua
local lat, lon = z2s.location()
if lat then
  local url = string.format(
    "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f&current=temperature_2m",
    lat, lon)
end
```

## Timers

| Function | Returns |
| --- | --- |
| `z2s.uptime_s()` | Seconds since the gateway started |
| `z2s.tick_ms()` | A millisecond counter. It wraps around, so only use it with `z2s.elapsed_ms()`. |
| `z2s.elapsed_ms(ref)` | Milliseconds since `ref` (a value of `z2s.tick_ms()`), correct across wrap-around |
| `z2s.after(ms, fn)` | Runs `fn()` once, after `ms` milliseconds. Returns the id of the timer, or `nil, "too many timers"`. From 1.9.58. |
| `z2s.cancel(id)` | Stops a timer. `true`, or `false` when it has already run; `nil` as the id does no harm. |

```lua
local off
z2s.on(5, "on", function()                 -- motion: light on, off after 90 s without motion
  z2s.action(6, "on")
  z2s.cancel(off)
  off = z2s.after(90000, function() z2s.action(6, "off") end)
end)
```

- Up to 32 timers can wait (12 on a C6; 16 and 8 before firmware 1.9.91), of all running scripts together, each from 50 ms to 24 hours. They end when the script is stopped or reloaded.
- `fn` has the limits of an event handler. It runs between two events, so it can be some milliseconds late.
- For something that repeats, use the `tick` events or start the timer again inside `fn`.

## Gateway state

```lua
z2s.status([field]) -> table | value
```

| Field | Value |
| --- | --- |
| `supla` | Supla status code (17 = registered and ready) |
| `ready` | `true` when registered with the Supla server |
| `network` | `true` when the gateway is on the Wi-Fi and has an address |
| `http` | `z2s.http()` requests queued, running or waiting for their callback |
| `http_free` | How many more requests fit |
| `zigbee` | `true` when the Zigbee stack is running |
| `pairing` | `true` while Zigbee pairing is open |
| `time` | `true` when the clock is synchronised |
| `uptime` | Seconds since the gateway started |
| `heap` | Free internal RAM, bytes |
| `block` | Largest free internal RAM block, bytes |
| `max_instr` | Most Lua instructions one event has used since the script started (from 1.9.58) |
| `max_ms` | Longest time an event has taken, in milliseconds (from 1.9.58) |

```lua
z2s.on(z2s.GATEWAY, "script_started", function()
  local st = z2s.status()
  if not st.ready then print("Supla not connected yet") end
end)
```

## User events

```lua
z2s.emit(n) -> bool
```

Raises user event `n` (1–8) on the gateway channel. Both sides see it:

- Lua: `z2s.on(z2s.GATEWAY, "user1", fn)` … `"user8"`.
- Local actions: source `GATEWAY EVENTS`, event `ON USER EVENT 1` … `8`.

A local action raises one with the action **RAISE USER EVENT** on the gateway channel, with subaction 0–7 for events 1–8. In Lua that is the same as `z2s.emit(n)` or `z2s.action(z2s.GATEWAY, 0x5C00 + n - 1)`.

So a local action can call a Lua handler (for example a Zigbee button rule that raises `user1`), and a script can start a local action (for example a Pushover message bound to `ON USER EVENT 2`). Local actions that raise each other in a loop stop after 4 levels. A Lua handler that emits the event it handles runs again and again, so don't do that.

## Sharing values between scripts

From firmware 1.9.91, for [several scripts that run together](lua.md#running-several-scripts-together). Every script has its own global variables. To show one to the others, write it with `_G.`:

```lua
-- script "Holidays"
_G.holiday = true

-- any other script, in a handler
if holiday then return end
```

- The others read it by its name. If a script gives the same name a value of its own (`holiday = false`), it sees that one.
- Functions can be shared the same way: `_G.is_night = function() ... end`.
- At the start the scripts run one after another, in the order you merged them. Read a shared value in a handler, for example `"script_started"`, not at the top of the script, or write `holiday or false`.
- To tell the others that something changed, use a [user event](#user-events).

These belong to all scripts together: `z2s.set_location()` (the last call counts), and the `z2s.on_message()` handler of a name, so give messages of different scripts different names.

## Low-level events

`z2s.watch(ch [, evt])` subscribes to an event without a callback of its own. Events then go to a global function `on_event(ch, evt)`, if the script defines one (each running script its own), as well as to `z2s.on()` rules. You rarely need this; `z2s.on()` is simpler.
