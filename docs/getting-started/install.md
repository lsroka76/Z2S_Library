# Install the firmware

Download the firmware from the [GitHub releases page](https://github.com/lsroka76/Z2S_Library/releases) and write it to the board over USB. You only need USB for the first install; boards with 8 MB of flash or more update themselves online after that.

## Pick the right file

Entries named **Release** are stable versions. Entries named **Devel** are test builds for trying fixes early.

Each release has several files. Their names tell you which board they are for:

| File name starts with | Board |
| --- | --- |
| `Z2S_Gateway.4MB.no_OTA` | ESP32-C6 with 4 MB flash |
| `Z2S_Gateway.8MB.OTA` | ESP32-C6 with 8 MB flash or more |
| `Z2S_Gateway.S3_Host.8MB.OTA` | ESP32-S3 with 8 MB flash or more and octal (OPI) PSRAM, such as N16R8 boards or the XIAO ESP32S3, with or without a C6 coprocessor |
| `Z2S_Gateway.S3_Host.4MB.no_OTA` | ESP32-S3 with quad (QSPI) PSRAM, such as boards with an ESP32-S3FH4R2 chip (4 MB flash, 2 MB PSRAM) or N8R2 modules, with or without a C6 coprocessor. Updates over USB only. |
| `Z2S_C6_NCP.4MB` | The C6 coprocessor for an S3 host, linked through its USB pins |
| `Z2S_C6_NCP.4MB.tx16_rx17` | The C6 coprocessor linked through GPIO16/GPIO17 (D6/D7 on a XIAO ESP32C6) instead; see [C6 link pins](../user-guide/web-gui.md#c6-link-pins-s3) |

The rest of the name tells you what the file contains:

- **`full_version`**: the complete image, including the bootloader and partition table. Write it at address `0x0`. It replaces everything on the board, including the gateway's settings, so use it for the first install.
- **`update_only`**: only the gateway program. Your settings, devices and channels stay. On 8 MB boards, upload it in the gateway's Update Center. 4 MB (`no_OTA`) boards have only one program slot, so the Update Center can't install firmware on them, neither from GitHub nor from a file. Write the file over USB at address `0x10000` instead.

    !!! warning
        Don't write an `update_only` file at `0x10000` on an 8 MB board. These boards have two program slots, and after an online update the gateway may be running from the second one, so the board would keep starting the old version.
- **`logs`** or **`no_logs`**: `logs` builds print detailed messages on the serial port and can [record them for a problem report](../user-guide/troubleshooting.md#sending-a-report-of-a-problem), which helps with debugging. Use `no_logs` for everyday use.

!!! tip "Which S3 file?"
    The PSRAM type decides. Modules and chips marked R8 have octal PSRAM: use `S3_Host.8MB.OTA`. Those marked R2 have quad PSRAM: use `S3_Host.4MB.no_OTA`. With the wrong file the gateway runs without PSRAM, so Lua doesn't start.

!!! info "4 MB C6 gateways installed before 1.5.0"
    The 4 MB C6 files are named `WARNING_NEW_SIZE` because version 1.5.0 changed the partition layout of 4 MB boards. A gateway installed before 1.5.0 has to be moved to the new layout once; see [Moving a 4 MB gateway](../user-guide/4mb-migration.md).

The coprocessor firmware for the S3 setup is published in its own release entries, named **C6 NCP**.

## Write the file to the board

You can flash from the browser, with nothing to install:

1. Open [Espressif's web flasher](https://espressif.github.io/esptool-js/) in Chrome or Edge.
2. Connect the board over USB and click `Connect`. If the board doesn't show up, hold **BOOT** while you plug it in.
3. Click `Erase Flash` (first install only).
4. Set `Flash Address` to `0x0`, choose the `full_version` file and click `Program`.
5. When it's done, unplug the board and plug it in again.

Or use [esptool](https://docs.espressif.com/projects/esptool/) from the command line (use `--chip esp32s3` for the S3):

```
esptool.py --chip esp32c6 erase_flash
esptool.py --chip esp32c6 write_flash 0x0 Z2S_Gateway.8MB.OTA.no_logs.full_version.bin
```

### S3 host + C6 coprocessor

Flash both boards before you connect them:

1. Write `Z2S_C6_NCP.4MB.no_logs.full_version.bin` to the C6, or the `tx16_rx17` file if the C6 is wired through its D6/D7 pins.
2. Write `Z2S_Gateway.S3_Host.8MB.OTA.no_logs.full_version.bin` to the S3.
3. Connect the boards as shown in [Choose your hardware](hardware.md#connecting-the-two-boards).

### ESP32-S3 keeps restarting: "XMC flash startup fail"

Some newer S3 boards have an XMC flash chip (XM25QH128AHIG) that the standard bootloader doesn't recognise. The gateway never starts, and the serial port repeats:

```
E (26) bootloader_flash: XMC flash startup fail
E (26) boot.esp32s3: failed when running XMC startup flow, reboot!
```

Replace the bootloader:

1. Check the chip with `esptool.py --chip esp32s3 flash_id`. It has to show `Manufacturer: 20` and `Device: 7018`. Don't use this file with any other chip.
2. Write the S3 `full_version` file as described above, if you haven't yet.
3. Download `S3_bootloader.XMC_0x207018.bin` from the same release and write it at address `0x0`. Don't erase the flash this time.

    ```
    esptool.py --chip esp32s3 write_flash 0x0 S3_bootloader.XMC_0x207018.bin
    ```
4. Unplug the board and plug it in again.

If the flashing tool stops while verifying, check the file with esptool:

```
esptool.py --chip esp32s3 verify_flash 0x0 S3_bootloader.XMC_0x207018.bin
```

Online updates and `update_only` files don't touch the bootloader, so you do this once. After writing a `full_version` file again, repeat step 3.

!!! warning "Experimental"
    This bootloader accepts the new chip but hasn't been tested for long on real boards. Please report how it works for you.

## Later updates

On boards with 8 MB of flash or more, use the gateway's Update Center: it checks GitHub for new releases and installs them, for the coprocessor too. See [Updates](../user-guide/updates.md).

On 4 MB boards, write the new `update_only` file at `0x10000` over USB (after the [one-time move](../user-guide/4mb-migration.md) if the gateway was installed before 1.5.0).

Next: [First setup](first-setup.md).
