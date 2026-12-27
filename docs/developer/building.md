# Building

## GitHub Actions

All firmware is built by the **Build Z2S Gateway** workflow (`.github/workflows/unified.yml`). Start it from the repository's `Actions` tab and pick a build mode:

| Mode | What it builds | Release |
| --- | --- | --- |
| `full_release` | All gateway variants, with and without logs | Release |
| `fast_no_logs` | All gateway variants, without logs | Release |
| `devel_logs_only` | All gateway variants, with logs | Devel (pre-release) |
| `devel_s3` | The S3 host (8 MB and 4 MB), with and without logs | Devel (pre-release) |
| `devel_tft` | The S3 builds with the TFT display (16 MB, and 8 MB without OTA), with and without logs | Devel (pre-release) |
| `ncp_only` | The C6 coprocessor | C6 NCP |

`Force Pre-Release` publishes any mode as a Devel pre-release. A release is published only if every build in it succeeded.

Every C6 gateway build includes Lua since 1.9.0 (`-DZ2S_ENABLE_LUA=1` in the C6 flags), switched off at run time by default. The separate `*_lua_*` variants and the `devel_c6_lua` mode were removed.

### Build flags reach C as well as C++

The workflow passes the same flags to `compiler.cpp.extra_flags`, `compiler.c.extra_flags` and `compiler.S.extra_flags`. Keep it that way for any flag that changes a structure or turns code on:

- `Z2S_Lua_Unity.c` is C, so `-DZ2S_ENABLE_LUA=1` given to C++ only fails at link time.
- `SUPLA_DISABLE_LOGS` changes the size of the SRPC parameters in `srpc.c` (C). Given to C++ only, as in 1.8.36 and 1.8.37, the two halves disagree and the gateway can't talk to Supla. `src/z2s_srpc_layout_check.*` now stops such a build at link time.

### Shorter logs in the builds with logs

In the gateway builds with logs the workflow also adds `-include src/z2s_logs_build.h` (with its full path) to the C and C++ flags, to save flash:

- The ESP32 core and the libraries print their log lines in the short format of `src/Z2S_log.h`, without the function name. Only errors show the line number. While diagnostic mode records, it saves these lines too.
- The debug and verbose messages of the Supla library are left out. With `DebugLevel=info` they were never printed, but their texts took up flash. With `DebugLevel=debug` or `verbose` they stay in.

The TFT builds don't get this flag: they have flash to spare, and a C file of LovyanGFX doesn't compile with it. A build without the flag, such as one from the Arduino IDE, works the same, but is bigger.

### Generated headers

Two headers are made from other files, and the workflow checks that they are up to date before compiling:

| Header | Made from | Command |
| --- | --- | --- |
| `examples/Z2S_Gateway/z2s_web_assets.h` | The pages in `examples/Z2S_Gateway/web/` | `python3 tools/gen_web_assets.py` |
| `examples/Z2S_Gateway/z2s_lua_prelude_bc.h` | The Lua prelude in `z2s_lua_prelude.h`, precompiled to bytecode | `python3 tools/gen_lua_prelude.py` (needs a host C compiler) |

After changing a page or the prelude, run the command and commit the header with it. `--check` only checks.

## Building on your own computer

!!! note "This section is still being written"
    It will cover:

    - Arduino IDE or arduino-cli with ESP32 core 3.3.6
    - The custom `boards.txt` and partition files from `partitions/`
    - The libraries and their versions
    - The build flags for each variant (`-DUSE_GEMINI_PROTOCOL=1` and others)
    - `examples/Z2S_Gateway/build_opt.h` (`-fno-exceptions`, which saves about 270 KB of flash on the C6, and `-DSUPLA_INSECURE_DEBUG_INTERFACE=1`, which lets diagnostic mode receive the log lines of the Supla library; it opens no port); the Arduino IDE picks it up by itself
