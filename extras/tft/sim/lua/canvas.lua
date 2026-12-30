-- Canvas block: every shape, errors, a room plan with touch, many shapes
local tick = 0
z2s.tft_page(1, {title = "Shapes", grid = 12, gap = 0, blocks = {
  {id = "c", type = "canvas", at = {1, 1, 12, 12}, border = false, radius = 0, shapes = {
    {"rect", 10, 10, 80, 50, color = "blue"},
    {"rect", 100, 10, 80, 50, color = "green", radius = 12},
    {"rect", 190, 10, 80, 50, color = "amber", width = 3, radius = 8},
    {"circle", 310, 35, 25, color = "red"},
    {"circle", 370, 35, 25, color = "pink", width = 4},
    {"triangle", 410, 60, 440, 10, 470, 60, color = "violet"},
    {"line", 10, 80, 100, 110, color = "white"},
    {"line", 110, 80, 150, 110, 190, 80, 230, 110, color = "teal", width = 5},
    {"arc", 290, 110, 30, -135, 135, color = "grey", width = 8},
    {"arc", 290, 110, 30, -135, 45, color = "orange", width = 8},
    {"arc", 370, 110, 28, 0, 360, color = "green", width = 6},
    {"arc", 440, 110, 28, 0, 90, color = "blue", width = 6},
    {"line", 0, 180, 479, 180, color = "#334155"}, {"line", 240, 150, 240, 243, color = "#334155"},
    {"text", 240, 180, "center ąęś", align = "center", valign = "center", font = 22},
    {"text", 5, 150, "left, top"},
    {"text", 474, 150, "right 12", align = "right", font = 12, color = "amber"},
    {"text", 5, 243, 21.5, valign = "bottom", font = 48},
    {"text", 474, 243, "mono 14", align = "right", valign = "bottom", font = 14, font_family = "mono"},
    {"icon", 170, 215, "bulb", size = 28, color = "amber"}, {"icon", 210, 215, "fire", size = 16, color = "red"},
    {"icon", 290, 215, "rain", size = 40}, {"icon", 350, 215, "sun", size = 64, opacity = 40},
    false,
    {"rect", 60, 30, 80, 60, color = "red", opacity = 40},
    {"circle", 480, 244, 20, color = "white"},
  }},
}})

local W = "#C9CED2"
local on = {salon = true, bedroom = false, kitchen = true}
local lamps = {{"salon", 55, 75}, {"bedroom", 215, 75}, {"kitchen", 95, 185}}
local function plan()
  local s = {
    {"rect", 0, 0, 340, 236, color = "#22303B"},
    {"rect", 0, 0, 170, 120, id = "room1", color = "#5B4334"},
    {"rect", 0, 0, 340, 236, color = W, width = 4}, {"line", 0, 120, 340, 120, color = W, width = 4},
    {"line", 170, 0, 170, 120, color = W, width = 4}, {"line", 130, 120, 130, 236, color = W, width = 4},
    {"text", 10, 8, "SALON", font = 12}, {"text", 180, 8, "SYPIALNIA", font = 12}, {"text", 10, 128, "KUCHNIA", font = 12},
    {"line", 140, 215, 210, 215, 210, 150, 320, 150, color = "orange", width = 3, id = "pipe"},
  }
  for _, l in ipairs(lamps) do
    s[#s + 1] = {"circle", l[2], l[3], 17, color = on[l[1]] and "#FBBF4C" or "#8B98A9", id = l[1]}
    s[#s + 1] = {"circle", l[2], l[3], 17, color = "white", width = 1}
    s[#s + 1] = {"icon", l[2], l[3], "bulb", size = 16, color = "#101820"}
  end
  return s
end
z2s.tft_page(2, {title = "Plan", gap = 4, blocks = {
  {id = "v", type = "value", at = {1, 1, 1, 2}, title = "Salon", value = "21.8°"},
  {id = "plan", type = "canvas", at = {2, 1, 3, 4}, shapes = plan()},
}})
z2s.on_tap(2, function(page, id, item, hold, x, y)
  print("tap", id, item, hold, x, y)
  if on[item] ~= nil then on[item] = not on[item] z2s.tft_set(2, "plan", {shapes = plan()}) end
end)
z2s.on_double_tap(1, function(page, id, item, x, y) print("double", id, item, x, y) end)

local function many(k)
  local s = {}
  for i = 0, 179 do
    s[i + 1] = {"circle", 13 + i % 18 * 26, 12 + i // 18 * 24, 8 + (i + k) % 4, color = i % 2 == 0 and "teal" or "blue", id = "s" .. i}
  end
  return s
end
local bad = {
  {"shape", {{"box", 1, 2, 3, 4}}}, {"number", {{"line", 1, 2, 3}}}, {"pairs", {{"line", 1, 2, 3, 4, 5}}},
  {"nan", {{"rect", 0 / 0, 1, 1, 1}}}, {"field", {{"circle", 1, 1, 1, radius = 3}}}, {"text", {{"text", 1, 1}}},
  {"icon", {{"icon", 1, 1, "nothing"}}}, {"id", {{"rect", 1, 1, 1, 1, id = "much too long an id"}}},
  {"long", {{"text", 1, 1, ("x"):rep(1200)}}}, {"entry", {5}}, {"range", {{"rect", 5000, 1, 1, 1}}},
}
z2s.on(z2s.GATEWAY, "tick1", function()
  tick = tick + 1
  if tick == 1 then
    for _, b in ipairs(bad) do
      local ok, err = pcall(z2s.tft_set, 1, "c", {shapes = b[2]})
      print((ok and "[ERR] accepted " or "") .. b[1] .. ": " .. tostring(err))
    end
    local s = many(0) s[181] = {"line", 1, 1, 2, 2}
    print(pcall(z2s.tft_set, 1, "c", {shapes = s}))
    local ok, err = pcall(z2s.tft_page, 3, {blocks = {{id = "c", type = "canvas", at = {1, 1, 4, 4}, pad = 4}}})
    print((ok and "[ERR] pad " or "") .. tostring(err))
  elseif tick == 2 then
    print(pcall(z2s.tft_set, 1, "c", {shapes = many(0)}))
  elseif tick == 3 then
    z2s.tft_set(1, "c", {shapes = false, title = "Empty"})
  elseif tick == 4 then
    local b = {}
    for i = 0, 11 do b[i + 1] = {id = "c" .. i, type = "canvas", at = {i % 4 + 1, i // 4 + 1, 1, 1}, shapes = many(0)} end
    z2s.tft_page(1, {title = "Twelve", blocks = b})
  end
end)
