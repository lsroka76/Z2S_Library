# Adding a device

Most new devices only need an entry in the device database, as long as an existing driver fits.

!!! note "This page is still being written"
    It will cover:

    - Finding the model ID and manufacturer name, and the device's zigbee2mqtt definition
    - Picking a driver (`Z2S_DEVICE_DESC_...`) that matches what the device does
    - Writing the database entry: endpoints and flags
    - Worked example: the TS0502A dimmer fixed in 1.7.114
    - When a device needs a new driver, and where the code goes
    - Testing, and how to send a pull request or an issue
