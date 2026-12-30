# Troubleshooting

Answers to the problems people ask about most on the forum.

## The gateway doesn't connect to Supla after an update

Open the web GUI by the gateway's IP address and look at `General information` on the `Gateway` tab.

- **A red line starting with `IDENTITY LOCKED`:** the gateway's settings file can't be read or has lost its GUID and AuthKey. The gateway waits instead of registering as a new device. See [Locked identity](backup-identity.md#locked-identity), and act before it has restarted 5 times.
- **The gateway shows up in Supla Cloud as a new device:** its identity was replaced. Put the old one back from a backup, see [Put an identity back](backup-identity.md#put-an-identity-back), then delete the new device in Supla Cloud.
- **Version 1.8.36 or 1.8.37, `no_logs` file:** these two builds couldn't connect to Supla at all. Install 1.8.38 or newer.
- **On a C6, a low `MaxAllocHeap` in the status panel:** the encrypted connection needs a free block of about 17 KB to reconnect. Close extra GUI windows, and if you use Lua, see [Limits on a C6](lua.md#limits-on-a-c6).

If the GUI doesn't open by name, use the IP address from your router: the `.local` name only works once the gateway is connected to Wi-Fi, and older versions started it only after connecting to Supla. The [telnet console](../reference/telnet.md) starts after a minute even when Supla can't be reached, and at once when the identity is locked.

## The LED blinks very fast and the gateway is offline

About 5 blinks a second mean **configuration mode**: the gateway has left your network and opened its own, `SUPLA-ZIGBEE-GATE-...`. Click the BOOT button once, or switch the power off and on once, and it comes back. Don't hold the button: 5 seconds in configuration mode reset the gateway to factory settings.

Since 1.9.78 a gateway with Wi-Fi and Supla settings comes back by itself, after 5 minutes if nobody uses the configuration page or the display. The `Last config mode` line in the [status panel](web-gui.md#general-information-and-status) then tells you why it was there:

- **`4 starts in a row shorter than 10 s`**: the power came and went a few times, or the gateway restarted several times soon after starting. Every kind of restart counts, also a crash.
- **`BOOT button`**, **`"Force config mode" switch`**, **`requested on the display`**: someone asked for it. The switch on the `Gateway` tab acts at the next restart, also one after an update.
- **`requested by Supla or an action`**: from Supla Cloud, the Supla app, or an action set up on the gateway.
- **`device table can't be read`**: the gateway's list of ZigBee devices can't be loaded. It restarts by itself only once for this reason, then stays in configuration mode. Update the firmware from the configuration page, or ask on the forum.

## Sensors show no value after a restart

Since 1.8.28 the last readings are kept over a planned restart, such as an update or `Restart gateway`. After a power cut or a crash, sensors show no value until they report again. See [What a restart keeps](updates.md#what-a-restart-keeps).

## The gateway restarts by itself

Since 1.9.74 the `Last restart` line in the [status panel](web-gui.md#general-information-and-status) tells you why the gateway started last time. The counters of brownouts and crashes appear after the first one and are kept over restarts, updates and power cuts.

- **`BROWNOUT (supply voltage too low)`**, in orange: the voltage dropped for a moment, usually when Wi-Fi starts to send. Try another 5 V power supply (2 A or more) and a short, good USB cable, and check that the plug sits firmly. The gateway can't warn you before it happens, because the drop is too short.
- **`CRASH`**: [send a report](#sending-a-report-of-a-problem). If there are brownouts too, change the power supply first: a weak supply can also cause crashes.
- **`power on`**: the power was off. A deep voltage drop or a loose plug can look the same.

On an S3 gateway this is about the S3 only, not the C6. To start counting again, for example after changing the power supply, press `Clear restart counters` on the `Gateway` tab, under `Recovery` (since 1.9.80), or use `RESTART-INFO CLEAR` in the [telnet console](../reference/telnet.md). Both also clear the `Last config mode` line.

## The GUI says "Opened in another window"

The gateway allows only a few GUI windows at a time, and opening another one disconnects the oldest. Click `Use this window` to continue there. See [Opening the GUI from more than one device](web-gui.md#opening-the-gui-from-more-than-one-device).

## The GUI asks for a password you don't know

Set a new one on the configuration page; see [Password](web-gui.md#password). Your devices and settings stay.

## A Lua script on a C6 doesn't start or stops by itself

The engine gives way when the gateway runs short of memory. The reason is shown in `Lua VM Telemetry`. See [When Lua doesn't start or stops by itself](lua.md#when-lua-doesnt-start-or-stops-by-itself).

## Sending a report of a problem

Since 1.9.40 the gateway can record its log to its own flash memory, so you can report a problem without a serial cable. This is called diagnostic mode. It is only in the `logs` files; `no_logs` files have no log to record.

1. Install the `logs` file of the version you use, as an `update_only` file. Your settings, devices and channels stay. Boards with OTA take it in the Update Center (upload the file, because the online update keeps the kind of file you have now); on 4 MB (`no_OTA`) boards write it over USB. See [Pick the right file](../getting-started/install.md#pick-the-right-file).
2. Open the `Gateway` tab and find `Diagnostics`. Choose when the recording should turn itself off (2, 8 or 24 hours) and click `Start`. If the problem happens while the gateway starts, click `Restart and record` instead.
3. Repeat the problem.
4. Click `Stop`, then `Download report`. You get one text file, `z2s_report_<gateway name>.txt`. Attach it to your forum post and write at what time the problem happened.
5. Go back to the `no_logs` file if you used it before. Download the report first: a `no_logs` build has no button for it.

The recording goes on after a restart, also after a crash. The report then says why the gateway restarted and, after a crash, where in the program it happened. The last seconds before a power cut are lost.

The report starts with the firmware version, memory, Supla status and the list of Zigbee devices. The log follows. Only the newest part is kept: 256 KB on boards with 4 MB of flash, 512 KB or 1 MB on bigger ones. In the logs measured so far that is at least the last 15 minutes on 4 MB boards and the last 30 minutes on the others, often much more, so stop the recording soon after the problem. The recording also ends by itself after 3 crashes in a row, each within a minute of the start, or when less than 100 KB of the gateway's file space is free. The report stays on the gateway until you click `Delete report` or start a new recording.

!!! info "What the report doesn't contain"
    The GUID and AuthKey, the e-mail address, the Wi-Fi name and password, the router's address (BSSID), SwitchBot tokens, the location, what Lua scripts print and the paths of their HTTP requests are replaced with `***` or a note. Addresses and names of Zigbee devices, names of your channels and local IP addresses stay in the report. Have a look at it before you post it in public.

The same works in the [telnet console](../reference/telnet.md): `DIAG START 2`, `DIAG STOP`, then `REPORT`.

## More to come

!!! note "This page is still being written"
    It will also cover:

    - A device doesn't pair, or pairs but creates no channels
    - A sensor shows the opposite state (open/closed, alarm/no alarm)
    - Battery devices show stale values or don't respond to settings
    - The web GUI doesn't open or is slow
    - What the memory panel shows, and when to worry
    - Resetting the Zigbee network or the whole gateway
