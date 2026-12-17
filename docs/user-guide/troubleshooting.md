# Troubleshooting

Answers to the problems people ask about most on the forum.

## The gateway doesn't connect to Supla after an update

Open the web GUI by the gateway's IP address and look at `General information` on the `Gateway` tab.

- **A red line starting with `IDENTITY LOCKED`:** the gateway's settings file can't be read or has lost its GUID and AuthKey. The gateway waits instead of registering as a new device. See [Locked identity](backup-identity.md#locked-identity), and act before it has restarted 5 times.
- **The gateway shows up in Supla Cloud as a new device:** its identity was replaced. Put the old one back from a backup, see [Put an identity back](backup-identity.md#put-an-identity-back), then delete the new device in Supla Cloud.
- **Version 1.8.36 or 1.8.37, `no_logs` file:** these two builds couldn't connect to Supla at all. Install 1.8.38 or newer.
- **On a C6, a low `MaxAllocHeap` in the status panel:** the encrypted connection needs a free block of about 17 KB to reconnect. Close extra GUI windows, and if you use Lua, see [Limits on a C6](lua.md#limits-on-a-c6).

If the GUI doesn't open by name, use the IP address from your router: the `.local` name only works once the gateway is connected to Wi-Fi, and older versions started it only after connecting to Supla. The [telnet console](../reference/telnet.md) starts after a minute even when Supla can't be reached, and at once when the identity is locked.

## Sensors show no value after a restart

Since 1.8.28 the last readings are kept over a planned restart, such as an update or `Restart gateway`. After a power cut or a crash, sensors show no value until they report again. See [What a restart keeps](updates.md#what-a-restart-keeps).

## The GUI says "Opened in another window"

The gateway allows only a few GUI windows at a time, and opening another one disconnects the oldest. Click `Use this window` to continue there. See [Opening the GUI from more than one device](web-gui.md#opening-the-gui-from-more-than-one-device).

## A Lua script on a C6 doesn't start or stops by itself

The engine gives way when the gateway runs short of memory. The reason is shown in `Lua VM Telemetry`. See [When Lua doesn't start or stops by itself](lua.md#when-lua-doesnt-start-or-stops-by-itself).

## More to come

!!! note "This page is still being written"
    It will also cover:

    - A device doesn't pair, or pairs but creates no channels
    - A sensor shows the opposite state (open/closed, alarm/no alarm)
    - Battery devices show stale values or don't respond to settings
    - The web GUI doesn't open or is slow
    - What the memory panel shows, and when to worry
    - Collecting logs: serial `logs` builds and the [telnet console](../reference/telnet.md)
    - Resetting the Zigbee network or the whole gateway
