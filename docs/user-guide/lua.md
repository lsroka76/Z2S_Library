# Lua scripts

On an **S3 host**, the gateway runs a built-in **Lua 5.5** engine. One script can hold many automations: schedules tied to the clock or to sunrise and sunset, rules that combine several sensors, delays, scenes and notifications. Everything runs on the gateway itself, without Supla Cloud or any other server.

Lua is not available on a C6 standalone gateway: the engine needs the S3's PSRAM and its second CPU core, so it isn't even compiled into C6 firmware. The clock and sun events described below (`ON SUNRISE`, `ON SUNSET`, `ON MIDNIGHT`, `ON EVERY HOUR`, `ON EVERY MINUTE`) still work on every gateway, in [local actions](local-actions.md) with the `GATEWAY EVENTS` channel as the source.

**On these pages:**

- here: setup, the `Lua` tab, limits and safety;
- [Schedules and events](lua-scheduling.md): `z2s.on()`, `z2s.window()` and `z2s.at()`, which cover most automations in a line or two;
- [API reference](lua-api.md): every `z2s.*` function, event and action;
- [Examples](lua-examples.md): ready-to-adapt scripts;
- [Writing scripts with an AI assistant](lua-ai-assistant.md): a prompt that teaches a chatbot the rules of this engine.

## Set your location first

Sunrise and sunset need the gateway's location. Local actions and Lua share this setting.

1. On the `Gateway` tab, find `Solar location: Lat,Lon,TzH,EuDst` under `Gateway settings`.
2. Enter latitude, longitude, your standard (winter) time zone in hours, and `1` if your country follows EU summer time (`0` if not), separated by commas, then click `Save`. For example `52.23,21.01,1,1` for Warsaw or `52.41,16.93,1,1` for Poznań.
    - If you paste only the coordinates, for example `52.4064, 16.9252` from Google Maps, the gateway assumes time zone `1` with EU summer time.
    - If you enter three values, summer time is **off**. Add the fourth value `1` to turn it on.
    - Saving an empty field turns the sun calculations off.
3. Once the gateway's clock is synchronised with Supla, the status panel at the top of the `Gateway` tab shows today's times, for example `Local time: 09:12 [01.12.2026] | Sunrise: 07:32 | Sunset: 15:44`.

Clock and sun events start by themselves once the clock is synchronised; you don't need a `START TIMER` action for them.

## The Lua tab

| Panel | What's there |
| --- | --- |
| `Safe Mode Status` | Whether the crash guard has blocked the script, the crash count, and `Clear Safe Mode & Reload` (active only in safe mode) |
| `Lua VM Telemetry` | Engine state (`NO SCRIPT`, `RUNNING`, `STOPPED`, `ERROR`, `SAFE MODE`), autostart, script size, memory used, peak and largest free block, events processed and dropped, watchdog trips, and the last error |
| `Lua Script Editor` | The editor and its buttons (below) |
| `Lua Console Output` | Output of `print()` and error messages, the last 1 KB; `Clear Console` empties it |

The editor's buttons:

- `Save & Reload`: checks the syntax, saves the script and starts it in a fresh engine. A syntax error is shown with its line number, and then nothing is saved and the running script keeps running. An empty editor isn't accepted; use `Delete Script` to remove a script.
- `Load`: loads the saved script into the editor. Clicking into an empty editor does the same.
- `Reload from Flash`: restarts the saved script.
- `Stop VM`: stops the script and removes its event subscriptions. The script stays saved.
- `Autostart on Boot`: whether the script starts when the gateway starts. It's on by default and independent of the other buttons: turning it off doesn't stop a running script, but after the next restart the engine stays `STOPPED`.
- `Delete Script`: click it, then click `Confirm Delete?` within 5 seconds. This deletes the script and its backup and stops the engine.

!!! tip "Testing a new script"
    Turn `Autostart on Boot` off while you test. If the script misbehaves, `Stop VM` or a restart gets you out, and the test version won't start again by itself.

