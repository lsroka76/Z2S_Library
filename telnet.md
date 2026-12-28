# Telnet console

The gateway has a telnet console on port 23 (when built with `USE_TELNET_CONSOLE`).
Type `HELP` for the list of commands, `HELP <command>` for details – the help is generated
from the same table the gateway uses, so it always matches the firmware.

## How to connect

Use PuTTY (connection type *Telnet*, port 23) or any telnet client.

![putty](putty.png)

To copy text from PuTTY select it with the mouse; to paste use SHIFT+INSERT or the right mouse button.

## Password

- The console asks for the **gateway password**, the same one as the web GUI. Set it in the web GUI: `Gateway` tab, `Security`.
- Without any password the console is open to anyone on your network; every login shows a warning.
- For a password on the console only, with the web GUI left open (6–32 characters, use quotes for spaces):
  ```
  SET-TELNET-PASSWORD "my console password"
  ```
  `CLEAR-TELNET-PASSWORD CONFIRM` removes it. Setting a gateway password replaces it, and both commands are then refused.
- Passwords are stored hashed (salted SHA-256), never in plain text.
- 3 wrong passwords lock the console for 1 minute (then 2, 4 … up to 15 minutes).
- **Forgot the password?** Put the gateway into Supla config mode (hold BOOT for 5 seconds, or switch the power on 4 times,
  each within 10 seconds) and fill in **NEW GATEWAY PASSWORD** – a new password, or `clear` to remove it. It is applied on
  the next boot, for the web GUI and for telnet.

## Switching it off

Turn off `Telnet console` in the web GUI (`Gateway` tab, `Security`). Port 23 closes at once and stays closed after a restart.

Telnet itself is not encrypted – use it only in your own network.

## Input rules

- Command names are case-insensitive (`open-network` = `OPEN-NETWORK`); arguments keep their case.
- Arguments are separated by spaces; `"double quotes"` allow spaces inside one argument.
- Numbers: decimal or hex with `0x` (channel numbers: decimal).
- Destructive commands need `CONFIRM` as the last argument, e.g. `REMOVE-CHANNEL 12 CONFIRM`.
- Invalid values are rejected with a message instead of being silently truncated.

## Commands

### General

| Command | Arguments | Description |
|---|---|---|
| `HELP` / `?` | `[command]` | List commands or show details |
| `VERSION` | | Firmware version |
| `TIME` | | Gateway local time |
| `MEMORY` | | Heap / flash statistics |
| `TASKS` | | Task CPU usage |
| `DIR` | | List LittleFS files |
| `DIAG` | `[START\|BOOT\|STOP\|STATUS\|DELETE] [hours]` | `logs` builds only: record the log to flash for a problem report. `START` records for 2 hours or the given time (1..24), `BOOT` does the same and restarts the gateway, `DELETE` removes the report |
| `REPORT` | | `logs` builds only: print the report of the last recording |
| `RESTART-INFO` | `[CLEAR]` | Why the gateway started last time, and how many restarts were caused by a low supply voltage or a crash (since 1.9.74). `CLEAR` sets the counters to 0 |
| `STATE-STORAGE` | | Were the saved channel states restored at the last boot? |
| `RESET-STATE-STORAGE` | `CONFIRM` | Clear the saved channel states at the next boot and restart – all channels start from defaults once, and the last sensor readings are not kept over this restart |
| `TRV-RESTORE` | `[ON\|OFF]` | Keep the heating state and valve opening of Zigbee thermostats over a planned restart (on by default, since 1.9.56). `OFF` works from the next restart |
| `SUPLAN` | `[ON\|OFF]` | Direct links to other Supla devices in the local network (experimental, off by default, since 1.9.69): show the status and the remote SUPLA channels, or switch it for the next restart |
| `CONFIG-INFO` | | Size of the Supla settings file (and what it is made of) and the state of the gateway's identity |
| `CONFIG-RESTORE-IDENTITY` | `guid authkey CONFIRM` | Write a GUID and AuthKey (32 hex digits each, e.g. from a backup) and restart |
| `CONFIG-NEW-IDENTITY` | `CONFIRM` | Only when the identity is locked: make a new one – the gateway registers as a new device in Supla Cloud |
| `CONFIG-PRUNE` | `[CONFIRM]` | List the settings left behind by removed channels; with `CONFIRM`, remove them |
| `RESTART` | `[delay_ms]` | Restart the gateway (default 1000 ms) |
| `START-GUI` | `[mode] [flags]` | Start the web GUI |
| `STOP-GUI` | | Stop the web GUI |
| `SET-TELNET-PASSWORD` | `"password"` | Set / replace the console password (refused while a gateway password is set) |
| `CLEAR-TELNET-PASSWORD` | `CONFIRM` | Remove the console password (refused while a gateway password is set) |
| `QUIT` / `EXIT` / `LOGOUT` | | Disconnect |

