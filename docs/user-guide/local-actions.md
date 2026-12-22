# Local actions

Local actions are rules that run on the gateway itself, so they keep working when the internet or Supla Cloud is down.

!!! note "This page is still being written"
    It will cover:

    - How an action is built: source channel, event, destination channel, action
    - Conditions and thresholds
    - Chained actions
    - A cookbook of ready examples, such as a light on motion after sunset or closing a valve on a water leak
    - Limits: how many actions, what runs where

## Gateway events

The `GATEWAY EVENTS` channel is the source for events of the gateway itself:

| Event | When |
| --- | --- |
| `ON SUPLA INITIALIZED`, `ON SUPLA REGISTERED AND READY` | Supla start, and every registration with the server (also after a reconnect) |
| `ON SUPLA CONNECTION LOST` | A registered gateway lost the Supla server (network or server down). Not sent on a planned restart. |
| `ON ZIGBEE STACK STARTED`, `ON ZIGBEE NETWORK OPEN`, `ON ZIGBEE NETWORK CLOSE` | Zigbee start, pairing opened and closed |
| `ON GUI STARTED` | The web GUI started |
| `ON EVERY 5 / 30 / 60 SECONDS`, `ON EVERY 24 HOURS` | Cyclic timer, after a `START TIMER` action on the gateway channel |
| `ON EVERY MINUTE`, `ON EVERY HOUR`, `ON MIDNIGHT`, `ON SUNRISE`, `ON SUNSET` | Clock and sun, once the clock is synchronised |
| `ON TIME SYNCED` | Once, when the clock first becomes valid after a start |
| `ON CLICK 2`, `ON CLICK 3`, `ON CLICK 4` | The gateway's own button. 1 click (pairing), 5 clicks (web GUI) and 10 clicks (config mode) keep their meaning. |
| `ON USER EVENT 1` … `8` | Raised by the `RAISE USER EVENT` action (subaction 0–7) or by a Lua script with `z2s.emit(n)` |

User events connect local actions and [Lua](lua-api.md#user-events): a rule can raise one for a script to handle, and a script can raise one that starts a rule. Rules that raise each other in a loop stop after 4 levels.

## Wall switch presses

Aqara wall switches (`lumi.switch.l2aeu1`, `lumi.switch.b2nc01`, `lumi.switch.b1nc01`, `lumi.switch.b1lc04`) send each press as an event of the switch channel. Use that channel as the source of the action:

| Pressed | Source channel | Single press | Double press |
| --- | --- | --- | --- |
| Left rocker (or the only one) | Left switch | `ON CLICK 1` | `ON CLICK 2` |
| Right rocker | Right switch | `ON CLICK 1` | `ON CLICK 2` |
| Both rockers | Left switch | `ON CLICK 3` | `ON CLICK 4` |

In Lua these events are `"click1"` to `"click4"`. To use a rocker without switching its light, set the `SWITCH MODE` attribute of that endpoint to `DECOUPLED`. Some switches may report presses only in that mode.

## Pushover notifications

A local action can send a notification to your phone through [Pushover](https://pushover.net). Enter your API token and user key on the `Pushover` tab, write the messages there, then pick **SEND PUSHOVER MESSAGE** and a message as the action of the gateway channel.

### Title, sound, priority

Extra Pushover fields follow the text, each as `&key=value`:

```text
Front door opened&title=Alarm&sound=siren&priority=1
```

| Key | Meaning |
| --- | --- |
| `title` | Title shown above the text |
| `sound` | Sound name, such as `siren` or `none` (see Pushover's list) |
| `priority` | `-2` (silent) … `2` (emergency) |
| `retry`, `expire` | Required with `priority=2`: repeat every `retry` s for `expire` s |
| `url`, `url_title` | A link and its label |
| `device` | Send to one of your devices only |
| `html`, `monospace` | `1` turns on HTML or monospace text |
| `ttl` | Delete the notification after this many seconds |

A `&` that isn't followed by one of these keys stays part of the text.

### Channel values in the text

| Placeholder | Is replaced by |
| --- | --- |
| `{12}` | Value of channel 12: temperature, power, position, 1/0 for on/off |
| `{12.humi}` | A named field, the same names as [`z2s.get()`](lua-api.md#reading-channels) in Lua: `humi`, `battery`, `rssi`, `voltage`, `energy`, `cool`, `mode` … |
| `{12.voltage.2}` | Field of phase 2 of an electricity meter |
| <code>{12&#124;1}</code> | With 1 decimal place (0–3); without it, up to 2 |
| `{time}`, `{date}` | Local time `HH:MM` and date `YYYY-MM-DD` |

Values are read when the action fires. A channel without a value shows `--`.

```text
Kitchen {12|1} °C, humidity {12.humi|0} %&title=Kitchen at {time}
```

### Limits

- The same message is sent at most once every 10 s; repeats in between are skipped.
- Up to 8 notifications wait while the network is down; if more come, the oldest is dropped.
- The whole text, fields included, can be up to 1023 characters.
- Sending runs in the background, so it doesn't hold up Zigbee or Supla.
