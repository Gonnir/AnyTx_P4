# AnyTx – Guition JC4880P443C-I-W (ESP32-P4, 4.3" 480×800)

The AnyTx RC transmitter (USB controller / SBUS / PPM / CRSF / Buttons and pots → ExpressLRS) on **a single board**.

> **Two boards, one project (in progress).** The S3 board (Guition JC3248W535, ESP32-S3, 480×320 landscape) is built from
> the same code. On the S3 the interface is fitted to the 480×320 display and the USB port can be switched (see *USB*).
> Still to do: CRSF with a real module, and trying sound and Wi-Fi on the S3 board. Where this document does not
> mention the S3, it refers to the P4 board.

**[User manual](docs/MANUAL.md)** for both boards ([PDF](docs/AnyTx_User_Manual.pdf)): wiring, first setup, every menu, troubleshooting.

## Structure

```
src/engine/   the engine: a port of the RP2040 code (mixer, CRSF, Engine, LinkServer, Companion, HID parser…)
              hal.h – interface of the hardware-dependent parts; engine_main.cpp – the counterpart of AnyTx.ino
src/hw/       shared hardware layer: the engine's HAL (hal_esp32.cpp), USB host and joystick, audio, SD listing, in-memory link
src/hw/p4/    the P4 board: board_pins.h (every pin), display (ST7701 MIPI-DSI + GT911), SD (SDMMC), codec (ES8311)
src/hw/s3/    the S3 board: board_pins.h, display (AXS15231B QSPI + touch), SD (SPI); hw/board.h: what a board implements
src/ui/form_*.h  board profiles: screen size, bars, home screen units (p4, s3)
src/ui/       the user interface (LVGL 9.2), reworked for 480×800
src/app, src/audio, src/net   unchanged parts of the panel firmware (LinkClient, WAV/MP3, Wi-Fi companion)
shared/       the link protocol (anytx_link.h)
sim/          full system simulation and tests running on the host
```

**Two FreeRTOS tasks:**
- *engine* (core 1, priority 5, 2 kHz tick): USB reports → auxiliary inputs → trim → mixing → override →
  throttle lock → link loss → CRSF/PPM output → timers, Special Functions, sound events → LinkServer.
- *user interface* (core 0): LVGL, touch, audio from the SD card, Wi-Fi companion, LinkClient.

The two talk over the old link protocol, but through two lock-free memory rings instead of a UART. So the engine and the UI
never touch each other's data (no thread-safety bugs), and the tested synchronisation logic stayed unchanged.
The engine is fully functional without the UI, just as the RP2040 was without the panel.

## Wiring

Every external signal is on the **JP1** pin header on the back (2×13, 2.54 mm). Signal levels are 3.3 V.

| Function | JP1 pin | Note |
|---|---|---|
| CRSF TX → ELRS module | **IO32** | with single-wire (JR/S.Port) wiring this is the only signal wire |
| CRSF RX ← ELRS module | **IO33** | only with two-wire wiring |
| AUX RX | **IO31** | SBUS (inverted, 8E2), CRSF aux / ELRS receiver, or the **RP2040 I/O expander** (see below) |
| PPM input | **IO30** | rising edge |
| PPM output (trainer) | **IO32** | on the CRSF TX pin when Output = PPM |
| 5 V, GND | 5V / GND | supply of the ELRS module |

The pins are in one place, at the top of `src/engine/config.h`, and can be overridden with a build flag (`-DPIN_CRSF_TX=…`).
Buttons and potentiometers can be wired directly to the free pins of JP1 (IO28, IO29, IO34, IO49–52), see below.
IO35 is a strapping pin, do not use it.

### Direct buttons and potentiometers on the panel (Panel I/O)

One pin = one button or one axis, without multiplexing. The engine reads them at 2 kHz (about 0.5 ms),
so this is the place for whatever is sensitive to latency (sticks, throttle); the less time-critical extra
buttons and potentiometers can go to the RP2040 I/O expander (200 Hz). Both work at the same time.

| Pin | Can be |
|---|---|
| IO28, IO29, IO34 | button |
| IO49, IO50, IO51, IO52 | button or potentiometer (ADC, 12 bit) |

- **Button**: by default it pulls the pin to GND (internal pull-up). With the "To 3V3" direction it pulls to 3.3 V (internal pull-down).
  Debouncing: the first edge counts immediately, after that it does not change for 15 ms.
- **Potentiometer**: its two ends to 3.3 V and GND, the wiper to the pin (a pot of around 10 kΩ is recommended). Calibration: Start →
  turn to min/max → Next → centre it → Save. The direction can be reversed and a deadband set. Never put more than 3.3 V on the pin!
- Setup: **System › Input device › Panel I/O** (the function and calibration of the pins belong to the board).
- Can be enabled per input device: **System › Input device › Panel buttons and pots**. It is enabled on the built-in input
  device; when disabled, the panel pins give 0 / their rest value.
- As a source: *Panel pots* / *Panel buttons* in input and mix lines (under their taught names); as a trim button on the Trims
  page; Special Function and sound trigger: *Panel button* / *Panel pot*.
- In the web editor: **Device › Panel I/O** (with live value and "take the live value as min/centre/max" buttons),
  the per-input-device switch on the *Controls* tab, and the panel pins in the source, trim and SF lists.
- The link protocol version is 6 (it cannot be mixed with the old panel firmware, but here everything runs on one chip).

### ADS1115 (4 more potentiometers over I2C)

An ADS1115 module wired to the **SDA / SCL** pins of JP1 (the same I2C bus as the touch controller and the audio codec;
its address does not clash with them). It does not take up any of the Panel I/O pins.

| ADS1115 | JP1 |
|---|---|
| VDD | **3V3** (not 5 V!) |
| GND | GND |
| SDA / SCL | SDA / SCL |
| ADDR | GND → 0x48 (any of 0x48–0x4B is fine, the firmware finds it) |
| A0–A3 | the wipers of the potentiometers (their two ends to 3V3 and GND) |

- Setup: **System › Input device › Panel I/O**, the "ADS1115" section at the bottom of the list: status (*Found at 0x48* /
  *Not found* / *Not used*), and A0–A3 individually *Off* or *Pot / axis*, with calibration, direction and deadband –
  the same way as the JP1 potentiometers (the raw range here is 0..32767, 3.3 V ≈ 26400).
- As a source: *Panel pot* → *ADS A0..A3*; also as a potentiometer for SF and sound triggers. The same per-input-device
  on/off switch applies to it (System › Input device › Panel buttons and pots).
- Timing: the chip measures one input at a time (860 samples/s); a separate background task (core 0) steps through the
  enabled ones in turn: ~1.3 ms per input, so 1 input refreshes in ~1.3 ms and 4 inputs in ~5 ms.
  The engine's 2 kHz loop never waits for I2C. So for a stick JP1 IO49–52 is better, the ADS is meant for secondary
  axes (knob, slider). Leave an unused input *Off*, that makes the others faster.
- If the chip does not answer (or drops off while running), its inputs stay at the rest (centre) value, the menu and
  the web editor show *Not found*, and the firmware looks for it again every half second.
- Web editor: the ADS1115 section at the bottom of **Device › Panel I/O**, with live value and status.

### RP2040 I/O expander (14 buttons + 4 potentiometers)

A **Waveshare RP2040-Zero** with its own firmware (`rp2040_io/`), the same on both boards. There is nothing to configure on the Zero.

| RP2040-Zero | Where to |
|---|---|
| **GP0** (TX) | S3: **RXD = IO44** (F1 connector, next to the USB-C); P4: **IO31** (JP1) |
| GND | GND (common) |
| 5V | 5 V. If the Zero is powered from its own USB, do **not** connect this, only GND and GP0 |
| GP2 … GP15 | 14 buttons or switches, the other contact to GND (internal pull-up, no resistor needed) |
| GP26 … GP29 | wipers of 4 potentiometers; their two ends to the Zero's **3V3** and GND pins (never to 5 V) |
| GP1 (RX) | not needed; can be wired to the S3's **TXD** (IO43), which carries the serial log, the expander does not read it |
| GP16 | taken: the LED of the board |

