# Web GUI

The gateway has its own web interface, the **Z2S control panel**. Open it at `http://` followed by the gateway's IP address, or at `http://Z2S_gateway.local` if your computer supports mDNS.

The GUI starts on its own after the start delay set in [First setup](../getting-started/first-setup.md#3-fill-in-the-configuration-page). If it's set not to start, click the gateway's **BOOT** button 5 times quickly.

## Tabs

| Tab | What it's for |
| --- | --- |
| `Gateway` | General information and the status panel, the mDNS name, the location used for sunrise and sunset, the [password](#password), restoring the Supla identity, [diagnostic mode](troubleshooting.md#sending-a-report-of-a-problem) (`logs` builds), running without Zigbee (S3), the status LED, the [gateway link](local-channels.md#gateway-link), which tabs to show, the `Lua scripting` and [`SupLAN`](suplan.md) switches, the Update Center and Zigbee OTA files |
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
| `Lua` | Lua scripts; shown when `Lua scripting` is on (see [Lua scripts](lua.md#turn-lua-on-or-off)) |

`Advanced devices` only shows the panels for device types you have paired.

<!-- TODO(vajera): check the one-line descriptions, especially SwitchBot. -->

## Light and dark theme

The `Theme` button at the top of the page switches between the light and the dark theme. The browser remembers your choice, also for the login page and the Update Center. Until you click it, the GUI follows the light or dark setting of your computer or phone. The TFT layout editor is always dark.

## Password

Without a password, anyone in your network can open the GUI and change the gateway. An orange bar at the top reminds you until you set one or click `Hide`.

To set a password, open the `Gateway` tab and go to `Security`. Type it twice (6-32 characters) and click `Save`. From then on:

- every browser asks for it once and stays logged in for 30 days, also after the gateway restarts. `Log out` is at the top of the page;
- the Update Center, file uploads and direct addresses such as `/partition` need the login too;
- the [telnet console](../reference/telnet.md) asks for the same password.

Saving another password, or clicking `Remove`, logs out every browser. After 5 wrong passwords the gateway refuses all logins for 30 seconds, then for longer, up to 8 minutes. Browsers that are logged in keep working.

**Forgot the password?** Hold the BOOT button for 5 seconds, or switch the power on 4 times, each within 10 seconds. The gateway starts its own Wi-Fi network, as in [First setup](../getting-started/first-setup.md#2-connect-to-the-gateways-network). Join it, open `http://192.168.4.1`, and fill in `NEW GATEWAY PASSWORD`, or type `clear` there to remove it. Your devices and settings stay.

!!! note
    The GUI uses plain HTTP, so the password is not encrypted on its way through your network. Don't use one that you use elsewhere, and don't open the gateway to the internet: use a VPN.

Updating from an older version doesn't set a password. A telnet password you already have keeps working until you set a gateway password.

The `Telnet console` switch in the same panel closes port 23.

## General information and status

The top of the `Gateway` tab shows two panels.

`General information` shows the firmware versions and the gateway's **Supla GUID**, the number Supla Cloud knows the gateway by. If the gateway's identity is locked, a red line starting with `IDENTITY LOCKED` appears under it; see [Backups and the Supla identity](backup-identity.md#locked-identity).

`Status` refreshes by itself. Besides memory, CPU, local time, sunrise and sunset, it shows:

| Line | What it tells you |
| --- | --- |
| `FreeHeap`, `MinimalFreeHeap`, `MaxAllocHeap` | Free internal RAM now, the lowest it has been since the start, and the largest free block. The encrypted Supla connection needs a block of about 17 KB each time it reconnects, so on a C6 `MaxAllocHeap` should stay well above 17,000 B. |
| `Last restart` | Why the gateway started last time, and how many restarts were caused by a supply voltage that was too low (brownouts) or by a crash (since 1.9.74). See [The gateway restarts by itself](troubleshooting.md#the-gateway-restarts-by-itself) |
| `Last config mode` | Why the gateway was in configuration mode, and how many restarts ago (since 1.9.78). Shown for 10 restarts after it; see [The LED blinks very fast and the gateway is offline](troubleshooting.md#the-led-blinks-very-fast-and-the-gateway-is-offline) |
| `Saved channel states` | Whether the channel states saved by Supla (relay states, counters, thermostat settings) were restored at the last start, and how much of their storage they use |
| `Supla config` | How big the gateway's Supla settings file is; see [The Supla settings file](backup-identity.md#the-supla-settings-file) |
| `SupLAN` | Shown when [SupLAN](suplan.md) is on: whether the server accepted the gateway, and the channels of other devices it uses |
| `GUI` | How many GUI windows are open, the most allowed, and the memory the GUI's text buffers use |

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

## Running without Zigbee (S3)

An S3 board without the C6 coprocessor can work as a Supla device without Zigbee: local channels, GPIO sensors, local actions, Pushover and Lua all work. Turn on `Run without Zigbee coprocessor (C6 NCP)` under `C6 coprocessor` on the `Gateway` tab, or choose `NONE` under `ZIGBEE COPROCESSOR` on the configuration page, then restart the gateway.

With the switch on, the gateway:

- never opens the link to the C6, so GPIO19 and GPIO20 stay free. On boards such as the XIAO ESP32S3 these are the USB port's pins.
- doesn't wait for the C6 at start-up and starts the GUI with your selected tabs as soon as Wi-Fi is connected. The `Supla GUI` start mode shows just the tabs a device without Zigbee needs.
- leaves the C6 out of the Update Center.

Zigbee controls that are still shown do nothing. Turn the switch off again to use a C6.

## C6 link pins (S3)

The S3 talks to the C6 coprocessor over a two-wire serial link. By default it uses GPIO19 and GPIO20, the S3's own USB pins, so the C6 can be connected with a USB cable. While the link runs, the S3's USB port doesn't work.

To keep USB free, for example on an S3 SuperMini whose only USB port is on those pins, wire the C6 to two other S3 pins and set them under `C6 coprocessor` on the `Gateway` tab (`C6 link TX GPIO`, `C6 link RX GPIO`, then `Save`), or on the configuration page. Restart the gateway to apply.

The C6's pins are fixed by its firmware. The usual C6 file (`Z2S_C6_NCP.4MB`) uses its USB pins. The `Z2S_C6_NCP.4MB.tx16_rx17` file uses GPIO16 and GPIO17 instead, which are the D6 and D7 pins of a XIAO ESP32C6, so no USB cable has to be cut:

| S3 | C6, usual file | C6, `tx16_rx17` file |
| --- | --- | --- |
| `C6 link TX GPIO` | D− (GPIO12) | GPIO17 (XIAO D7) |
| `C6 link RX GPIO` | D+ (GPIO13) | GPIO16 (XIAO D6) |
| GND | GND | GND |

With the `tx16_rx17` file the C6 writes its log to its own USB port. Write this file to the C6 over USB the first time. After that the Update Center installs the matching file by itself: the C6 tells the S3 which pins it uses, and General information shows them next to the NCP version. The C6 also refuses an update file made for other pins, so a wrong file in the Update Center can't cut the link.

Keep the wires short: the link runs at 2 Mbit/s. The gateway refuses the same kind of pins as for the status LED (below), and the two link pins can't be the same. If the saved pins can't be used, it falls back to GPIO19 and GPIO20. With wrong wiring the gateway just doesn't find the C6 and starts a minimal GUI over Wi-Fi, where you can correct the pins.

## C6 antenna (XIAO C6)

The XIAO ESP32C6 has a built-in ceramic antenna and a U.FL socket for an external one. A switch on the board connects the radio to one of them, and the gateway sets that switch. By default it picks the U.FL socket, as earlier versions did. Without an antenna on that socket the C6 hears Zigbee devices badly, and a standalone XIAO C6 also has weak Wi-Fi.

Choose the antenna on the `Gateway` tab, or on the configuration page. With an S3 it is `C6 antenna` under `C6 coprocessor`, saved with the `Save` button of the C6 LED below it. On a standalone C6 it is under `Gateway settings`.

| Choice | For |
| --- | --- |
| External (U.FL) | A XIAO C6 with an antenna on its U.FL socket (the default) |
| Built-in (ceramic) | A XIAO C6 without an external antenna |
| Not a XIAO C6 (GPIO3/14 free) | Other C6 boards: the gateway leaves GPIO3 and GPIO14 alone |

On a standalone C6 the choice applies as soon as you save it. With an S3 and the C6 coprocessor, the S3 keeps the choice and sends it to the C6 whenever the link comes up, so it applies at once and again after every C6 restart or update. This needs C6 firmware 1.5.1 or newer; an older C6 stays on the U.FL socket, and the line under the setting says so.

A wrong choice can't break the link between the S3 and the C6: the C6 only hears worse until you change it back.

## C6 LED (S3 with the C6 coprocessor)

The S3 shows the gateway's Supla status on its own LED (see [Status LED](#status-led)). The C6 coprocessor can show what happens on the Zigbee side on its LED. Set it under `C6 coprocessor` on the `Gateway` tab, below the antenna: `C6 LED: flash on Zigbee traffic`, `C6 LED type` and `C6 LED GPIO`, then `Save`.

| Board | Type | GPIO |
| --- | --- | --- |
| ESP32-C6 DevKit, C6 SuperMini | RGB (WS2812), the default | 8 |
| XIAO ESP32C6 | Plain, on = LOW | 15 |

What the LED shows, most important first:

| State | RGB LED | Plain LED |
| --- | --- | --- |
| C6 firmware update | purple, fast blink | fast blink |
| No contact with the S3 | red, double blink every 2 s | double blink every 2 s |
| A new device joined | blue for a second | on for a second |
| Network open for pairing | green, blinking once a second | blinking once a second |
| A device's firmware update | cyan, blinking twice a second | blinking twice a second |
| Zigbee traffic | short white flash | short flash |
| Otherwise | off | off |

"No contact with the S3" shows from the C6's start until the S3 talks to it, and again if the S3 goes quiet for more than 75 seconds: the S3 sends the C6 a sign of life every 30 seconds. Turn off `flash on Zigbee traffic` if the flashing bothers you.

The settings work like the antenna: the S3 keeps them and sends them to the C6 whenever the link comes up, and the C6 remembers the last good ones, so the LED works from its start. This needs C6 firmware 1.5.1 or newer.

Both the S3 and the C6 check the GPIO. They refuse the C6's link pins, its USB pins (GPIO12, GPIO13), the BOOT button (GPIO9), GPIO3 and GPIO14 unless `C6 antenna` is `Not a XIAO C6`, and on the C6 also flash pins and pins a driver holds. If the C6 refuses the pin, its LED stays off and the line under the settings says so. A wrong LED setting can't break the link.

## Status LED

The gateway shows its Supla status on a status LED. By default this is the board's RGB LED (WS2812). For another LED, set its type and GPIO under `Status LED` on the `Gateway` tab and click `Save`, or set them on the configuration page. The change applies after a restart.

| Type | For |
| --- | --- |
| RGB (WS2812) | Addressable RGB LEDs, as on most S3 and C6 boards |
| Plain, on = HIGH | An ordinary LED that lights when the pin is high |
| Plain, on = LOW | An ordinary LED that lights when the pin is low, such as the user LED of the XIAO ESP32S3 (GPIO21) and the XIAO ESP32C6 (GPIO15) |
| None | No status LED |

The gateway refuses pins it can't use: flash and PSRAM pins, the serial console, the BOOT button, the C6 link pins (while the link is on), on a standalone C6 the antenna switch pins GPIO3 and GPIO14 (unless `C6 antenna` is `Not a XIAO C6`), and pins already taken by a driver, such as a LocalPWM channel. Don't choose a pin that one of your local channels uses.

## Opening the GUI from more than one device

Every open GUI window, in any browser or on any device, keeps a connection to the gateway and costs memory. So the gateway allows only a few at a time:

| Gateway | Windows at the same time |
| --- | --- |
| S3 host | 5 |
| C6 | 2, or 1 while a Lua script is loaded |

When you open one window too many, the **oldest** one is disconnected and shows `Opened in another window: this one is disconnected.` Click `Use this window` there to take the GUI back; then the other window is disconnected instead.

The `GUI` line in the status panel shows the windows open now and the limit. It also shows the memory used by the GUI's text buffers. These only grow while the gateway runs, as you open more tabs and lists, and are freed at the next restart.

To free the GUI's memory without a restart, use `STOP-GUI` in the [telnet console](../reference/telnet.md), and `START-GUI` or 5 clicks on the BOOT button to start it again. On a C6 with many devices or a Lua script, close the GUI when you're done with it.
