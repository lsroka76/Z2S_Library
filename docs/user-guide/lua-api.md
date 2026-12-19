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
| [`z2s.set_temperature(ch, temp_c)`](#setting-values) | `true` if queued |
| [`z2s.set_value(ch, value)`](#setting-values) | `true` if queued |
| [`z2s.set_humidity(ch, pct)`](#setting-values) | `true` if queued |
| [`z2s.get_pin(ch, pin)`, `z2s.set_pin(ch, pin [, state])`](#logic-gate-pins) | `boolean`/`nil`; `true` if queued |
| [`z2s.watch(ch [, evt])`](#low-level-events) | `true` if subscribed |
| [`z2s.time([field])`](#time-and-sun) | table, integer or `nil` |
| [`z2s.sun([field])`](#time-and-sun) | table, value or `nil` |
| [`z2s.set_location(lat, lon [, tz_h [, eu_dst]])`](#time-and-sun) | `true` if valid |
| [`z2s.uptime_s()`, `z2s.tick_ms()`, `z2s.elapsed_ms(ref)`](#timers) | integer |
| [`z2s.status([field])`](#gateway-state) | table or value |
| [`z2s.emit(n)`](#user-events) | `true` if queued |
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
| Gateway, state (`z2s.GATEWAY`) | `"script_started"`, `"supla_ready"`, `"supla_lost"`, `"zigbee_started"`, `"pairing_on"`, `"pairing_off"`, `"gui_started"` |
| Gateway button (`z2s.GATEWAY`) | `"click2"`, `"click3"`, `"click4"`: clicks of the gateway's own button |
| User events (`z2s.GATEWAY`) | `"user1"` … `"user8"`, see [User events](#user-events) |

Notes:

- Binary sensors (motion, door, flood) send `"on"` and `"off"` along with `"change"`.
- Subscribing to a `tick*` event starts the gateway's cyclic timer if it isn't running. That timer is shared with local actions.
- `"tick1"` runs your handler every second, so keep it short. On the C6 the garbage collector also runs more often.
- `"script_started"` is the first event after every start or reload of the script. It needs no subscription to arrive at `on_event()`, and `z2s.on(z2s.GATEWAY, "script_started", fn)` works as usual.
- `"supla_ready"` comes after every registration with the Supla server, so also after a reconnect. `"supla_lost"` comes when a registered gateway loses the server (network or server down), but not on a planned restart.
- `"zigbee_started"` and `"supla_ready"` often come before the script has started. Read [`z2s.status()`](#gateway-state) in `"script_started"` to learn the state at start, and use the events for later changes.
- On the gateway's button, 1 click opens or closes Zigbee pairing, 5 clicks start the web GUI and 10 clicks enter config mode, so only 2, 3 and 4 clicks are free.
- Clock and sun events need a synchronised clock (and, for sun events, a location). A sun event that already passed when the gateway started is not sent that day.
- Z2S's own numeric event IDs can be used too: `0x4000`–`0xFFFF`, except `0x6000`–`0x6063`. A callback receives an event by its name when it has one, otherwise as a number.

## Reading channels

```lua
z2s.get(ch [, field [, phase]])
```

Reads a channel's current state. It returns `nil` when the channel doesn't exist or has no valid reading yet.

| Channel | Default value | Other fields |
| --- | --- | --- |
| Any channel | (below) | `"online"` (boolean), `"battery"` (0–100 %), `"rssi"` (dBm, Zigbee devices) |
| Relay, virtual relay, binary sensor | `true` / `false` | |
| Roller shutter | Position 0–100 (0 = open, 100 = closed) | |
| Valve | `true` = open | `"closed"`: `true` = closed |
| Thermometer | Temperature, °C | |
| Temperature and humidity | Temperature, °C | `"humidity"` (or `"humi"`), % |
| Pressure | Pressure | |
| General-purpose measurement or meter (incl. Calculated GPM) | Value | |
| Dimmer, Local PWM | Brightness 0–100 | `"cct"`: colour temperature (dimmers) |
| RGB | Colour brightness | `"r"`, `"g"`, `"b"`, `"hue"` (0–359), `"sat"` (0–100), `"mode"` |
| Dimmer + RGB (RGBCCT) | Brightness | `"color"`, `"cct"`, `"r"`, `"g"`, `"b"`, `"hue"` (0–359), `"sat"` (0–100), `"mode"` |
| Thermostat | Heating setpoint, °C | `"cool"`: cooling setpoint; `"mode"`: mode number |
| Electricity meter | Power, W | `"voltage"` (V), `"current"` (A), `"freq"` (Hz), `"energy"` or `"fwd_energy"` (kWh), `"rvr_energy"` (kWh, returned) |
| Logic gate | Output, boolean | `"mask"` or `"value"`: input bits; `"pins"`: number of inputs |

`"mode"` of a light: `0` = off, `1` = white on, `2` = colour on (white and colour are never on together).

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

## Setting values

| Function | What it does |
| --- | --- |
| `z2s.set_brightness(ch, pct)` | Sets the brightness or PWM level, 0–100 %, of a dimmer, an RGBCCT light or a [Local PWM](local-channels.md#local-pwm) |
| `z2s.set_position(ch, pct)` | Moves a roller shutter to a position, 0–100 % (100 = closed) |
| `z2s.set_setpoint(ch, heat_c [, cool_c [, keep_off]])` | Sets a thermostat's setpoint in °C |
| `z2s.set_temperature(ch, temp_c)` | Sets the temperature, °C, of a virtual thermhygrometer without a source |
| `z2s.set_value(ch, value)` | Sets the value of a [Local virtual GPM](local-channels.md); `nil` clears it (no value) |
| `z2s.set_humidity(ch, pct)` | Sets the humidity, 0–100 %, of a virtual thermhygrometer without a source; `nil` = not available |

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

They work on Zigbee lights only (RGB, RGBCCT; `set_cct` also on dimmer channels with colour temperature). `z2s.set_brightness()` sets the white part.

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

## Timers

| Function | Returns |
| --- | --- |
| `z2s.uptime_s()` | Seconds since the gateway started |
| `z2s.tick_ms()` | A millisecond counter. It wraps around, so only use it with `z2s.elapsed_ms()`. |
| `z2s.elapsed_ms(ref)` | Milliseconds since `ref` (a value of `z2s.tick_ms()`), correct across wrap-around |

## Gateway state

```lua
z2s.status([field]) -> table | value
```

| Field | Value |
| --- | --- |
| `supla` | Supla status code (17 = registered and ready) |
| `ready` | `true` when registered with the Supla server |
| `zigbee` | `true` when the Zigbee stack is running |
| `pairing` | `true` while Zigbee pairing is open |
| `time` | `true` when the clock is synchronised |
| `uptime` | Seconds since the gateway started |
| `heap` | Free internal RAM, bytes |
| `block` | Largest free internal RAM block, bytes |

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

## Low-level events

`z2s.watch(ch [, evt])` subscribes to an event without a callback of its own. Events then go to a global function `on_event(ch, evt)`, if the script defines one, as well as to `z2s.on()` rules. You rarely need this; `z2s.on()` is simpler.
