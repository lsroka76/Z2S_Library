-- Moving icons on page 1. tick1 draws one block again: its icon goes on.
local function fails(what, f, ...)
  local ok, err = pcall(f, ...)
  if ok or not tostring(err):find(what, 1, true) then print("[ERR] expected: " .. what .. ", got " .. tostring(err)) end
end

z2s.tft_page(1, {title = "Animacje", blocks = {
  {id = "bell",  type = "icon",  at = {1, 1, 1, 2}, icon = "bell", color = "red", anim = "pulse", sub = "Alarm"},
  {id = "warn",  type = "value", at = {2, 1, 2, 2}, icon = "warning", color = "amber", anim = "blink", title = "Bateria", value = "8%"},
  {id = "load",  type = "icon",  at = {4, 1, 1, 2}, icon = "refresh", color = "blue", anim = "spin", sub = "Pobieram"},
  {id = "cards", type = "cards", at = {1, 3, 4, 2}, cards = {
    {title = "Dzis", icon = "sun", anim = "spin", value = "21°"},
    {title = "Jutro", icon = "rain", anim = "pulse", value = "14°"},   -- the fifth: stays still
    {title = "Sroda", icon = "snow", value = "-1°"},
  }},
}})

fails("anim must be", z2s.tft_set, 1, "bell", {anim = "jump"})
fails("anim must be", z2s.tft_set, 1, "bell", {anim = true})
fails("unknown field", z2s.tft_set, 1, "cards", {anim = "spin"})

local n = 0
z2s.on(z2s.GATEWAY, "tick1", function()
  n = n + 1
  z2s.tft_set(1, "warn", {value = n .. "%"})
end)
