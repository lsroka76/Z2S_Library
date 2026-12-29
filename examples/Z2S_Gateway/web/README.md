# Web pages served by the gateway

| File | Served at | Used by |
| --- | --- | --- |
| `index.html` | `/` | main GUI (`Z2S_ESPUI.cpp`) |
| `update_center.html` | Update Center path | `ESPAsyncHTTPUpdateServer.cpp` |
| `login.html` | every page address, until the browser is logged in | `Z2S_ESPUI.cpp` |
| `z2s_backup.js` | `/z2s_backup.js` | partition backup dialog (`z2s_web_gui.cpp`) |
| `lua_library.js` | `/lua_library.js` | script list and editor of the Lua tab (`z2s_lua_web_gui.cpp`) |
| `config_update.html` | `/update` in the config mode | `core/HTTPUpdateServer.h` |

The firmware does not contain these files directly: `tools/gen_web_assets.py`
compresses them into `../z2s_web_assets.h`, and the gateway sends them with
`Content-Encoding: gzip`. That saves about 59 KB of flash. `config_update.html`
goes into `core/HTTPUpdateServer.h`, which the build copies into the ESP32 core.

After editing a page, run from the repository root:

    python3 tools/gen_web_assets.py

and commit the page together with the regenerated `z2s_web_assets.h`
or `core/HTTPUpdateServer.h`.
The build checks that the header matches the pages.

Text between `<!--Z2S:S3_ONLY-->` and `<!--Z2S:END_S3_ONLY-->` is sent only
by the S3 host build.
