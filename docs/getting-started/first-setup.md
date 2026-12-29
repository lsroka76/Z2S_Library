# First setup

A new gateway starts in **configuration mode**: it creates its own Wi-Fi network, where you enter your Wi-Fi and Supla details. Zigbee stays off until that's done.

## 1. Allow new devices in Supla Cloud

Supla Cloud only accepts a new device while registration of new devices is enabled. Sign in to [Supla Cloud](https://cloud.supla.org) and turn it on before you continue.

While you're there, note your **Supla server address** (for example `svr12.supla.org`); you'll need it in step 3.

## 2. Connect to the gateway's network

Power the gateway. After a few seconds, a Wi-Fi network named `SUPLA-ZIGBEE-GATE-` followed by part of the board's MAC address appears. It has no password.

Connect your phone or computer to it and open `http://192.168.4.1` in a browser.

A gateway with the touch display shows the network's name and the address on its screen, with a QR code: scan it once to join the network, then again to open the page.

## 3. Fill in the configuration page

| Field | What to enter |
| --- | --- |
| Wi-Fi name and password | Your home network (2.4 GHz) |
| Supla server and e-mail | Your Supla server address and the e-mail of your Supla account |
| `SELECT GUI START MODE` | Which tabs the web GUI shows. Pick **Standard GUI** to begin with; you can change this later. |
| `GUI START DELAY (S)` | How many seconds after start-up the web GUI starts |
| `ZIGBEE COPROCESSOR` | S3 only. `C6 NCP` for a gateway with the C6 coprocessor. `NONE` for an S3 board without one; see [Running without Zigbee](../user-guide/web-gui.md#running-without-zigbee-s3). |
| `C6 LINK TX GPIO (TO C6 D-)` and `C6 LINK RX GPIO (FROM C6 D+)` | S3 only. The S3 pins of the link to the C6. Leave them at 19 and 20 unless you wired the C6 elsewhere; see [C6 link pins](../user-guide/web-gui.md#c6-link-pins-s3). |
| `STATUS LED TYPE` and `STATUS LED GPIO (-1 = NONE)` | Your board's status LED; see [Status LED](../user-guide/web-gui.md#status-led). Leave them as they are for the usual boards. |
| `NEW GATEWAY PASSWORD, 6-32 CHARACTERS (or clear)` | Optional. The password for the web GUI and the [telnet console](../reference/telnet.md); see [Password](../user-guide/web-gui.md#password). `clear` removes it. |

Then click `SAVE & RESTART`.

On a gateway with the touch display you can do this without a phone or computer: tap `Set up here` on the display, fill in Wi-Fi, e-mail and server, and tap `Save and restart`. The gateway tries the Wi-Fi password before you save it. The other fields in the table are only on the configuration page.

## 4. Check Supla

After the restart, the gateway connects to your Wi-Fi and to Supla. It appears in Supla Cloud as **Zigbee <=> Supla Gateway**, with a few channels of its own:

- **Gateway sensors notifications**: a switch that turns the notifications of the gateway's alarm sensors on and off.
- **CPU usage** and **Maximum Allocatable Heap Block**: health readings of the gateway itself.

<!-- TODO(vajera): say whether device registration must stay enabled in Supla Cloud
     while pairing Zigbee devices (new channels), or can be turned off now. -->

## 5. Open the web GUI

When the start delay has passed, open the gateway's address in a browser: `http://` followed by the IP address your router gave it (see your router's list of connected devices). If your computer supports mDNS, `http://Z2S_gateway.local` also works; you can change this name on the `Gateway` tab.

Which tabs you see depends on the GUI start mode; see [Web GUI](../user-guide/web-gui.md).

## The BOOT button

| Press | What happens |
| --- | --- |
| 1 click | Opens the Zigbee network for 180 seconds, so new devices can join. Click again to close it. |
| 5 quick clicks | Starts the web GUI now, for example when it's set not to start on its own. |
| Hold for 5 seconds | Enters configuration mode (the gateway restarts into it). |
| 1 click in configuration mode | Leaves configuration mode and restarts, once Wi-Fi and Supla are set. |
| Hold for 5 seconds in configuration mode | **Resets the gateway to factory settings.** |

You can also enter configuration mode without the button: switch the power off and on 4 times in a row, each time within 10 seconds of switching it on. On the touch display, open `System`, then `Actions`, and tap `Config mode` twice; `Exit (reboot)` on the configuration mode screen restarts the gateway.

Since 1.9.78 configuration mode ends by itself on a gateway that already has its Wi-Fi and Supla settings: the gateway restarts after 5 minutes if nobody opened the configuration page or touched the display, or 15 minutes after the last use. So a gateway that got there by accident, for example after a few short power cuts, comes back online. A gateway without these settings waits for you.

Next: [Pair a device](pairing.md).
