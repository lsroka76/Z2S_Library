# Building

## GitHub Actions

All firmware is built by the **Build Z2S Gateway** workflow (`.github/workflows/unified.yml`). Start it from the repository's `Actions` tab and pick a build mode:

| Mode | What it builds | Release |
| --- | --- | --- |
| `full_release` | All gateway variants, with and without logs | Release |
| `fast_no_logs` | All gateway variants, without logs | Release |
| `devel_logs_only` | All gateway variants, with logs | Devel (pre-release) |
| `devel_s3` | The S3 host (8 MB and 4 MB), with and without logs | Devel (pre-release) |
| `ncp_only` | The C6 coprocessor | C6 NCP |

`Force Pre-Release` publishes any mode as a Devel pre-release. A release is published only if every build in it succeeded.

## Building on your own computer

!!! note "This section is still being written"
    It will cover:

    - Arduino IDE or arduino-cli with ESP32 core 3.3.6
    - The custom `boards.txt` and partition files from `partitions/`
    - The libraries and their versions
    - The build flags for each variant (`-DUSE_GEMINI_PROTOCOL=1` and others)
