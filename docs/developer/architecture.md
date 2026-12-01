# Architecture

How the gateway is put together, for anyone reading or changing the code.

!!! note "This page is still being written"
    It will cover:

    - The three firmwares: C6 standalone, S3 host and C6 coprocessor (NCP), and what each runs
    - The Gemini protocol between the S3 host and the coprocessor
    - Devices, channels and the device database (`src/z2s_devices_database.h`)
    - The web GUI (`Z2S_ESPUI`) and its control pool
    - Storage: what is kept in NVS and LittleFS
    - Memory rules: what goes to PSRAM and why `EXT_RAM_BSS_ATTR` does nothing in this core
