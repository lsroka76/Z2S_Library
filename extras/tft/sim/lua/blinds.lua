-- Blind, vertical slider and buttons with a confirmation, for "./z2s_tft_sim out blinds"
last = {}
z2s.tft_page(6, {title = "Rolety i brama", grid = 8, blocks = {
  {id = "a", type = "blind", at = {1, 1, 2, 6}, title = "Salon", ch = 30},
  {id = "b", type = "blind", at = {3, 1, 2, 6}, title = "Bez kanału", value = 20, color = "amber"},
  {id = "c", type = "slider", at = {5, 1, 1, 6}, vertical = true, value = 21, min = 15, max = 25, step = 0.5, unit = "°"},
  {id = "d", type = "slider", at = {6, 1, 2, 6}, vertical = true, title = "Lampa", ch = 4, buttons = true},
  {id = "i", type = "icon", at = {8, 1, 1, 3}, icon = "gate", color = "blue"},
  {id = "j", type = "icon", at = {8, 4, 1, 3}, icon = "fan", color = "green"},
  {id = "gate", type = "button", at = {1, 7, 2, 2}, text = "\u{E101} Brama", confirm = "Na pewno?"},
  {id = "r", type = "button", at = {3, 7, 2, 2}, ch = 0, confirm = true},
  {id = "o", type = "button", at = {5, 7, 4, 2}, options = {"Dom", "Urlop"}, value = "Dom", confirm = "Na pewno wyjeżdżasz?"},
}})
z2s.tft_page(7, {title = "Małe", blocks = {
  {id = "a", type = "blind", at = {1, 1, 1, 2}, ch = 30},
  {id = "b", type = "blind", at = {2, 1, 1, 1}, ch = 30},
  {id = "c", type = "blind", at = {3, 1, 1, 2}, title = "Lampa", ch = 4},
  {id = "d", type = "slider", at = {4, 1, 1, 4}, vertical = true, value = false},
  {id = "e", type = "blind", at = {1, 3, 3, 2}, title = "Szeroka", ch = 32, enabled = false},
}})
z2s.on_set(function(v, id) last[id] = v; print("set", id, v) end)

local function wrong(what, b)
  b.id = "x"; b.at = {1, 1, 4, 4}
  local ok, err = pcall(z2s.tft_page, 8, {blocks = {b}})
  if ok then error("no error: " .. what) end
  print("refused " .. what .. ": " .. err)
end
wrong("blind with min", {type = "blind", min = 5})
wrong("knob vertical", {type = "knob", vertical = true})
wrong("vertical = 1", {type = "slider", vertical = 1})
wrong("knob confirm", {type = "knob", confirm = true})

z2s.on(z2s.GATEWAY, "tick1", function()
  assert(last.a == "stop", "stop with a channel")
  assert(last.b == "stop", "stop without a channel")
  assert(last.c > 21 and last.c <= 25, "vertical slider")
  assert(last.gate == nil, "one tap is not enough")
end)
z2s.on(z2s.GATEWAY, "tick2", function() assert(last.gate == true, "second tap"); assert(z2s.get(3, "temperature") > 0) end)
z2s.on(z2s.GATEWAY, "tick3", function() assert(last.o == nil, "option without the second tap") end)
z2s.on(z2s.GATEWAY, "tick4", function() assert(last.o == "Urlop", "option"); print("checks passed") end)
