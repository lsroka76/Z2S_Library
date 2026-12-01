# Pair a device

Pairing has two sides: the gateway opens its Zigbee network for new devices, and the device is put into pairing mode so it looks for a network to join.

## 1. Check that the device is supported

Look up the device's model ID and manufacturer name in [Supported devices](../reference/supported-devices.md). Many Tuya devices share one model ID (for example `TS0601`), so the manufacturer name must match too.

## 2. Open the gateway's network

Use any of these; each opens the network for 180 seconds:

- On the `ZigBee settings` tab of the web GUI, turn on `Pairing mode (disable/enable for 180 s)`.
- Click the gateway's **BOOT** button once.
- Use subdevice pairing for the gateway in the Supla app or Supla Cloud.

<!-- TODO(vajera): add the exact menu path for subdevice pairing in the Supla app and Cloud. -->

## 3. Put the device into pairing mode

How depends on the device; check its manual. Usually you hold its button for about 5 seconds until a light blinks, or switch a bulb off and on several times.

When the device joins, the gateway asks it what it is and creates its Supla channels. You can follow this on the `ZigBee devices` tab, and the new channels appear in the Supla app.

## Tips

- **Pair close to the gateway**, then move the device to its place. Mains-powered devices (plugs, relays, bulbs) relay messages for others, so add them first; they extend the network's range.
- **Keep battery devices awake while they pair.** They go back to sleep quickly to save power and may miss the gateway's questions. Pressing their button every few seconds during pairing helps.
- **A device paired before to another hub** usually has to be reset first, so it leaves the old network.

If a device joins but doesn't work as expected, see [Troubleshooting](../user-guide/troubleshooting.md).
