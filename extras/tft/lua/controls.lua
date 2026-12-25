-- Control page for a TFT display: a PI controller (Calculated GPM) that drives a
-- Local PWM, and a fan with a rule of its own.
-- Set the layout of page PAGE to "Lua page" in the TFT editor first.
local PAGE   = 1
local PI     = 22      -- Calculated GPM: PI or PID controller
local HEATER = 21      -- Local PWM it drives
local TEMP   = 20      -- its thermometer
local FAN    = 4       -- dimmer or Local PWM

local limit = 26       -- fan on above this temperature

z2s.tft_page(PAGE, {
  title = "Greenhouse",
  grid = 8,
  blocks = {
    -- with ch the display reads and sets the channel itself
    {id = "set", type = "knob", at = {1, 1, 4, 6}, title = "Temperature", ch = PI, min = 10, max = 30},
    {id = "mode", type = "button", at = {1, 7, 4, 2}, ch = PI, minutes = 60},
    {id = "out", type = "gauge", at = {5, 1, 2, 4}, title = "Heater", ch = HEATER,
     zones = {{60, "green"}, {85, "amber"}, {100, "red"}}},
    {id = "temp", type = "gauge", at = {7, 1, 2, 4}, title = "Now", ch = TEMP, min = 0, max = 40, color = "orange"},
    -- without ch the script gives the value and gets the new one
    {id = "limit", type = "slider", at = {5, 5, 4, 2}, title = "Fan above", min = 20, max = 35, step = 0.5,
     unit = "°", value = limit},
    {id = "fan", type = "button", at = {5, 7, 4, 2}, options = {"OFF", "AUTO", "FULL"}, value = "AUTO"},
  }
})

local fan = "AUTO"

local function drive_fan()
  local t = z2s.get(TEMP)
  local level = 0
  if fan == "FULL" then level = 100
  elseif fan == "AUTO" and t and t > limit then level = 60 end
  if z2s.get(FAN) ~= level then z2s.set_brightness(FAN, level) end
end

-- runs once, when the finger is lifted
z2s.on_set(PAGE, "limit", function(value)
  limit = value
  drive_fan()
end)

z2s.on_set(PAGE, "fan", function(value)
  fan = value
  drive_fan()
end)

z2s.on(TEMP, "change", drive_fan)
