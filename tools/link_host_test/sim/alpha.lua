local function bad(want, ...)
  local ok, e = pcall(...)
  print("bad", not ok and e:find(want, 1, true) and "ok" or ("WRONG " .. tostring(e)))
end
bad("gateway must be", z2s.send, "", "x", 1)
bad("name must be", z2s.send, "beta", string.rep("n", 32), 1)
bad("name must be", z2s.send, "beta", "a\0b", 1)
bad("longer than 128", z2s.send, "beta", "x", string.rep("x", 129))
bad("value must be", z2s.send, "beta", "x", {})
bad("function expected", z2s.send, "beta", "x", 1, 5)
bad("function expected", z2s.on_message, "x", 5)
bad("function expected", z2s.on_message)
bad("z2s.send_fast: value must be", z2s.send_fast, "beta", "x", {})
bad("longer than 128", z2s.send_fast, "beta", "x", string.rep("x", 129))

local function res(what) return function(ok, err) print("result", what, ok, err) end end
z2s.on_message("pong", function(from, _, v) print("pong", from, v) end)
local steps = {
  function() for _, v in ipairs{21.5, 7, "żółw", "", true, false, -2147483648} do assert(z2s.send("beta", "v", v)) end z2s.send("127.0.0.22", "last", nil, res("values")) end,
  function() z2s.send("127.0.0.23", "early", 1, res("wrong key")) z2s.send("beta.local", "ping", 40, res("ping")) end,
  function() z2s.send("nobody", "x", 1, res("nohost")) z2s.send("gone", "x", 1, res("gone")) end,
  function() z2s.send("beta", "crash", 1, res("crash")) end,
  function() z2s.send("beta", "full", 1, res("full")) z2s.send("beta", "after", 2, res("after")) end,
  function() end, function() end,
  function() z2s.send("beta", "reload", 1, res("reload")) end,
  function() z2s.send("beta", "ping", 50, res("ping2")) end,
  function() z2s.send_fast("nohost", "x", 1) for k = 1, 5 do z2s.send_fast("beta", "newest", k) end end,
  function() end, function() end, function() end, function() end, function() end,
  function() print("fast", z2s.send_fast("nohost", "x", 1)) z2s.send_fast("beta", "bin", "\0\1\255") for k = 2, 4 do z2s.send_fast("beta", "f" .. k, k) end print("fast", z2s.send_fast("beta", "f5", 5)) end,
  function() z2s.send("beta", "off", 1, res("off")) end,
  function() z2s.send("beta", "x", 1, res("nobody")) end,
  function() z2s.send("127.0.0.23", "late", 2, res("right key")) end,
  function() local n, e = 0 for k = 1, 9 do local r, x = z2s.send("gone", "x", k) if r then n = n + 1 else e = x end end print("queued", n, e) end,
}
local t, k = 0, 1
function tick() t = t + 1 if t % 5 == 0 and steps[k] then steps[k]() k = k + 1 end end
