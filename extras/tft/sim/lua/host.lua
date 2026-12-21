-- The faked part of z2s.* for the simulator: clock, location, web answers.
z2s.GATEWAY = 254
function z2s.watch() return true end
function z2s.sun() return {sunrise = 454, sunset = 942, is_day = false} end
function z2s.location() return 50.061, 19.937, 1, true end
-- Monday 21 Dec 2026, 20:15
local T = {hour = 20, minute = 15, second = 0, weekday = 1, day = 21, month = 12, year = 2026, unix = 0}
function z2s.time(f) if f then return T[f] end return T end

local answers = {
  ["current.temperature_2m"] = -3.6, ["current.apparent_temperature"] = -8.1,
  ["current.relative_humidity_2m"] = 86, ["current.pressure_msl"] = 1013.4,
  ["current.wind_speed_10m"] = 14.2, ["current.wind_direction_10m"] = 292,
  ["current.weather_code"] = 85, ["current.is_day"] = 0,
  ["daily.weather_code"] = {85, 73, 2, 0, 3, 61},
  ["daily.temperature_2m_max"] = {-1.1, -1.4, 1.2, 2.0, 4.1, 5.3},
  ["daily.temperature_2m_min"] = {-6.4, -6.2, -7.1, -14.4, 0.2, 2.1},
  ["daily.precipitation_probability_max"] = {90, 80, 10, 0, 20, 100},
  ["hourly.temperature_2m"] = {-3.6, -4.0, -4.4, -4.9, -5.3, -5.6, -5.9, -6.2, -6.4, -6.3, -6.0, -5.4,
                               -4.5, -3.4, -2.3, -1.5, -1.1, -1.2, -1.9, -2.7, -3.3, -3.7, -4.0, -4.4},
  ["hourly.precipitation"] = {0.3, 0.5, 0.6, 0.4, 0.2, 0.1, 0, 0, 0, 0, 0, 0,
                              0, 0, 0, 0, 0.1, 0.2, 0.2, 0.3, 0.4, 0.2, 0.1, 0},
  ["hourly.weather_code"] = {85, 85, 73, 73, 71, 71, 3, 3, 2, 2, 1, 0, 0, 1, 2, 2, 3, 71, 71, 73, 73, 71, 3, 2},
  ["hourly.is_day"] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0},
}

http_fail = ""
local waiting = {}
function z2s.http(req, fn)
  assert(#req.url <= 383, "URL too long")
  assert(#req.json <= 8, "too many json paths")
  if #waiting >= 4 then return nil, "busy" end
  waiting[#waiting + 1] = {req, fn}
  return #waiting
end
function sim_http_next()
  local w = table.remove(waiting, 1)
  if not w then return nil end
  if http_fail ~= "" then return w[2], {ok = false, status = 0, err = http_fail} end
  local r = {ok = true, status = 200, values = {}}
  for _, p in ipairs(w[1].json) do r.values[p] = answers[p] end
  return w[2], r
end
