# Install the firmware

Download the firmware from the [GitHub releases page](https://github.com/lsroka76/Z2S_Library/releases) and write it to the board over USB. You only need USB for the first install; boards with 8 MB of flash or more update themselves online after that.

## Pick the right file

Entries named **Release** are stable versions. Entries named **Devel** are test builds for trying fixes early.

Each release has several files. Their names tell you which board they are for:

| File name starts with | Board |
| --- | --- |
| `Z2S_Gateway.4MB.no_OTA` | ESP32-C6 with 4 MB flash |
| `Z2S_Gateway.8MB.OTA` | ESP32-C6 with 8 MB flash or more |
| `Z2S_Gateway.S3_Host.8MB.OTA` | ESP32-S3 host (with a C6 coprocessor) |
| `Z2S_C6_NCP.4MB` | The C6 coprocessor for an S3 host |

The rest of the name tells you what the file contains:

- **`full_version`**: the complete image, including the bootloader and partition table. Write it at address `0x0`. It replaces everything on the board, including the gateway's settings, so use it for the first install.
- **`update_only`**: only the gateway program. Upload it in the gateway's Update Center, or on 4 MB boards write it at address `0x10000`. Your settings, devices and channels stay.

    !!! warning
        Don't write an `update_only` file at `0x10000` on an 8 MB board. These boards have two program slots, and after an online update the gateway may be running from the second one, so the board would keep starting the old version.
- **`logs`** or **`no_logs`**: `logs` builds print detailed messages on the serial port, which helps with debugging. Use `no_logs` for everyday use.

!!! info "4 MB gateways installed before 1.5.0"
    The 4 MB files are named `WARNING_NEW_SIZE` because version 1.5.0 changed the partition layout of 4 MB boards. A gateway installed before 1.5.0 has to be moved to the new layout once; see [Moving a 4 MB gateway](../user-guide/4mb-migration.md).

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

1. Write `Z2S_C6_NCP.4MB.no_logs.full_version.bin` to the C6.
2. Write `Z2S_Gateway.S3_Host.8MB.OTA.no_logs.full_version.bin` to the S3.
3. Connect the boards as shown in [Choose your hardware](hardware.md#connecting-the-two-boards).

## Later updates

On boards with 8 MB of flash or more, use the gateway's Update Center: it checks GitHub for new releases and installs them, for the coprocessor too. See [Updates](../user-guide/updates.md).

On 4 MB boards, write the new `update_only` file at `0x10000` over USB (after the [one-time move](../user-guide/4mb-migration.md) if the gateway was installed before 1.5.0).

Next: [First setup](first-setup.md).
