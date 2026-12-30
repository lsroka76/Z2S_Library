# SupLAN (experimental)

SupLAN lets Supla devices in one local network work together directly. A thermostat on one gateway can use a temperature sensor of another Supla device, or its valves can switch a boiler relay on another one, without the value going through the Supla server.

!!! warning "Experimental"
    Supla marks SupLAN in its device library as experimental, and its message format can still change. When you update one gateway that uses SupLAN, update the others too.

## What you need

- SupLAN on in **both** devices. Two Z2S gateways are enough; other devices need firmware with SupLAN.
- Both devices on the same Supla account and in the same local network. Guest Wi-Fi, client isolation and separate VLANs block it: devices find each other by multicast on UDP port 2016.
- An internet connection when you set up a link. After that the server is not needed for the values to flow.

## Turn it on

1. On the `Gateway` tab, under `Select GUI tabs (requires restart)`, turn on `SupLAN (experimental)`. From [telnet](../reference/telnet.md): `SUPLAN ON`.
2. Restart the gateway.
3. Check the `SupLAN` line in the `Status` panel, or type `SUPLAN` in telnet. It should say `accepted by the server`.

SupLAN is off by default and takes no memory then. On a C6 it needs free memory, so watch `FreeHeap` and `MaxAllocHeap` in the `Status` panel for a day, above all if you also use Lua.

## Link channels

You make links in Supla Cloud, in the settings of the channel that uses the other one. For a thermostat, choose the main thermometer, and Cloud also offers channels of your other SupLAN devices. Links made this way are approved by themselves. The device's `Local communication` tab in Cloud lists what each device may read or control.

