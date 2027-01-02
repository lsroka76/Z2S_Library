# Lua scripts

The gateway has a built-in **Lua 5.5** engine. One script can hold many automations: schedules tied to the clock or to sunrise and sunset, rules that combine several sensors, delays, scenes and notifications. Everything runs on the gateway itself, without Supla Cloud or any other server.

Lua works on every gateway from version 1.9.0:

- On an **S3 host** it is on by default and uses the S3's PSRAM.
- On a **C6 standalone** gateway (4 MB and 8 MB) it is in the firmware but **off by default**, because the C6 has no PSRAM and every kilobyte of RAM counts. Turn it on with the `Lua scripting` switch (see [Turn Lua on or off](#turn-lua-on-or-off)). Scripts are smaller there; see [Limits on a C6](#limits-on-a-c6).

The clock and sun events described below (`ON SUNRISE`, `ON SUNSET`, `ON MIDNIGHT`, `ON EVERY HOUR`, `ON EVERY MINUTE`) also work without Lua, in [local actions](local-actions.md) with the `GATEWAY EVENTS` channel as the source.

**On these pages:**

- here: setup, the `Lua` tab, limits and safety;
- [Schedules and events](lua-scheduling.md): `z2s.on()`, `z2s.window()` and `z2s.at()`, which cover most automations in a line or two;
- [API reference](lua-api.md): every `z2s.*` function, event and action;
- [Examples](lua-examples.md): ready-to-adapt scripts;
- [Writing scripts with an AI assistant](lua-ai-assistant.md): a prompt that teaches a chatbot the rules of this engine.

## Turn Lua on or off

On the `Gateway` tab, under `Select GUI tabs (requires restart)`, the `Lua scripting` switch turns the Lua engine and the `Lua` tab on or off together. Restart the gateway to apply the change.

- **Off:** the engine doesn't start, the `Lua` tab is gone, and Lua takes no RAM at run time. Your saved script stays in the gateway's file system.
- **On:** the engine starts after the restart, and the `Lua` tab appears. With `Autostart on Boot` on, the saved script starts too.

The default is on for an S3 host and off for a C6. On a C6 that you use without scripts, leave it off: the memory goes to Wi-Fi, Supla, TLS and the web GUI.

## Set your location first

Sunrise and sunset need the gateway's location. Local actions and Lua share this setting.

1. On the `Gateway` tab, find `Solar location` under `Gateway settings`.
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
| `Lua VM Telemetry` | Engine state (`NO SCRIPT`, `RUNNING`, `STOPPED`, `ERROR`, `SAFE MODE`), autostart, script size, memory used, peak and largest free block, events processed and dropped, watchdog trips, the smallest free stack, and the last error |
| `Lua Memory (no PSRAM)` | C6 only: the size of the engine's memory and the low-memory guard; see [Limits on a C6](#limits-on-a-c6) |
| `Lua Scripts` | The saved scripts and the editor; see [The script library](#the-script-library) |
| `Lua Console Output` | Output of `print()` and error messages, the last 1 KB (768 bytes on a C6); `Clear Console` empties it |

### The script library

From version 1.9.64 the gateway keeps many saved scripts. One of them runs, or from 1.9.91 [several together](#running-several-scripts-together). The `Lua Scripts` panel lists them with their size; what runs is marked with its state.

Each script has these buttons:

- `Run`: stops what is running and starts this script alone. On the running script the button says `Restart`.
- `Merge & Run` (from 1.9.91): starts this script next to the running one. You see it while a script is running. On merged scripts the buttons are `Restart all` and `Unmerge & Stop`.
- `Edit`: opens the script in the editor below the list. Clicking into an empty editor opens the running script.
- `Rename`, `Copy`: names have up to 31 bytes; letters such as `ą` or `ż` take 2.
- `Settings` (S3 from 1.9.100, C6 from 1.9.101): opens the form of a script that has [settings](lua-api.md#script-settings): its channels, temperatures, times. `Save settings` starts a running script again with the new values, unless the script can take them over while it runs. You see the button only on scripts with such a form.
- `Clear data` (S3): deletes the values the script stored with [`z2s.storage`](lua-api.md#stored-values). You see it only when there are some.
- `Delete`: deletes the script, with its settings and stored values, after a question. Deleting a running script also stops it; scripts merged with it go on.

Below the editor:

- `Save`: checks the syntax and saves the script in the library. What runs doesn't change: if you save the running script, the gateway goes on with the version it started, and the list says so.
- `Save & Run`: the same, and then starts it in a fresh engine.

A syntax error is shown with its line number, and then nothing is saved. On an S3 the running script keeps running during the check. On a C6 the check needs the engine's memory, so the running script stops for it and then starts again.

**What to expect when you switch scripts:**

- Devices keep the state the last script left them in. Its timers are gone: a light it was going to turn off in 5 minutes stays on.
- Variables are lost, as with every reload. What a script put into [`z2s.storage`](lua-api.md#stored-values) stays (S3).
- The Lua pages of the TFT are cleared. A page the new script doesn't draw stays empty.
- If a script started with `Run` stops with an error at its start, nothing runs. The list shows the error; click `Run` on another script to go back.
- Safe mode ends.

**Limits:** 16 scripts on an S3, 8 on a C6. They share the gateway's file system with its settings and the TFT's pictures. A save is refused when it would leave less than 256 KB free (about 290 KB on an S3 with 8 MB of PSRAM from firmware 1.9.74, 100 KB on a C6). A script of 200 KB or more takes up to four times its size there (library, running copy, the version before the last save, compiled copy), so a board with 8 MB of flash has room for one script that big; a board with 16 MB for several.

**After the update** to 1.9.64 your script is in the library as `My script` and runs as before. Older firmware runs the script that ran last, but doesn't show the others. If you change the script there, the list shows it as `(not in the library)` after the next update; `Add to library` gives it a name. If you start another script first, the gateway adds it by itself.

The other buttons in the panel:

- `Reload from Flash`: restarts the saved script, or all merged ones.
- `Stop VM`: stops all running scripts and removes their event subscriptions. They stay saved.
- `Autostart on Boot`: whether the script that ran last starts when the gateway starts. It's on by default and independent of the other buttons: turning it off doesn't stop a running script, but after the next restart the engine stays `STOPPED`.

!!! tip "Testing a new script"
    Turn `Autostart on Boot` off while you test. If the script misbehaves, `Stop VM` or a restart gets you out, and the test version won't start again by itself.

### Scripts on the TFT display

From firmware 1.9.93, on a gateway with the TFT display. Tap `Lua` at the bottom and then `Scripts`: the library is listed there, 4 scripts per page, with the same buttons as in the web GUI.

- `Merge & Run` starts a script next to the running ones, and `Stop` takes it out again. Use this for a game or a page you want to see for a while: your main script goes on.
- `Run` stops what is running and starts this script alone, so it asks for a second tap.

- The gear (from 1.9.100) opens the [settings](#settings-on-the-tft-display) of a script. You see it only on scripts that have some for the display.

Adding, editing and deleting scripts stays in the web GUI.

#### Settings on the TFT display

From firmware 1.9.100. A script can offer some of its [settings](lua-api.md#script-settings) on the display: numbers, switches and times with `tft = true`. Tap the gear next to the script in the `Scripts` list.

- `-` and `+` change a number by one step. Hold the button to go faster. A time has its own buttons for the hour and for the minutes.
- `x` empties a field that may stay empty.
- Changed fields are blue. Nothing happens until you tap `Save`. Then a running script gets the new values, or starts again with them, as after `Save settings` in the web GUI.
- The arrow at the top left goes back to the list. With unsaved changes it asks for a second tap.

Channels and texts are chosen in the web GUI, `Lua` tab.

**Back to the main script by itself.** Below the list in the `Lua Scripts` panel, choose the `Main script` and after how many minutes it starts again (1 to 1440, 0 = never), then click `Save`. When other scripts run without it, the gateway waits until nobody has touched the display for that long, and then starts the main script alone.

- Every touch of the display starts the time again, and so does starting another script. The `Scripts` list shows the time left.
- It also works after a restart of the gateway, and when the other script was started in the web GUI or stopped with an error. Set it to 0 while you test a new script for hours.
- It does nothing while the main script runs, also merged, after `Stop VM`, and in safe mode.
- Scripts that were merged with the main script before are not started again with it.

### Running several scripts together

From firmware 1.9.91. Start one script with `Run`, then click `Merge & Run` on the others. Each stays a script of its own: you edit, save and unmerge it separately, and an error message names the script and its line, for example `Weather:12: ...`.

| | S3 | C6 |
| --- | --- | --- |
| `Merge & Run` | The script starts next to the others. They keep their timers and variables. | All scripts start again, because compiling needs the engine's memory. |
| `Unmerge & Stop` | The other scripts start again without it. | The same |

- **If the script fails at its start**, it is taken out again and the others go on. The reason is shown below the list. If it had already run some of its code, the others start again, because what it set up can't be taken apart.
- **After a restart** of the gateway all merged scripts start again, in the order you merged them. One that fails then stays in the list as `not running`; the others run.
- **Variables and functions** are separate, also global ones, so two scripts can use the same names. To share a value on purpose, write it with `_G.`, see [Sharing values between scripts](lua-api.md#sharing-values-between-scripts).
- **Errors** in a handler of one script don't stop the handlers of the others. Safe mode, `Stop VM` and the heap guard of a C6 stop all of them.
- **`Save & Run`** on a merged script starts all of them again, with the new version.
- **Shared limits:** all scripts together have the event subscriptions, timers, HTTP requests and waiting events of one engine, and its memory. The size limit of a script applies to each one. A time limit applies to one event, with the handlers of all scripts for it.
- **Settings** belong to one script each. `Save settings` on a merged script starts all of them again, unless that script takes new values over while it runs.
- **`z2s.storage`** and the **pages of the TFT** belong to one script each: see [Stored values](lua-api.md#stored-values) and [Pages on the TFT display](lua-api.md#pages-on-the-tft-display).
- Older firmware runs only the first script of the set.

!!! tip "On a C6"
    Merging helps most here. Each script is compiled alone, and compiling is what needs the most memory. So several short scripts can run where one long script with the same content fails with `not enough memory`. While they run, they need about the same memory as one script. If a script fits but would leave less than 3 KB free, it is taken out again. A bigger [arena](#limits-on-a-c6) makes room for more.

## How the engine keeps the gateway safe

- **One engine.** All running scripts share it. The gateway runs a copy of the script you started with `Run` (`lua_script_v1.z2s` in its file system, with a checksum); the saved scripts are in `lua_lib_01.z2s` and so on. If the copy is damaged, the gateway restores it from the library when it starts.
- **Size:** at most **256 KB** (262,144 bytes) on an S3 with 8 MB of PSRAM (128 KB before firmware 1.9.74, 64 KB before 1.9.62), **64 KB** (65,536 bytes) on an S3 with 2 MB of PSRAM, **12 KB** (12,288 bytes) on a C6 (8 KB before firmware 1.9.52). The built-in helpers (`z2s.on`, `z2s.window`, `z2s.at`) are stored in the firmware and don't count towards this limit.
- **Compiled copy:** after a script has started once, the gateway keeps a compiled copy (`lua_script_v1.bc`, and `lua_bc_01.bc` and so on for merged scripts). Later starts load that copy instead of compiling the script again, which is faster and needs less memory. Saving a new script or installing new firmware makes a fresh copy by itself.
- **Own memory:** the engine runs in a separate block of memory, its *arena*. A script that runs out of memory gets an error; the gateway keeps working.
    - S3: 2 MB of PSRAM, or 384 KB on a board with 2 MB of PSRAM (on the bigger boards 1 MB before firmware 1.9.74, 512 KB before 1.9.62). The last 16 KB are kept free. It never takes the internal RAM that Wi-Fi, Supla, Zigbee and TLS need.
    - C6: 32 KB of internal RAM by default (24–48 KB), taken only while a script is loaded. A guard stops the script when the gateway itself runs short of memory; see [Limits on a C6](#limits-on-a-c6).
- **Own task:** scripts run in their own low-priority task, on the S3's second core (the C6 has only one core). Together with the time limits below, a script can't hold up the gateway for long.
- **Time limits:**
    - Running the script's top level (on load or reload) may take at most **500 ms on an S3 (30 ms on a C6 and before firmware 1.9.37) or 200,000 Lua instructions (40,000 on a C6 and before firmware 1.9.58)**.
    - Each event callback, and the window check after loading, may take at most **400 ms on an S3 (200 ms before firmware 1.9.74; 20 ms on a C6 and before firmware 1.9.42) or 100,000 instructions (25,000 on a C6 and before firmware 1.9.58)**.
    - `Lua VM Telemetry` shows how close the script comes (from 1.9.58): `Load` is the last start, `Most` the event that used the most instructions and the one that took the longest, with their names.
    - When a limit is exceeded, the code is stopped with an error, even inside `pcall()`, so an endless loop can't hang the gateway. `Lua VM Telemetry` counts these as watchdog trips.
- **Crash guard (safe mode):**
    - If the gateway crashes twice while running Lua code, the script is blocked at the next start and the engine shows `SAFE MODE`. Fix the script, then click `Clear Safe Mode & Reload`. Since 1.9.56 the **Lua** page of the TFT display has the same button, `Clear safe mode & start script`.
    - Restarting the gateway doesn't end safe mode. Unplugging it does.
    - The crash count resets after 60 seconds of stable running, and when you unplug the gateway.
    - The script isn't always the cause: a crash elsewhere in the gateway or a drop in supply voltage counts too, if Lua code was running at that moment. To find out what happened, [send a report](troubleshooting.md#sending-a-report-of-a-problem).
- **Sandbox:**
    - Available: the safe basic functions (`print`, `pcall`, `xpcall`, `error`, `assert`, `pairs`, `ipairs`, `next`, `select`, `type`, `tonumber`, `tostring`, `setmetatable`, `getmetatable` and the `raw*` functions) and the `table`, `string` and `math` libraries.
    - Not available: `os`, `io`, `package`, `require`, `debug`, `coroutine`, `utf8`, `load`, `loadfile`, `dofile` and `collectgarbage`.
- **Numbers:** 32-bit integers and 32-bit floats. Integers go up to about 2.1 billion. Floats have about 7 significant digits, which is plenty for temperatures, but don't add up energy in Wh over years in one variable.
- **Nesting:** the engine's internal stack is small. Very deep nesting, such as recursion through `pcall()` or code nested dozens of levels deep, stops with a "C stack overflow" error. Keep recursion shallow.
- **Queues:**
    - at most **64** event subscriptions of all running scripts together (48 on a C6, 32 before firmware 1.9.91);
    - up to 32 incoming events can wait for the script (16 on a C6);
    - up to 32 outgoing commands can wait for the gateway, which carries out up to 16 of them per main-loop pass.

## Limits on a C6

A C6 has 512 KB of RAM in total, and no PSRAM. It holds everything: Wi-Fi, the Supla connection with its TLS encryption, Zigbee, your devices and channels, and the web GUI. Lua has to fit in what is left, so on a C6:

| | S3 host | C6 |
| --- | --- | --- |
| Script size | 256 KB (64 KB on a board with 2 MB of PSRAM) | 12 KB |
| Engine memory (arena) | 2 MB of PSRAM (384 KB on a board with 2 MB), always reserved | 32 KB of internal RAM (24–48 KB), only while a script is loaded |
| Events waiting for the script | 32 | 16 |
| Console | 1 KB | 768 bytes |
| Web GUI windows at the same time | 5 | 1 while a script is loaded, otherwise 2 |

The language and most `z2s.*` functions are the same on both, so a script that fits a C6 runs on either. Only the S3 has `z2s.storage` and `z2s.json` (firmware 1.9.75 and newer) and the functions for the TFT.

On a C6 the arena usually runs out before the 12 KB do. As a guide, a script of 8 KB with few comments needs an arena of about 44 KB, and one of 11–12 KB needs the full 48 KB and may still not fit. Comments and indentation count towards the script size, but take almost no engine memory.

### Memory settings

The `Lua Memory (no PSRAM)` panel on the `Lua` tab has three settings. Click `Save` after changing them.

| Setting | Default | Meaning |
| --- | --- | --- |
| `Arena (KB, 24-48)` | 32 | Memory for the engine. A new size applies the next time the engine takes its memory, for example after a restart. |
| `Guard: min free heap (KB, 12-64)` | 24 | The guard stops Lua when the gateway's free memory stays below this for 3 seconds. |
| `Guard: min largest block (KB, 8-40)` | 17 | The same for the largest free block, but only while the gateway isn't connected to Supla. A new encrypted connection needs blocks of about 17 KB. Once it's connected, it already holds that memory, so a smaller largest block is normal then. |

Leave them at their defaults unless the telemetry tells you otherwise:

- If the script stops with a memory error and `Lua VM Telemetry` shows the peak close to the arena size, raise the arena in 4 KB steps.
- If the gateway has many devices and channels, or the guard keeps stopping Lua, lower the arena to 24 KB and keep the script small.
- Don't lower the guard values to keep a script running. They protect the gateway's connection to Supla.

### When Lua doesn't start or stops by itself

The engine refuses to take memory, or gives it back, rather than let the gateway run short. The reason is shown as the last error in `Lua VM Telemetry` and in the console:

| Message | What happened | What to do |
| --- | --- | --- |
| `Not started: heap too low for the 32 KB arena (...)` | The gateway didn't have the arena plus the guard's free memory plus 4 KB left, or no single free block as large as the arena. | Close other GUI windows and click `Reload from Flash`, lower the arena, or remove devices or channels you don't use. |
| `Stopped: gateway heap low (...); arena freed` | The guard saw too little free memory for 3 seconds, stopped the script and gave its memory back. `Supla connecting` in the message means the largest free block was too small for a new Supla connection. | Usually nothing: Lua starts again by itself, see [Automatic restart](#automatic-restart). If it keeps happening, check `MaxAllocHeap` on the `Gateway` tab and lower the arena. |
| `Not started at boot: low heap or reset while Lua ran last time. Reload to try again.` | After a guard stop, or a crash or reset while Lua held its memory, the script doesn't start with the gateway. This keeps a gateway from restarting again and again. After a guard stop it can still start later by itself, see below. | Wait, or click `Reload from Flash` to start it by hand. |

### Automatic restart

After the guard stops Lua, the gateway starts the script again by itself once its memory has recovered. It shows what it's doing in an `Auto:` line in `Lua VM Telemetry` and in the console.

- It waits 5 minutes after the first stop, 15 after the second and 60 after the third.
- The free memory must stay at or above the arena plus the guard's free memory plus 8 KB (64 KB with the defaults) for 3 minutes. There must also be a free block the arena fits in. While the gateway isn't connected to Supla, that block must also leave room for a new connection: arena plus 17 KB.
- It restarts at most 3 times in 24 hours. After that, Lua stays stopped until you click `Reload from Flash`. The count survives a restart of the gateway.
- It doesn't restart after a crash or watchdog reset while Lua held its memory, or when `Autostart on Boot` is off. Click `Reload from Flash` then.
- `Stop VM` and deleting the running script cancel a waiting restart. `Reload from Flash` resets the count.
- A restarted script starts fresh: timers and variables from before the stop are gone.

### Firmware updates

A gateway update from GitHub stops the script on a C6 and gives its memory back before the download starts, because the download needs it. The gateway restarts after the update, and the script starts as usual. If the update fails, the script starts again right away. `Check for updates` doesn't stop the script. If memory is too short for it, it says `Not enough memory for the GitHub check (...)`. Try again later.

| `Auto:` line | Meaning |
| --- | --- |
| `waiting: try 1/3 in 5 min if heap recovers` | Lua will start again once the wait is over and memory has been good for 3 minutes. |
| `Lua auto-restarted (1/3 in 24 h)` | The script was started again. |
| `limit reached (3/3 in 24 h) - Reload to start` | Lua stopped too often. Find out why before you start it again. |
| `off after a reset while Lua held its memory - Reload to start` | The gateway crashed or reset while Lua was running, so it won't start Lua by itself. |

!!! tip "One GUI window on a C6"
    Each open web GUI window costs memory. While a script is loaded on a C6, the gateway allows only one window: opening a second one disconnects the first. Close the GUI when you're done with it.

## Rules for writing scripts

- **Commands take effect a moment later.** `z2s.action()`, `z2s.set_pin()`, `z2s.set_brightness()`, `z2s.set_rgb()`, `z2s.set_color_brightness()`, `z2s.set_cct()`, `z2s.set_position()`, `z2s.set_setpoint()`, `z2s.set_temperature()`, `z2s.set_value()` and `z2s.set_humidity()` are queued and carried out on the gateway's next loop pass. A `z2s.get()` right after them still returns the old state.
- **Nothing may block.** There is no `delay()` or `sleep()`. Delays are built from events: remember a time with `z2s.uptime_s()` or `z2s.tick_ms()`, and check it on `"tick5"` or `"minute"`. See [Examples](lua-examples.md#turn-a-light-off-after-a-delay).
- **Expect `nil`.** A sensor before its first report, an offline device, and `z2s.time()` or `z2s.sun()` before the clock is synchronised all return `nil`.
- **Use Supla channel numbers.** The channel number is the one shown on the `Supla channels` tab (0–254), not the index in double brackets `[[...]]`.
- **Errors stay local.** An error inside a `z2s.on()`, `z2s.window()` or `z2s.at()` callback is printed to the console as `[ERR name] ...` and doesn't stop the other rules. An error at the script's top level stops the whole script (state `ERROR`).
