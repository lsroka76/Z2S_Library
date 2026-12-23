-- starts without a key, gets a wrong one, later the right one
print("nokey", z2s.on_message(function(from, name, value) print("got", from, name, value) end))
print("nokey", z2s.send("alpha", "x", 1))
print("short", z2s.setkey("too short"))
local t = 0
function tick()
  t = t + 1
  if t == 5 then z2s.setkey("some other key 1") end
  if t == 85 then z2s.setkey("same key for all") end
end
