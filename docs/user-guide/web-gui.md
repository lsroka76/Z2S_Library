# Web GUI

The gateway has its own web interface, the **Z2S control panel**. Open it at `http://` followed by the gateway's IP address, or at `http://Z2S_gateway.local` if your computer supports mDNS.

The GUI starts on its own after the start delay set in [First setup](../getting-started/first-setup.md#3-fill-in-the-configuration-page). If it's set not to start, click the gateway's **BOOT** button 5 times quickly.

## Tabs

| Tab | What it's for |
| --- | --- |
| `Gateway` | Status and memory panel, the mDNS name, the location used for sunrise and sunset, which tabs to show, the Update Center and Zigbee OTA files |
| `WiFi & Supla credentials` | Wi-Fi network, Supla server and e-mail |
| `ZigBee settings` | Pairing, radio power and channel, install codes, Zigbee factory reset |
| `ZigBee devices` | Paired devices: names, signal (RSSI), firmware version, battery limits, removing devices, Zigbee OTA updates |
| `Supla channels` | Channel names and functions, flags, keepalive, timeout and refresh times, channel parameters |
| `Local actions` | Rules that run on the gateway itself, without Supla Cloud |
| `Pushover` | Pushover account and notification messages |
| `Clusters & Attributes` | Low-level Zigbee tools: read and write attributes, configure reporting, send commands |
| `Advanced devices` | Extra settings for Sonoff water valves, the Tuya gas detector and the Moes alarm siren |
| `Tuya custom cluster (0xEF00) devices` | Read and send Tuya datapoints |
| `Switchbot channels` | SwitchBot devices controlled through the SwitchBot cloud |
| `IR remote devices` | Learn and send infrared codes |
| `Lua` | Lua scripts (S3 host only) |

`Advanced devices` only shows the panels for device types you have paired.

<!-- TODO(vajera): check the one-line descriptions, especially SwitchBot. -->

## Changing the Zigbee channel

On the `ZigBee settings` tab, enter a channel (11 to 26) and press **Change**. The gateway asks you to press **Change** again within 30 s, then moves the running network to the new channel. Devices stay paired.

- Mains-powered devices (plugs, bulbs, relays) switch right away.
- Battery devices miss the switch and find the network again after their next failed poll. A device that reports rarely can stay offline until its next report, or until you press its button.
- A few older devices never look for the network on other channels. Re-pair only those. Don't remove them from the gateway first: their channels and local actions stay unchanged.

Press **Read** about 25 s later to see the result. The new channel is also saved, so a network formed later (after a Zigbee factory reset) uses it too. If Zigbee isn't running, **Change** only saves the channel for that later network.

From telnet, `CHANGE-ZIGBEE-CHANNEL <channel> CONFIRM` does the same, and `GET-ZIGBEE-PRIMARY-CHANNEL` shows the result.

!!! note "S3 gateway"
    On the S3 the change runs on the C6 coprocessor. Update the C6 NCP firmware together with the S3 firmware; an older NCP doesn't support it.

## Choosing which tabs to show

Every tab costs memory and makes the GUI slower to load, especially on phones, so show only the ones you need. There are two ways to choose:

- **GUI start mode**, on the configuration page: a preset set of tabs.
- **One switch per tab** under `Select GUI tabs (requires restart)` on the `Gateway` tab, for any combination. Once you use these switches, they take the place of the preset; the change applies after a restart.

| GUI start mode | Tabs |
| --- | --- |
| No GUI on start | None, until you start it with the BOOT button |
| Minimal GUI | Gateway, credentials, ZigBee settings |
| Standard GUI | Minimal + devices, channels, local actions, Pushover |
| Extended GUI | Standard + Clusters & Attributes |
| Full GUI | Extended + Tuya custom cluster |
| Full GUI + AD | Full + Advanced devices |
| Full GUI + SB | Full + SwitchBot, without Pushover |
| Standard GUI + AD | Standard + Advanced devices |
| Developer GUI | Gateway, ZigBee settings, Clusters & Attributes, Advanced devices, Tuya custom cluster |
| Supla GUI | Gateway, credentials, channels, local actions, Pushover |

The list on the configuration page has a few more combinations of these tabs. No preset includes the `IR remote devices` tab; turn it on with its switch on the `Gateway` tab.

## Opening the GUI from more than one device

<!-- TODO(vajera): explain what happens with two open browser tabs or devices, and how
     to stop the GUI to free memory. -->
