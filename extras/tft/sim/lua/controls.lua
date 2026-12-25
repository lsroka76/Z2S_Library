-- Knob, slider, gauge and button without a channel, for "./z2s_tft_sim out controls"
last = {}
z2s.tft_page(2, {title = "Bez kanału", grid = 8, blocks = {
  {id = "k", type = "knob", at = {1, 1, 3, 5}, title = "Pokrętło", min = 0, max = 50, step = 5, value = 20,
   sub = "obroty", mark = 30, zones = {{20, "green"}, {40, "amber"}, {50, "red"}}},
  {id = "s", type = "slider", at = {4, 1, 5, 2}, title = "Suwak", min = -10, max = 10, step = 0.1, value = 1.5, unit = " kW"},
  {id = "s2", type = "slider", at = {4, 3, 3, 1}, value = 40, unit = "%", buttons = false},
  {id = "g", type = "gauge", at = {7, 3, 2, 3}, min = 0, max = 2000, value = 612, sub = "ppm",
   zones = {{800, "green"}, {1400, "amber"}, {2000, "red"}}},
  {id = "off", type = "knob", at = {4, 4, 3, 2}, value = 3, max = 10, enabled = false},
  {id = "t", type = "button", at = {1, 6, 2, 3}, text = "Lampa", value = false},
  {id = "p", type = "button", at = {3, 6, 2, 3}, title = "Brama", text = "Impuls", color = "blue"},
  {id = "o", type = "button", at = {5, 6, 4, 3}, title = "Tryb", options = {"Dom", "Noc", "Urlop"}, value = 2},
}})
z2s.tft_page(3, {title = "Małe i błędne", blocks = {
  {id = "a", type = "knob", at = {1, 1, 1, 1}, value = 5, max = 9},
  {id = "b", type = "slider", at = {2, 1, 1, 1}, value = 5, max = 9},
  {id = "c", type = "gauge", at = {3, 1, 1, 1}, value = 5, max = 9},
  {id = "d", type = "button", at = {4, 1, 1, 1}, options = {"A", "B", "C", "D"}},
  {id = "e", type = "knob", at = {1, 2, 2, 2}, ch = 77},
  {id = "f", type = "knob", at = {3, 2, 2, 2}, ch = 20, title = "Termometr"},
  {id = "h", type = "button", at = {1, 4, 2, 1}, ch = 0, text = "Gniazdko"},
  {id = "i", type = "gauge", at = {3, 4, 2, 1}, title = "Bez wartości"},
}})
z2s.on_set(function(v, id, page) last[page .. id] = v; print("all", v, math.type(v), id, page) end)
z2s.on_set(2, "s", function(v, id) last.s = v; print("slider", v)
  if v > 5 then z2s.tft_set(2, "s", {value = 5}) end
end)

local function wrong(what, f, ...)
  local ok, err = pcall(f, ...)
  if ok then error("no error: " .. what) end
  print("refused " .. what .. ": " .. err)
end
local function page(b) b.id = "x"; b.at = {1, 1, 4, 4}; return {blocks = {b}} end
wrong("max < min", z2s.tft_page, 4, page {type = "knob", min = 5, max = 1})
wrong("step 0", z2s.tft_page, 4, page {type = "knob", step = -1})
wrong("one option", z2s.tft_page, 4, page {type = "button", options = {"A"}})
wrong("no such option", z2s.tft_page, 4, page {type = "button", options = {"A", "B"}, value = "C"})
wrong("zones", z2s.tft_page, 4, page {type = "gauge", zones = {{5, "red"}, {4, "green"}}})
wrong("field", z2s.tft_page, 4, page {type = "gauge", ch = 1, field = "x"})
wrong("knob field", z2s.tft_page, 4, page {type = "knob", minutes = 1})
wrong("value", z2s.tft_page, 4, page {type = "knob", value = "abc"})
wrong("on_set", z2s.on_set, 2, "s", 5)

function sim_checks()                       -- called on "tick5"
  assert(last["2k"] == 25, "knob " .. tostring(last["2k"]))
  assert(math.type(last["2k"]) == "integer")
  assert(last["2t"] == true and last["2p"] == true and last["2o"] == "Urlop")
  assert(last["2s"] == nil and last.s > 5)
  z2s.on_set(2, "s", nil)
  print("checks passed")
end
z2s.on(z2s.GATEWAY, "tick5", function() sim_checks() end)
z2s.on(z2s.GATEWAY, "tick1", function() z2s.tft_set(2, "k", {sub = "nowy opis"}) end)
z2s.on(z2s.GATEWAY, "tick2", function() z2s.tft_set(2, "k", {value = 45}); z2s.tft_set(2, "t", {text = "Lampa!"})
  z2s.tft_set(2, "g", {value = 1700}); z2s.tft_set(2, "o", {value = "Dom"}) end)
z2s.on(z2s.GATEWAY, "tick3", function() z2s.tft_set(2, "k", {max = 100}) end)
