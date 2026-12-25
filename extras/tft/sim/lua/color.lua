-- Colour blocks, for "./z2s_tft_sim out color"
last = {}
z2s.tft_page(8, {title = "Światła", grid = 8, blocks = {
  {id = "led", type = "color", at = {1, 1, 5, 5}, title = "Pasek LED", ch = 40},
  {id = "white", type = "color", at = {6, 1, 3, 5}, title = "Biel", ch = 40, white = true},
  {id = "own", type = "color", at = {1, 6, 4, 3}, title = "Bez kanału", value = "#FF00FF"},
  {id = "strip", type = "color", at = {5, 6, 4, 2}, value = "green"},
}})
z2s.tft_page(9, {title = "Małe", blocks = {
  {id = "a", type = "color", at = {1, 1, 2, 2}, ch = 40},
  {id = "b", type = "color", at = {3, 1, 2, 2}, title = "Kula", ch = 41},
  {id = "c", type = "color", at = {1, 3, 1, 1}, ch = 40},
  {id = "d", type = "color", at = {2, 3, 2, 1}, title = "Kula", ch = 41},
  {id = "e", type = "color", at = {4, 3, 1, 1}, ch = 7},
  {id = "f", type = "color", at = {1, 4, 2, 1}, value = false, enabled = false},
  {id = "g", type = "color", at = {3, 4, 2, 1}, ch = 43},
}})
z2s.on_set(function(v, id) last[id] = v; print("set", id, v) end)

local function wrong(what, b)
  b.id = "x"; b.type = "color"; b.at = {1, 1, 4, 4}
  local ok, err = pcall(z2s.tft_page, 8, {blocks = {b}})
  if ok then error("no error: " .. what) end
  print("refused " .. what .. ": " .. err)
end
wrong("white without ch", {white = true})
wrong("number as colour", {value = 5})
wrong("min", {min = 5})

z2s.on(z2s.GATEWAY, "tick1", function()
  assert(last.led and last.led:match("^#%x%x%x%x%x%x$"), "colour of a light")
  assert(last.own and last.own ~= "#FF00FF", "colour without a channel")
  assert(last.white == nil and last.strip == nil)
  assert(z2s.tft_set(8, "strip", {value = last.own}))
  print("checks passed")
end)
