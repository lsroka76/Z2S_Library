-- receiver: checks what arrives, answers by name and by address
local n = 0
z2s.on_message(function(from, name, value, ip)
  print("any", from, name, math.type(value) or type(value), value, ip)
end)
z2s.on_message("ping", function(from, name, value, ip)
  assert(from == "alpha" and ip == "127.0.0.21")
  z2s.send(ip, "pong", value + 1)
  z2s.send(from, "pong", value + 2)
end)
z2s.on_message("reload", function() reload = true end)
z2s.on_message("crash", function() error("handler failed") end)
z2s.on_message("off", function() z2s.on_message(nil) for _, x in ipairs{"ping", "reload", "crash", "full", "off"} do z2s.on_message(x, nil) end end)
z2s.on_message("full", function() z2s.refuse(true) t0 = z2s.ms() end)
function tick() if t0 and z2s.ms() - t0 > 700 then z2s.refuse(false) t0 = nil end end