The [PI/PID and linear map functions](local-channels.md#calculated-gpm) with a thermostat as the source also use its remote sensor.

## Remote SUPLA channel

From firmware 1.9.70, the gateway can read any channel of your Supla account for its own use: in [local actions](local-actions.md), [Lua scripts](lua-api.md#reading-channels), notifications and on the TFT display. From 1.9.71 it can also switch a channel of another device and receive the events of its buttons, directly over the local network. The remote channel is not a channel in Supla, like a logic gate.

1. In Supla Cloud, open the channel you want to use and note its ID.
2. On the gateway's `Supla channels` tab, click `Add remote SUPLA channel` and select the new channel.
3. In `PARAM(1)`, enter the ID and click `Save`.
4. Choose the source in the function list:

    | Source | What it does | What it needs |
    | --- | --- | --- |
    | `LAN: read` | Reads a channel of another device with SupLAN on, directly | Both devices in the same network. Works without the internet once access is granted |
    | `LAN: read and control` | The same, and switches it | As above |
    | `LAN: button events` | Receives presses of a button (an action trigger channel) | As above |
    | `Server: read any channel` | Reads any other channel of your account, also of devices without SupLAN | An internet connection |

    SupLAN must be on in this gateway for both.

5. If the status says `approve it in Cloud`, open the device in Supla Cloud, tab `Local communication`, and approve the request. Changing the source usually needs a new approval.

The status and the value are in the channel's information panel, after `Remote SUPLA channel`. After a change of the ID or the source it is refreshed once, after 4 seconds; later, select the channel again to refresh it. The telnet command `SUPLAN` lists all remote channels.

| Status | Meaning |
| --- | --- |
| A value | The channel works |
| `checking...` | The ID or the source was just changed |
| `access granted, no value now` | The other device is offline, or its last value expired |
| `access granted` | A button: ready, it has no value to show |
| `approve it in Cloud`, `access rejected in Cloud` | Your decision in Supla Cloud |
| `waiting for access`, `waiting for the server` | Usually passes in a moment. If it stays with a `LAN` source, check that the other device has SupLAN on |
| `wrong ID, or a channel of this gateway` | Use the gateway's own channels directly |
| `SupLAN is off` | Turn it on and restart |

**In actions**, it can be the source of events such as a change, turn on and turn off, and of conditions, such as above 25°. A condition uses the main value; for humidity, use the conditions with `(2ND VALUE)`. The first value after a restart or a break doesn't start any action, so a condition that already holds then works only after the value has crossed the limit again.

**In Lua**, `z2s.get()` returns `nil` when there is no valid value, and `z2s.get(ch, "online")` tells whether there is one. There is no room temperature for a remote thermostat (add its thermometer instead), and no power for a remote electricity meter, only `"energy"`.

### Switch a channel of another device

Choose the source `LAN: read and control`. The remote channel can then be the target of local actions, of `z2s.action()` in Lua, and of a tap on the TFT display (relays, valves and, from 1.9.81, thermostats).

| Remote channel | Actions |
| --- | --- |
| Relay, light switch, staircase timer | `TURN ON`, `TURN OFF`, `TOGGLE` |
| Gate, garage door, door lock (impulse) | `TURN ON` or `TOGGLE` gives one impulse. `TURN OFF` does nothing |
| Dimmer, RGB light | `TURN ON`, `TURN OFF`, `TOGGLE`; from 1.9.72 also `SET WHITE BRIGHTNESS`, `BRIGHTEN ...` and `DIM ...` (white, RGB, all; also with a step), `WARMER WHITE`, `COOLER WHITE`, `SET COLOUR TEMPERATURE` |
| Valve | `OPEN`, `CLOSE`, `TOGGLE` |
| Roller shutter and similar | `OPEN`, `CLOSE`, `STOP`, `MOVE UP`, `MOVE DOWN`, the `... OR STOP` actions. `TOGGLE` works as step by step. From 1.9.72 also `SET SHUTTER POSITION` |
| Thermostat | `TURN ON`, `TURN OFF`, `TOGGLE`; from 1.9.72 also `INCREASE TEMPERATURE` and `DECREASE TEMPERATURE` (0.5 °C), `SWITCH TO MANUAL MODE`, `SWITCH TO WEEKLY SCHEDULE MODE` and the toggle of both |

- **In Lua**, from 1.9.72, these also work on a remote channel: `z2s.set_brightness()`, `z2s.set_rgb()`, `z2s.set_color_brightness()`, `z2s.set_cct()`, `z2s.set_position()` and `z2s.set_setpoint()`.
- `z2s.set_rgb()` without a brightness turns a colour that is off on at 100 %, because its last brightness isn't known here. Black (0, 0, 0) isn't sent.
- On the TFT display, the setpoint and the mode (off, manual, schedule) of a remote thermostat can be set from 1.9.81. Its room temperature isn't shown: add its thermometer as another channel. The display doesn't know the temperature range of the other thermostat, which limits the value itself.
- The tilt of blinds and the values of lights and shutters on the TFT display can't be set yet.
- A thermostat that follows a master thermostat ignores a new temperature.
- A command is sent once. When the other device has no valid value here, for example because it is offline, the command is dropped, not sent later.
- When the other device is also a Z2S gateway, its lights need firmware 1.9.71 or newer to be switched this way.

### Forward temperature and humidity

From firmware 1.9.73, a remote channel can pass its temperature and humidity on to a channel of this gateway, for example to a Sonoff thermometer with a display. It works with a remote thermometer, humidity sensor or both in one, and with every source except `LAN: button events`. With the source `Server: read any channel`, any thermometer of your Supla account can be shown on the display.

1. In `PARAM(2)`, enter the number of the channel that should get the values, and click `Save`. `-1` turns forwarding off.
2. For a SNZB-02DR2, choose in `PARAM(3)` which external source of the display to use: `1` or `2`. Other channels ignore it.
3. For a Sonoff display, set the refresh time of **the display's channel** (`Channel timings panel`), for example to 60. With 0, nothing is sent to the display.

| Target channel | What it takes | When the remote value is lost |
| --- | --- | --- |
| Sonoff SNZB-02DR2 | Temperature and humidity, two sources | The source is cleared on the display |
| Sonoff SNZB-02UL | Temperature and humidity, one source | The display is no longer updated and may keep the last value |
| Remote thermometer | Temperature | The value is dropped after the remote thermometer's refresh time (default 30 seconds) |
| Virtual thermhygrometer | Temperature and humidity | The last value stays |

- The number of the target is shown in the information panel, for example `to #12`. `can't take T/H` means that the channel is of another type.
- A display gets new values at most every 10 seconds, and unchanged ones once a minute. Other channels get them every 10 seconds.
- A virtual thermhygrometer must have no source channel of its own (its `PARAM(3)` = `255`), or that source overwrites the value.
- Use a source of a display for one sensor only: either forwarding or the resending of temperature from another channel.
- Sonoff valves don't need this. Choose the other device's thermometer as the main thermometer in Supla Cloud, see [Link channels](#link-channels).

### Buttons of another gateway

Choose the source `LAN: button events` and use the remote channel as the source of actions with the events `ON CLICK 1` to `ON CLICK 5` and `ON HOLD`. SupLAN doesn't tell a long click from a short one, so both arrive as `ON CLICK`. Rotation events don't arrive.

## When the other device is missing

A value from another device expires after about 3 minutes. The thermostat then shows a sensor error in Supla. It doesn't show the temperature of the Zigbee valve instead, as it does with a sensor on the same gateway.

A Zigbee valve keeps its mode and setpoint, and heats by its own sensor until the value returns:

- Valves that the gateway calibrates with the external sensor get their calibration cleared.
- Sonoff and Aqara valves are switched to their own sensor after 5 minutes without a value, and back when it returns.
- Bosch and Danfoss valves can't be switched this way. The gateway stops sending the temperature, and the valve decides when to use its own sensor.

## Status

| Text | Meaning |
| --- | --- |
| `accepted by the server` | The server knows this gateway as a SupLAN device |
| `waiting for the server` | Not registered yet, or the server doesn't support SupLAN |
| `network port open` | The gateway listens for other devices |
| `remote channels` | How many channels of other devices this gateway uses, and how many have a value now |
| `on after a restart`, `off after a restart` | The switch was changed; restart the gateway |
| `switched off by the gateway` | SupLAN could not start, or the gateway crashed 3 times in a row with it on. Everything else works as before; you can turn it on again |

## Turn it off

Turn the switch off and restart. The links stay in the channel settings in Cloud, but this gateway can no longer read the other device: a thermostat that uses a remote sensor shows a sensor error. Choose a local sensor for it first.
