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

### A service with OAuth tokens

S3 only, from firmware 1.9.87. The script reads a value from a service whose access token expires (here SolarEdge, API V2). When the service answers 401, it gets new tokens and asks again. The tokens stay in the [stored keys](lua-api.md#tokens-that-change-oauth) `se_id`, `se_secret`, `se_access` and `se_refresh`, all for the host `monitoringapi.solaredge.com`; the script never sees them.

```lua
local HOST = "https://monitoringapi.solaredge.com/v2"
local URL  = HOST .. "/sites/123456/overview"   -- the address you need
local renewing, wait_until = false, nil

local function renew(done)
  if renewing then return end
  renewing = true
  local id, err = z2s.http({
    url = HOST .. "/oauth2/token", method = "POST",
    headers = {["Content-Type"] = "application/json"},
    body = z2s.json.encode({grant_type = "refresh_token", client_id = "{{se_id}}",
                            client_secret = "{{se_secret}}", refresh_token = "{{se_refresh}}"}),
    save = {access_token = "se_access", refresh_token = "se_refresh"},
    json = {"expires_in", "error"}
  }, function(r)
    renewing = false
    if r.saved or (r.err or ""):find("only in RAM", 1, true) then
      print("new tokens", r.values["expires_in"], r.err or "saved")
      done()
    else
      print("no new tokens:", r.err or r.values and r.values["error"] or r.status)
      if r.status == 400 or r.status == 401 then print("authorise again on the service's page") end
      wait_until = z2s.uptime_s() + 1800            -- don't hammer the server
    end
  end)
  if not id then renewing = false print("not sent: " .. err) end
end

local function read(again)
  z2s.http({url = URL, headers = {Authorization = "Bearer {{se_access}}"}, keep_body = true,
            json = "id"}, function(r)
    if r.ok then
      print(r.body)                                 -- pick your fields with json = {...}
    elseif r.status == 401 and not again then
      if not wait_until or z2s.uptime_s() > wait_until then renew(function() read(true) end) end
    else
      print("no data:", r.err or r.status)
    end
  end)
end

z2s.on(z2s.GATEWAY, "minute", function()
  if (z2s.time("minute") or 1) % 30 == 0 then read() end    -- mind the service's limits
end)
```

## Pages on the TFT display

For a gateway with the 3.5" TFT display. Set the pages used by the script to **Lua page** in the TFT editor first (see [Pages on the TFT display](lua-api.md#pages-on-the-tft-display)).

### Weather forecast

Current weather and 5 days on page 1, a 24-hour chart on page 2. Tap to switch between them, hold to refresh. The forecast is for the gateway's location (`Gateway` tab) and comes from [Open-Meteo](https://open-meteo.com) (CC BY 4.0, no key needed for home use). It is read every 30 minutes; after 2 hours without new data the blocks turn grey. The same file is in `extras/tft/lua/weather.lua`.

```lua
-- Prognoza pogody na wyswietlaczu TFT (dane: Open-Meteo.com, bez klucza)
-- Strona 1: teraz i 5 dni. Dotkniecie otwiera strone 2 (wykres 24 h),
-- przytrzymanie odswieza dane. W edytorze TFT ustaw strone 1 i 2 na "Lua page".

local PLACE = "Kraków"          -- tylko napis; dane sa dla lokalizacji bramki
local MAIN, CHART = 1, 2        -- numery stron w edytorze TFT
local EVERY = 30 * 60           -- odswiezanie [s]
local STALE = 2 * 3600          -- po tym czasie bez danych bloki szarzeja [s]

local DAYS = {"Pon", "Wt", "Śr", "Czw", "Pt", "Sob", "Nd"}
local DIRS = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"}
local TEXT = {
  [0] = "Bezchmurnie", "Prawie bezchmurnie", "Częściowe zachmurzenie", "Pochmurno",
  [45] = "Mgła", [48] = "Mgła osadzająca szadź",
  [51] = "Słaba mżawka", [53] = "Mżawka", [55] = "Silna mżawka",
  [56] = "Marznąca mżawka", [57] = "Marznąca mżawka",
  [61] = "Słaby deszcz", [63] = "Deszcz", [65] = "Ulewny deszcz",
  [66] = "Marznący deszcz", [67] = "Marznący deszcz",
  [71] = "Słaby śnieg", [73] = "Śnieg", [75] = "Intensywny śnieg", [77] = "Krupa śnieżna",
  [80] = "Przelotny deszcz", [81] = "Przelotny deszcz", [82] = "Gwałtowna ulewa",
  [85] = "Przelotny śnieg", [86] = "Silny przelotny śnieg",
  [95] = "Burza", [96] = "Burza z gradem", [99] = "Burza z gradem",
}

z2s.tft_page(MAIN, {title = "Pogoda", blocks = {
  {id = "now",  type = "value", at = {1, 1, 2, 2}, stale = STALE, sub = "Pobieram dane"},
  {id = "info", type = "list",  at = {3, 1, 2, 2}, stale = STALE},
  {id = "days", type = "cards", at = {1, 3, 4, 2}, stale = STALE},
}})
z2s.tft_page(CHART, {title = "Pogoda 24 h", blocks = {
  {id = "day", type = "chart", at = {1, 1, 4, 4}, stale = STALE},
}})

local function fmt(f, v) return v and string.format(f, v) or "--" end

local due, rain24 = 0, nil

local function failed(r)
  print("pogoda: " .. (r.err or r.status))
  due = z2s.uptime_s() + 60                       -- nastepna proba za minute
end

local function show_now(r)
  if not r.ok then return failed(r) end
  local function v(name) return r.values["current." .. name] end
  local code, t, deg = v("weather_code"), z2s.time(), v("wind_direction_10m")
  z2s.tft_set(MAIN, "now", {
    value = fmt("%.1f°C", v("temperature_2m")),
    icon  = code and code + (v("is_day") == 0 and 100 or 0) or false,
    sub   = TEXT[code] or "",
    sub2  = t and string.format("%s, %02d:%02d", PLACE, t.hour, t.minute) or PLACE,
  })
  z2s.tft_set(MAIN, "info", {rows = {
    {"Odczuwalna", fmt("%.0f°C", v("apparent_temperature"))},
    {"Wiatr", fmt("%.0f km/h ", v("wind_speed_10m")) .. (deg and DIRS[(deg + 22) // 45 % 8 + 1] or "")},
    {"Wilgotność", fmt("%.0f%%", v("relative_humidity_2m"))},
    {"Opady 24 h", fmt("%.1f mm", rain24)},
  }})
end

local function show_forecast(r)
  if not r.ok then return failed(r) end
  local V = r.values
  local wd = z2s.time("weekday") or 1

  local cards = {}
  local code, tmax = V["daily.weather_code"], V["daily.temperature_2m_max"]
  local tmin, prob = V["daily.temperature_2m_min"], V["daily.precipitation_probability_max"]
  for i = 2, 6 do                                 -- 1 = dzisiaj
    cards[i - 1] = {
      title = DAYS[(wd + i - 2) % 7 + 1], icon = code[i],
      value = fmt("%.0f°", tmax[i]), value2 = fmt("%.0f°", tmin[i]),
      sub = fmt("%.0f%%", prob[i]),
    }
  end
  z2s.tft_set(MAIN, "days", {cards = cards})

  local temp, rain = V["hourly.temperature_2m"], V["hourly.precipitation"]
  local hcode, day = V["hourly.weather_code"], V["hourly.is_day"]
  local h0, x, icons, sum, lo, hi = z2s.time("hour") or 0, {}, {}, 0, nil, nil
  for i = 1, #temp do
    x[i] = string.format("%02d", (h0 + i - 1) % 24)
    icons[i] = hcode[i] and hcode[i] + (day[i] == 0 and 100 or 0)
    sum = sum + (rain[i] or 0)
    if temp[i] then
      lo, hi = math.min(lo or temp[i], temp[i]), math.max(hi or temp[i], temp[i])
    end
  end
  rain24 = sum
  z2s.tft_set(CHART, "day", {
    x = x, icons = icons, note = fmt("min %.0f°", lo) .. fmt("  max %.0f°", hi),
    series = {
      {name = "temperatura °C", data = temp, color = "orange"},
      {name = "opady mm", data = rain, kind = "bar"},
    },
  })
end

local function refresh()
  local lat, lon = z2s.location()
  if not lat then
    z2s.tft_set(MAIN, "now", {sub = "Ustaw lokalizację bramki"})
    return
  end
  due = z2s.uptime_s() + EVERY
  local base = string.format("https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f" ..
                             "&timezone=auto", lat, lon)
  z2s.http({url = base .. "&forecast_days=6&forecast_hours=24" ..
      "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max" ..
      "&hourly=temperature_2m,precipitation,weather_code,is_day",
    json = {"daily.weather_code", "daily.temperature_2m_max", "daily.temperature_2m_min",
            "daily.precipitation_probability_max", "hourly.temperature_2m",
            "hourly.precipitation", "hourly.weather_code", "hourly.is_day"}}, show_forecast)
  z2s.http({url = base .. "&current=temperature_2m,apparent_temperature,relative_humidity_2m," ..
      "wind_speed_10m,wind_direction_10m,weather_code,is_day",
    json = {"current.temperature_2m", "current.apparent_temperature",
            "current.relative_humidity_2m", "current.wind_speed_10m",
            "current.wind_direction_10m", "current.weather_code", "current.is_day"}}, show_now)
end

z2s.on(z2s.GATEWAY, "script_started", refresh)
z2s.on(z2s.GATEWAY, "tick60", function()
  if z2s.uptime_s() >= due then refresh() end
end)

z2s.on_tap(function(page, id, item, hold)
  if hold then refresh()
  elseif page == MAIN then z2s.tft_show(CHART)
  elseif page == CHART then z2s.tft_show(MAIN) end
end)
```

### Power chart and a switch by touch

The last hour of a power meter, a room sensor, and a plug you can switch from the display. The same file is in `extras/tft/lua/channels.lua`.

```lua
-- Own page from gateway channels: power history, values, a switch by touch.
-- Set page 3 to "Lua page" in the TFT editor and change the channel numbers.

local PAGE  = 3
local METER = 1      -- electricity meter
local ROOM  = 2      -- temperature and humidity
local PLUG  = 0      -- relay, switched by a tap

local history = {}

z2s.tft_page(PAGE, {title = "Dom", blocks = {
  {id = "power", type = "value", at = {1, 1, 2, 2}, title = "Moc", icon = "bolt", color = "amber"},
  {id = "room",  type = "value", at = {3, 1, 2, 1}, title = "Sypialnia", icon = "thermometer"},
  {id = "plug",  type = "value", at = {3, 2, 2, 1}, title = "Gniazdko TV", sub = "dotknij", icon = "plug"},
  {id = "graph", type = "chart", at = {1, 3, 4, 2}, title = "Moc, ostatnia godzina [W]"},
}})

local function update()
  local p = z2s.get(METER)
  local t, h = z2s.get(ROOM), z2s.get(ROOM, "humi")
  z2s.tft_set(PAGE, "power", {value = p and string.format("%.0f W", p) or false})
  z2s.tft_set(PAGE, "room", {
    value = t and string.format("%.1f°C", t) or false,
    sub   = h and string.format("%.0f%% RH", h) or false,
  })
  history[#history + 1] = p or false              -- false = gap in the line
  if #history > 60 then table.remove(history, 1) end
  z2s.tft_set(PAGE, "graph", {series = {{data = history, color = "amber", min = 0}}})
end

local function plug()
  local on = z2s.get(PLUG)
  z2s.tft_set(PAGE, "plug", {value = on and "ON" or "OFF", color = on and "green" or "grey"})
end

z2s.on(PLUG, "change", plug)
z2s.on(z2s.GATEWAY, "tick60", update)
z2s.on(z2s.GATEWAY, "script_started", function() update(); plug() end)
z2s.on_tap(PAGE, function(page, id)
  if id == "plug" then z2s.action(PLUG, "toggle") end
end)
```

### Calendar with holidays

A calendar with the Polish public holidays, Easter included, and birthdays. A tap on a day tells what it is; a swipe changes the month. The same file is in `extras/tft/lua/calendar.lua`. Needs firmware 1.9.58.

```lua
-- Calendar with the Polish public holidays, and a table of birthdays.
-- Set page 4 to "Lua page" in the TFT editor. Swipe or tap the arrows for
-- other months; tap a day to see what it is. Needs firmware 1.9.58.

local PAGE = 4

local HOLIDAYS = {                                   -- the same every year
  ["01-01"] = "Nowy Rok",         ["01-06"] = "Trzech Króli",
  ["05-01"] = "Święto Pracy",     ["05-03"] = "Święto Konstytucji 3 Maja",
  ["08-15"] = "Wniebowzięcie NMP", ["11-01"] = "Wszystkich Świętych",
  ["11-11"] = "Święto Niepodległości", ["12-24"] = "Wigilia",
  ["12-25"] = "Boże Narodzenie",  ["12-26"] = "Drugi dzień Świąt",
}
local BIRTHDAYS = {["03-14"] = "Ania", ["07-02"] = "Tomek", ["12-29"] = "Babcia"}

-- Month and day of <days> after 1 March
local function fromMarch(days)
  local m = 3
  for _, len in ipairs {31, 30, 31, 30} do
    if days < len then break end
    days, m = days - len, m + 1
  end
  return m, days + 1
end

-- Easter Sunday, in days after 1 March (Gauss / Meeus)
local function easter(y)
  local a, b, c = y % 19, y // 100, y % 100
  local h = (19 * a + b - b // 4 - (b - (b + 8) // 25 + 1) // 3 + 15) % 30
  local l = (32 + 2 * (b % 4) + 2 * (c // 4) - h - c % 4) % 7
  return h + l - 7 * ((a + 11 * h + 22 * l) // 451) + 21
end

local function addEaster(names, y)
  for days, name in pairs {[0] = "Wielkanoc", [1] = "Poniedziałek Wielkanocny",
                           [49] = "Zielone Świątki", [60] = "Boże Ciało"} do
    names[string.format("%04d-%02d-%02d", y, fromMarch(easter(y) + days))] = name
  end
end

local names = {}                                     -- date = name
z2s.tft_page(PAGE, {title = "Kalendarz", blocks = {
  {id = "cal", type = "calendar", at = {1, 1, 3, 4}, lang = "pl"},
  {id = "day", type = "text", at = {4, 1, 1, 2}, fit = true, font = 16, items = {"Dotknij dnia"}},
  {id = "who", type = "table", at = {4, 3, 1, 2}, title = "Urodziny", font = 12, lines = "none"},
}})

local function fill()
  local t = z2s.time()
  if not t then return end                           -- clock not set yet
  names = {}
  for d, name in pairs(HOLIDAYS) do names[d] = name end
  addEaster(names, t.year)
  addEaster(names, t.year + 1)
  local holidays, marks, rows = {}, {}, {}
  for d in pairs(names) do holidays[#holidays + 1] = d end
  for d, name in pairs(BIRTHDAYS) do
    marks[#marks + 1] = {d, color = "green"}
    rows[#rows + 1] = {d, name}
  end
  table.sort(rows, function(a, b) return a[1] < b[1] end)
  for _, r in ipairs(rows) do r[1] = r[1]:sub(4) .. "." .. r[1]:sub(1, 2) end   -- 14.03
  z2s.tft_set(PAGE, "cal", {holidays = holidays, marks = marks})
  z2s.tft_set(PAGE, "who", {rows = rows})
end

z2s.on(z2s.GATEWAY, "script_started", fill)
z2s.on(z2s.GATEWAY, "time_synced", fill)
z2s.on(z2s.GATEWAY, "midnight", fill)

z2s.on_tap(PAGE, function(page, id, item, hold, date)
  if id ~= "cal" or not date then return end
  local day = date:sub(6)                            -- "12-25"
  local text = names[date] or names[day] or "Zwykły dzień"
  if BIRTHDAYS[day] then text = "Urodziny: " .. BIRTHDAYS[day] end
  z2s.tft_set(PAGE, "day", {items = {{text = {{day:sub(4) .. "." .. day:sub(1, 2), color = "amber"}, "\n" .. text}}}})
end)
```

### Control page with a knob and a slider

A page to run a greenhouse heater: a knob for the setpoint of a PI controller ([Calculated GPM](local-channels.md#controllers-linear-map-pi-and-pid)) that drives a Local PWM, `AUTO` and `MANUAL`, two gauges, and a fan with a rule of its own. The upper blocks have a channel (`ch`), so the display reads and sets it without any code. The slider and the fan buttons belong to the script. The same file is in `extras/tft/lua/controls.lua`. Needs firmware 1.9.61. More about the blocks: [Controls](lua-api.md#controls).

```lua
-- Control page for a TFT display: a PI controller (Calculated GPM) that drives a
-- Local PWM, and a fan with a rule of its own.
-- Set the layout of page PAGE to "Lua page" in the TFT editor first.
local PAGE   = 1
local PI     = 22      -- Calculated GPM: PI or PID controller
local HEATER = 21      -- Local PWM it drives
local TEMP   = 20      -- its thermometer
local FAN    = 4       -- dimmer or Local PWM

local limit = 26       -- fan on above this temperature

z2s.tft_page(PAGE, {
  title = "Greenhouse",
  grid = 8,
  blocks = {
    -- with ch the display reads and sets the channel itself
    {id = "set", type = "knob", at = {1, 1, 4, 6}, title = "Temperature", ch = PI, min = 10, max = 30},
    {id = "mode", type = "button", at = {1, 7, 4, 2}, ch = PI, minutes = 60},
    {id = "out", type = "gauge", at = {5, 1, 2, 4}, title = "Heater", ch = HEATER,
     zones = {{60, "green"}, {85, "amber"}, {100, "red"}}},
    {id = "temp", type = "gauge", at = {7, 1, 2, 4}, title = "Now", ch = TEMP, min = 0, max = 40, color = "orange"},
    -- without ch the script gives the value and gets the new one
    {id = "limit", type = "slider", at = {5, 5, 4, 2}, title = "Fan above", min = 20, max = 35, step = 0.5,
     unit = "°", value = limit},
    {id = "fan", type = "button", at = {5, 7, 4, 2}, options = {"OFF", "AUTO", "FULL"}, value = "AUTO"},
  }
})

local fan = "AUTO"

local function drive_fan()
  local t = z2s.get(TEMP)
  local level = 0
  if fan == "FULL" then level = 100
  elseif fan == "AUTO" and t and t > limit then level = 60 end
  if z2s.get(FAN) ~= level then z2s.set_brightness(FAN, level) end
end

-- runs once, when the finger is lifted
z2s.on_set(PAGE, "limit", function(value)
  limit = value
  drive_fan()
end)

z2s.on_set(PAGE, "fan", function(value)
  fan = value
  drive_fan()
end)

z2s.on(TEMP, "change", drive_fan)
```

### Room plan with touchable lamps

From 1.9.84. A [canvas](lua-api.md#canvas) over your own picture: lamps you can tap, and temperatures in the rooms. Upload the plan as a picture of 480 × 244 pixels with the name `plan` first (see [Images](lua-api.md#images)), then put in your channel numbers and places.

```lua
-- Room plan with lamps on page 1 ("Lua page" in the TFT editor)
local PAGE = 1
local LAMPS = {                 -- id = channel, place in pixels
  salon   = {ch = 0, x = 180, y = 100},
  kitchen = {ch = 4, x = 215, y = 200},
}
local ROOMS = {                 -- thermometer, place in pixels
  {ch = 2, x = 134, y = 32},
}

local function shapes()
  local list = {}
  for id, d in pairs(LAMPS) do
    local on = z2s.get(d.ch)
    list[#list + 1] = {"circle", d.x, d.y, 18, color = on and "amber" or "grey", id = id}
    list[#list + 1] = {"icon", d.x, d.y, "bulb", size = 22, color = "#101820"}
  end
  for _, r in ipairs(ROOMS) do
    local t = z2s.get(r.ch)
    list[#list + 1] = {"text", r.x, r.y, t and string.format("%.1f°", t) or "--", color = "amber"}
  end
  return list
end

z2s.tft_page(PAGE, {title = "Home", gap = 0, background = "plan", blocks = {
  {id = "plan", type = "canvas", at = {1, 1, 4, 4}, opacity = 0, border = false, shapes = shapes()},
}})

local function draw() z2s.tft_set(PAGE, "plan", {shapes = shapes()}) end
for _, d in pairs(LAMPS) do z2s.on(d.ch, "change", draw) end
for _, r in ipairs(ROOMS) do z2s.on(r.ch, "change", draw) end

z2s.on_tap(PAGE, function(page, id, item)
  if LAMPS[item] then z2s.action(LAMPS[item].ch, "toggle") end
end)
```

### Display brightness by a light sensor

The dimmed display follows the light in the room: 2 % in the dark, 40 % from 500 lx. It needs firmware 1.9.102. The square root makes the change even to the eye.

```lua
local LUX = 12                    -- channel of the light sensor
local DARK, BRIGHT = 2, 40        -- dimmed brightness in %
local FULL = 500                  -- lx at which BRIGHT is reached

local function update()
  local lux = z2s.get(LUX)
  if not lux then                 -- no reading: as in the display settings
    z2s.tft_brightness()
    return
  end
  local part = math.min(1, math.sqrt(math.max(0, lux) / FULL))
  z2s.tft_brightness({dimmed = DARK + (BRIGHT - DARK) * part})
end

z2s.on(z2s.GATEWAY, "script_started", update, "tft_light_start")
z2s.on(LUX, "change", update, "tft_light")
```

For fixed hours you don't need a script: see [Display brightness](lua-api.md#display-brightness).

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