- Firmware: plug in the Zero while holding the BOOT button, then copy `bin/anytx_io_expander_rp2040_zero.uf2` to the
  `RPI-RP2` drive. Building: `pio run -d rp2040_io`.
- Checking without AnyTx: the Zero's LED blinks slowly and changes colour when a button is pressed; the live values can be seen on its USB serial port (115200).
- Setup: **System › Input device › Panel I/O**, *RP2040 I/O expander* at the bottom of the list: status, the pressed buttons, and the four
  potentiometers (Pot / axis, calibration). The buttons work by themselves. In the source pickers they are called *Exp GP2…GP15* and *Exp GP26…GP29*;
  the teaching wizard recognises them too (a potentiometer has to be set to *Pot / axis* first). *Use in this model* is needed here as well.
- On the P4 the serial input is shared with SBUS, the ELRS repeater and the old Pot/Btn UART mode: the expander is switched off in those.
  On the S3 it has its own receiver and works next to any input mode.
- **Dropout:** if the expander sends nothing for 250 ms and an input or mix line of the model uses it, every channel goes to its failsafe value
  (Hold or Fixed), so a throttle wired to it does not jump to the middle. After a dropout longer than 3 s the start-up throttle check applies again.
- Protocol: 115200 8N1, 18 bytes every 5 ms, CRC16 (`shared/iox.h`). Debouncing: 15 ms, in the engine.

**The old second RP2040** (Pot/Btn UART packet) can still be used as a separate input mode: its TX to **IO31**, common GND, and set System › Input device › Input devices › Input type to *Pot/Btn UART*.
The packet format is unchanged (115200 8N1, `AA 55 n_pot n_btn …`). The CRSF of an ELRS receiver
(*ELRS repeater*) or SBUS (*SBUS input*) can be connected to the same place.

### SBUS and PPM

| Signal | S3 | P4 |
|---|---|---|
| SBUS in (straight from the receiver, without an inverter) | IO14 | IO31 |
| PPM in | IO14 | IO30 |
| PPM out (Output = PPM) | IO17 | IO32 |

- The pin is a 3.3 V one: a 5 V PPM or SBUS signal needs a voltage divider (e.g. 10 kΩ + 20 kΩ). A common GND is always needed.
- SBUS uses the CRSF scale (172 / 992 / 1811 = -100 / 0 / +100 %) and passes through 1:1 without calibration. If you calibrated an
  SBUS input in a version before 2026-12-22, calibrate it again.
- PPM: 4-16 channels, rising edge to rising edge, 1000-2000 µs. Corrupted frames are dropped, the channels do not slip.
- Measured on S3 hardware by reading back the pin's own signal: SBUS 647 / 647 frames without errors; PPM 8 channels accurate to the µs (before that it
  jumped by +-40 µs and the last channel was missing). Not tried yet with a real receiver / another radio.
- Trying it with a receiver: 1. wire it as above; 2. System › Input device › Input devices › Input type = *SBUS input* (or PPM); 3. in the log
  `input: SBUS In, ... frames, 0 bad`; 4. the channels move between -100…+100 %; 5. the receiver's failsafe puts the channels into failsafe.

### USB
- **"High speed" USB-C** = USB host for the controller (gamepad, Xbox 360/One, PS3/4/5, EdgeTX radio, T8L HID or CRSF-CDC).
  With a USB-C (male) → USB-A (female) OTG adapter. USB hubs are handled by ESP-IDF, but it has not been tried with a hub.
  Tried on the P4: RadioMaster T8L in USB joystick mode (2026-12-24).
- **"Full speed" USB-C** = USB-Serial/JTAG: upload, serial log, power.
- On the board the VBUS of the two ports is a common 5 V rail: the controller gets power when the board is supplied from the other USB-C or
  from the 5 V of JP1. (With only the lithium battery, 5 V on the host port is not certain.)

### USB port: controller or PC (S3: System › Input device › USB port)

The P4 has two USB-C ports, so it has no such menu item: the "High speed" port belongs to the controller (or the joystick output), the "Full speed" one to the PC.

| Setting | S3: the only USB-C |
|---|---|
| **Input** (default) | USB host: gamepad, EdgeTX radio, CRSF-CDC; the PC does not see the board in this mode (no COM port) |
| **PC** | log and upload (USB-Serial/JTAG) |
| Output type = *USB joystick* | joystick with a serial port next to it (log, upload); PID 0x0008 |

- Switching saves and restarts. The joystick output always takes the port; the label of the row shows who is using it.
- **Getting the S3 back for the PC** from *Input* mode: *PC* in the menu; or *System › Device › Safe*; or the BOOT button pressed immediately
  **after** power-on (RESET) and held for 2 s. If BOOT is already pressed during RESET,
  the chip enters download mode: uploading works then too.
- On the S3 the log also goes out on UART0 (F1 connector: IO43 TX, IO44 RX, 115200).

**Test steps for the S3 (whether the USB-C supplies power as a host has not been measured on hardware yet):**

| # | Step | Good if | If not |
|---|---|---|---|
| 1 | USB port = *Input*, power the board from the F1 VIN (5 V) or a battery, nothing in the USB-C | it starts, the label is *Gamepad, radio, CRSF* | power supply |
| 2 | OTG adapter into the USB-C, measure VBUS with a multimeter, without a controller | 4.75–5.25 V | the board does not supply power: a powered OTG adapter or hub is needed |
| 3 | Gamepad into the adapter | the gamepad's LED is on, the counters of *System › Input info* increase | step 2, another adapter |
| 4 | Move the sticks | the Channels page follows | *USB options › Raw HID* |

### USB joystick output (for PC simulators)

**System › Output › Output type = USB joystick** (restarts). The "High speed" USB-C is then not a host but a
HID device: it appears on the PC as a game controller called **"AnyTx Joystick"** (Windows: *Game Controllers* / `joy.cpl`,
Linux: `/dev/input/js*`, macOS: HID gamepad), without a driver. In the web editor: Device › Output.

| HID | Channel |
|---|---|
| X, Y, Z, Rx, Ry, Rz, Slider, Dial (16 bit, ±32767) | CH1–CH8 (after mixing, trim, curve and failsafe, as it would go to ELRS) |
| buttons 1–8 | CH9–CH16 above +50% |
| buttons 9–16 | CH9–CH16 below −50% (so a 3-position switch is two buttons) |

- Inputs in this mode: Panel I/O, ADS1115, the RP2040 I/O expander, SBUS/PPM in, virtual buttons
  and axes – **not a USB controller**, because the port now goes to the PC.
- The header shows "NO PC (USB)" until the PC has recognised it; then "READY". On the Output screen: *PC connected*.
- The engine computes at 2 kHz, the report is sent immediately on a change (at most ~1 kHz), and the HS endpoint can be polled every
  125 µs: the latency towards the PC is ~1–2 ms.
- USB ID: VID 0x1209 / PID 0x0007 (pid.codes test ID, for own use).
- The "Full speed" USB-C (log, upload) is independent of this and keeps working.
- To go back: Output type = CRSF or PPM (restarts, the USB host starts again). Can also be chosen per model (see *Input devices and models*).

## Storage: SD card or internal flash

- **With an SD card** (FAT32): the settings, the input devices and the models are on the card:
  `/anytx/settings.bin`, `/anytx/r/RRRR/radio.bin` and `/anytx/r/RRRR/MMMM.bin` (one folder per input device).
  They can be backed up and copied on a computer. On the first start, if there is no AnyTx data on the card yet but there is on the
  internal flash, it is copied over once (the internal copy stays as a backup).
