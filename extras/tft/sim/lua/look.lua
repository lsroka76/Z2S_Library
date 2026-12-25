-- Fine grid, colours, backgrounds, fonts, texts, touch and z2s.after. Pages 6 to 8; tick1 goes on.
local function V(id, at, t) t.id, t.type, t.at = id, t.type or "value", at return t end
local rooms = {}
for i = 1, 6 do rooms[i] = V("r" .. i, {(i - 1) % 3 * 4 + 1, (i - 1) // 3 * 2 + 1, 4, 2}, {title = "Pokój " .. i, value = 18 + i .. ",5 °C", color = "amber"}) end
rooms[7] = V("wide", {1, 5, 8, 4}, {title = "Zużycie", value = "1 234", sub = "kWh w tym miesiącu", icon = "chart", sub_font = 12})
rooms[8] = V("txt", {9, 5, 4, 8}, {type = "text", font = 12, items = {"Czcionka 12: więcej tekstu w wąskiej kolumnie.", "Drugi akapit"}})
rooms[9] = V("one", {1, 9, 8, 1}, {title = "a", value = "b", border = false})
rooms[10] = V("two", {1, 10, 4, 2}, {title = "Ogród", value = "-3,5 °C", icon = "snow", color = "blue"})
rooms[11] = V("three", {5, 10, 2, 2}, {value = "ON", color = "green", align = "center"})
rooms[12] = V("four", {7, 10, 2, 2}, {type = "icon", icon = "garage"})
local symbols = {"star", "heart", "calendar", "calendar-check", "hourglass", "stopwatch", "lock", "unlock", "key", "shield", "user", "users", "baby", "paw", "bed", "couch", "bath", "shower", "toilet", "utensils", "coffee", "tv", "desktop", "server", "phone", "mobile", "camera", "microphone", "hot", "cold", "drop", "leaf", "tree", "seedling", "solar-panel", "charging-station", "gas", "factory", "car", "bus", "train", "plane", "bicycle", "garage", "cart", "gift", "cake", "church", "school", "recycle", "dumpster", "radiation", "smoking", "chart", "bars", "coins", "wallet", "info", "question", "alert", "check", "cross", "flag", "pin", "globe", "robot", "toggle-on", "toggle-off", "moon-symbol", "sun-symbol", "cloud-symbol", "pills", "broom", "tools", "wrench", "gauge", "sliders", "newspaper", "book", "comment", "thumbs-up", "thumbs-down", "smile", "frown", "hot-tub", "snowplow"}
local function icons(from)
  local b = {}
  for r = 0, 3 do
    local c = {}
    for i = 1, 7 do local n = symbols[from + r * 7 + i] if n then c[#c + 1] = {icon = n, title = n} end end
    if #c > 0 then b[#b + 1] = V("s" .. r, {1, r * 3 + 1, 12, 3}, {type = "cards", cards = c, border = false}) end
  end
  return b
end
local e8 = {}
for i = 1, 8 do e8[i] = V("e" .. i, {i, (i - 1) % 4 * 2 + 1, 1, 2}, {value = i, bg = ({"red", "green", "blue", "violet"})[i % 4 + 1], radius = i * 3, color = "white", align = "center"}) end
e8[9] = V("c", {1, 7, 1, 2}, {type = "icon", icon = "bolt", color = "amber", border = "amber"})
local pages = {
  {grid = 12, blocks = rooms},
  {grid = 8, background_color = "#1A1030", blocks = e8},
  {background = "back", blocks = {V("a", {1, 1, 2, 2}, {title = "Salon", value = "21,5 °C", icon = "sun", opacity = 40, border = false}), V("b", {3, 1, 2, 1}, {title = "Taras", value = "3 °C", opacity = 0, border = false}),
    V("c", {3, 2, 2, 1}, {type = "image", src = "logo"}), V("d", {1, 3, 4, 2}, {type = "cards", bg = "#000000", opacity = 50, radius = 0, border = "blue", cards = {{title = "Pn", value = 1}, {title = "Wt", value = 2}, {title = "Śr", value = 3}}})}},
  {blocks = {V("p4", {1, 1, 2, 2}, {title = "pad 4", value = "12,5", sub = "margines 4", pad = 4}), V("p30", {3, 1, 2, 2}, {title = "pad 30", value = "12,5", sub = "margines 30", pad = 30, radius = 30, border = "green"}),
    V("l", {1, 3, 2, 2}, {type = "list", pad = 24, bg = "#3B2410", rows = {{"Prąd", 5}, {"Gaz", 3}}, label_font = 12}), V("t", {3, 3, 2, 2}, {type = "table", pad = 4, border = false, rows = {{"a", 1}, {"b", 2}}})}},
  {blocks = {V("t1", {1, 1, 2, 2}, {type = "text", items = {{text = {"Jutro ", {"deszcz", color = "blue"}, ", pojutrze ", {"słońce i wiatr", color = "amber"}, " #1 na całym wybrzeżu"}, time = "8:00"}, {text = "zwykły"}}}),
    V("t2", {3, 1, 2, 2}, {type = "text", align = "center", valign = "center", items = {{text = {{"CZERWONY", color = "red"}, "\n", {"ZIELONY", color = "green"}, "\nbiały"}}}}),
    V("t3", {1, 3, 2, 2}, {type = "text", items = {"Linia 1\nLinia 2\n\nLinia 4 po pustej"}}),
    V("t4", {3, 3, 2, 2}, {type = "text", align = "right", font = 22, items = {{text = {"Bardzo długi tekst ", {"który się nie mieści w tym bloku", color = "violet"}, " i kończy się kropkami, bo linii jest za dużo na ten blok"}}}})}},
  {blocks = {V("f1", {1, 1, 2, 2}, {type = "text", fit = true, items = {"Krótko"}}), V("f2", {3, 1, 2, 2}, {type = "text", fit = true, items = {string.rep("Dłuższy tekst zmniejsza się sam. ", 6)}}),
    V("f3", {1, 3, 2, 2}, {type = "list", fit = true, rows = {{"a", 1}, {"b", 2}}}), V("f4", {3, 3, 2, 2}, {type = "list", fit = true, rows = {{"Pierwszy", 1}, {"Drugi", 2}, {"Trzeci", 3}, {"Czwarty", 4}, {"Piąty", 5}, {"Szósty", 6}}})}},
  {blocks = {V("m1", {1, 1, 4, 2}, {type = "text", font_family = "mono", font = 14, items = {"Godz.  Linia  Kierunek\n12:05    151  Dworzec\n12:17      7  Szpital żółć"}}), V("m2", {1, 3, 2, 2}, {font_family = "mono", title = "Licznik", value = "001234,5", change = "+1,2", sub = "€ 12,50 ★ \u{F015}"}),
    V("m3", {3, 3, 2, 2}, {type = "list", font_family = "mono", rows = {{"L1", "231,0 V"}, {"L2", " 29,5 V"}, {"L3", "230,1 V"}}})}},
  {blocks = {V("n1", {1, 1, 2, 2}, {title = "12", title_font = 12, value = "12", font = 12, sub = "sub 22", sub_font = 22}), V("n2", {3, 1, 2, 1}, {title = "Rząd", value = "5", sub = "sub 16", sub_font = 16}),
    V("n3", {3, 2, 2, 1}, {type = "text", font = 12, items = {"≤ ≥ ≠ ≈ ∞ √ Ω α β λ ★ ☆ ♥ ← ↑ → ↓ € ✓ ✗", "● ○ ■ □ ▲ ▼ ☀ ☂ ⚡ ♻ x⁴ H₂O ℃"}}), V("n4", {1, 3, 1, 2}, {title = "Wąski", value = "7", icon = "drop", sub = "sub", sub_font = 16}),
    V("n5", {2, 3, 3, 2}, {type = "cards", font = 12, sub_font = 12, cards = {{title = "A", value = "1", sub = "sub"}, {title = "B", value = "2", value2 = "3", sub = "sub"}, {title = "C", value = "4", icon = "bus", sub = "sub"}}})}},
  {grid = 12, blocks = icons(0)},
  {grid = 12, blocks = icons(28)}}
local i = 0
z2s.on(z2s.GATEWAY, "tick1", function()
  i = i + 1
  local p = pages[i]
  p.title = "Strona " .. i
  assert(z2s.tft_page(6, p))
  if i % 2 == 0 then assert(z2s.tft_title(6, "Nowy tytuł " .. i, "green")) end
end)

-- text width
local function eq(a, b, what) if a ~= b then print("[ERR] " .. what, a, b) end end
eq(z2s.tft_text_width("iii", 16, "mono"), z2s.tft_text_width("WWW", 16, "mono"), "mono")
eq(z2s.tft_text_width(""), 0, "empty")
eq(z2s.tft_text_width("abc\nabcabc", 14), z2s.tft_text_width("abcabc", 14), "two lines")
if z2s.tft_text_width("WWW", 28) <= z2s.tft_text_width("WWW", 12) then print("[ERR] sizes") end
if z2s.tft_text_width("W") <= z2s.tft_text_width("i") then print("[ERR] letters") end

-- touch, page 8
local seen = {}
assert(z2s.tft_page(8, {blocks = {V("big", {1, 1, 4, 4}, {title = "Dotyk", value = "-"})}}))
z2s.on_tap(8, function(p, id, item, hold) seen[#seen + 1] = hold and "hold" or "tap" print("tap", id, item, hold) end)
z2s.on_double_tap(8, function(p, id) seen[#seen + 1] = "double" print("double", id) end)
z2s.on_swipe(8, function(p, dir, id) seen[#seen + 1] = dir print("swipe", dir, id) end)
z2s.on(z2s.GATEWAY, "check_touch", function() eq(table.concat(seen, " "), "tap double hold left right up down", "touch") end)

-- timers
local log = {}
local gone = z2s.after(60, function() log[#log + 1] = "cancelled" end)
z2s.after(500, function() log[#log + 1] = "b" z2s.after(100, function() log[#log + 1] = "c" end) end)
z2s.after(60, function() log[#log + 1] = "a" end)
eq(z2s.cancel(gone), true, "cancel") eq(z2s.cancel(gone), false, "cancel twice") eq(z2s.cancel(nil), false, "cancel nil")
local ids = {}
for k = 1, 14 do ids[k] = assert(z2s.after(1e6, print)) end
eq(select(2, z2s.after(1000, print)), "too many timers", "limit")
for k = 1, 14 do z2s.cancel(ids[k]) end
z2s.on(z2s.GATEWAY, "check_timers", function() eq(table.concat(log, " "), "a b c", "timers") end)

local function bad(t, page)
  t.id, t.at, t.type = "x", t.at or {1, 1, 4, 4}, t.type or "value"
  page = page or {} page.blocks = {t}
  local ok, err = pcall(z2s.tft_page, 7, page)
  print(ok and "[ERR] accepted" or err)
end
bad({at = {5, 1, 1, 1}}) bad({}, {grid = 6}) bad({at = {13, 1, 1, 1}}, {grid = 12}) bad({opacity = 101}) bad({radius = 31}) bad({pad = 3}) bad({border = "blau"}) bad({font_family = "sans"}) bad({font = 13})
bad({type = "list", sub_font = 12}) bad({type = "image", pad = 5}) bad({fit = true}) bad({type = "text", items = {{text = {{"a", colour = "red"}}}}}) bad({type = "text", items = {{text = {true}}}})
print(z2s.tft_title(9, "x")) print(pcall(z2s.after, -1, print)) print(pcall(z2s.after, 100)) print(pcall(z2s.tft_text_width, "a", 13))
