-- Chart axes: own scales with labels on both sides. Page 5; tick1 goes on.
local eur = {4.4795, 4.4631, 4.4612, 4.4701, 4.4540, 4.4502, 4.4330}
local usd = {4.1391, 4.1622, 4.1735, 4.2010, 4.1874, 4.1666, 4.1610}
local x = {"11.12", "14.12", "15.12", "16.12", "17.12", "18.12", "21.12"}
local function with(t, more) for k, v in pairs(more or {}) do t[k] = v end return t end
local function chart(l, r)
  z2s.tft_set(5, "c", {x = x, note = "EUR 4.43  USD 4.16", series = {
    with({name = "EUR", data = eur, color = "white"}, l), with({name = "USD", data = usd, color = "orange"}, r)}})
end
z2s.tft_page(5, {title = "Historia NBP", blocks = {{id = "c", type = "chart", at = {1, 1, 4, 3}}}})
chart()
local steps = {
  function() chart({axis_step = 0.01}, {axis_step = 0.05, axis_decimals = 3}) end,
  function() chart({axis_labels = false}) end,
  function() chart(nil, {axis_labels = false}) end,
  function() chart({min = 4.1, max = 4.5}, {min = 4.1, max = 4.5}) end,
  function() chart(nil, {min = 4.0, max = 4.3}) end,
  function() chart(nil, {kind = "bar", data = {0, 1.2, 3.4, 0, 0.2, 7.5, 2}, axis_step = 2}) end,
  function() chart({data = {5, 5, 5}}, {data = {-3, -3}}) end,
  function() chart({data = {-20000, 135000}}, {data = {0.0001, 0.00037}}) end,
}
local i = 0
z2s.on(z2s.GATEWAY, "tick1", function() i = i + 1 steps[i]() end)
for _, bad in ipairs({{axis_step = 0}, {axis_step = "a"}, {axis_decimals = 5}, {axis_format = "%s"}}) do
  local ok, err = pcall(chart, bad)
  print(ok and "[ERR] accepted" or err)
end
