# Updates

Gateways with 8 MB of flash or more update themselves online. 4 MB gateways are updated over USB; see [Install the firmware](../getting-started/install.md#later-updates).

## Update Center

Open it with the `Gateway Update Center` button on the `Gateway` tab, or go to `http://<gateway address>/update`.

- **Online update**: checks GitHub for the latest release and installs it. On an S3 host it also updates the C6 coprocessor; `Update all` updates both.
- **Upload a file**: install an `update_only` file you downloaded yourself.
- **Allow updates from Supla Cloud (no backup)**: lets Supla Cloud offer firmware updates for the gateway. It's off on a new gateway, so turning it on is your agreement. Cloud updates skip the gateway's own backup step, so the Update Center is the safer route.

<!-- TODO(vajera): describe what the Update Center backs up before an update, the order
     and restarts of "Update all", and what to do if an update fails. -->

## Zigbee device firmware (Zigbee OTA)

Some Zigbee devices can receive firmware updates through the gateway:

1. Get the OTA file for your device from its manufacturer.
2. Upload it with `Upload Zigbee OTA file` on the `Gateway` tab.
3. Select the device on the `ZigBee devices` tab and start the update there.

Battery devices take a long time, sometimes hours, because they only wake up now and then. When you're done, clear the uploaded file in the Update Center to free the space.
