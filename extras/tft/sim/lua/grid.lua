-- Table and calendar blocks. Page 6; tick1 goes on.
local function T(id, at, t) t.id, t.type, t.at = id, "table", at return t end
local function C(id, at, t) t.id, t.type, t.at = id, "calendar", at return t end
local rates = {{"EUR", "4,2731", {"+0,4%", color = "green"}}, {"USD", "3,6420", {"-0,2%", color = "red"}}, {"CHF", "4,5102", "0,0%"}, {"GBP", "5,1207", {"+1,1%", color = "green"}}}
local hours = {}
for r = 1, 12 do
  hours[r] = {string.format("%02d:00", r - 1)}
  for c = 2, 8 do hours[r][c] = {(r * c) % 17, bg = (r * c) % 17 > 12 and "#5B1D1D" or (r * c) % 17 < 5 and "#14432A" or nil} end
end
local xmas = {"01-01", "01-06", "05-01", "05-03", "08-15", "11-01", "11-11", "12-24", "12-25", "12-26", "2026-04-05", "2026-04-06", "2027-03-28", "2027-03-29"}
local pages = {
  {T("a", {1, 1, 4, 4}, {title = "Kursy walut", columns = {{title = "Waluta"}, {title = "Kurs", align = "right"}, {title = "Zmiana", align = "right"}}, rows = rates})},
  {T("a", {1, 1, 4, 4}, {columns = {{title = "Godz."}, {title = "Pn"}, {title = "Wt"}, {title = "Śr"}, {title = "Cz"}, {title = "Pt"}, {title = "So", color = "blue"}, {title = "Nd", color = "red"}},
     align = "center", lines = "all", rows = hours})},
  {T("a", {1, 1, 2, 4}, {title = "Szerokości", columns = {{width = 3}, {width = 1, align = "right"}}, rows = {{"Bardzo długa nazwa licznika", 12}, {"Gaz", "3,1"}, {"Woda ciepła", "0,4", color = "blue"}, {"Suma", "15", bg = "#1E3A5F"}}}),
   T("b", {3, 1, 2, 2}, {rows = {{"L1", "231 V"}, {"L2", "229 V"}}, valign = "bottom"}),
   T("c", {3, 3, 2, 2}, {font = 22, lines = "none", rows = {{{"21,5", align = "center", color = "amber"}, {"48 %", align = "right"}}, {"19,0"}}})},
  {T("a", {1, 1, 4, 2}, {title = "Wąsko", rows = {{"Pierwsza długa kolumna z tekstem", "druga też całkiem długa kolumna", "3", "czwarta kolumna"}, {"a", "b", "c", "d"}}}),
   T("b", {1, 3, 1, 1}, {rows = {{"a", 1}, {"b", 2}, {"c", 3}}}), T("c", {2, 3, 1, 2}, {}), T("d", {3, 3, 2, 2}, {title = "Puste", columns = {{title = "A"}, {title = "B"}}})},
  {C("cal", {1, 1, 4, 4}, {lang = "pl", holidays = xmas, marks = {"2026-12-28", {"2026-12-25", color = "violet"}, {"12-06", color = "green"}}})},
  {C("cal", {1, 1, 4, 4}, {lang = "pl", months = 3, holidays = xmas, today_color = "green", saturday_color = "blue", week_numbers = true})},
  {C("cal", {1, 1, 2, 4}, {month = "2026-02", title = "Ferie", nav = false, marks = {"2026-02-16", "2026-02-17"}}), C("two", {3, 1, 2, 4}, {months = 2, lang = "pl"})},
  {C("cal", {1, 1, 4, 4}, {months = 4, week_numbers = true}), },
  {C("cal", {1, 1, 2, 3}, {font = 14}), C("b", {3, 1, 2, 2}, {}), C("c", {3, 3, 2, 1}, {}), C("d", {1, 4, 1, 1}, {}), C("e", {3, 4, 2, 1}, {title = "x", months = 4})}}
local i = 0
z2s.on(z2s.GATEWAY, "tick1", function() i = i + 1 assert(z2s.tft_page(6, {title = "Tabela " .. i, blocks = pages[i]})) end)
z2s.on_tap(6, function(page, id, item, hold, extra) print("TAP", id, item, hold, extra) end)
local function bad(t)
  t.id, t.at = "x", {1, 1, 4, 4}
  local ok, err = pcall(z2s.tft_page, 7, {blocks = {t}})
  print(ok and "[ERR] accepted" or err)
end
local wide, big = {}, {}
for k = 1, 13 do wide[k] = k end
for r = 1, 14 do big[r] = {1, 2, 3, 4, 5, 6, 7, 8, 9} end
bad {type = "table", rows = {wide}}
bad {type = "table", rows = big}
bad {type = "table", rows = {{{"a", colour = "red"}}}}
bad {type = "table", rows = {"a"}}
bad {type = "table", columns = {{width = 0}}}
bad {type = "table", lines = "both"}
bad {type = "calendar", month = "2026-13"}
bad {type = "calendar", month = "12.2026"}
bad {type = "calendar", holidays = {"24.12"}}
bad {type = "calendar", marks = {{"2026-2-3"}}}
bad {type = "calendar", months = 5}
bad {type = "calendar", lang = "de"}
bad {type = "calendar", nav = "no"}
-- long texts: cut, not lost memory
local long = {}
for r = 1, 14 do long[r] = {} for c = 1, 8 do long[r][c] = string.rep("ż", 30) end end
assert(z2s.tft_page(7, {blocks = {{id = "t", type = "table", at = {1, 1, 4, 4}, rows = long}}}))
assert(z2s.tft_set(7, "t", {lines = "all"}) and z2s.tft_set(7, "t", {rows = {}}) and z2s.tft_set(7, "t", {rows = long}))
