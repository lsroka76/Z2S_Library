# Lua examples

Replace the channel numbers with your own (Supla channel numbers from the `Supla channels` tab). The examples can all go into one script; just don't declare the same `local` name twice.

## Lights

### Outdoor light from 15 minutes before sunset until 23:00

```lua
z2s.window(10, { ref = "sunset", offset = -15 }, "23:00")
```

This window is self-healing: after a power cut at 20:00, the light comes back on. In summer, when sunset minus 15 minutes falls after 23:00, the window stays inactive instead of switching on for almost a day.

### All night, or until 1 am

```lua
z2s.window(10, "sunset", "sunrise")                       -- crosses midnight by itself
z2s.window(11, "sunset", "01:00", { overnight = true })   -- mixed window: needs overnight
```

### Morning and evening on one light

Windows on the same channel are combined with OR:

```lua
z2s.window(10, "05:30", "sunrise")   -- early morning
z2s.window(10, "sunset", "23:00")    -- evening
```

### Christmas lights, 15 December to 6 January

```lua
z2s.window(14, "sunset", "23:30", { date_from = 1215, date_to = 106 })
```

### Night mode for a dimmer, without switching it on

```lua
local DIMMER = 12

z2s.window(function(active, changed)
  if not changed then return end            -- only at 22:00 and 06:00 (and at start)
  local cur = z2s.get(DIMMER)
  if cur and cur > 0 then                   -- only if the light is on
    z2s.set_brightness(DIMMER, active and 20 or 80)
  end
end, "22:00", "06:00")
```

### Turn a light off after a delay

Motion turns the hall light on after dark, and it goes off 60 seconds after the last motion. Lua has no `sleep()`, so the script remembers when to switch off and checks that every 5 seconds.

```lua
local MOTION, HALL_LIGHT = 4, 10
local hall_off_at = 0

z2s.on(MOTION, "on", function()
  if z2s.sun("is_day") == true then return end      -- daytime: do nothing
  if z2s.get(HALL_LIGHT) ~= true then
    z2s.action(HALL_LIGHT, "on")
  end
  hall_off_at = z2s.uptime_s() + 60                  -- each motion restarts the 60 s
end, "hall_on")

z2s.on(z2s.GATEWAY, "tick5", function()
  if hall_off_at > 0 and z2s.uptime_s() >= hall_off_at then
    hall_off_at = 0
    if z2s.get(HALL_LIGHT) == true then
      z2s.action(HALL_LIGHT, "off")
    end
  end
end, "hall_off")
```

Without a location, `z2s.sun("is_day")` is `nil`, so the light reacts at any time of day.

### One button switches everything off

A virtual relay acts as the button, for example on a wall switch or as a tile in the Supla app:

```lua
local ALL_OFF_BTN = 20
local LIGHTS = { 3, 7, 11, 14 }

z2s.on(ALL_OFF_BTN, "on", function()
  for _, ch in ipairs(LIGHTS) do
    if z2s.get(ch) == true then
      z2s.action(ch, "off")
    end
  end
  z2s.action(ALL_OFF_BTN, "off")     -- release the button
  print("All lights off")
end, "all_off")
```

If you set the virtual relay's function to `MOMENTARY (STATELESS PULSE)`, it never stays on, and the "release the button" line isn't needed. `z2s.get(ch) == true` checks only on/off channels; for a dimmer in the list, test `(z2s.get(ch) or 0) > 0` instead.

### A second light with a quick off–on of the first

Switch the main light off and on again within 4 seconds, and the extra light (an LED strip, say) toggles:

```lua
local MAIN_LIGHT, EXTRA_LIGHT = 10, 11
local last_on = nil

z2s.on(MAIN_LIGHT, "on", function()
  if last_on and z2s.elapsed_ms(last_on) <= 4000 then
    last_on = nil
    z2s.action(EXTRA_LIGHT, "toggle")
    print("Double switch: extra light toggled")
  else
    last_on = z2s.tick_ms()
  end
end, "double_switch")
```

## Blinds, water, tariffs

### Blinds: workdays and weekends

The blinds open 15 minutes after sunrise, but not before 07:00 on workdays or 08:30 at weekends. They close 20 minutes after sunset, at 22:00 at the latest.

```lua
local BLIND = 11   -- 0 = open, 100 = closed

z2s.at({ ref = "sunrise", offset = 15, min = "07:00" }, { weekday = "workdays" }, function()
  z2s.set_position(BLIND, 0)
end)

z2s.at({ ref = "sunrise", offset = 15, min = "08:30" }, { weekday = "weekend" }, function()
  z2s.set_position(BLIND, 0)
end)

z2s.at({ ref = "sunset", offset = 20, max = "22:00" }, function()
  z2s.set_position(BLIND, 100)
end)
```

### Garden watering: Mon, Wed, Fri 06:00–06:20, May to September

A window is safer than a timer: if the gateway restarts at 06:10, watering resumes and still stops at 06:20.

```lua
local WATER_VALVE_RELAY = 18

z2s.window(WATER_VALVE_RELAY, "06:00", "06:20", {
  month   = { 5, 6, 7, 8, 9 },
  weekday = { 1, 3, 5 },
})
```

### Water heater on a two-rate tariff

Cheap periods 13:00–15:00 and 22:00–06:00, as in the Polish G12 tariff:

