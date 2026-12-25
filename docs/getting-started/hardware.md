# Choose your hardware

The gateway's Zigbee radio is an **ESP32-C6**. You can use a C6 on its own, or pair it with an **ESP32-S3** that runs the gateway while the C6 only handles Zigbee. An S3 can also run without a C6, as a Supla device without Zigbee.

| Setup | Boards | Online updates | Best for |
| --- | --- | --- | --- |
| C6 standalone, 4 MB | One ESP32-C6 with 4 MB flash | No, USB only | Trying it out, small installations |
| C6 standalone, 8 MB | One ESP32-C6 with 8 MB flash or more | Yes | Most users |
| S3 host + C6 coprocessor | ESP32-S3 with 8 MB flash or more and octal PSRAM (N8R8, N16R8, XIAO ESP32S3), plus an ESP32-C6 with 4 MB flash or more | Yes, for both boards | Large installations, bigger Lua scripts |
| S3 host (quad PSRAM) + C6 coprocessor | ESP32-S3 with quad PSRAM (N8R2, or an ESP32-S3FH4R2 chip with 4 MB flash), plus an ESP32-C6 | The C6 yes, the S3 over USB only | Small S3 boards such as the S3 SuperMini |
| S3 without Zigbee | Any of the S3 boards above, no C6 | As above | Local channels, GPIO sensors, local actions, Lua - see [Running without Zigbee](../user-guide/web-gui.md#running-without-zigbee-s3) |

## C6 standalone

One board does everything: Wi-Fi, the Supla connection, the web GUI and the Zigbee network.

- **4 MB flash** is enough for the gateway, but not for online updates: every update is written over USB.
- **8 MB flash or more** adds online updates from the gateway's Update Center and from Supla Cloud.
- **Lua scripts** work on both from version 1.9.0, but are off by default and limited to 12 KB (8 KB before firmware 1.9.52), because the C6 has no PSRAM. See [Lua scripts](../user-guide/lua.md#turn-lua-on-or-off).

On a **XIAO ESP32C6**, check the antenna setting: by default the gateway uses the board's U.FL socket, so without an external antenna, choose the built-in one. See [C6 antenna](../user-guide/web-gui.md#c6-antenna-xiao-c6).

## S3 host + C6 coprocessor

The S3 runs the gateway, and the C6 runs a small coprocessor firmware (NCP) that drives the Zigbee radio. The two boards talk over a 2 Mbit/s serial link.

What you gain:

- Much more memory: the S3's PSRAM holds devices, channels, the web GUI and encrypted connections, which leaves room for large installations.
- Room for bigger Lua scripts: 128 KB of script and 1 MB of PSRAM for the engine (64 KB and 384 KB on boards with 2 MB of PSRAM). A C6 runs Lua too, with smaller scripts; see [Limits on a C6](../user-guide/lua.md#limits-on-a-c6).
- Online updates for both boards from one place.

The PSRAM type decides which S3 file you install:

- **Octal PSRAM** (modules marked R8, such as N8R8, N16R8 and the XIAO ESP32S3): the `S3_Host.8MB.OTA` files, with online updates.
- **Quad PSRAM** (marked R2, such as N8R2 and the ESP32-S3FH4R2 chip): the `S3_Host.4MB.no_OTA` files. The S3 itself updates over USB only; the C6 coprocessor still updates online from the Update Center.

See [Pick the right file](install.md#pick-the-right-file).

### Connecting the two boards

The C6 end of the link is fixed by its NCP file, and the S3 end is set in the gateway. There are two ways to wire them.

#### Through the USB pins (the usual NCP file)

| ESP32-S3 | ESP32-C6 | Signal |
| --- | --- | --- |
| GPIO 19 (USB D−) | GPIO 12 (USB D−) | S3 TX → C6 RX |
| GPIO 20 (USB D+) | GPIO 13 (USB D+) | C6 TX → S3 RX |
| GND | GND | Common ground |

These are the native USB pins of both chips, so a plain USB cable between the two native USB ports makes the connection. GPIO19/20 are the gateway's default S3 link pins.

- The link takes the native USB port of both boards. Flash and read logs through the boards' other port: the USB-UART port on DevKit boards. A XIAO ESP32C6 has only one USB port, so it gives no logs this way.
- A USB cable carries power only if the S3 puts 5 V on its USB port, and most S3 boards don't. Power the C6 separately, or run a 5V wire from the same supply (see [Power](#power)).

#### Through four wires (the tx16_rx17 NCP file)

The `Z2S_C6_NCP.4MB.tx16_rx17` file links the C6 through GPIO16 and GPIO17 (D6 and D7 on a XIAO ESP32C6). On the S3 you choose the pins under `C6 link pins` on the `Gateway` tab; see [C6 link pins](../user-guide/web-gui.md#c6-link-pins-s3).

| ESP32-S3 | ESP32-C6 | Signal |
| --- | --- | --- |
| C6 link TX GPIO | GPIO 17 (XIAO D7) | S3 TX → C6 RX |
| C6 link RX GPIO | GPIO 16 (XIAO D6) | C6 TX → S3 RX |
| GND | GND | Common ground |
| 5V | 5V | Power for the C6, if both run from one supply |

Good S3 pins:

| S3 board | C6 link TX | C6 link RX |
| --- | --- | --- |
| ESP32-S3-DevKitC-1 (N8R8, N16R8) | GPIO 17 | GPIO 18 |
| XIAO ESP32S3 | GPIO 1 (D0) | GPIO 2 (D1) |

Both USB ports stay free this way: flash and read logs through USB on either board.

!!! tip "First start of a XIAO ESP32S3"
    Until you change the link pins, the S3 uses GPIO19/20, which on the XIAO ESP32S3 are its USB port. So its USB port disappears at the first start: that's expected. Set the pins over Wi-Fi. To flash it over USB later, hold **BOOT** while you plug it in. Don't use the XIAO's D6/D7 for the link: the S3 sends its logs there.

### Wires

The link runs at 2 Mbit/s, so keep the wires short:

- Up to about 15 cm is best; boards side by side or stacked are ideal. Up to about 30 cm works with a ground wire next to the signals. Don't go beyond about 50 cm.
- Run GND next to TX and RX, for example as neighbouring wires of a ribbon cable in the order TX, GND, RX, 5V.
- The wire thickness hardly matters: 0.08-0.25 mm² (AWG 28-24) is fine. Solder the wires for a permanent build; loose Dupont jumpers can make the C6 restart.

The `Gemini UART` line in the gateway's status panel shows `crc_err` and `lost`. If they stay at 0 or barely move over a day, the wiring is good.

### Power

Power both boards from one supply: through the S3's USB and the 5V wire to the C6, or from an external 5 V supply on both 5V pins.

- On many low-cost S3 DevKit clones (N16R8 boards with RST and BOOT next to the module), the 5V pin gives no 5 V out until you bridge the **IN-OUT** pads. Once they're bridged, never feed 5 V into that pin while a USB cable is plugged into the S3.
- Before you plug USB into the C6 while it's powered from the S3, take its 5V wire off, so two supplies don't meet.

### C6 board settings

Set these on the S3's `Gateway` tab once the boards are connected:

| Board | C6 antenna | C6 LED |
| --- | --- | --- |
| ESP32-C6 DevKit, C6 SuperMini | Not a XIAO C6 | RGB (WS2812), GPIO 8 |
| XIAO ESP32C6 | External (U.FL) with an antenna, otherwise Built-in | Plain, on = LOW, GPIO 15 |

See [C6 antenna](../user-guide/web-gui.md#c6-antenna-xiao-c6) and [C6 LED](../user-guide/web-gui.md#c6-led-s3-with-the-c6-coprocessor). The S3's own [status LED](../user-guide/web-gui.md#status-led) is RGB on GPIO 48 on the DevKitC-1 (GPIO 38 on some v1.1 boards), and plain, on = LOW, on GPIO 21 on the XIAO ESP32S3.

<!-- TODO(vajera): add the boards and cable you use yourself, if you want an example setup here. -->

## The BOOT button

The gateway uses the board's **BOOT** button: GPIO 9 on the C6 and GPIO 0 on the S3. You use it to open the Zigbee network, start the web GUI and enter configuration mode; see [First setup](first-setup.md#the-boot-button).

## What else you need

- A Wi-Fi network on **2.4 GHz** (the ESP32 can't use 5 GHz).
- A [Supla Cloud](https://cloud.supla.org) account, or your own Supla server.
- Zigbee devices from the [Supported devices](../reference/supported-devices.md) list.

Next: [Install the firmware](install.md).