- **Without a card**: the LittleFS partition of the internal flash (`default_16MB.csv`, label "spiffs").
- Sounds: the **EdgeTX sound pack** in exactly the structure of the zip (`SOUNDS/en/SYSTEM/…`, `SOUNDS/en/…`), see below.
  If there is no `SOUNDS` folder, the old numbered files keep working from the `/sounds` folder (or the root): `0114_hello.wav`, `114.mp3` etc.

### Sounds: EdgeTX sound pack

Copy the contents of `edgetx-sdcard-sounds-en-*.zip` unchanged to the root of the SD card
(→ `/SOUNDS/en/SYSTEM/0000.wav …`, `/SOUNDS/en/armed.wav …`). The firmware recognises it at start-up (if there is no `en`,
the first language that has a `SYSTEM` folder) and assigns a track number to all 568 files (`src/audio/edgetx_en.h`,
generated: `tools/gen_edgetx_sounds.py` from the pack's `voices/en-US.csv` description). The player converts the 16 kHz mono WAVs
to 44.1 kHz (checked by decoding all 568 files).

| Event / function | Sound file | Track |
|---|---|---|
| Startup | SYSTEM/hello.wav – "Welcome to EdgeTX" | 114 |
| Link up | first connection: SYSTEM/telemco.wav – "telemetry connected"; later SYSTEM/telemok.wav – "telemetry recovered" | 115 |
| Link lost | SYSTEM/telemko.wav – "telemetry lost" | 116 |
| Throttle warning | SYSTEM/thralert.wav | 117 |
| Signal low / critical | SYSTEM/rssi_org.wav / rssi_red.wav – "RF signal low / critical" | 118 / 119 |
| Trim max / min / centre | SYSTEM/maxtrim / mintrim / midtrim.wav | 120 / 121 / 122 |
| Inactivity | SYSTEM/inactiv.wav – "inactivity alarm" | 123 |
| Minute announcement | number: SYSTEM/0000–0099.wav (track = 1 + number), then SYSTEM/minute0.wav "minute" / minute1.wav "minutes" | 1–100, 111/112 |
| Timer over | Timer 1/2/3: SYSTEM/timovr1/2/3.wav – "timer N elapsed"; Timer 4: warnng.wav – "warning" (the pack has 3 timers) | 113 |
| SF "Reset timer" (Timer 1–3) | timrs1/2/3.wav – "timer N reset" | 1412–1414 |
| Battery: low / critical | SYSTEM/lowbatt.wav – "transmitter battery low" / clobat.wav – "critical low battery" | 1190 / 1370 |

- The track number of the other sounds (flags, flight modes, car, video …) is 1000 + the CSV's "String ID"; the sound picker shows the
  phrases of the pack ("gear up", "armed") and searches them too. Own files come first, then the phrases, finally the numbers.
- Own sound: put it into the `/SOUNDS/en` folder (wav or mp3); it gets a number between 2000 and 2999 computed from its name,
  which stays the same after a restart.
- If you replace the default sound of an event with your own, that one is played (the refinement of timers/link above applies only
  to the default value).
- Old settings work unchanged: the existing defaults (111–123, 1–100) point to the matching files of the pack.
  Battery sounds saved earlier as "Off" change once to the new default.
- Web editor: a number or a phrase can be typed into the sound fields (suggestion list with the pack's 568 phrases), with the text of the sound below.
- The current storage is shown in the System › Device › Storage row.
- *System › Device › Free memory*: the free internal RAM and PSRAM, with the lowest value measured since start-up in brackets. Yellow if the
  low point of the internal RAM went below 48 KB.
- The user interface's own settings (brightness, theme, battery, Wi-Fi) are in NVS, as before.
- The home screen layout is on the storage, per model: `/anytx/home.bin` and `/anytx/home/*.bin` (`/littlefs/...` without a card).

## Building and uploading

PlatformIO (pioarduino 55.03.39 = Arduino core 3.3.9, ESP-IDF 5.5):

```
pio run -e jc4880p443_r3 -t upload     # ESP32-P4 rev 3.x (newer production)  <- default
pio run -e jc4880p443 -t upload        # ESP32-P4 rev 1.x (the 2025 boards)
pio run -e jc3248w535 -t upload        # ESP32-S3, JC3248W535 (in progress, see above)
pio device monitor
```

The first lines of the serial log show the chip revision (`chip rev …`), or use `esptool.py chip_id`.
With the wrong variant the bootloader stops with a "chip revision" error – upload with the other environment then.
Use the **Full speed** USB-C for uploading. If the board does not enter download mode: hold the BOOT button + RESET.

The following should appear on the serial monitor:
`AnyTx (ESP32-P4, JC4880P443) starting`, `SD: … MB card`, `engine fs: …`, `display: ST7701 480x800 MIPI-DSI ready`,
`touch: GT911 …`, `audio: ES8311 ready`, `usb: host started on the high-speed USB-C port`.

## The menu (480×800, portrait)

Four tabs at the bottom:
- **Home** – customisable, swipeable pages (up to 6), with up to 8 widgets below each other on each page.
  One page by default: the two sticks (with trims), the timer, the full link statistics and CH5–CH12.
  With several pages, swipe horizontally (or tap the dots at the bottom) to change pages. See below: *Home screen*.
- **Channels** – the 16 **outputs** (EdgeTX Outputs): value, bar, name, and how many mix lines drive it. Tapping opens the
  output editor: *Mixes* (the mix lines of the channel), name, direction, lower / upper limit, subtrim, output curve,
  failsafe (and capturing the current value), *Reset*.
- **Model** – what is saved with the model:
  - *Active model*: **Models** (the models of the loaded input device: save, new, load, rename, delete), Setup wizard,
    Model settings (output, Model ID);
  - *Mixing*: **Inputs**, **Mixes**, **Curves**, **Global variables**, **Trims**;
  - *Switches and functions*: Logic switches, Special functions, Timers;
  - *Telemetry and screen*: Telemetry, Find model, Home screen.
- **System** – what belongs to the device or to the input device:
  - *Radio link*: ELRS Setup (live parameter tree from the module), Output setup, Wireless;
  - *Input device*: **Input devices** (select / load, new, rename, USB binding, delete), **Controls** (teaching wizard), Calibration, the on/off switch of the panel buttons / pots,
    Panel I/O, USB options (the Input type is on the Input devices page);
  - *Sound and alerts*: **Sound setup** (sound, volume, Events, Triggers, Beeps), Safety;
  - *Display and power*: Display, Battery;
  - *System*: Flight log, Input info, Device (storage, restart, safe mode, factory reset).
- The status bar shows the name of the running model (or "not saved" if it is not in the library yet).
- Sound setup moved to the System tab, because the sound settings belong to the device and are not per profile. The sound switch
  and volume used to be on the System tab separately as well; this duplication is gone. The Beeps rows moved to their own
  page, and the sounds of the battery alarms to the end of the Events list.

### Bluetooth game controller

The board has no Bluetooth output of its own: use the **"BLE Joystick" mode of the ELRS module** for this (on ESP32-based
TX modules, started from the ELRS Lua menu / System › ELRS Setup). AnyTx still sends CRSF to the module then,
and the module passes the channels on as a Bluetooth gamepad – it does not transmit a radio signal meanwhile.
This way the C6's radio is used only by Wi-Fi (web editor).

### Beeps (tone generator) and the trim centre stop

The panel can also beep on the speaker, without a separate buzzer or sound file. The firmware generates the tone
(`src/audio/tone.h`) and mixes it over the announcements, so it does not interrupt them.

- **Trim beep:** a short tone at every step, whose pitch follows the position of the trim (600–1600 Hz).
  Two short high tones sound at the centre, and a longer high (upper) or low (lower) tone at the ends. It also respects the
  per-channel "trim sound off" setting. If many trims change at once (loading a profile), it does not beep.
- **Countdown:** a count-down timer beeps every second in the last 5 / 10 / 20 / 30 seconds before it
  expires; higher in the last 3 seconds.
- **Backup alarm:** if a sound file is missing or there is no SD card, a two-tone alarm sounds instead. So
  the battery and link alarms can be heard without the sound pack too.
- Setup: **System › Sound setup › Beeps**:
    - main switch;
    - beep volume relative to the main volume, with a test button;
    - trim beep;
    - countdown;
    - missing file.

  These are the panel's own settings, and the panel backup (`u.beep`, `u.beepfb`) carries them too.

**Trim centre stop:** with a held trim button (physical, virtual or panel button) the trim stops at its centre. This
is so even if the step would jump over zero. If the button is still held after **0.8 seconds**, the trim moves on
slowly (in 100 ms steps). A new press moves it on immediately.

### Three-layer model (EdgeTX style): Inputs → Mixes → Outputs

Mixing follows that of EdgeTX, and the arithmetic is the same (in −1024…+1024 internal units, `shared/model_def.h`, used by the engine,
the display and the web editor's preview alike). There are no flight modes, there are global variables.

**1. Inputs (Model › Mixing › Inputs)** – I1–I16, each can have a name and several lines (64 lines in total).
- The value of the input is the **first line** whose switch is on (or that has no switch). This gives you
  dual rate, for example: a 70 % line on a switch at the top, and the 100 % line without a switch below it.
- Per line: **source** (taught stick / pot / button, virtual axis and button, panel pot and button, MAX, trim, GV,
  logic switch), **weight** and **offset** (±100 % or ±GVn), **curve** (Expo / Diff / Function / Curve CVn or
  mirrored !CVn), **switch** (can be negated), **trim** (off or T1–T8).
- The source and the switch can also be learned (**Learn**: move the stick or press the button), for a new line and in an existing one;
  panel and expander controls count too.
- Order: source → curve → weight → offset, and the trim at the end.

**2. Mixes (Model › Mixing › Mixes)** – up to 64 lines, run in order per channel.
- Source: input (I1–I16), any taught or virtual control, MAX, trim, GV, channel (the value of the previous
  cycle), logic switch.
- **Weight and offset ±500 %** (or ±GVn), curve, switch (can be negated), **Add / Multiply / Replace**, *Include trim*,
  *Toggle* for a switch source (changes on every press), **delay up/down** and **slow up/down** (in 0.1 s units).
- The value of a switch source (button, logic switch) is −100 / +100 %.
- In the lines of the channel and in the line editor a **live bar** on the right of the header shows the current
  output of the channel (%), so the effect is visible while editing.
- If the line has a curve, a **curve preview** appears in the editor: the curve in small, with a dot on it that
  shows the current value of the source live (in → out %). For a CVn curve, tapping the card opens the curve editor,
  and Back returns from there to the same line.

**3. Outputs (Channels tab)** – the final 16 channels. The order is as in EdgeTX's `applyLimits`:
output curve → **subtrim** (±100.0 %, in 0.1 % steps) → **min / max** (this *scales*: −100 % gives the lower limit,
+100 % the upper one, it does not clip) → **direction** → CRSF. Failsafe per line: hold or a value.

**Curves (Model › Mixing › Curves)** – CV1–CV16, 2–17 points, even or custom x, optionally smooth (Hermite).
In the editor the points can be dragged (the page does not scroll meanwhile); the graph is narrower than the screen, and the page can be scrolled by finger next to it; changing the number of points resamples the curve.

**Global variables (Model › Mixing › Global variables)** – GV1–GV9: name, value, min / max, 0 or 1 decimals.
- As a weight / offset ±GVn (in %, rounded with one decimal), as a mix line or logic switch source its own value.
- Special function: **Adjust GV** – sets it to a value, follows a source, or steps it on every activation.

**Trims (Model › Mixing › Trims)** – the values of T1–T8 and the step belong to the model. The trim buttons come from the input device (during teaching
or on the Trims page), so all models of the input device use the same buttons. The trim display of the home
screen always shows T1–T4, and T5–T8 only if they have a button, with the name of the control.

### Input devices (System › Input device › Input devices) and models (Model › Models)

The library is on the SD card (`/r/RRRR/radio.bin` and `/r/RRRR/MMMM.bin`), with a practically unlimited number of entries.
- **Input device**: the taught controls (name, kind, trim), the calibration, the trim buttons and the on/off switch of the
  panel buttons. It can be **bound to a USB device** (VID:PID), **built-in** (the panel's own buttons and pots,
  without an external input), or **manual** (a copy of the running input device). A new USB one is only added, the running one
  stays loaded, and its controller need not be plugged in: the first unknown one plugged in later is bound to it (VID 0xFFF1 until then).
- **Model**: everything else (inputs, mixes, outputs, curves, GVs, trims, logic switches, functions, timers,
  telemetry alarms, Model ID, output), and its own home screen.
- The two screens are separate: **System › Input device › Input devices** manages the input devices (which one should be
  loaded, new, rename, USB binding, delete), while **Model › Models** always shows the models of the loaded input device
  (save, new empty or copied model, load, rename, delete). If another device gets loaded meanwhile (for example
  by plugging in USB), the Models screen shows that one's models immediately.
- On the page of a model (tap its row): *Load*, *Rename*, **Picture** (the model's picture from the SD card) and *Delete*.
  The picture of the model is also shown in small before its name in the Models list.
- With an empty library a **BUILT-IN** input device with a *MODEL 1* is created at start-up.
- When a bound USB controller is plugged in, its input device is loaded with its most recently used model. If no input
  device is bound to the controller, the running one stays.
- The output of a model (*Model settings › Output*: Device default / CRSF / PPM / USB joystick) can differ from the running one:
  loading then saves and restarts; with the same output there is no restart.
- Saving: *Save* on the Models page, or the *Also save into the active input device and model* switch of the web editor.

**Web editor (AnyTxCompanion).** *Input devices & models*: the library (load, edit, copy, rename,
delete, new input device with USB binding, download, full backup and restore – with the models' home screens). Tabs of the *Model*
group: Inputs, Mixes, Outputs, Curves (with a graph), Global variables, Trims, Logic switches, Functions & timers,
Model settings; the *Input device* group: Controls (names, kinds and trims of the taught controls; the switch of the panel buttons)
and Calibration. A saved model can also be edited without disturbing the running one (*Edit* in the row of the model). The old
(version 1, profile-based) backup files cannot be restored.
- Companion protocol (version 2): input device keys `pio tbtn ctl.N cal.N`; model keys `mid tso pout trim in.N.name
  ex.N mx.N out.N out.N.name cv.N cv.N.name gv.N gv.N.name sf.N ta.N ls.N tm.N`; library commands `RLIST MLIST RGET MGET
  RBEGIN/RSET/REND MBEGIN/MSET/MEND RLOAD MLOAD RDEL MDEL RREN MREN`, home screen `HGET/HBEGIN/HDATA/HEND/HDEL rrrr mmmm`.

### Teaching wizard (System › Input device › Controls)

Every stick, pot, button and trim button has to be taught once: *Teach a control* → move it (an axis over its full
travel, press a button) → name → does it have a trim (if so, the up and down buttons have to be pressed too) → next.
The panel's own pots and buttons are recognised as well. After this their names appear in every source list (e.g. "Aileron
(Axis 1)"). *Make inputs* creates inputs and mix lines from the taught sticks.

The **Setup wizard** works in this structure too: it creates inputs (with the trims), mix lines and outputs,
and puts the motor curve into CV1 as an output curve.

### Telemetry (Model › Telemetry)

The ELRS module also passes on the CRSF telemetry of the receiver and the flight controller (Betaflight/INAV/ArduPilot), and AnyTx
processes it:

| Frame | Sensors |
|---|---|
| 0x08 Battery | battery voltage, current, consumption (mAh), charge % |
| 0x02 GPS | position, speed, heading, GPS altitude, satellites |
| 0x09 Baro / 0x07 Vario | barometric altitude, climb rate (m/s) |
| 0x1E Attitude | pitch, roll, yaw |
| 0x0A Airspeed | airspeed |
| 0x21 Flight mode | flight mode text (e.g. ACRO, ANGLE, !FS!) |
| 0x14 Link statistics | LQ, RSSI, SNR |

- **The Telemetry page** lists only the sensors already seen, with live values. If a sensor is not updated for 3 s,
  a faint "--" appears (the receiver went silent or the model is switched off).
- **Alarms**: 4 per profile. An alarm has a sensor (numeric only), a condition (*Falls below* /
  *Rises above*), a threshold (in the unit of the sensor) and a sound (an alarm beep by default, or a track from the SD card). The
  alarm sounds when the condition has held for 1 s, then repeats every 15 s while it holds. It does not alarm on
  stale data. The default threshold of a new alarm depends on the sensor (battery 10.5 V, charge 20 %, LQ 50 %, RSSI
  −100 dBm, satellites 6 etc.).
- **Telemetry widget** on the home screen (Home screen › Add widget › Telemetry), 1 unit high, shows 1–3 values
  in a row. The ✎ button in the widget's row opens the setup view: *First / Second / Third value*, each of them
  any sensor or *None*.
  - With a single value the name is on the left and the value on the right in large digits.
  - Two or three values are placed next to each other, each with its name above it and a thin separator. A GPS position
    wraps into two lines in a narrow column.
  - Without fresh data "--" is shown.
  - Older layout files only have the first value, the other two are empty.
- Web editor: at the bottom of the *Functions & timers* tab, in the *Telemetry alarms* section. Companion key:
  `ta.N=sensor,above(0/1),threshold,track`. The threshold is an integer including the decimals of the sensor, for example 105 = 10.5 V.
- The version of the internal link protocol is 13 (12: logic switches, 13: mix lines and Say value). The engine and the display are in the same firmware, so this only
  matters for development.

### Logic switches (Model › Switches and functions › Logic switches)

16 conditions (L1–L16) that can be used as switches: as the switch or source of an input or mix line,
as the trigger of a special function or sound, and as the start condition of the flight log.

| Function | Meaning |
|---|---|
| a > x, a < x | analog source compared to a value |
| \|a\| > x, \|a\| < x | the same with the absolute value |
| a > b, a < b | two analog sources compared to each other |
| a AND b, a OR b, a XOR b | two switch sources, both can be negated |
| Sticky | *a* switches it on, *b* switches it off; the off switch wins |
| Timer | on for *x*, off for *x2*, repeating while the AND condition holds |

- **Analog source:** input (I1–I16), stick / axis, channel output, virtual axis, panel pot, trim (%),
  global variable (its own value), telemetry sensor (in the unit of the sensor, e.g. 10.5 V), timer (seconds).
- **Switch source:** input button, virtual button, panel button, another logic switch.
- **AND condition:** a further condition can be given to every switch (can be negated).
- **Delay:** the condition has to hold for this long to switch on; it switches off immediately.
- **Duration:** after switching on it stays on only for this long (pulse). It comes again only if the condition
  has ceased first.
- Evaluation runs in the engine, once per cycle, before mixing. A switch sees the lower-numbered ones fresh and
  the higher-numbered ones from the previous cycle.
- In the list a green dot shows the on state, in the editor "Now: ON / off".
- Web editor: *Logic switches* tab (`ls.N` key).

### Reading out telemetry (special function: Say value)

- Announces the value of the selected sensor from the number and unit files of the EdgeTX sound pack, e.g.
  "eleven point eight volts" or "one thousand two hundred thirty-four milliamp-hours".
- **Repeat every:** repeats every this many seconds while the trigger holds (0 = only once, on the edge).
- Without fresh data "telemetry lost" sounds.
- The sequence of sounds is played one after the other (the queue is 12 items long).

### Flight log (System › Flight log)

- **Record:** *Off*, *While telemetry* (while the receiver or the FC sends data) or *While a logic switch* (e.g.
  when armed).
- **Interval:** 0.2 / 0.5 / 1 / 2 / 5 s.
- **File:** `anytx/logs/<model>-001.csv`, every recording gets a new number.
- **Columns:** time, GPS position, speed, heading, satellites, battery (V, A, mAh, %), altitude, climb rate, pitch / roll
  / yaw, airspeed, LQ / RSSI / SNR, flight mode, all 16 channels (%).
- A short dropout of less than 5 s does not split the log into two files.

### Find model (Model › Telemetry and screen › Find model) and the Model position widget

- **Last position:** the display keeps storing the last valid GPS position (with satellites, not 0,0). It is
  available even if the widget is not on the screen.
- **Saving:** it goes to the file `anytx/lastpos.txt` if it was saved more than 10 s ago and has changed, and immediately when the
  signal is lost. So it survives a restart.
- **Contents of the page:** coordinates, age ("Live", "35 s ago", "Before the last restart"), GPS altitude,
  satellites, speed.
- **QR code:** contains a `https://maps.google.com/?q=<lat>,<lon>` link. Scanned with a phone's camera, the position
  opens on a map.
- **Model position widget:** 2 units, the coordinates and the age on the left, the QR code on the right. Tapping it opens the
  Find model page.

### Setup wizard (Model › Setup wizard)

The vehicle has to be chosen in the first step:

- **Aircraft**: quad, plane, V-tail, flying wing (elevon), twin-engine with differential thrust (as before).
- **Car / truck**:
  - *Car / truck*: steering servo and one speed controller (ESC);
  - *Tank / skid steer*: two motors, steering comes from the speed difference of the two sides.

  Driving styles: *All-round / basher*, *On-road*, *Drift*, *Crawler / scale*, *Beginner / kids*.
- **Boat**:
  - *rudder + motor*;
  - *twin motor*: a rudder and two motors, the steering also drives the motors differentially;
  - *Sailboat*: rudder and sail winch.

  Styles: *Fast / racing*, *Scale / cruising*, *Beginner / kids*.

The style only pre-fills the values; each can be changed in the following steps:

| Style | Steering expo | Steering travel | Throttle expo | Forward | Brake / reverse |
|---|---|---|---|---|---|
| All-round / basher | 20% | 100% | 15% | 100% | 100% |
| On-road / touring | 30% | 90% | 10% | 100% | 60% |
| Drift | 10% | 100% | 30% | 100% | 50% |
| Crawler / scale | 0% | 100% | 45% | 100% | 100% |
| Beginner / kids (car) | 25% | 80% | 20% | 40% | 30% |
| Fast / racing (boat) | 30% | 90% | 20% | 100% | 50% |
| Scale / cruising (boat) | 15% | 100% | 30% | 100% | 100% |
| Beginner / kids (boat) | 25% | 80% | 20% | 40% | 40% |

The **Motor and ESC** step sets the curve of the throttle channel (5 points):

- **ESC type**:
  - *Neutral in the middle*: forward / brake / reverse, car ESCs and most boat ESCs;
  - *Neutral at the bottom*: forward only, aircraft-type ESC, common in fast boats.
- **Throttle control**:
  - *Springs to centre*: pistol grip or sprung stick. With a bottom-neutral ESC only the upper half of the lever drives then.
  - *Stays where left*: throttle lever without a spring.
- **Forward limit**: top speed.
- **Brake / reverse**: proportion of brake and reverse.
- **Throttle expo**: finer slow driving.

The expo and travel of the steering are set in the *Feel and safety* step. The failsafe is here too: the motor goes to
neutral, the steering to the centre.

The channel order by default is CH1 steering, CH2 throttle; this can be swapped. The switch channels follow the main
channels (from CH3 on a car). The step also offers suggestions: lights, 2-speed gearbox, diff lock, winch,
drift gyro gain, pump, horn.

**Throttle check at start-up:** the wizard sets it to the throttle channel (System › … › Throttle channel). The "rest
position" is now the failsafe value of the throttle channel, if there is one; otherwise the bottom of the channel, as before.
- On a car or boat, where neutral is in the middle, the output does not start until the throttle is centred. Until then the channel
  stays at **neutral**, not at the minimum, which would mean full brake or reverse.
- On an aircraft (failsafe −100%) everything is as before.

The check is a global setting: if you switch between profiles, the throttle channel is that of the wizard run last.

### Home screen and virtual buttons

Editor: **Model › Home screen** (or a long press on an empty part of Home).

**Standard widget size.** A page is exactly **7 units** high: seven 1-unit widgets fill it without scrolling
(even together with the page dots). Every widget is a whole number of units high (1 unit = 86 px, with 6 px between them):

| Size | Widgets |
|---|---|
| 1 unit | Timer (slim), All timers, Link summary, Channels 1–8 / 5–12 / 9–16, Model info, Telemetry, Virtual axis, Trims (up to 4 trims), Virtual buttons 1 u, empty button widget |
| 2 units | Model position (GPS + QR), Gimbals, Timer, Timer (huge), Link stats, Channels (all 16), Model image, Trims (5–8 trims), Virtual buttons 2 u |
| 3 units | Virtual buttons 3 u |
| 4 units | Virtual buttons 4 u |

- The default page (Gimbals 2 + Timer 2 + Link stats 2 + Channels 5–12 1) is exactly 7 units.
- In the editor the header of the page shows how full it is (e.g. *Widgets – 6 / 7 units*), and the rows of the widgets show
  their own size. Above 7 units the header says "scrolls", and the page stays scrollable.
- The channel widgets arrange the channels in 4 columns (name and value, with the bar below). The picture box of Model image
  is now 2 units (211 × 162 px).

**Saved per model.** Every model can have its own home screen: pages, widgets,
settings of the virtual buttons and axes, positions of the sliders.
- As long as a model has none of its own, it uses the **default layout**. On the first edit it gets its own layout,
  and from then on that is loaded together with the model. (Moving the sliders / switches is not enough for this, their position is saved
  to wherever the layout came from.)
- *Save as default*: the current layout becomes the default. *Use default layout*: the model's own layout is deleted
  and it gets the default.
- *Models › Save as new*: the new model gets the current layout. Deleting a model also deletes its layout.
- Without a saved model everything goes into the default layout.
- Files: `/anytx/home.bin` (default) and `/anytx/home/RRRRMMMM.bin` (per model, with the numbers of the input device and the model).
- **Pages**: new page, the order of the widgets on each page (up / down), delete, new widget, delete the page.
- **Widgets**: Gimbals (two sticks + trims + the values of the 4 channels; ✎: channel, reversal and trim per axis),
  **Stick + channels** (one stick with its two trims, next to it the bars of 4 chosen channels; ✎: the stick's channels, reversible, its trims,
  the channels of the 4 bars), **Classic S3 home** (the old S3 home screen, 5 units), Trims only (CH1–4 and every channel that has a trim button),
  Timer (arc, selectable), Timer (compact) – one thin row, Timer (large) – very large digits, readable from a distance,
  All timers, Link stats (9 values), Link summary (LQ, RSSI, SNR, TX power),
  Channels 1-8 / 5-12 / 9-16 / All channels, Virtual buttons 1 u / 2 u / 3 u / 4 u
  (fixed height; 1 u: one row, the others 4 buttons: 2 × 2, 6: 3 × 2, 8: 4 × 2), Virtual axis 1–8, Model info.
- **Virtual buttons (Virt 1–16)**: every button widget has its own count, shown after its name
  (2 / 4 / 6 / 8, with the widget's ✎ button in the page editor). The numbering **continues** from widget to widget
  (in page order, top to bottom): e.g. a 4 u widget with 4 buttons (Virt 1–4), a 1 u one with 8 below (Virt 5–12).
  With the *First button* setting a widget can also start from a fixed Virt (e.g. the same set on another page),
  and the numbering continues from there. There are 16 buttons in total; whatever does not fit is left out (the editor says so).
  Per button a name (max. 9 characters) and a mode: *Momentary* (while pressed) or *Latching* (tap on, tap again off).
  The old *Virtual buttons* / *Big virtual buttons* widgets become the matching 1–4 u size on loading (`home_sanitize()`).
  The old setting (common count) is carried over: the existing button widgets start from Virt 1, as before.
- Use in the engine under the name **Virt 1–16**:
  - source or switch in an input or mix line (*Virtual buttons*; can be latched with *Toggle* in a mix line);
  - trim button: Model › Mixing › Trims, or in the teaching wizard (the same repeat as with physical buttons);
  - Special Functions trigger: Trigger source = *Virtual button* (pressed / released);
  - (the companion file format accepts it in the sound triggers too).
- The main view of the editor lists only the virtual buttons and axes that are placed.
- **Virtual axes (VAxis 1–8)**: each is a separate widget (*Virtual axis 1…8*). Their kind can be set under Model › Home screen ›
  Virtual axes, together with their names:
  - *Slider* – horizontal slider, stays in place (like a potentiometer; its position survives a restart);
  - *Spring slider* – jumps to the centre when released;
  - *6-pos switch* – 6 buttons in a row, one active at a time: -100 / -60 / -20 / +20 / +60 / +100 %.
  As a source: *Virtual axes* › VAxis N in an input or mix line (with weight and curve, like a real axis).
  Dragging the slider does not change the page. If the display goes silent, the axis stays in place (unlike the buttons, it does not release).
- Safety: the display repeats the state every 250 ms; if it does not arrive for 1 s, the engine treats every virtual button
  as released. While changing pages / dragging, a momentary button is released.
- The engine now sends a trim set with trim buttons (physical or virtual) back to the display, so the trim bars
  follow immediately (earlier they were refreshed only at the next synchronisation).
- The version of the link protocol became 4 (`MSG_VIRT` = 16-bit button mask + 8 axes, `SRC_VIRT`, `SRC_VAXIS`, virtual trim codes `0x40–0x4F`).
  `home.bin` is version 3; an older (version 1 or 2) file is converted automatically.

Status bar at the top: logo, the running model (tap for the Models page), status (READY / FAILSAFE / TX CUT /
THROTTLE HIGH / NO ELRS MODULE / battery), Save button, link quality or battery voltage.
All three themes (Neon square, Midnight, Blue light) were kept; the fonts are one step larger to suit the denser display.

### Picture widget (Model image)

The picture **belongs to the model**: it is chosen in the **Model › Models › the model's row › Picture** field (in the same place where the
model can be renamed). The **Model image** widget (Model › Home screen › Add widget) always shows the picture of the loaded model,
with the name of the model next to it (*MODEL*) and the input below (the name of the input device and the kind of input); when the model changes,
the picture changes too.

1. copy the pictures to the **`/anytx/images/`** folder of the SD card (the firmware creates the folder at start-up);
2. Model › Models › the model › **Picture** › choose the file (*No picture* at the top of the list removes the picture).
   The picture is shown in small next to the field, and before the name of the model in the Models list.

The name of the picture is in the model's file: a copy of the model carries it, and so does backup / restore (companion key: `img=`;
in the web editor *Model settings › Picture*). The same picture can be on several widgets (it is loaded once).

Format: PNG (transparency too) or **baseline** JPEG (a progressive JPEG is rejected with an error message);
at most 2048×2048 pixels and 8 MB; the file name at most 47 characters, without accents (only such files appear in the
list). The picture is fitted into the 211×132 frame keeping its aspect ratio, so the best result
comes from a size of about **211×132** (or 422×264). The decompressed pictures are in PSRAM (~110 KB per picture).
If the chosen file is missing, the widget shows its name and looks for it again every 5 seconds. **Replacing** a picture that is
already shown (under the same name) takes effect after choosing it again from the Picture list, or after a restart.

**Setting up the stick widgets** (Model › Home screen › page › the widget's ✎ button):
- *Gimbals*: the X and Y axes of the left and right stick each show a chosen channel (Mode 2 by default: CH4 / CH3, CH1 / CH2),
  each can be **reversed** (only the picture, the channel does not change), and a trim can be chosen for each (T1–T8 or none).
  Between the two sticks are the names and values of the four channels.
- *Stick + channels*: one stick (CH1 / CH2 by default, reversible, with trims T1 / T2), next to it 4 chosen channels
  (CH5–CH8 by default) with name, bar and value. 2 units high.
- *Classic S3 home*: the home screen of the old two-chip S3 version in one widget: two sticks with trims, the timer ring between them,
  LQ / RSSI / SNR, and CH5–CH8 at the bottom. 5 units high (exactly one page on the S3); the sticks are set up the same way as in the *Gimbals* widget.
- The setting is saved together with the layout (per model).

### Menu transition effects ("glitch scan")

- **Changing tabs**: the new page is in place immediately, and a neon scan line sweeps the old picture away from top to bottom
  (light streak, colour-shifted ghost line, "data flashes", slipping glitch slices on the old picture), 190 ms.
- **Into a submenu**: a vertical line from left to right, **leaving (back)**: from right to left (170 ms).
- Meanwhile the title of the page is "decoded" from random characters, the tab indicator slides over with a spring, and the icon of the new tab flashes.
- It stays fast: the old picture comes from the display's framebuffer (it is not redrawn), and only the band swept by the line
  is refreshed per frame (measured in the simulator, ~10% of the screen per frame; there is no transparency layer).
- **Off by default**; to switch it on: **System › Display › Menu animations** (when off, the change is immediate). Code: `src/ui/fx.cpp`.
- Demo from the simulator: `docs/screens/menu_fx.gif` (real speed) and `menu_fx_slow.gif` (slowed down 4×);
  to regenerate: `ANYTX_FX_FRAMES=1 <repo>/sim/build/p4/ui_sim 1 && python3 <repo>/sim/fx_gif.py` in an empty folder.

## What changed compared to the RP2040 + panel version

- No RP2040 and no panel UART: the engine runs on the P4 (the original logic almost word for word, `src/engine/`).
- USB host: instead of TinyUSB/PIO-USB, the ESP-IDF USB Host Library on the P4's high-speed OTG port
  (`src/hw/usb_host_esp.cpp`): HID (with our own descriptor parser), Xbox 360/One, PS3 enable report, CDC-ACM.
- CRSF: ESP32 UART1, hardware polarity inversion; in half duplex the TX driver is active only while transmitting;
  in one-pin mode the GPIO matrix takes reception from the TX pin too (handling of our own echo is the original).
- AUX: UART2; SBUS now runs with real 8E2. PPM out: RMT; PPM in: MCPWM capture (the edges are timed by hardware).
- Watchdog: ESP-IDF task watchdog (5 s), and if the USB task stops, the engine does not feed it (like the Core1 supervision).
  Safe mode and the automatic safe mode after 3 crashes use RTC memory, with unchanged logic.
- New: after writing an ELRS parameter the engine reads the field back (like elrs.lua) – so the new value of fields arriving
  in several chunks (e.g. Packet Rate) is visible immediately. ELRS Setup shows the reading progress live.
- `MixTarget::LOW/HIGH` was renamed `LO/HI` (LOW/HIGH are macros in the ESP32 Arduino core); the file format did not change.

## Tests (on the host)

```
sim/run_tests.sh              # everything: unit tests + simulation, both board profiles
sim/run_tests.sh unit         # only the unit tests
sim/run_tests.sh sim p4       # only the simulation, with the P4 profile (without the model exchange, which needs both)
```

**Moving models between the two boards.** The SD card (library, home screen layouts, pictures) can be moved from a P4 to an S3 and back. The
simulation checks this in both directions (`sim/xchg.h`): a model with every field filled is saved on one board, loaded, compared, edited and saved
on the other, then loaded again on the first one. `src/engine/file_layout.h` makes the build fail if a compiler would lay the files out differently.
- A page of the P4 (7 units) scrolls on the S3 (5 units); the layout itself does not change.
- A button or potentiometer wired to a P4 pin that the S3 does not have (IO28, IO29, IO34, IO52) stays in the model, but on the S3 the
  potentiometer reads its centre and the button is released. With *Throttle check* on, a throttle on such a pin stays at minimum.
- Unit tests under ASan/UBSan: battery, encoder, link protocol, panel settings, sound, logic switches, telemetry,
  **`test_model`** (the EdgeTX curves, validity, GV references and the three-layer mixer: first active input line,
  trim, Add / Multiply / Replace, delay, slow, toggle, min / max scaling, subtrim, direction, failsafe, trim buttons, default models)
  and **`test_bools`** (the library: saving / loading / paging / renaming / binding / deleting input devices and models, repairing
  damaged files).
- **Full system simulation** (`sim/ui_sim.cpp`): the REAL engine and the REAL UI run over the in-memory link,
  with a simulated ELRS TX module (DEVICE_INFO, chunked parameter tree, writing, Bind, link statistics, single-wire
  echo) and a simulated USB gamepad (a real HID descriptor through the engine's own parser). 874 checks (230 each with the other two themes):
  start-up and synchronisation, CRSF frames towards the module, sticks → channels, changing a weight in the engine,
  ELRS tree and writing, timer, the library of input devices and models (built-in input device, new / copied / deleted input device and model, USB binding), the teaching wizard, the editors of inputs / mix lines / outputs / curves / GVs, saving, throttle lock, failsafe, and the home screen editor
  (4 virtual buttons, renaming, latching mode, a second page with 6 widgets, reordering), Virt 1 → CH5 as a source
  (+100% when pressed, back when released), Virt 3 as a trim-up button (2 taps = +2), a latching button down to the engine,
  changing pages by swiping, per-model home screen (a new model inherits it, saving / restoring the default, changing models), big virtual buttons, 6-position switch (CH6 in exactly the six positions) and slider (CH7, dragging does not change the page), Panel I/O (calibrating a potentiometer, a bouncing button, trim with a panel button, on/off per input device), and the web editor's commands over the Wi-Fi channel (pin.N, pio, panel sources, live LP line), and the ADS1115 (missing chip, found at 0x49, calibration, as a source of CH11, unplugged while running). The JS of the web page is tested under jsdom too (`test/web/*.js`: library, backup / restore, the three layers, curves, GVs, logic switches, telemetry). It is clean under ASan/UBSan as well. `test_home` checks the clean-up of the layout file.
  It saves screenshots with all three themes (`sim/run/<profile>_t<theme>/shots/`).

## What could NOT be verified in the first version (and where to look)

This list was written before the first run on real hardware. Both boards have been running since then (see the measurements at the end),
but if something does not work on yours, these are the suspects (each can be fixed in one file):

1. **Display** (`src/hw/p4/display.cpp`): the vendor's ST7701 initialisation and DPI timing (`src/hw/p4/st7701/`), DMA2D
   refresh with one frame buffer. If the picture is shifted or flickers: the DPI timing is in `esp_lcd_st7701.h`.
2. **Touch**: GT911 with direct register reads, without mirroring (following the community configurations). If the touch
   is mirrored, the coordinates of `touch_read()` have to be reversed.
3. **Sound**: the ES8311 registers come from the Espressif driver, slave mode, 44.1 kHz, MCLK = 256·fs; amplifier: IO11.
4. **USB host**: the ESP-IDF API is verified (it builds), but it has not run with a real gamepad. The counters of the Input info
   screen show how far a device gets.
5. **CRSF half-duplex pin switching** (`hal_esp32.cpp`, `CrsfPortEsp::driveTx`): with the ESP32's GPIO matrix.
   If a single-wire module does not answer, try the two-wire wiring (IO32 + IO33 joined through a 100 Ω resistor to the module's signal).
   Measured on S3 hardware in one-pin mode: our own frames can be read back without errors (508 / 508). The spike before the frame
   (an extra byte) and releasing the S3's direct UART pins (IO17 / IO18, IOMUX) are fixed.
6. **Wi-Fi**: the esp-hosted firmware of the C6 (factory v2.x) has to match the hosted version of Arduino core 3.3.9;
   if Wi-Fi does not start, the firmware of the C6 has to be updated.
7. **Battery**: off by default (`-DPIN_VBAT_ADC=53` for the board's own single-cell battery connector, 68k/100k divider).
8. The SD card operations (saving, changing models, library) run on a background task while the control loop keeps going (`hal_fs_run`);
   when the input device changes, the last channel values are sent until it is done. Settings are saved after 2 s of inactivity or on the Save button.

## Ready-made binaries

**First upload** – the full image to address 0x0 (bootloader + partitions + application). **Note: this also
erases the NVS** (saved Wi-Fi network and password, access key, the panel's settings: brightness, theme, battery…):
```
esptool.py --chip esp32p4 -b 921600 write_flash 0x0 bin/anytx_jc4880p443_rev1_factory.bin   # P4 rev 1.x
esptool.py --chip esp32p4 -b 921600 write_flash 0x0 bin/anytx_jc4880p443_rev3_factory.bin   # P4 rev 3.x
esptool.py --chip esp32s3 -b 921600 write_flash 0x0 bin/anytx_jc3248w535_factory.bin        # S3
```
**Update** – only the application to address **0x10000**; the settings (NVS) and the contents of the SD card are kept:
```
esptool.py --chip esp32p4 -b 921600 write_flash 0x10000 bin/anytx_jc4880p443_rev1_update.bin   # P4 rev 1.x
esptool.py --chip esp32p4 -b 921600 write_flash 0x10000 bin/anytx_jc4880p443_rev3_update.bin   # P4 rev 3.x
esptool.py --chip esp32s3 -b 921600 write_flash 0x10000 bin/anytx_jc3248w535_update.bin        # S3
```
(In the browser-based esptool-js: address 0x10000 next to the file.) The input devices and models are on the SD card, not even the factory
image erases them. The backup of the web editor (Input devices & models › Back up everything) also contains the panel's settings and the home
screens – when made over Wi-Fi (connected to the panel).
Screenshots from the simulator: `docs/screens/`.

---

**Work in progress.** The firmware is under continuous testing, and the repository is updated regularly.

### Free internal RAM on the S3 (measured on hardware, 2026-12-23)

Load: USB host running (without a controller), Wi-Fi hotspot, and the P4 as a client that in each round downloads the page twice, logs in, reads
the settings with `GET` and requests live data.

| State | Free / low point |
|---|---|
| Before the changes, 1 minute of load | 5.7 / 4.3 KB, the client could not connect |
| 30 minutes of load (before the final reduction) | 56 / 48.0 KB, 0 failed allocations, no restart |
| **Final configuration**, 1 minute of load | 64 / **57 KB** (the same before the final reduction: 51 KB) |
| Final configuration, PC mode, without Wi-Fi | 145 KB |

What gave the extra room: the LVGL objects go only to PSRAM (`BOARD_LV_INTERNAL_RESERVE`), two 15 KB display buffers instead of 37.5 KB ones (`hw/s3/display.cpp`), the unused
classes of TinyUSB are left out (`hw/s3/usb_unused.c`), the `LinkServer` is in PSRAM, and the web server's stack is 6 KB.
Not tried: with a real USB controller and a visible picture widget. Reading the settings by the Companion (`GET`) used to
stop the S3's engine loop for 14 ms; now it sends a few lines per loop, so in the same test the longest RC frame gap is 7.1 ms instead of 17.
### Picture and start-up (S3, 2026-12-23, measured on the board)

| | before | now |
|---|---|---|
| Scrolling a menu (System, Model) | 5.6 fps | **15 fps** |
| Home screen | 18 fps | **27 fps** |
| Opening a tab (all menus are ready) | 0.03-1.5 s the first time | 2-28 ms + the first frame (49-79 ms) |
| Start-up to the home screen | 2-3 s without the menus | about 6 s, with a boot screen |
| Engine | about 1100-1250 loops/s | about 1650 loops/s |

The "before" scrolling value was already measured with the new push method and a 16-row band. What brought the gain: the program runs from PSRAM (`hw/s3/psram_code.cpp`), a 48-row internal drawing band, pushing
the picture in a separate task with DMA and two frames (`hw/s3/display.cpp`), direct rotation (`blit.h`), and a style cache.
When Wi-Fi is switched on, the band moves to PSRAM (`display_release_ram()`): scrolling is then about 12 fps while Wi-Fi is on. When it is switched off, the S3 stops the radio
completely (`BOARD_WIFI_NATIVE`), and the display gets its internal band back within half a second to a second (`display_reclaim_ram()`): measured, after four on / off cycles it is still
14-15 fps with 77 KB of free internal RAM, without a leak. On the P4 the radio (C6) still only sleeps, the display does not use an internal band there.

Low point of the free internal RAM (1 minute, USB host + Wi-Fi hotspot + a Companion client connecting from the board to itself): **65 KB**, without allocation errors, the longest
RC frame gap 6.0 ms. Without Wi-Fi, with the USB host 74 KB, in PC mode about 100 KB.

### CRSF timing (measured on hardware, 2026-12-22, without a module)

| | S3 | P4 (rev3) |
|---|---|---|
| RC frame gap at 250 Hz, while drawing | average 4.00 ms, typically 3.2–4.7 ms, the largest 5.6 ms | average 4.00 ms, 3.4–4.6 ms |
| Engine loop | about 1250 loops/s, one loop averages 0.7 ms, the longest gap is under 3 ms | 2000 loops/s, average 0.15 ms, the longest gap is about 0.8 ms |
| Saving the settings to the SD card | 116–123 ms, in the background (earlier the engine loop stopped for 45–91 ms, and no RC frames were sent meanwhile) | not measured |
| Longest gap between two RC frames during *Save* / loading a model (before -> now) | 30-31 / 168-406 ms -> 4.6 / 5.0 ms | 5 / 133-521 ms -> 4.5 / 4.5 ms |

The module asks for the frame interval, and we follow it accurately in µs (150 Hz = 6666 µs, earlier rounded to 6 ms, which gave 167 Hz).
In two-wire mode without a module the floating RX pin can pick up our own transmission (on the P4 `rx ... ok` increases while the module is `NOT FOUND`): harmless.
The log prints every 2 s: `engine: ...` and `crsf: ...` (interval min / average / max, own echo, received frames).

**Test with an ELRS module (still to be done):**

| Step | What to do | Good if |
|---|---|---|
| 1 | Single-wire module: signal to IO17, common GND, separate supply for the module; System › Output: *1 pin* | `module found` in the log, the module appears in the header |
| 2 | Two-wire: module RX -> IO17, module TX -> IO18; System › Output: *2 pin TX/RX* | the same, `rx ... ok` increases, `bad` does not |
| 3 | System › ELRS Setup | the module's menu loads completely |
| 4 | Change the packet rate to 150 / 250 / 500 Hz | the average of `RC gap` is 6666 / 4000 / 2000 µs |
| 5 | Press trims while connected to a receiver | LQ does not drop when saving |
