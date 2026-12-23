-- anim = "weather": every image that has it. tick1 shows the next four,
-- tick2 the same ones in the other sizes, tick3 greys a stale block.
local ICONS = {"clear", "clear-night", "partly", "partly-night", "cloudy", "fog", "drizzle", "rain",
               "sleet", "snow", "showers", "showers-night", "snow-showers", "snow-showers-night",
               "thunder", "hail", "wind", "sunrise", "umbrella", "wind:90"}
local first, moving = 1, true

local function anim() return moving and "weather" or false end

local function show()
  local b = {}
  for i = 0, 3 do
    b[i + 1] = {id = "i" .. i, type = "icon", at = {i + 1, 1, 1, 2}, icon = ICONS[first + i], anim = anim()}
  end
  z2s.tft_page(1, {title = "Pogoda", blocks = b})
end

local function sizes()
  z2s.tft_page(1, {title = "Pogoda", blocks = {
    {id = "big", type = "icon", at = {1, 1, 1, 2}, icon = ICONS[first], anim = anim()},
    {id = "now", type = "value", at = {2, 1, 2, 2}, icon = ICONS[first + 1], anim = anim(), title = "Teraz", value = "21°"},
    {id = "low", type = "value", at = {4, 1, 1, 1}, icon = ICONS[first + 2], anim = anim(), value = "8"},
    {id = "cards", type = "cards", at = {1, 3, 4, 2}, cards = {
      {title = "Dzis", icon = ICONS[first + 3], anim = anim(), value = "21°"},
      {title = "Jutro", icon = "rain", value = "14°"},
    }},
  }})
end

z2s.on(z2s.GATEWAY, "tick1", function() show(); first = (first + 4 > #ICONS) and 1 or first + 4 end)
z2s.on(z2s.GATEWAY, "tick2", function() sizes(); first = (first + 4 > #ICONS) and 1 or first + 4 end)
z2s.on(z2s.GATEWAY, "tick3", function() z2s.tft_set(1, "i0", {stale = 1}) end)
z2s.on(z2s.GATEWAY, "tick4", function() moving = not moving; first = 1 end)