## How the engine keeps the gateway safe

- **One script.** The gateway keeps a single script (`lua_script_v1.z2s` in its file system, with a checksum and a `.bak` copy). Put all your automations in that one file.
- **Size:** at most **16 KB** (16,384 bytes). The built-in helpers (`z2s.on`, `z2s.window`, `z2s.at`) are stored in the firmware and don't count towards this limit.
- **Own memory:** the engine runs in a separate 128 KB block of PSRAM, with a soft limit of 112 KB. It never takes the internal RAM that Wi-Fi, Supla, Zigbee and TLS need. A script that runs out of memory gets an error; the gateway keeps working.
- **Own task:** scripts run in their own low-priority task on the S3's second core. Together with the time limits below, a script can't hold up the gateway for long.
- **Time limits:**
    - Running the script's top level (on load or reload) may take at most **30 ms or 40,000 Lua instructions**.
    - Each event callback, and the window check after loading, may take at most **20 ms or 25,000 instructions**.
    - When a limit is exceeded, the code is stopped with an error, even inside `pcall()`, so an endless loop can't hang the gateway. `Lua VM Telemetry` counts these as watchdog trips.
- **Crash guard (safe mode):**
    - If the gateway crashes twice while running Lua code, the script is blocked at the next start and the engine shows `SAFE MODE`. Fix the script, then click `Clear Safe Mode & Reload`.
    - The crash count resets after 60 seconds of stable running, and when you unplug the gateway.
- **Sandbox:**
    - Available: the safe basic functions (`print`, `pcall`, `xpcall`, `error`, `assert`, `pairs`, `ipairs`, `next`, `select`, `type`, `tonumber`, `tostring`, `setmetatable`, `getmetatable` and the `raw*` functions) and the `table`, `string` and `math` libraries.
    - Not available: `os`, `io`, `package`, `require`, `debug`, `coroutine`, `utf8`, `load`, `loadfile`, `dofile` and `collectgarbage`.
- **Numbers:** 32-bit integers and 32-bit floats. Integers go up to about 2.1 billion. Floats have about 7 significant digits, which is plenty for temperatures, but don't add up energy in Wh over years in one variable.
- **Nesting:** the engine's internal stack is small. Very deep nesting, such as recursion through `pcall()` or code nested dozens of levels deep, stops with a "C stack overflow" error. Keep recursion shallow.
- **Queues:**
    - at most **32** event subscriptions per script;
    - up to 32 incoming events can wait for the script;
    - up to 32 outgoing commands can wait for the gateway, which carries out up to 16 of them per main-loop pass.

## Rules for writing scripts

- **Commands take effect a moment later.** `z2s.action()`, `z2s.set_pin()`, `z2s.set_brightness()`, `z2s.set_rgb()`, `z2s.set_color_brightness()`, `z2s.set_cct()`, `z2s.set_position()` and `z2s.set_temperature()` are queued and carried out on the gateway's next loop pass. A `z2s.get()` right after them still returns the old state.
- **Nothing may block.** There is no `delay()` or `sleep()`. Delays are built from events: remember a time with `z2s.uptime_s()` or `z2s.tick_ms()`, and check it on `"tick5"` or `"minute"`. See [Examples](lua-examples.md#turn-a-light-off-after-a-delay).
- **Expect `nil`.** A sensor before its first report, an offline device, and `z2s.time()` or `z2s.sun()` before the clock is synchronised all return `nil`.
- **Use Supla channel numbers.** The channel number is the one shown on the `Supla channels` tab (0–254), not the index in double brackets `[[...]]`.
- **Errors stay local.** An error inside a `z2s.on()`, `z2s.window()` or `z2s.at()` callback is printed to the console as `[ERR name] ...` and doesn't stop the other rules. An error at the script's top level stops the whole script (state `ERROR`).
