# Gateway link host test

`run.sh` tests the gateway link on a PC: messages between scripts (`z2s.send`, `z2s.on_message`), remote relays and resent temperature/humidity:

- `test_link_core.cpp`: the protocol (`z2s_link_core.h`) on a simulated network that loses, repeats and reorders packets, with replayed, forged and damaged ones, also for `z2s.send_fast` (only the newest counts).
- `test_remote_core.cpp`: the rules for remote relays and temperature/humidity (`z2s_remote_core.h`) on the same kind of network: gateways that are off, restart, are switched at the same time or only know the old TCP commands. Relay pairs must always end up equal.
- `test_share_core.cpp`: channels on the display of another gateway (`z2s_share_core.h`), over the real link engine on the same kind of network: changes, restarts, lost gateways, old firmware, the channel list, damaged data, and taps (allowed or not, given up in time, never carried out twice or late).
- `sim/remote.cpp`: the real `z2s_link.cpp` and `z2s_remote_link.cpp` in two processes, next to an older gateway (`old_gateway.py`).
- `sim/gateway.cpp`: three gateways as three processes on `127.0.0.x`, with the real `z2s_link.cpp` and `z2s_lua_link.cpp`, Lua, BearSSL and UDP. mDNS is a stub. `check.py` compares their output.

It takes about a minute. It doesn't test the web GUI, the real mDNS or Wi-Fi.
