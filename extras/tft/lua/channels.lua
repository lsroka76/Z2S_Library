-- Own page from gateway channels: power history, values, a switch by touch.
-- Set page 3 to "Lua page" in the TFT editor and change the channel numbers.

local PAGE  = 3
local METER = 1      -- electricity meter
local ROOM  = 2      -- temperature and humidity
local PLUG  = 0      -- relay, switched by a tap

local history = {}

z2s.tft_page(PAGE, {title = "Dom", blocks = {
  {id = "power", type = "value", at = {1, 1, 2, 2}, title = "Moc", icon = "bolt", color = "amber"},
  {id = "room",  type = "value", at = {3, 1, 2, 1}, title = "Sypialnia", icon = "thermometer"},
  {id = "plug",  type = "value", at = {3, 2, 2, 1}, title = "Gniazdko TV", sub = "dotknij", icon = "plug"},
  {id = "graph", type = "chart", at = {1, 3, 4, 2}, title = "Moc, ostatnia godzina [W]"},
}})

local function update()
  local p = z2s.get(METER)
  local t, h = z2s.get(ROOM), z2s.get(ROOM, "humi")
  z2s.tft_set(PAGE, "power", {value = p and string.format("%.0f W", p) or false})
  z2s.tft_set(PAGE, "room", {
    value = t and string.format("%.1f°C", t) or false,
    sub   = h and string.format("%.0f%% RH", h) or false,
  })
  history[#history + 1] = p or false              -- false = gap in the line
  if #history > 60 then table.remove(history, 1) end
  z2s.tft_set(PAGE, "graph", {series = {{data = history, color = "amber", min = 0}}})
end

local function plug()
  local on = z2s.get(PLUG)
  z2s.tft_set(PAGE, "plug", {value = on and "ON" or "OFF", color = on and "green" or "grey"})
end

z2s.on(PLUG, "change", plug)
z2s.on(z2s.GATEWAY, "tick60", update)
z2s.on(z2s.GATEWAY, "script_started", function() update(); plug() end)
z2s.on_tap(PAGE, function(page, id)
  if id == "plug" then z2s.action(PLUG, "toggle") end
end)
