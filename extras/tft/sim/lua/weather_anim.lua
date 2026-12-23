-- anim = "weather": every image that has it. tick1 shows the next four,
-- tick2 the same ones in the other sizes, tick3 greys a stale block.
-- tick5 fills a page with more icons than may move, tick6 with ten
-- busy ones, tick7 is a forecast.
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
-- 5 bells (4 may move), then 7 weather icons (6 are left for them)
z2s.on(z2s.GATEWAY, "tick5", function()
  local cards, b = {}, {}
  for i = 1, 7 do cards[i] = {title = "" .. i, icon = "rain", anim = "weather", value = "1"} end
  for i = 1, 4 do b[i] = {id = "b" .. i, type = "icon", at = {i, 1, 1, 1}, icon = "bell", anim = "pulse"} end
  b[5] = {id = "b5", type = "icon", at = {1, 2, 1, 1}, icon = "bell", anim = "pulse"}
  b[6] = {id = "cards", type = "cards", at = {1, 3, 4, 2}, cards = cards}
  z2s.tft_page(1, {title = "Limit", blocks = b})
end)

-- tick6: ten weather icons, the ones that send the most
z2s.on(z2s.GATEWAY, "tick6", function()
  local cards, b = {}, {}
  for i = 1, 6 do cards[i] = {title = "" .. i, icon = i % 2 == 0 and "showers" or "thunder", anim = "weather", value = "1"} end
  for i = 1, 4 do b[i] = {id = "b" .. i, type = "icon", at = {i, 1, 1, 2}, icon = i % 2 == 0 and "moon" or "sun", anim = "weather"} end
  b[5] = {id = "cards", type = "cards", at = {1, 3, 4, 2}, cards = cards}
  z2s.tft_page(1, {title = "10", blocks = b})
end)

-- tick7: a forecast, now and 5 days
z2s.on(z2s.GATEWAY, "tick7", function()
  local days = {{"Pn", "rain"}, {"Wt", "showers"}, {"Sr", "partly"}, {"Cz", "cloudy"}, {"Pt", "snow"}}
  local cards = {}
  for i, d in ipairs(days) do cards[i] = {title = d[1], icon = d[2], anim = "weather", value = "1" .. i .. "°"} end
  z2s.tft_page(1, {title = "Pogoda", blocks = {
    {id = "now", type = "value", at = {1, 1, 4, 2}, icon = "sun", anim = "weather", title = "Teraz", value = "21°"},
    {id = "days", type = "cards", at = {1, 3, 4, 2}, cards = cards},
  }})
end)

z2s.on(z2s.GATEWAY, "tick4", function() moving = not moving; first = 1 end)
