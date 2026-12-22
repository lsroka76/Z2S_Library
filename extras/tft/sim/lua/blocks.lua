-- Test script of the simulator: every block type in several sizes, limits
-- and wrong calls. Pages 4, 5 and 6.

z2s.tft_page(4, {title = "Giełda", blocks = {
  {id = "wig", type = "value", at = {1, 1, 2, 2}, title = "WIG20", value = "2 418,55", change = "+1.24%",
   sub = "max 2 431,02", sub2 = "min 2 388,10"},
  {id = "list", type = "list", at = {3, 1, 2, 2}, title = "Kursy", rows = {
    {"EUR/PLN", "4,2731", color = "green"}, {"USD/PLN", "3,6420", color = "red"}, {"BTC", 91250.5}}},
  {id = "ch", type = "chart", at = {1, 3, 4, 2}, title = "WIG20, dziś", mark = 20, note = "17:05", series = {
    {data = {2391, 2388, 2395, 2402, 2399, 2405, 2411, 2408, false, 2410, 2415, 2420, 2431, 2426, 2422,
             2419, 2424, 2420, 2417, 2418.55}, color = "teal"}}},
}})

z2s.tft_page(5, {title = "Wiadomości", title_color = "blue", blocks = {
  {id = "news", type = "text", at = {1, 1, 4, 3}, items = {
    {time = "20:10", text = "Śnieżyca na południu kraju: zamknięte trzy przejścia graniczne, kierowcy czekają nawet 6 godzin", color = "amber"},
    {time = "19:42", time_color = "teal", text = "„Cytat” – rząd przyjął projekt… budżet 12 mld €"},
    {time = "18:55", text = "Skoki narciarskie: drugie miejsce w drużynie"},
    "Wiersz bez godziny"}},
  {id = "a", type = "value", at = {1, 4, 1, 1}, title = "PM2.5", value = 38, color = "amber"},
  {id = "b", type = "value", at = {2, 4, 1, 1}, value = "ON", icon = "bulb", color = "green"},
  {id = "c", type = "value", at = {3, 4, 1, 1}, value = "21.4°"},
  {id = "d", type = "icon",  at = {4, 4, 1, 1}, icon = "wind:225"},
}})

local bars, colors, x = {}, {}, {}
for i = 1, 24 do
  bars[i] = 0.45 + 0.35 * math.sin(i / 3.3)
  colors[i] = bars[i] < 0.25 and "green" or bars[i] > 0.65 and "red" or false
  x[i] = string.format("%02d", i - 1)
end
z2s.tft_page(6, {title = "Energia", blocks = {
  {id = "price", type = "chart", at = {1, 1, 3, 3}, title = "Cena prądu zł/kWh", x = x, mark = 21,
   series = {{data = bars, kind = "bar", colors = colors, color = "blue"}}},
  {id = "now", type = "value", at = {4, 1, 1, 2}, title = "Teraz", icon = "bolt", value = "0,62", change = "+8%", sub = "zł/kWh"},
  {id = "ic", type = "icon", at = {4, 3, 1, 1}, icon = "sun"},
  {id = "row", type = "value", at = {1, 4, 2, 1}, title = "Bojler", icon = "water", value = "54°C", sub = "grzeje od 13:00"},
  {id = "cards", type = "cards", at = {3, 4, 2, 1}, cards = {
    {title = "L1", value = "231 V"}, {title = "L2", value = "229 V"}, {title = "L3", value = "234 V"}}},
}})

-- wrong calls: each must fail with a message, and never touch the pages
local function bad(what, page, t)
  local ok, err = pcall(z2s.tft_page, page, t)
  if ok then print("[ERR] accepted: " .. what) else print(what .. ": " .. err) end
end
bad("page 7", 7, {blocks = {}})
bad("no blocks", 6, {title = "x"})
bad("empty", 6, {blocks = {}})
bad("type", 6, {blocks = {{id = "a", type = "graph", at = {1, 1, 1, 1}}}})
bad("grid", 6, {blocks = {{id = "a", type = "text", at = {4, 1, 2, 1}}}})
bad("overlap", 6, {blocks = {{id = "a", type = "text", at = {1, 1, 2, 2}}, {id = "b", type = "text", at = {2, 2, 1, 1}}}})
bad("same id", 6, {blocks = {{id = "a", type = "text", at = {1, 1, 1, 1}}, {id = "a", type = "text", at = {2, 2, 1, 1}}}})
bad("field", 6, {blocks = {{id = "a", type = "value", at = {1, 1, 1, 1}, colour = "red"}}})
bad("color", 6, {blocks = {{id = "a", type = "value", at = {1, 1, 1, 1}, color = "#12"}}})
bad("time_color", 6, {blocks = {{id = "a", type = "text", at = {1, 1, 1, 1}, items = {{text = "x", time_color = "sky"}}}}})
bad("title_color", 6, {title_color = "sky", blocks = {{id = "a", type = "text", at = {1, 1, 1, 1}}}})
bad("icon", 6, {blocks = {{id = "a", type = "icon", at = {1, 1, 1, 1}, icon = "sunny"}}})
bad("font", 6, {blocks = {{id = "a", type = "text", at = {1, 1, 4, 4}, font = 15}}})
bad("kind", 6, {blocks = {{id = "a", type = "chart", at = {1, 1, 4, 4}, series = {{data = {1}, kind = "pie"}}}}})
bad("rows", 6, {blocks = {{id = "a", type = "list", at = {1, 1, 1, 1}, rows = {"x"}}}})
local ok, err = z2s.tft_set(6, "nope", {value = 1})
if ok or err ~= "no such block" then print("[ERR] tft_set of a missing block") end
