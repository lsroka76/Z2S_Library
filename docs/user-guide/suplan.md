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
