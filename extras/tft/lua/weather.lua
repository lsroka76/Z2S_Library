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
