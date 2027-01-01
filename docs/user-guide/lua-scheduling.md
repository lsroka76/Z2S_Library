# Schedules and events

Three built-in functions cover most automations. You don't need to write an `on_event()` function, your own event router or any sun formulas; each rule's errors are caught separately.

| Function | Use it for |
| --- | --- |
| `z2s.on(ch, evt, fn)` | Reacting to something: a sensor, a button, a channel turning on, a clock or sun event |
| `z2s.window(target, start, stop, opts)` | Keeping something on during a period of the day, and putting it back in the right state after a restart |
| `z2s.at(time, opts, fn)` | Doing something once a day at a given time |

Sun times need the [location](lua.md#set-your-location-first) to be set.

## z2s.on — react to events

```lua
z2s.on(ch, [evt,] fn [, name])
```

- Calls `fn(ch, evt)` every time channel `ch` sends event `evt`. Without `evt`, it reacts to `"change"`. Events are listed in the [API reference](lua-api.md#events).
- It subscribes to the event itself (once, however many rules use it).
- `name` appears in the console when the function fails, as `[ERR name] ...`. Without it, the name is `ch:evt`.
- Several rules may listen to the same event; they run in the order they were written.

```lua
z2s.on(4, "on", function()            -- motion sensor 4 detects motion
  z2s.action(10, "on")                -- light 10 on
end, "hall_motion")

z2s.on(z2s.GATEWAY, "sunset", function()
  print("Sunset: " .. (z2s.sun("set_str") or "?"))
end)
```

The running scripts can subscribe to at most **64** different channel-and-event pairs (48 on a C6, 32 before firmware 1.9.91). `z2s.window()` and `z2s.at()` together use one of them (`"minute"`). Going over the limit stops the script with the error `too many watches`.

## z2s.window — keep a state during a period

```lua
z2s.window(target, start, stop [, opts])
```

Every minute, and straight after the script is (re)loaded, the gateway works out whether each window is active. That makes windows **self-healing**: after a power cut or a `Save & Reload` in the middle of a window, the state is put back.

**With a channel number as the target,** the window keeps a relay on during the window and off outside it:

- A command is sent only when the channel's state differs, so at most one command per minute.
- Several windows on the **same channel are combined with OR**: the channel is on while any of them is active. This is how to make "morning and evening" or an electricity tariff with two cheap periods.
- If you switch the channel by hand, the window puts it back at the next minute: on during the window, off outside it. If manual changes should last, use a function target (below) or a pair of `z2s.at()` rules instead.

!!! warning "Relays only"
    A channel target works for on/off channels: relays, virtual relays and similar switches. Dimmers and roller shutters report a number, not on or off, so the window would send them a command every minute. Use a function target for them.

**With a function as the target,** the window calls `fn(active, changed, t, sun)` every minute:

| Argument | Meaning |
| --- | --- |
| `active` | `true` while the window is active |
| `changed` | `true` when `active` changed since the last call, and on the first call after the script loads |
| `t` | The time table from [`z2s.time()`](lua-api.md#time-and-sun) |
| `sun` | The sun table from [`z2s.sun()`](lua-api.md#time-and-sun), or `nil` |

Function windows aren't combined; each runs on its own. To act only at the edges of the window, and leave manual changes alone in between, start the function with `if not changed then return end`. Because `changed` is also `true` right after loading, the current state is applied once at start.

```lua
-- Dim the hallway to 20 % at night, back to 80 % in the morning
z2s.window(function(active, changed)
  if not changed then return end
  local cur = z2s.get(12)
  if cur and cur > 0 then                       -- only if the light is on
    z2s.set_brightness(12, active and 20 or 80)
  end
end, "22:00", "06:00")
```

### Windows that cross midnight

The rules for windows where `stop` comes before `start`:

- **Automatic** when both ends are fixed times (`"22:00"` → `"06:00"`) or the pair is `"sunset"` → `"sunrise"`.
- **Off by default for mixed windows**, such as `"sunset"` → `"23:00"`. In summer, sunset can fall after 23:00; the window then simply stays inactive that day instead of switching on for almost 24 hours.
- **For a mixed window that really crosses midnight** (`"sunset"` → `"01:00"`), add `{ overnight = true }`.

A window whose start equals its stop is never active.

## z2s.at — once a day

```lua
z2s.at(time, [opts,] fn)
```

Calls `fn(t, sun)` once a day at the given time:

- It fires within two minutes after the time, which covers small clock corrections.
- If the gateway is off or restarting during those two minutes, that day's call is skipped. For a state that must be right after a restart, use `z2s.window()`.
- `opts` takes the calendar filters below, and `name` for error messages.

```lua
z2s.at({ ref = "sunset", offset = 20, max = "22:00" }, function()
  z2s.set_position(11, 100)        -- close the blind 20 min after sunset, by 22:00 at the latest
end)
```

## Times

`start`, `stop` and the time of `z2s.at()` accept:

| Form | Example | Meaning |
| --- | --- | --- |
| `"HH:MM"` | `"06:30"` | A fixed time |
| `"sunrise"`, `"sunset"` | `"sunset"` | Today's sunrise or sunset |
| Minutes after midnight | `390` | 06:30 (0–1439) |
| Table | `{ ref = "sunrise", offset = 15, min = "07:00", max = "08:30" }` | `ref` (any of these forms) plus `offset` minutes. The result is moved no earlier than `min` and no later than `max`. |
| Function | `function(t, sun) return 450 end` | Returns minutes after midnight, or `nil` to skip today |

On a day without sunrise or sunset (far north), and while no location is set, sun-based times return nothing and those windows and events are skipped.

## Calendar filters

`opts` of `z2s.window()` and `z2s.at()` can limit them to certain days:

| Option | Values |
| --- | --- |
| `weekday` | `1` (Monday) to `7` (Sunday), a list such as `{1, 3, 5}`, or `"workdays"` (Mon–Fri) or `"weekend"` (Sat–Sun) |
| `day` | Day of the month, 1–31, or a list |
| `month` | 1–12, or a list such as `{5, 6, 7, 8, 9}` |
| `year` | A year, or a list |
| `date_from`, `date_to` | A date range as `MMDD`, both ends included, for example `date_from = 1215, date_to = 106` for 15 December to 6 January across New Year. Give both. |
| `overnight` | `true` or `false` to override the [midnight rule](#windows-that-cross-midnight) (`z2s.window()` only) |
| `name` | Name shown in error messages |

All the filters you give must match. They are checked against the current date every minute. So for a window from 22:00 to 06:00, `weekday = 5` (Friday) covers Friday 00:00–06:00 and Friday from 22:00, not the early hours of Saturday.