### Zigbee network

| Command | Arguments | Description |
|---|---|---|
| `OPEN-NETWORK` | `[seconds 0..254]` | Permit joining (default 180 s, 0 closes) |
| `CLOSE-NETWORK` | | Stop permit join |
| `GET-ZIGBEE-PRIMARY-CHANNEL` | | Show the Zigbee channel |
| `CHANGE-ZIGBEE-CHANNEL` | `channel(11..26) CONFIRM` | Move the running network to another channel – devices stay paired |
| `SET-ZIGBEE-PRIMARY-CHANNEL` | `channel(11..26) CONFIRM` | Save the channel for a network formed later (after a Zigbee factory reset) and restart |
| `GET-ZIGBEE-TX-POWER` | | Show TX power |
| `SET-ZIGBEE-TX-POWER` | `[dBm -24..20]` | Set TX power (default 20) |
| `NWK-SCAN` | `[short_address]` | Neighbour table of the coordinator, or of a router (results arrive asynchronously). Not available on S3+C6 builds. |
| `RESET-ZIGBEE-STACK` | `CONFIRM` | Factory reset of the Zigbee stack – all devices must be paired again |

### Channels and devices

| Command | Arguments | Description |
|---|---|---|
| `LIST-CHANNELS` / `LIST-DEVICES` | | List Supla channels |
| `LIST-ZB-DEVICES` | | List Zigbee devices |
| `REMOVE-CHANNEL` | `channel CONFIRM` | Remove a channel and restart |
| `UPDATE-DEVICE-TIMINGS` | `channel KEEPALIVE\|TIMEOUT\|REFRESH seconds` | Channel timings |
| `UPDATE-DEVICE-RGB-MODE` | `channel HS\|XY\|TUYA-HS\|TUYA-XY` | RGB color mode |
| `BOTR9V-BOOT-TIMER` | `[ON\|OFF]` | S3 gateways only: after a restart of the S3 alone, allow commands to a BOTR9V wall thermostat once 60 s have passed and it is quiet (on by default). `OFF` keeps them blocked until it sends its weekly schedule or rejoins, as before 1.9.56. Used from the next restart |
| `SET-TEMP` | `channel temperature_x100` | Set a virtual thermometer (`2150` = 21.50 °C) |
| `ADD-ACTION` | `name src action dst event` or `name src action dst condition t1 t2` | Add a local action |
| `UPDATE-CHANNEL-FLAGS` / `UPDATE-DEVICE-FLAGS` | `channel SET\|CLEAR bit\|FLAG_NAME` | Channel flags |
| `UPDATE-ZB-DEVICE-FLAGS` | `channel SET\|CLEAR bit\|ZBD_FLAG_NAME` | Zigbee device flags |
| `UPDATE-DEVICE-PARAMS` | `channel param_id(1..4) value` | Channel user data |
| `BIND-ZB-DEVICES` | `src_slot dst_slot src_ep dst_ep cluster [UNBIND]` | Bind / unbind two Zigbee devices |

`ADD-ACTION` values – actions: `TURN_ON TURN_OFF TOGGLE SET CLEAR INCREASE_TEMPERATURE DECREASE_TEMPERATURE TOGGLE_OFF_MANUAL_WEEKLY_SCHEDULE_MODES DIM_W BRIGHTEN_W`;
events: `ON_TURN_ON ON_TURN_OFF ON_CHANGE`; conditions: `ON_LESS ON_LESS_EQ ON_GREATER ON_GREATER_EQ ON_BETWEEN ON_BETWEEN_EQ ON_EQUAL`.

Flags – a number is a **bit index** (0..31), a name is the flag itself:
- channel: `FLAG_DISABLE_NOTIFICATIONS` (bit 5), `FLAG_TRV_AUTO_TO_SCHEDULE` (bit 3), `FLAG_IAS_MSG_DISABLED` (bit 1)
- Zigbee device: `ZBD_FLAG_DISABLE_BATTERY_MSG` (bit 6), `ZBD_FLAG_DISABLE_BATTERY_PERCENTAGE_MSG` (bit 7), `ZBD_FLAG_DISABLE_BATTERY_VOLTAGE_MSG` (bit 8)

