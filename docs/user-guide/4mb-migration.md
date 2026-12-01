# Moving a 4 MB gateway to the new partition layout

From version **1.5.0**, the gateway program no longer fits in the program partition that 4 MB C6 boards used before (the layout from January 2025). The new layout takes a few hundred kB from the file partition and gives it to the program.

That's why the 4 MB `update_only` files carry `WARNING_NEW_SIZE` in their name: they only work on a gateway that already has the new layout.

- **New gateway:** install a `full_version` file of 1.5.0 or later, as in [Install the firmware](../getting-started/install.md). Later updates need nothing special.
- **Existing gateway installed before 1.5.0:** back it up, install `full_version`, then restore the backup, as described below. You do this once; after that, `update_only` files at `0x10000` work as before.

The steps use [ESPConnect](https://thelastoutpostworkshop.github.io/ESPConnect/), which runs in Chrome or Edge. It isn't the fastest way, but it is the safest and hardest to get wrong.

Original announcement and discussion: [Supla forum](https://forum.supla.org/viewtopic.php?p=233957#p233957).

## Part 1: Back up the gateway

1. Connect the gateway over USB, open ESPConnect and click `CONNECT`.
2. Go to `Flash Tools` and click `DOWNLOAD ALL PARTITIONS`.

    !!! warning
        The download sometimes fails partway. Check that you have all **10** `.bin` files. If it keeps failing, download these partitions one by one with `DOWNLOAD SELECTED PARTITION`: `nvs`, `spiffs`, `zb_storage`, `zb_fct`, `rcp_fw`.

3. Go to `LittleFS Tools` and download the gateway's files by hand, keeping the folder structure:
    - the three files in the root folder,
    - all files in the `supla` folder, saved into a folder named `supla`,
    - all files in the `z2s_gateway` folder, saved into a folder named `z2s_gateway`.

    You can skip the `zigbee_ota` folder.

You now have everything needed to rebuild the gateway in the new layout.

## Part 2: Install the new version

1. Erase the flash (optional, but recommended).
2. Write a `full_version` file of 1.5.0 or later at `0x0`, with or without logs.

## Part 3: Restore the backup

1. Connect the gateway over USB, open ESPConnect and click `CONNECT`.
2. Go to `Flash Tools`, then the `Flash Firmware` panel. For each of these four files:
    1. choose the file as the firmware binary,
    2. pick the matching entry under `Recommended offsets` (the flash offset fills in, for example `0x9000` for `nvs`),
    3. click `FLASH FIRMWARE`.

    | File | Offset entry |
    | --- | --- |
    | the `nvs` file | `nvs` |
    | `zb_storage.bin` | `zb_storage` |
    | `zb_fct.bin` | `zb_fct` |
    | `rcp_fw.bin` | `rcp_fw` |

    !!! danger "Don't write the other six files"
        The remaining `.bin` files from the backup belong to the old layout and must not be written to the new gateway.

3. Go to `LittleFS Tools`:
    1. Editing is locked at first: click `BACKUP` to unlock `SAVE TO FLASH`.
    2. Upload all the files you downloaded from LittleFS, in the same folders.
    3. Go back to the LittleFS root folder and only then click `SAVE TO FLASH`.

Restart the gateway. It should start with its previous settings, devices and Zigbee network.
