-- full screen: "./z2s_tft_sim out full"
local function plan(page, look)
  look.gap = 0
  look.blocks = {{id = "c", type = "canvas", at = {1, 1, 4, 4}, border = false, radius = 0}}
  assert(z2s.tft_page(page, look))
  local w, h = z2s.tft_size(page, "c")
  local pw, ph = z2s.tft_size(page)
  assert(w == pw and h == ph)
  z2s.tft_set(page, "c", {shapes = {
    {"rect", 0, 0, w, h, color = "blue", width = 2},
    {"line", 0, 0, w - 1, h - 1}, {"line", w - 1, 0, 0, h - 1},
    {"text", w / 2, h / 2, w .. " x " .. h, font = 28, align = "center", valign = "center"},
    {"rect", w - 60, 0, 60, 30, id = "corner", color = "green", opacity = 60},
  }})
  return h
end
assert(z2s.tft_size(1) == 480 and select(2, z2s.tft_size(1)) == 244)      -- nothing there yet
assert(plan(1, {title = "Both"}) == 244)
assert(plan(2, {fullscreen = true}) == 320)
assert(plan(3, {hide_top = true}) == 276)
assert(plan(4, {title = "No menu", hide_bottom = true}) == 288)
assert(plan(5, {title = "Same", fullscreen = true, hide_top = false}) == 288)
assert(z2s.tft_size(2, "nobody") == false)
assert(not pcall(z2s.tft_page, 6, {fullscreen = 1, blocks = {}}))
assert(z2s.tft_page(6, {fullscreen = true, blocks = {
  {id = "k", type = "knob", at = {1, 1, 2, 4}, value = 20},
  {id = "s", type = "slider", at = {3, 1, 1, 4}, value = 30, vertical = true},
  {id = "v", type = "color", at = {4, 1, 1, 4}, value = "#FF0000"}}}))
local w, h = z2s.tft_size(6, "k")
assert(w == 228 and h == 304, w .. " " .. h)
assert(z2s.tft_page(7, {fullscreen = true, grid = 12, gap = 2, blocks = {
  {id = "a", type = "text", at = {1, 1, 12, 1}, items = {"low"}},
  {id = "t", type = "table", at = {1, 2, 12, 11}, columns = {{title = "A"}, {title = "B"}}, rows = {{1, 2}, {3, 4}}}}}))
assert(z2s.tft_page(8, {fullscreen = true, blocks = {
  {id = "v0", type = "slider", at = {1, 1, 1, 4}, value = 100, vertical = true, buttons = false},
  {id = "x", type = "text", at = {2, 1, 3, 4}, items = {"text"}}}}))
z2s.on_tap(function(page, id, item, hold, x, y) print("tap", page, id, item, x, y) end)
z2s.on_swipe(function(page, dir) print("swipe", page, dir) end)
z2s.on_set(function(value, id, page) print("set", page, id, value) end)
