# Backups and the Supla identity

Supla Cloud knows your gateway by two numbers, its **GUID** and its **AuthKey**. Together they are the gateway's **identity**. The gateway makes them at its very first start and keeps them in its settings file.

As long as the identity stays the same, the gateway keeps its place in Supla Cloud: its channels, names, scenes, schedules, notifications and history. If the identity is lost, the gateway registers as a **new device**, and all of that has to be set up again. Local actions are not affected: they use the gateway's own channel numbers.

This page explains how to keep a backup, how the gateway protects its identity, and how to put an identity back.

## Make a backup

Open the Update Center (`Gateway Update Center` on the `Gateway` tab) and go to `Partition Backup`. The browser downloads the gateway's memory areas as files:

| Button | What it saves |
| --- | --- |
| `NVS` | Settings kept outside the file system, such as the saved channel states, the GUI and Lua settings, and the GUI password (as a hash) |
| `LittleFS (spiffs)` | The gateway's file system: the Supla settings file with the identity, devices, channels, local actions and the Lua script |
| `ZigBee (zb_storage)` | The Zigbee network, so paired devices stay paired. Not shown on an S3 without the C6 coprocessor. |
| `Backup All Partitions` | All of the above, one file each |

The files are named after the address you opened the GUI with, for example `192.168.1.20_spiffs_backup.bin`. Keep them somewhere safe. The `spiffs` file holds the AuthKey, which works like a password for the gateway, and the [keys stored for scripts](lua-api.md#keys-and-tokens-outside-the-script); the `NVS` file is enough to get past the GUI password.

Make a new backup after bigger changes, such as pairing several devices, and before every update. The Update Center offers this by itself: before it installs a file, it asks `Backup & Update` or `Update without Backup`. Updates started from Supla Cloud can't make a backup first; see [Updates](updates.md#update-center).

!!! warning "`full_version` files erase everything"
    Writing a `full_version` file over USB erases the whole flash, including the identity, the Zigbee network and all settings. Use it for a first install, or when you have a backup to restore.

## The Supla settings file

The Supla part of the gateway's settings, including the identity, lives in one file, `/supla-dev.cfg`, with a copy in `/supla-dev.cfg.bak`. It grows with every channel: a gateway with 40 or more devices can reach several kilobytes.

Up to version 1.8.30, this file could be at most 4,160 bytes. Since 1.8.31:

- the file can grow up to 16 KB;
- the identity, e-mail, server and Wi-Fi details are written first in the file;
- the copy (`.bak`) is always kept within 4,160 bytes, with the identity first. If you go back to firmware 1.8.30 or older, that firmware reads the copy. It keeps the identity and Wi-Fi, but may lose the settings of some channels that didn't fit.

The `Supla config` line in the [status panel](web-gui.md#general-information-and-status) shows the size:

| Shown | Meaning |
| --- | --- |
| `1234 of 4160 bytes (29%)` | Fine. Older firmware can read the whole file. |
| Yellow, `near the limit of older firmware` | Above 80 % of 4,160 bytes. Only matters if you go back to 1.8.30 or older. |
| Yellow, `older firmware gets a trimmed backup` | Bigger than 4,160 bytes. Fine for this firmware; older firmware gets the trimmed copy. |
| Red, `NOT SAVED, config too large` | The settings no longer fit in 16 KB and can't be saved. Remove channels you don't need, then run `CONFIG-PRUNE`. |

Removing a channel used to leave its Supla settings in the file. `CONFIG-PRUNE` in the [telnet console](../reference/telnet.md) lists such leftovers, and `CONFIG-PRUNE CONFIRM` removes them. `CONFIG-INFO` shows how the file's size is made up.

!!! info "Why gateways became new devices after an update"
    Up to 1.8.30, when the settings file was full, the gateway silently left out what didn't fit, and that could be the identity. The gateway then made a new one at the next start and appeared in Supla Cloud as a new device. Gateways with many devices were hit most, often after an update or a downgrade. Since 1.8.31 this can't happen this way, and a lost identity can often be found in an older backup (see below).

## Locked identity

If the settings file exists but can't be read, or was read but has no GUID or AuthKey, the gateway **doesn't make a new identity**. Instead it locks:

- nothing is written to the settings file;
- the gateway doesn't register with Supla, so no new device appears in Supla Cloud;
- `General information` on the `Gateway` tab shows a red line starting with `IDENTITY LOCKED`;
- the [telnet console](../reference/telnet.md) starts as soon as Wi-Fi is up, so you can use `CONFIG-INFO`;
- in configuration mode, Zigbee isn't started, so the gateway's own Wi-Fi network works on a C6.

You then have three ways out:

1. **Put the old identity back** from a backup, as described below. This is the best choice: the gateway returns as the same device in Supla Cloud.
2. **Start with a new identity:** `CONFIG-NEW-IDENTITY CONFIRM` in the telnet console. The gateway registers as a new device. Enable registration of new devices in Supla Cloud first.
3. **Wait:** after **5 locked starts in a row**, the lock is released by itself. A file that couldn't be read is set aside as `/supla-dev.cfg.broken`, and the gateway starts with empty settings, so you enter the Wi-Fi and Supla details again in configuration mode. A file without an identity gets a new one, so the gateway becomes a new device. This way a gateway that also lost its Wi-Fi details doesn't stay unreachable forever.

!!! warning
    Every restart of a locked gateway counts towards the 5. If you want to keep the old identity, restore it before the gateway has restarted 5 times.

## Put an identity back

### 1. Find the GUID and AuthKey

You need both, each as 32 hexadecimal digits. Supla Cloud shows the GUID of a device, but never its AuthKey, so the AuthKey has to come from a backup of the gateway's file system (the `spiffs` file).

The script [`tools/z2s_extract_identity.py`](https://github.com/lsroka76/Z2S_Library/blob/main/tools/z2s_extract_identity.py) in the repository reads such a file. It needs Python 3 and nothing else:

```
python3 z2s_extract_identity.py 192.168.1.20_spiffs_backup.bin
```

It prints every GUID and AuthKey pair it finds. Besides the current settings file, it also finds older copies that the file system left behind, so it can often recover an identity that the current file had already lost. If it finds more than one pair, compare the GUIDs with the one shown for the gateway in Supla Cloud (device details) and use the matching pair.

The script works with backups from any version, including the partition dumps described in [Moving a 4 MB gateway](4mb-migration.md).

### 2. Enter them in the gateway

On the `Gateway` tab, under `Recovery`:

1. Paste the GUID into `Supla identity: GUID (32 hex digits)`.
2. Paste the AuthKey into `AuthKey (32 hex digits)`.
3. Type `RESTORE` in capital letters into `Type RESTORE to confirm`.
4. Click `Restore`.

The gateway saves the identity and restarts, and comes back as the Supla Cloud device of that identity. Dashes and colons in the numbers are ignored, so you can paste the GUID as Supla Cloud shows it.

From the telnet console, `CONFIG-RESTORE-IDENTITY <guid> <authkey> CONFIRM` does the same.

If the settings file couldn't be read, it is set aside as `/supla-dev.cfg.broken` before the identity is saved. The gateway may then start in configuration mode and ask for the Wi-Fi and Supla details again.

### 3. Tidy up Supla Cloud

If the gateway had already registered as a new device, delete that new device in Supla Cloud. The old device comes back online with its channels.

!!! tip "Replacing a broken board"
    Restoring works on a healthy gateway too, for example on a new board that replaces a broken one: the new board then takes over the old device in Supla Cloud. Never run two gateways with the same identity at the same time.
