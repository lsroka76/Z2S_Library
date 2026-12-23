# Gateway link host test

`run.sh` tests the messages between gateways (`z2s.send`, `z2s.on_message`) on a PC:

- `test_link_core.cpp`: the protocol (`z2s_link_core.h`) on a simulated network that loses, repeats and reorders packets, with replayed, forged and damaged ones.
- `sim/`: three gateways as three processes on `127.0.0.x`, with the real `z2s_link.cpp` and `z2s_lua_link.cpp`, Lua, BearSSL and UDP. mDNS is a stub. `check.py` compares their output.

It takes about 40 seconds. It doesn't test the web GUI, the real mDNS or Wi-Fi.
