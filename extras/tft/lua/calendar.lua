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
