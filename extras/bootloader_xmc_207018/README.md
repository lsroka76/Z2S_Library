# ESP32-S3 bootloader for XMC flash 0x207018

`S3_bootloader.XMC_0x207018.bin` is for ESP32-S3 boards whose 16 MB flash is an XMC XM25QH128AHIG (JEDEC ID `0x207018`). The standard ESP-IDF bootloader doesn't know this ID and restarts forever:

```
E (26) bootloader_flash: XMC flash startup fail
E (26) boot.esp32s3: failed when running XMC startup flow, reboot!
```

How to use it: [Install the firmware](../../docs/getting-started/install.md#esp32-s3-keeps-restarting-xmc-flash-startup-fail).

## What is in it

- ESP-IDF commit `f56bea3d` (Apache-2.0), the one behind arduino-esp32 3.3.6, with [xmc_207018.patch](xmc_207018.patch): the ID check accepts `0x207018` too. As for the other known XMC chips, the special XMC start sequence is then skipped.
- DIO, 80 MHz, 16 MB header. The normal S3 images use QIO. How this chip enables QIO isn't confirmed, so this file stays with DIO; reading code from flash is slower.
- It fits every S3 image of the gateway (4, 8 and 16 MB): this chip is always 16 MB, and the image brings its own partition table.

## Status: experimental

Checked in QEMU with a simulated `0x207018` flash (the standard bootloader loops, this one starts the program). One user reported on 23 Dec 2026 that it works on their board, written and verified with Flash Download Tool 3.9.11 (the first try hung while verifying, the second went through). No long-term test yet. XMC's start sequence for this chip isn't confirmed. ESP-IDF issues: [18947](https://github.com/espressif/esp-idf/issues/18947), [19396](https://github.com/espressif/esp-idf/issues/19396).

## Rebuild

`./build.sh` downloads ESP-IDF, applies the patch and builds the file again. The same sources and tool versions give the same bytes.

SHA-256: `c0648bcbd8682c64378e750741f8e936e9b834639dde158b8326856d9d4c15c6`