```lua
local WATER_HEATER = 22
z2s.window(WATER_HEATER, "13:00", "15:00")
z2s.window(WATER_HEATER, "22:00", "06:00")
```

## Heating and climate

### Room temperature by heat source

With a fireplace and a gas boiler: while the fireplace heats, the rooms may be warmer (24 °C); on gas, 20 °C. Here channel 20 is the relay that is on while the fireplace heats, for example the one that blocks the boiler.

```lua
local FIREPLACE = 20
local THERMOSTATS = { 31, 32 }
local T_FIREPLACE, T_GAS = 24, 20

local function apply()
  local fire = z2s.get(FIREPLACE)
  if fire == nil then return end                    -- state not known yet
  local t = fire and T_FIREPLACE or T_GAS
  for _, ch in ipairs(THERMOSTATS) do
    z2s.set_setpoint(ch, t, nil, true)              -- true: leave switched-off thermostats off
  end
end

z2s.on(FIREPLACE, "change", apply)
apply()                                             -- also once at start
```

### Bathroom fan by humidity

On above 70 %, off below 60 %. The gap between the two values (hysteresis) keeps the fan from switching on and off all the time.

```lua
local HYGROMETER, FAN = 6, 21
local ON_ABOVE, OFF_BELOW = 70, 60

z2s.on(z2s.GATEWAY, "minute", function()
  local h = z2s.get(HYGROMETER, "humidity")
  if h == nil then return end
  local fan = z2s.get(FAN)
  if h > ON_ABOVE and fan == false then
    z2s.action(FAN, "on")
  elseif h < OFF_BELOW and fan == true then
    z2s.action(FAN, "off")
  end
end, "bath_fan")
```

### Pressure reduced to sea level

A Zigbee weather sensor reports absolute pressure. The script converts it to sea-level pressure and publishes it on a `Local virtual GPM` (set its unit to hPa in Supla Cloud).

```lua
local TEMP, P_ABS, P_SEA = 10, 11, 12   -- thermometer, pressure, virtual GPM
local ALTITUDE = 128                    -- metres above sea level

local function update()
  local t = z2s.get(TEMP)     -- °C
  local p = z2s.get(P_ABS)    -- hPa
  if not t or not p then
    z2s.set_value(P_SEA, nil)
    return
  end
  local k = 0.0065 * ALTITUDE
  z2s.set_value(P_SEA, p * (1 - k / (t + 273.15 + k)) ^ -5.257)
end

z2s.on(z2s.GATEWAY, "script_started", update, "p_sea_start")
z2s.on(P_ABS, "change", update, "p_sea_p")
z2s.on(TEMP,  "change", update, "p_sea_t")
```

`"change"` comes only when a reading really changes, so the value is recalculated on each new pressure or temperature, and once when the script starts.

## Notifications and maintenance

These send Pushover notifications: `z2s.notify()` with your own text, or a message set up on the `Pushover` tab (replace `1` with your message's number).

### Daily battery check

Once a day, one notification lists every device with a low battery, plus any that haven't reported a level.

```lua
local BATTERY_DEVICES = {     -- channel = name shown in the notification
  [4]  = "Front door",
  [6]  = "Bathroom",
  [9]  = "Kitchen",
  [15] = "Garage",
}
local LOW = 20                -- %

z2s.at("18:00", { name = "battery_check" }, function()
  local lines = {}
  for ch, name in pairs(BATTERY_DEVICES) do
    local b = z2s.get(ch, "battery")
    if b == nil then
      lines[#lines + 1] = name .. ": no data"
    elseif b < LOW then
      lines[#lines + 1] = string.format("%s: %d%%", name, math.floor(b))
    end
  end
  if #lines > 0 then
    table.sort(lines)                      -- pairs() has no fixed order
    local text = table.concat(lines, "\n")
    print(text)
    z2s.notify(text, "Low battery")        -- one notification for all
  end
end)
```

The notification reads, for example:

```text
Low battery
Bathroom: 12%
Garage: 19%
Kitchen: no data
```

### A sensor goes offline

```lua
local FLOOD_SENSOR = 8

z2s.on(FLOOD_SENSOR, "offline", function()
  print("Flood sensor offline")
  z2s.notify("Flood sensor offline since {time}&sound=siren", "Flood sensor", 1)
end, "flood_offline")
```

`{time}` is filled in when the notification is queued, and `&sound=siren` picks the sound (see [Pushover notifications](local-actions.md#pushover-notifications)). To send a message set up on the `Pushover` tab instead, use `z2s.action(z2s.GATEWAY, 0x8000 + n)`.

### Monthly counter reset and a daily sun report

```lua
z2s.at("00:05", { day = 1 }, function(t)
  z2s.action(40, "reset")
  print(string.format("New month %04d-%02d: counter reset", t.year, t.month))
end)

z2s.on(z2s.GATEWAY, "midnight", function()
  local s = z2s.sun()
  if s and s.rise_str then
    print("Today: sunrise " .. s.rise_str .. ", sunset " .. s.set_str)
  end
end)
```

## Mixing with local actions

### Day/night signal for a logic gate

If you prefer to build rules in local actions, a short script can feed a logic gate's input with "it's night": pin 0 is set from sunset to sunrise.

```lua
local NIGHT_GATE, NIGHT_PIN = 25, 0

z2s.window(function(active, changed)
  if not changed then return end
  z2s.set_pin(NIGHT_GATE, NIGHT_PIN, active)
end, "sunset", "sunrise")
```
