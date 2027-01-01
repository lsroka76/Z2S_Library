# Local channels

Local channels live on the gateway itself instead of on a Zigbee device. They appear in Supla like any other channel of the gateway, and you can use them in local actions. Some read or drive the board's own pins (a relay, a sensor, a PWM output), others compute values or hold state: logic gates, virtual relays, calculated sensors and controllers.

## Adding and setting up a local channel

1. On the `Supla channels` tab, open the `Local logic & channels` panel and click the `Add ...` button for the type you want.
2. Select the new channel in the `Channels` list.
3. If the type has several functions, choose one in `Select local channel function`.
4. Enter its settings in `Channel custom parameters` (fields `PARAM(1)` to `PARAM(4)`, each with its own `Save` button) and, where used, in `Channel timings panel` (keepalive, timeout, refresh).

The label of each field tells you what it means for the selected channel. To delete a local channel, select it and click `Remove local channel`.

## Types

| Button | What it is |
| --- | --- |
| `Add logic gate` | Combines input pins with a logic operator: AND, OR, NOT, XOR, NAND, NOR, 3-input AND/OR, ONE-HOT, AT MOST ONE, INHIBIT, MAJORITY, or an S-R, J-K, D or T latch. Actions set the pins; the gate's output drives its events. |
| `Add virtual relay` | A switch with no hardware: a normal switch (restore, on or off after restart), a momentary pulse, or an astable cycle (on time, off time, number of cycles). |
| `Add virtual binary` | A binary sensor set and cleared by actions, optionally cleared automatically after a time. |
| `Add HTTP binary` | A binary sensor that calls a web address when it turns on, and repeats the call while it stays on. |
| `Add virtual hvac` | A thermostat without its own output; its heating and cooling drive other channels through actions. |
| `Add remote relay` / `Add remote thermometer` | A relay or thermometer of another Z2S gateway on your network. See [Channels of another gateway](#channels-of-another-gateway). |
| `Add remote SUPLA channel` | Reads a channel of any other device on your Supla account by its Cloud ID (since 1.9.70, needs SupLAN). Can also switch it, or receive button events, over the local network (since 1.9.71). See [Remote SUPLA channel](suplan.md#remote-supla-channel). |
| `Add virtual thermhygrometer` | A temperature and humidity channel that copies another channel. Without a source (`PARAM(3)` = `255`) a Lua script sets its values, see [Setting values](lua-api.md#setting-values). |
| `Add calculated thermometer` | A thermometer computed from another channel: dew point, heat index (feels like), a thermostat's heating setpoint, or a Calculated GPM's settings. |
| `Add calculated GPM` | A measurement computed from other channels, or a controller that drives a fan, heater or valve. See [Calculated GPM](#calculated-gpm). |
| `Add virtual GPM` | A general-purpose measurement set by actions. |
| `Add local relay (GPIO)` / `Add local binary (GPIO)` | A relay output or a binary input on one of the board's pins. |
| `Add local hvac (GPIO)` | A thermostat that switches one of the board's pins. |
| `Add local DS18B20 (GPIO)`, `Add local SHT3x (I2C)`, `Add local SHT4x (I2C)`, `Add local BH1750 (I2C)`, `Add local MAX44009 (I2C)`, `Add local HC-SR04 (GPIO)`, `Add local ADC (GPIO)` | Sensors wired to the board: temperature, temperature and humidity, light, ultrasonic distance, analog voltage. For DS18B20 see [DS18B20 thermometers](#ds18b20-thermometers). |
| `Add local PWM (GPIO)` | A PWM output on one of the board's pins, shown in Supla as a dimmer. See [Local PWM](#local-pwm). |
| `Add local BME280 (I2C)`, `Add local BMP280 (I2C)`, `Add local BME680 (I2C)`, `Add local SCD4x (I2C)`, `Add local AHT20+BMP280 (I2C)` | Sensors that give several values: temperature, humidity, pressure, gas resistance, CO₂. One click adds all the sensor's channels. See [Multi-channel sensors](#multi-channel-sensors). |
| `Add local AHT10/AHT20 (I2C)` | An AHT10, AHT20, AHT21 or AHT25 temperature and humidity sensor: one channel. See [AHT10/AHT20](#aht10aht20). |

!!! warning "Pins"
    Use only free GPIO pins. Pins used for flash, PSRAM, USB or booting are not safe, and on an S3 host GPIO 19 and 20 carry the link to the C6 coprocessor.

## Channels of another gateway

Two Z2S gateways in the same local network can share relay states and temperatures directly, without the Supla server.

- **Remote relay:** add one on both gateways. In each, enter the other gateway's IP address or its mDNS name with the prefix `mdns://` (`mdns://upstairs`), and the number of the remote relay there. Switching one then switches the other. To drive a real relay, connect it to the remote relay with [local actions](local-actions.md).
- **Remote thermometer:** turn on resending of the temperature in the flags of the source channel, and give it the address of the other gateway and the number of the remote thermometer (or virtual thermhygrometer) there. With [SupLAN](suplan.md#forward-temperature-and-humidity), values of any Supla device can be forwarded too.

### Gateway link

From firmware 1.9.53, gateways can exchange these values as signed messages (UDP port 1235). In the `Gateway Link` panel on the `Gateway` tab of **every** gateway, enter the same key (12–63 characters) and click `Save key`. It works at once; the channel settings stay the same. The same key is used for [messages between Lua scripts](lua-api.md#messages-between-gateways), but Lua doesn't have to be on.

With a key:

- The gateway doesn't stop and wait when the other one is off.
- A relay state or temperature that didn't arrive is sent again, first every 30 seconds, later every minute. Only the newest value is sent.
- A remote relay changes when the other gateway confirms. If both are switched while they can't reach each other, the later change wins on both.
- After a restart, a remote relay takes over the state of the other one.
- Nobody without the key can switch a relay through the link.

Without a key, gateways use the older commands on TCP port 1234, as before. They have no protection: any device in your network can send them.

**Older firmware:** if a gateway doesn't answer on the link, it gets the old TCP command. So you can update the gateways one by one. When all of them have a key and firmware 1.9.53 or newer, turn off `Accept old TCP commands` on each. That closes port 1234.

A new gateway, set up for the first time with firmware 1.9.54 or newer, starts with `Accept old TCP commands` off. Turn it on if an older gateway, or one without a key, has to send commands to it.

### Channels of another gateway on the TFT display

From firmware 1.9.59, a gateway with the 3.5" TFT display can show channels of up to 4 other Z2S gateways as normal tiles. From 1.9.60 it can also control them, when the other gateway allows it.

1. Enter the same link key on every gateway (see [Gateway link](#gateway-link)). All of them need firmware 1.9.59 or newer; the other gateways need no display and no other settings.
2. On the gateway with the display, open `TFT Display` (or `http://<gateway>/tft`). Under `Other gateways`, enter the mDNS name or IP address of each gateway and click `Save gateways`.
3. In a slot of a custom page, choose the `Gateway`, then the `Channel`. The editor asks the other gateway for its channels, which takes a few seconds. Click `Save to gateway`.

To control these channels from the display, switch on `Allow control from the display of other gateways` on the gateway that **owns the channels** (`Gateway` tab > `Gateway Link`). It is off by default and applies to all its channels that a display shows. Both gateways need firmware 1.9.60 or newer. Then a tap works as on the display's own channels: relays, valves, lights, roller shutters and thermostats. A tile's `confirm` option works too.

- After a tap the tile shows `waiting...` until the new state arrives.
- A tap that isn't answered within 3 seconds is given up and the display says so. The other gateway may still have received it, so look at the tile before you tap again.
- A tap switches only from the state that the display showed. If the channel has changed in the meantime, nothing is switched and the tile is refreshed.
- From 1.9.65, lights with colours have a `Colour` button after a tap on the tile, see [Colour of a light on a tile](#colour-of-a-light-on-a-tile). Both gateways need firmware 1.9.65 or newer; with an older one on the other side the button isn't there.
- Restart, pairing and updates of the other gateway aren't possible from the display.
- **All channels without tiles** (from 1.9.93): step 3 isn't needed just to look around. Tap `Devices` at the bottom of the display, then `Gateways` and the name of a gateway. The list shows all its channels with their states, 4 per page, like the list of the display's own channels. A tap on a row controls the channel, if the other gateway allows it. Only the gateway with the display needs firmware 1.9.93. States of up to 64 channels are kept current at once; on a bigger gateway the next 64 load when you page on.
- Anyone who can use the display can switch these channels. Think twice before you allow it on a gateway with a gate or a lock.

Good to know:

- A change arrives within a second or two. A single channel is sent at most once a second.
- When a gateway doesn't answer for about a minute, its tiles turn grey and say why: `no connection`, `gateway not found`, `old firmware there` or `no link key`. They come back by themselves.
- One display shows at most 64 different channels of each gateway. A gateway sends its channels to at most 2 displays.
- The Home view, the night clock and the Devices view show only the gateway's own channels.
- The states are signed, not encrypted: someone in your network can read them.

## DS18B20 thermometers

DS18B20 sensors share one data wire, the **1-Wire bus**. Each sensor has its own fixed 64-bit address, so many of them can hang on one GPIO pin. The gateway gives each sensor its own Supla thermometer channel.

### Wiring

| DS18B20 | Gateway |
| --- | --- |
| GND | GND |
| VDD | 3.3 V |
| DATA | A free GPIO pin, and a **4.7 kΩ resistor** between DATA and 3.3 V |

One resistor per pin is enough, however many sensors are on it. Ready-made waterproof sensors have three wires, usually black (GND), red (VDD) and yellow or white (DATA). Use only free pins, as for every local channel (see [Pins](#types) above).

### Find the sensors' addresses

1. On the `Supla channels` tab, open the `Local logic & channels` panel.
2. Enter the GPIO pin in the number field next to `Scan 1-Wire (GPIO)` (4 by default), then click `Scan 1-Wire (GPIO)`.
3. The status line of the panel lists the sensors on that pin, for example:

    ```text
    1-Wire scan, GPIO 4: 2 sensor(s)
    1. 28FF55CA6B18018D   21.4 °C   channel #12 LOCAL DS18B20 (GPIO)
    2. 28A1B2C3D4E5F601   19.8 °C   free
    ```

    Each line has the address, the temperature now, and the channel that already reads this sensor, or `free`.

To tell sensors apart, warm one in your hand and scan again: its temperature goes up.

What the scan can also say:

- `0 sensor(s)` and `Check 3.3 V, GND and the 4.7 kOhm pull-up between DATA and 3.3 V.`: no sensor answered. Check the wiring and the resistor.
- `no reading` instead of a temperature: the sensor was found but gave no valid reading. Check its power; long cables may need a stronger pull-up (2.2 kΩ).
- `parasite power`: at least one sensor takes its power from the data wire (VDD connected to GND). This works for a few sensors on short wires; for reliable readings connect VDD to 3.3 V.
- `GPIO ... can't be used`: the pin is taken by flash, PSRAM, USB, the console, the BOOT button, the status LED or the C6 link. Pick another one.

The scan works whether or not the pin already has DS18B20 channels. It doesn't change any setting.

### Add a channel per sensor

1. Click `Add local DS18B20 (GPIO)` once for each sensor.
2. Select the new channel in the `Channels` list.
3. `PARAM(1)`: the sensor's address from the scan, for example `28FF55CA6B18018D`. Click `Save`.
4. `PARAM(2)`: the GPIO pin. Click `Save`.

If only one sensor is on the pin, you can leave the address empty: the channel then reads the first sensor the bus finds. With two or more sensors, always enter the addresses, because the order in which they are found can change.

Each sensor is read every 10 seconds at full resolution (0.0625 °C). The timings panel isn't used. Channels on the same pin share one bus, and you can use several pins.

A DS18B20 channel can be the source of local actions and Lua rules, like any thermometer.

## Calculated GPM

A Calculated GPM is a general-purpose measurement channel whose value the gateway computes. It has two kinds of functions:

- **Calculated values** from another channel: air-quality figures from a temperature and humidity sensor, or a device's battery level.
- **Controllers** that turn a temperature into an output of 0–100 % and send it to a PWM output or a relay.

| Function (as in `Select local channel function`) | Source channel | Result |
| --- | --- | --- |
| `VPD (VAPOR PRESSURE DEFICIT) [kPa]` | Temperature and humidity | How dry the air is for plants: the saturation vapour pressure minus the actual one |
| `ABSOLUTE HUMIDITY [g/m3]` | Temperature and humidity | Grams of water per cubic metre of air |
| `SPECIFIC ENTHALPY [kJ/kg]` | Temperature and humidity | Heat content of the air (at standard pressure) |
| `DEW POINT SPREAD (CONDENSATION MARGIN) [K]` | Temperature and humidity | Temperature minus dew point. Near 0 means condensation. |
| `EQUILIBRIUM MOISTURE CONTENT (EMC) [%]` | Temperature and humidity | Moisture that wood settles at in this air (USDA Wood Handbook formula) |
| `READ CHANNEL BATTERY LEVEL [%]` | Any channel | Battery level of the channel's device, so you can chart it or use it in actions |
| `PWM LINEAR MAP (TEMP -> 0-100%) [%]` | Thermometer, temperature and humidity sensor, or thermostat | Output that follows the temperature between two points |
| `PWM PI CONTROLLER (TEMP -> 0-100%) [%]` | Same | Output that holds the temperature at a setpoint |
| `PWM PID CONTROLLER (TEMP -> 0-100%) [%]` | Same | As PI, with a damping term for fast-changing temperatures |

Enter the source channel number in `PARAM(3)`.

### Calculated values

For the five air functions, the source must be a temperature and humidity channel. For the battery level, it can be any channel: the gateway reads the battery of the device the channel belongs to.

!!! warning "Set the refresh time"
    The air functions are computed every **refresh** seconds (`Channel timings panel`). The refresh time of a new channel is 0, which means "never", so the channel shows no value until you set it, for example to 60. The battery level is read every 60 seconds when the refresh time is 0.

### Controllers: linear map, PI and PID

A controller reads a temperature, computes an output between 0 and 100 %, and shows it as the channel's value. If you enter a destination channel, it also drives that channel:

- **Local PWM** destination: the output becomes the PWM level directly.
- **Relay** destination (any relay channel, Zigbee or local): the output is turned into time-proportional switching (TPI). With 30 % and a 10-minute period, the relay is on for 3 minutes and off for 7, in every period.

Other channel types do nothing as a destination.

| Setting | Field | Meaning |
| --- | --- | --- |
| Algorithm parameters | `PARAM(1)` | Comma-separated values; see each algorithm below |
| Failsafe | `PARAM(2)` | What to do when the temperature can't be read: `-1` keeps the last output, `0`–`100` forces that output |
| Source | `PARAM(3)` | Thermometer, temperature and humidity sensor, or thermostat channel |
| Destination | `PARAM(4)` | Local PWM or relay channel, or `-1` for none |
| Refresh | timings | How often the output is computed, in seconds. 0 means every 5 seconds. |
| Keepalive | timings | TPI period for a relay destination, in seconds. 0 means 600; the minimum is 10. |
| Timeout | timings | Shortest on or off time for a relay destination, in seconds. 0 means a tenth of the period, at most 60. It is never more than half the period. |

!!! warning "Channels created with older firmware"
    A new Calculated GPM starts with no destination (`-1`). Channels created with older firmware started with destination `0` instead. If such a channel's `PARAM(4)` shows `0` and you didn't choose channel 0, set it to `-1` or the channel you want before choosing a controller function.

#### Linear map

`PARAM(1)`: `T_min,T_max,Duty_min,Duty_max`, for example `20.0,30.0,20,100`.

At `T_min` or below, the output is `Duty_min`. At `T_max` or above, it is `Duty_max`. In between it changes in a straight line. With the example, a fan runs at 20 % up to 20 °C, at 60 % at 25 °C and at full speed from 30 °C.

- The output never drops below `Duty_min`. To switch the output off below `T_min`, set `Duty_min` to 0.
- To get more output when it's colder (heating), swap the temperatures: `30.0,20.0,20,100` gives 100 % at 20 °C and below.
- With a thermostat as the source, the controller reads the thermostat's thermometer and goes to 0 % while the thermostat is off.

#### PI and PID

`PARAM(1)`: `Setpoint,Kp,Ki` for PI, or `Setpoint,Kp,Ki,Kd` for PID, for example `21.5,10.0,0.05` or `21.5,10.0,0.05,1.0`.

| Parameter | Unit | What it does |
| --- | --- | --- |
| Setpoint | °C | Temperature to hold |
| Kp | % per °C | Output for each degree of error. A positive Kp means heating (more output when too cold), a negative Kp means cooling (more output when too warm). |
| Ki | % per °C per second | Slowly adds output while the error lasts, so the temperature reaches the setpoint exactly. `0.05` adds 3 % per minute for each degree of error. |
| Kd | % per °C/s | PID only: holds back the output while the temperature is rising fast (or falling fast, when cooling) |

How the controller behaves:

- The added-up part never pushes the output beyond 0–100 %, so it recovers quickly after a long period at full output.
- The damping term (Kd) reacts only to the measured temperature, not to setpoint changes, and is smoothed against sensor noise.
- When the controller is switched back on, it continues from the current level of its Local PWM destination instead of starting from zero.
- Changing Kp, Ki or Kd while it runs keeps the accumulated part of the output.

**With a thermostat as the source**, the thermostat decides:

- the setpoint, which is the thermostat's heating or cooling setpoint, so the `Setpoint` value in `PARAM(1)` is ignored;
- the direction, from its mode. In heat-and-cool mode the sign of Kp chooses.
- the temperature, read from the thermostat's main thermometer, or its auxiliary one if the thermostat is set to control by that. A differential thermostat gives the difference of the two.

While the thermostat is off, off because of its sensor, or in a mode other than heat, cool or heat-and-cool, the output is 0 %. This way you set the temperature in the Supla app as usual, and the controller does the fine control.

**Tuning:** start with PI, a Kp of 10 to 20 and a Ki of about 0.02. If the temperature swings around the setpoint, lower Kp. If it settles too slowly or stays below the setpoint, raise Ki in small steps. Add Kd (PID) only when the temperature reacts quickly and overshoots, for example with a small electric heater.

#### Switching the controller off and adjusting it with actions

As the destination of a local action, a controller channel accepts:

- `TURN ON`, `TURN OFF` and `TOGGLE`. Off sets the output and the destination to 0 %. On resumes control.
- The `CGPM: ...` actions, which raise or lower one setting and save it:
    - `T_MIN` and `T_MAX` (by 0.1, 0.5, 5 or 10 °C), and `DUTY_MIN` and `DUTY_MAX` (by 1 or 5 %), for the linear map;
    - `SETPOINT` (by 0.1, 0.5, 5 or 10 °C), for PI and PID without a thermostat as the source.

    For example, `CGPM: INCREASE SETPOINT (+0.5)`. Two buttons can then work as "warmer" and "cooler". The 5 and 10 °C steps need firmware 1.9.64 or newer.

The on/off state is saved. After a restart, a switched-off controller stays off and leaves its destination as it is, so you can keep controlling a fan or heater by hand meanwhile.

#### Taking over by hand: MANUAL

A running controller sets its destination again and again, so a level you set yourself doesn't last. On a gateway with the TFT display, the controller panel (see below) has a `MANUAL` button for this. It makes the controller let go of its destination:

- A Local PWM keeps its level, and the knob on the display now sets it. A relay is switched off, and the round button on the display switches it.
- `AUTO` gives control back. PI and PID continue from the current PWM level. The output can still change at once, because it is computed anew from the temperature.
- MANUAL ends by itself after the time chosen in the TFT editor (2 hours by default). A restart of the gateway starts that time from the beginning.
- `TURN OFF` from an action also works during MANUAL: it sets the output to 0 %, and the controller then stays off.

!!! warning "Heaters"
    In MANUAL nothing watches the temperature. Don't use a controller as the only protection of a heater: keep a thermal cut-out or another safety device in the circuit.

#### Control panels on the TFT display

From firmware 1.9.61, a page of the 3.5" TFT display can be a ready-made panel. In the TFT editor (`http://<gateway>/tft`), choose the `Layout` of a custom page:

| Layout | Main control | Around it |
| --- | --- | --- |
| `Panel: controller` | A knob for the setpoint of a PI or PID controller (`AUTO`), or for the PWM level (`MANUAL`). Linear map has no setpoint, so in `AUTO` the panel only shows its output. | Temperature, setpoint, output, `AUTO` / `MANUAL` |
| `Panel: thermostat` | A knob for the setpoint of a thermostat | Two tiles of your choice, the state, `OFF` / `ON` / `AUTO` |
| `Panel: level` | A knob for a dimmer, a Local PWM or a roller shutter | Three tiles of your choice, quick buttons |
| `Panel: gauges` | Three gauges with a scale you set | Three normal tiles |
| `Panel: blinds` (from 1.9.62) | Up to six roller shutters, each as a window you pull the blind of | With two or more: one more window that moves all of them. Below: up, stop, 50 % and down for all |
| `Panel: light` (from 1.9.63) | One light over the whole page: a colour field, one pixel per degree of colour, and the brightness | 8 ready colours, on / off, and for a lamp with white a switch to a field of colour temperature and brightness |
| `Panel: scenes` (from 1.9.98) | Six buttons, each starts a [scene](#scenes-on-the-tft-display) | |

- For the controller panel you choose only the Calculated GPM channel. The panel finds the temperature source and the destination by itself. You can set the range and the step of the setpoint, and how long MANUAL lasts.
- The knob sends its value once, when you lift your finger. The `-` and `+` buttons send it 0.7 seconds after the last tap.
- Each new setpoint is saved in the flash memory of the gateway.
- On the blinds panel 0 % is open and 100 % closed. `All` shows the average position. A shutter that is offline is left out of commands for all.
- On the light panel, `Colour` and `White` only change the field. The light follows when you touch the field or a ready colour. While you drag, it gets a command about every 0.4 seconds and the final one when you lift the finger. Colours need a Zigbee light of this gateway; a Local PWM or a plain dimmer only gets the brightness.
- The main control of a panel must be a channel of this gateway, not of another one.

To show the setpoint or `T_min`/`T_max` in the Supla app, add a **calculated thermometer** with the function `READ CGPM SETPOINT (PI/PID)`, `READ CGPM T_MIN (LINEAR MAP)` or `READ CGPM T_MAX (LINEAR MAP)`, and the Calculated GPM's channel number as its source. It updates whenever the value changes.

### Scenes on the TFT display

From firmware 1.9.98, one tap can set up to 32 channels of the gateway. There are 18 scenes.

1. Open the `/tft` editor and press `Scenes`, then a free place. Give the scene a name, an icon and a colour.
2. Press `+ Add channels`, tick the channels and add them. They come with the state they have now.
3. Set what each channel gets: on / off, brightness, colour, `% closed` of a roller shutter, temperature. `Read current values` sets all rows to what the channels are now. Drag the rows to change the order.
4. `Test scene` runs it at once and shows the result of each channel. `Save scenes` stores all scenes.
5. Press `Back to layout` and give a page the layout `Panel: scenes`, or a tile of another page the kind `Scene`. Save the layout.

- The button shows the progress, then `Done`, or the first channel that failed. Hold the button to see all of them.
- `no answer` means that nothing was heard from the Zigbee device within 5 seconds of the last command. Thermostats are not checked, because battery ones take the command when they wake up.
- Skipped channels: offline, deleted, or of another type than when you added them. The rest of the scene runs.
- With `Ask to confirm`, a second tap within 4 seconds starts the scene.
- Gates, garage doors and door locks can't be in a scene, and neither can channels of other gateways.
- `Export` saves the scenes as a readable JSON file. Channel numbers differ on another gateway, so check the channels after `Import` there.

### Colour of a light on a tile

From firmware 1.9.65, a tap on the tile of an RGB or RGBCCT light opens the brightness window with a `Colour` button. It opens the same controls as `Panel: light`: the colour field, brightness, 8 ready colours, on / off and, for a lamp with white, the `White` field. It works from the `Devices` list too, and for lights of [other gateways](#channels-of-another-gateway-on-the-tft-display) that allow control.

The other button in the brightness window, `White %` / `Colour %`, chooses which brightness the slider changes.

## Local PWM

A Local PWM drives one of the board's pins with a PWM signal, for a fan, an LED strip through a driver, or a heating actuator. In Supla it's a dimmer: 0 % is off, 1–100 % is the level.

| Field | Format | Meaning |
| --- | --- | --- |
| `PARAM(1)` | `Pin,FreqHz,MinDuty,MaxDuty`, for example `18,5000,20,100` | GPIO pin; frequency in Hz (0 means 5000); duty at the lowest level (1 %) and at full level (100 %), both in percent |
| `PARAM(2)` | `0` or `1` | `1` inverts the signal, for drivers that switch on with a low level |
| `PARAM(3)` | `8`–`12` | Resolution in bits (other values mean 10) |

### How the level becomes a duty cycle

- **0 %** is always 0 duty: the output is off, or constantly high when inverted.
- **100 %** is `MaxDuty`.
- **1–99 %**, when `MinDuty` is above 0: `1 %` is `MinDuty`, and the levels in between are spread evenly up to `MaxDuty`. Use this for fans or LEDs that don't start below a certain duty: with `MinDuty` 20, every level above 0 really turns them on.
- **1–99 %**, when `MinDuty` is 0: the duty is the level times `MaxDuty` / 100.

Leave `MaxDuty` at 100 unless the load must never get full power.

### Frequency and resolution

Higher frequencies need fewer bits. If the gateway can't produce the combination you entered, the pin stays off and the log shows `ledcAttach failed`; lower the frequency or the resolution. 4-pin PC fans expect about 25 kHz. LEDs and most heater drivers work at a few kHz.

### Switching and actions

- Turning on (from the Supla app, an action or `TOGGLE`) brings back the last level that was used, not 100 %.
- The level is saved and restored after a restart.
- In local actions it accepts `TURN ON`, `TURN OFF`, `TOGGLE`, `BRIGHTEN WHITE` and `DIM WHITE` (10 % steps), and `BRIGHTEN WHITE WITH STEP` and `DIM WHITE WITH STEP` with a step of 0–100 in the subaction. Its own events (turn on, turn off, change) can drive other actions.
- In Lua scripts on an S3 host, use `z2s.set_brightness(ch, percent)`.
- As the destination of a [Calculated GPM](#calculated-gpm) controller, it follows the controller's output.

## Multi-channel sensors

BME280, BMP280, BME680, SCD4x and the AHT20+BMP280 board give several values from one reading. One click adds all of the sensor's channels:

| Button | First channel | Other channels |
| --- | --- | --- |
| `Add local BME280 (I2C)` | Temperature and humidity | Pressure (GPM, hPa) |
| `Add local BMP280 (I2C)` | Thermometer | Pressure (GPM, hPa) |
| `Add local BME680 (I2C)` | Temperature and humidity | Pressure (GPM, hPa), gas resistance (GPM, kΩ) |
| `Add local SCD4x (I2C)` | Temperature and humidity | CO₂ (GPM, ppm) |
| `Add local AHT20+BMP280 (I2C)` | Temperature and humidity (from the AHT20) | Pressure (GPM, hPa, from the BMP280) |

BME680 and BME688 use the same button. SCD4x covers SCD40 and SCD41.

The AHT20+BMP280 is a small board with two chips on one I2C bus. Temperature comes from the AHT20; the BMP280's own temperature is used only to calculate the pressure. If one of the chips stops answering, its channel shows no value and the other one keeps working; the gateway tries to bring the missing chip back every 10 readings.

### Settings

All settings are in the **first channel**; the other channels have none.

| Field | Format | Meaning |
| --- | --- | --- |
| `PARAM(1)` | `SDApin,SCLpin`, for example `21,22` | I2C pins |
| `PARAM(2)` | `0x76` or `0x77` | I2C address (BME/BMP: `0x76` or `0x77`; SCD4x always uses `0x62`). AHT20+BMP280: the BMP280's address, `0x77` on most boards; the AHT20 is always at `0x38`. |
| `PARAM(3)` | meters, for example `250` | Altitude. BME280, BMP280, BME680, AHT20+BMP280: pressure is converted to sea level; `0` shows the measured pressure. SCD4x: used for CO₂ compensation. |
| `refresh` (timings panel) | seconds | How often the sensor is read; default 30, at least 5 |

The SCD4x measures every 30 seconds in its low-power mode, so a shorter refresh doesn't give newer values. The BME680 heats its gas sensor for every reading, which warms the chip slightly; keep the refresh at 30 seconds or more for accurate temperature.

Units, precision, multipliers and dividers of the GPM channels can be changed in Supla Cloud like for any GPM.

### In Supla Cloud

Each sensor is a separate subdevice of the gateway, named after its first channel, for example `LOCAL BME280 (I2C) (Local::BME280)`. Its serial number shows the pins and address, for example `LOCAL-I2C-SDA21-SCL22-0x76`. A name change in the gateway shows up in the Cloud after the next connection.

Deleting any of the sensor's channels deletes the whole sensor, in Supla Cloud and in the gateway alike. Channels you don't need can be hidden in Supla Cloud instead. A gateway can have up to 16 such sensors.

When a sensor stops answering, its channels show no value after three missed readings, and the gateway tries to reconnect every 10 seconds.

## AHT10/AHT20

`Add local AHT10/AHT20 (I2C)` adds one temperature and humidity channel for an AHT10, AHT20, AHT21 or AHT25. The gateway recognizes which one it is by itself.

Its only setting is `PARAM(1)`: the I2C pins as `SDApin,SCLpin`, for example `21,22`. The address is always `0x38`. How often it's read is set with `refresh` in the timings panel (default 30 seconds).

Unlike the multi-channel sensors, it's an ordinary single channel: it isn't a separate subdevice in Supla Cloud.

For the board with both an AHT20 and a BMP280, use `Add local AHT20+BMP280 (I2C)` instead (see [Multi-channel sensors](#multi-channel-sensors)): it gives one temperature channel and adds pressure.

