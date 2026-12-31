# Updates

Gateways with 8 MB of flash or more update themselves online. 4 MB gateways are updated over USB; see [Install the firmware](../getting-started/install.md#later-updates).

## Update Center

Open it with the `Gateway Update Center` button on the `Gateway` tab, or go to `http://<gateway address>/update`.

- **Online update**: checks GitHub for the latest release and installs it. On an S3 host it also updates the C6 coprocessor; `Update all` updates both.
- **Upload a file**: install an `update_only` file you downloaded yourself.
- **Partition backup**: download the gateway's settings, files and Zigbee network to your computer; see [Backups and the Supla identity](backup-identity.md#make-a-backup).
- **Allow updates from Supla Cloud (no backup)**: lets Supla Cloud offer firmware updates for the gateway. It's off on a new gateway, so turning it on is your agreement. Cloud updates skip the gateway's own backup step, so the Update Center is the safer route.

From 1.9.88, the online update checks that it really talks to GitHub: the server's certificate must come from a certificate authority the gateway knows. If it doesn't, the gateway downloads nothing and says that the certificate is not trusted. This can also happen when GitHub changes its certificate authority. Then download the `update_only` file with your browser and use **Upload a file**; it doesn't need this check. `Check for updates` also needs the right date, which the gateway gets from the Supla server after it connects.

Before an update starts, the Update Center asks whether to back up first: `Backup & Update` downloads the `nvs`, `spiffs` and `zb_storage` areas to your computer, then installs the update; `Update without Backup` skips that. Take the backup: it is the only way back if the gateway loses its settings or its Supla identity.

<!-- TODO(vajera): describe the order and restarts of "Update all", and what to do if an
     update fails. -->

## Update from the TFT display

On a gateway with the touch display and 16 MB of flash, the `Actions` tab of the `System` page shows the installed and the latest version. Tap `Check`, then `Update` twice. The gateway installs everything that is newer, the C6 coprocessor first, shows the progress and restarts.

There is no backup step on the display. Make one in the [Update Center](#update-center) first. The 8 MB display board can't update itself, so it doesn't show these buttons; update it over USB.

### The picture is upside down

Some enclosures hold the display upside down, and flashing the full firmware image over USB erases the setting that corrects it. Tap `Rotate screen` in the `Actions` tab of the `System` page. The picture and the touch turn by 180° at once, and the gateway remembers it. The same button is at the top of the configuration mode screen, which is the first one you see after a full flash.

### The picture looks like a negative

From 1.9.86, open `TFT Display` in the web GUI, turn on `Invert colours` under **Display** and save. The colours change at once, without a restart. The gateway expects an IPS panel (Nettigo MSP3526); ST7796 displays with a TN panel, such as the 4-inch MSP4031, show inverted colours. Flashing the full firmware image over USB erases this setting too.

## What a restart keeps

Devices, channels, local actions, the Lua script and the Zigbee network are stored in flash and survive any restart. Relay states, counters and thermostat settings are restored from Supla's saved channel states; the `Saved channel states` line in the [status panel](web-gui.md#general-information-and-status) tells you whether that worked.

Since 1.8.28, the gateway also keeps the **last readings** of these channels over a planned restart:

- Zigbee thermometers, temperature and humidity sensors, general-purpose measurements and meters;
- virtual thermhygrometers, dew point and heat index thermometers, and virtual GPM channels;
- since 1.9.56, the heating state of Zigbee thermostats, and the valve opening of those that report it.

Without this, those channels show no value after a restart until each sensor reports again, which can take a long time for a battery sensor. Local actions with conditions such as "temperature below 19 °C" could also fire again, just because the first new reading looked like a change.

How it works:

- The values are saved just before a planned restart: `Restart gateway` in the GUI, an update from the Update Center or Supla Cloud, `RESTART` in telnet, a restart from Supla Cloud, and entering configuration mode.
- At the next start they are restored before local actions are set up, so a restored value doesn't trigger anything. Conditions start from the restored value.
- A value is restored only while it is still valid: the channel's timeout keeps counting from the last real reading. A channel with no timeout keeps its restored value for at most 65 minutes after its last reading (30 minutes before 1.9.68), and nothing is restored after more than 24 hours off.
- A thermostat's heating state is kept for at most 10 minutes, counted from the restart. The thermostat's own report replaces it as soon as it's known, and nothing extra is sent to the thermostat. `TRV-RESTORE OFF` in [telnet](../reference/telnet.md) turns this off.
- Since 1.9.68, the clock keeps running over a planned restart, so schedules don't wait for the Supla server.
- Readings that were already offline or never arrived are not saved.

Not covered: a power cut, a crash, and a filesystem update. After those, channels start empty as before. `RESET-STATE-STORAGE CONFIRM` in telnet starts clean on purpose: it clears the saved channel states and skips the readings too.

### Thermostats in program mode

Since 1.9.68, a Zigbee thermostat in program mode (weekly schedule) stays in it after a restart:

- Without the time, for example after a power cut with no internet, the thermostat keeps its last temperature until the gateway gets the time from the Supla server. A window sensor assigned to it still works.
- A temperature set on the thermostat itself is ignored until the thermostat has shown the program's temperature once, for at most 10 minutes. The gateway sends the program's temperature again. After that, a change on the thermostat switches it to manual mode, unless you turned that off in Supla Cloud. If the time comes later, the 10 minutes start again.

## Going back to an older version

You can install an older `update_only` file in the Update Center like any other. Check these first:

- **Make a backup** before going back.
- **1.9.53 and older** have no GUI password, so the web GUI is open again.
- **1.8.0** moved to a newer Supla device library, which converts the settings of thermostat, valve and container channels to a new format. Firmware older than 1.8.0 can't read them, so these channels lose their settings when you go back past 1.8.0.
- **1.8.30 and older** read only the first 4,160 bytes of the Supla settings file. The gateway keeps a trimmed copy for them, with the identity first, but some channel settings may be missing. See [The Supla settings file](backup-identity.md#the-supla-settings-file).

## Zigbee device firmware (Zigbee OTA)

Some Zigbee devices can receive firmware updates through the gateway:

1. Get the OTA file for your device from its manufacturer.
2. Upload it with `Upload Zigbee OTA file` on the `Gateway` tab.
3. Select the device on the `ZigBee devices` tab and start the update there.

Battery devices take a long time, sometimes hours, because they only wake up now and then. When you're done, clear the uploaded file in the Update Center to free the space.
