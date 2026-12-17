# Z2S Gateway

Z2S is a gateway between Zigbee devices and [SUPLA](https://www.supla.org). It runs on an ESP32-C6, the chip with the Zigbee radio, and connects your Zigbee sensors, switches, lights and thermostats directly to Supla Cloud or your own Supla server. You don't need zigbee2mqtt, an MQTT broker or a separate computer.

## What it does

- Acts as a Zigbee coordinator: your Zigbee devices pair with the gateway, not with a vendor hub.
- Creates a Supla channel for each device function, so a temperature and humidity sensor shows up in the Supla app like any other Supla device.
- Works in both directions: readings go to Supla, and switching, dimming or thermostat changes come back to the device.
- Has its own web GUI for devices, channels, local actions, notifications and low-level Zigbee tools.
- Runs automations on the gateway itself, without the internet: local actions, and Lua scripts on both the S3 and the C6.
- Updates itself online from GitHub releases (on boards with 8 MB of flash or more).

## Where to start

<div class="grid cards" markdown>

- **New to Z2S?** Start with [Choose your hardware](getting-started/hardware.md), then follow the Getting started pages in order.
- **Is my device supported?** Check the [Supported devices](reference/supported-devices.md) list, generated from the gateway's own database.
- **Something not working?** See [Troubleshooting](user-guide/troubleshooting.md), or ask on the [Supla forum](https://forum.supla.org/viewforum.php?f=127).

</div>

## Help and feedback

- Discussion and support: the [Z2S section of the Supla forum](https://forum.supla.org/viewforum.php?f=127).
- Bugs and missing devices: [GitHub issues](https://github.com/lsroka76/Z2S_Library/issues).
- Firmware downloads: [GitHub releases](https://github.com/lsroka76/Z2S_Library/releases).

!!! tip "Reading in another language"
    These docs are written in English. Your browser can translate them (in Chrome or Edge: right-click → **Translate**). GUI labels and code stay in English, so they match what you see on the gateway's screens.