```
UPDATE-CHANNEL-FLAGS 5 SET FLAG_DISABLE_NOTIFICATIONS
UPDATE-CHANNEL-FLAGS 5 SET 5
UPDATE-ZB-DEVICE-FLAGS 5 SET ZBD_FLAG_DISABLE_BATTERY_MSG
```

### ZCL tools

| Command | Arguments |
|---|---|
| `READ-ATTRIBUTE` | `channel cluster attr [SYNC\|ASYNC] [direction] [ddr] [manuf_spec] [manuf_code]` |
| `WRITE-ATTRIBUTE` | `channel cluster attr type size value [manuf_spec manuf_code]` |
| `CONFIGURE-REPORTING` | `channel cluster attr type min max delta [SYNC\|ASYNC]` |
| `CUSTOM-CMD` | `channel cluster cmd type size hex [SYNC\|ASYNC] [direction] [ddr] [manuf_spec] [manuf_code]` |
| `DEVICE-DISCOVERY` | `channel` |
| `QUERY-DEVICE-INFO` | `channel MANUFACTURER_NAME\|MODEL_ID\|POWER_SOURCE\|SW_BUILD_ID` |

- `cluster`: number or `BASIC POWER ONOFF LEVEL POLL COVER THERMOSTAT COLOR ILLUMINANCE TEMP PRESSURE HUMI OCCUPANCY IAS SM EM`
- `type`: number or `BOOL 8BITMAP 16BITMAP 32BITMAP U8 U16 U24 U32 U48 S8 S16 S32 ENUM8 ENUM16 SINGLE OCTSTR CHARSTR ARRAY SET`
- `WRITE-ATTRIBUTE`: numeric types take a number and size 1, 2 or 4; string / array types (0x41..0x51) take `size` bytes as hex (max 64).
- `CUSTOM-CMD`: payload is `size` bytes as hex (max 64); default is ASYNC.

```
READ-ATTRIBUTE 5 ONOFF 0x0000
WRITE-ATTRIBUTE 5 ONOFF 0x4003 ENUM8 1 0xFF
CONFIGURE-REPORTING 5 TEMP 0x0000 S16 10 300 50
CUSTOM-CMD 5 0xEF00 0x00 0x42 4 00010101
```

## Gateway identity

The `CONFIG-...` commands belong to the identity guard added in 1.8.31: if the Supla settings file can't be read or has lost the gateway's GUID and AuthKey, the gateway doesn't register as a new device but locks its identity. The console then starts as soon as Wi-Fi is up, even without a Supla connection, so these commands are always within reach.

```
CONFIG-INFO
CONFIG-RESTORE-IDENTITY 0123456789ABCDEF0123456789ABCDEF FEDCBA9876543210FEDCBA9876543210 CONFIRM
```

The AuthKey works like a password: the gateway never writes the arguments of this command to its log. The docs page *Backups and the Supla identity* explains when to use which command and how to get the numbers from a backup.

## Changes compared to v0.8.x

- Password protection (see above).
- Arguments are no longer upper-cased; quoted arguments are supported.
- `REMOVE-CHANNEL`, `SET-ZIGBEE-PRIMARY-CHANNEL`, `RESET-ZIGBEE-STACK`, `CLEAR-TELNET-PASSWORD` and `RESET-STATE-STORAGE` need `CONFIRM`.
- `OPEN-NETWORK` above 254 s is rejected (before, 300 silently became 44 s).
- Numeric flag values are bit indexes for both flag commands (as documented before; `UPDATE-DEVICE-FLAGS` used them as masks).
- `SET-TEMP` now updates the right channel.
- `UPDATE-DEVICE-TIMINGS ... AUTOSET` was removed – it silently changed REFRESH.
- `READ-RSSI` was removed (it did nothing). `UPDATE-DEVICE-DESC/SID`, `UPDATE-CHANNEL-TYPE/FUNC`, `CLEAR-BATTERY-LEVEL` were already disabled.
- New: `HELP`, `CLOSE-NETWORK`, `SET-TELNET-PASSWORD`, `CLEAR-TELNET-PASSWORD`, `STATE-STORAGE`, `RESET-STATE-STORAGE`.
