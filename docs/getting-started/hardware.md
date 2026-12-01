# Choose your hardware

The gateway runs on an **ESP32-C6**, because that chip has the Zigbee radio. You can use a C6 on its own, or pair it with an **ESP32-S3** that runs the gateway while the C6 only handles Zigbee.

| Setup | Boards | Online updates | Best for |
| --- | --- | --- | --- |
| C6 standalone, 4 MB | One ESP32-C6 with 4 MB flash | No, USB only | Trying it out, small installations |
| C6 standalone, 8 MB | One ESP32-C6 with 8 MB flash or more | Yes | Most users |
| S3 host + C6 coprocessor | ESP32-S3 with 8 MB flash or more and 8 MB octal PSRAM (N8R8, N16R8), plus an ESP32-C6 with 4 MB flash or more | Yes, for both boards | Large installations, Lua scripts |

## C6 standalone

One board does everything: Wi-Fi, the Supla connection, the web GUI and the Zigbee network.

- **4 MB flash** is enough for the gateway, but not for online updates: every update is written over USB.
- **8 MB flash or more** adds online updates from the gateway's Update Center and from Supla Cloud.

## S3 host + C6 coprocessor

The S3 runs the gateway, and the C6 runs a small coprocessor firmware (NCP) that drives the Zigbee radio. The two boards talk over a 2 Mbit/s serial link.

What you gain:

- Much more memory: the S3's 8 MB of PSRAM holds devices, channels, the web GUI and encrypted connections, which leaves room for large installations.
- Lua scripts (S3 only).
- Online updates for both boards from one place.

The S3 build needs **octal PSRAM**, so pick an N8R8 or N16R8 module. Boards with quad PSRAM (N8R2, N16R2) don't work with it.

### Connecting the two boards

| ESP32-S3 | ESP32-C6 | Signal |
| --- | --- | --- |
| GPIO 19 | GPIO 12 | S3 TX → C6 RX |
| GPIO 20 | GPIO 13 | C6 TX → S3 RX |
| GND | GND | Common ground |

These are the native USB pins of both chips (D− and D+), so on each board the link uses the port that's wired to them.

<!-- TODO(vajera): describe the boards and cable you use, how the two boards are powered,
     and which USB port is used for flashing and logs while the link is connected. -->

## The BOOT button

The gateway uses the board's **BOOT** button: GPIO 9 on the C6 and GPIO 0 on the S3. You use it to open the Zigbee network, start the web GUI and enter configuration mode; see [First setup](first-setup.md#the-boot-button).

## What else you need

- A Wi-Fi network on **2.4 GHz** (the ESP32 can't use 5 GHz).
- A [Supla Cloud](https://cloud.supla.org) account, or your own Supla server.
- Zigbee devices from the [Supported devices](../reference/supported-devices.md) list.

Next: [Install the firmware](install.md).
