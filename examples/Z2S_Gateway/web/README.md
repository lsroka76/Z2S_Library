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
by the S3 host build, text between `<!--Z2S:C6_ONLY-->` and `<!--Z2S:END_C6_ONLY-->`
only by the C6 build.

## Light and dark theme

`<html class="light">` switches a page to the light theme. A script in the
head of each page sets it from `localStorage.z2sTheme` (the `Theme` button of the
main GUI), or from the system's setting while nothing was picked yet.
Use the variables from `:root` for new colours, or `var(--x,#dark)` with
`--x` set only in `.light`. Text colours that the firmware writes into its
messages (`#f87171`, `#fb923c`, `#fbbf24`, `white`) are changed by the rules
under `.light` in `index.html`; a new one needs a rule there.
`config_update.html` and the TFT layout editor have one theme.
