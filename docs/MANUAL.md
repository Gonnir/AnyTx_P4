# AnyTx – User Manual

For both boards: **P4** (Guition JC4880P443, ESP32-P4, 4.3", 480×800 portrait) and **S3** (Guition JC3248W535, ESP32-S3, 3.5", 480×320 landscape).
Firmware state: 23 December 2026, work in progress.

This manual replaces the *AnyTx Touch Panel* manual of the old two-chip version (S3 panel + RP2040 engine). A printable copy is in
[AnyTx_User_Manual.pdf](AnyTx_User_Manual.pdf); developer details and measurements are in the [README](../README.md).

> **Safety first.** Test every new setup with the **propellers removed**, or with the wheels off the ground. Switch **Wi-Fi off** before you fly or drive.

- [1 Introduction](#1-introduction)
- [2 Wiring](#2-wiring)
- [3 Using the touch interface](#3-using-the-touch-interface)
- [4 First setup](#4-first-setup)
- [5 The model: from stick to channel](#5-the-model-from-stick-to-channel)
- [6 Input devices and models](#6-input-devices-and-models)
- [7 The Home screen](#7-the-home-screen)
- [8 Radio link](#8-radio-link)
- [9 Safety](#9-safety)
- [10 System settings](#10-system-settings)
- [11 AnyTx Companion in a browser](#11-anytx-companion-in-a-browser)
- [12 Quick recipes](#12-quick-recipes)
- [13 Installing and updating the firmware](#13-installing-and-updating-the-firmware)
- [14 Troubleshooting](#14-troubleshooting)
- [15 Limits](#15-limits)

## 1 Introduction

AnyTx turns a touch-screen board into an RC transmitter. It reads a USB game controller, an EdgeTX radio, an SBUS / PPM / CRSF receiver, or your
own buttons and potentiometers, mixes them into 16 channels, and sends them to an ExpressLRS (ELRS) module, a PPM trainer port, or a PC as a USB joystick.

Everything runs on one board: there is no separate RP2040 any more. The menus, the models and the files are the same on both boards;
only the size of the screen and the pins differ.

<p align="center"><img src="manual/s3_36_home_page1_dots.png" width="420" alt="S3: home page1 dots"> <img src="manual/p4_36_home_page1_dots.png" width="190" alt="P4: home page1 dots"><br><i>The Home screen on the S3 and on the P4 (Neon square theme).</i></p>

### 1.1 The two boards side by side

| | S3 (JC3248W535) | P4 (JC4880P443) |
|---|---|---|
| Screen | 480×320, landscape | 480×800, portrait |
| Height of one Home page | 5 units | 7 units |
| USB-C ports | one, switched between controller and PC | two: *High speed* for the controller, *Full speed* for the PC |
| Own pins for buttons / pots | 3 (all can be buttons or pots) | 7 (4 of them can be pots) |
| RP2040 I/O expander | own input, works next to any input type | shares the serial input with SBUS, ELRS repeater and Pot/Btn UART |
| Start-up | about 6 s, with a boot screen | about 3 s, with a boot screen |

### 1.2 What you need

- One of the two boards, with the AnyTx firmware (chapter 13).
- Something to steer with: a USB controller with an OTG adapter, a receiver, or your own buttons and pots.
- An ELRS transmitter module, a PPM trainer connection, or a PC.
- A stable 5 V supply. The ELRS module needs its own 5 V too; do not power it from a 3.3 V pin.
- Recommended: a FAT32 microSD card for the models, pictures, sounds and flight logs. Without a card the settings and models are kept in the internal flash.

### 1.3 What has not been tried on real hardware yet

Both boards run the firmware, and the timing of the output has been measured. The following has so far been checked only in the simulator or with the
board's own signal, so try it carefully on the bench first: a real ELRS module, a real SBUS / PPM receiver, a real USB controller on the S3 (including whether
its USB-C supplies power to the controller), sound on the S3, and moving an SD card between the two boards.
On the P4 a RadioMaster T8L in USB joystick mode has been tried and works.

## 2 Wiring

All signals are 3.3 V. Always connect the grounds.

| Signal | S3 | P4 (JP1 header) |
|---|---|---|
| CRSF to the module, or PPM out | **IO17** (connector P3 / P4) | **IO32** |
| CRSF from the module (two-wire only) | **IO18** (P3 / P4) | **IO33** |
| SBUS in / ELRS receiver in | **IO14** (P2) | **IO31** |
| PPM in | **IO14** (P2) | **IO30** |
| RP2040 expander (its GP0) | **RXD = IO44** (F1, next to the USB-C) | **IO31** |
| Buttons only | – | IO28, IO29, IO34 |
| Buttons or potentiometers | IO6, IO7, IO9 (P2) | IO49, IO50, IO51, IO52 |
| ADS1115 (I2C) | SDA IO4, SCL IO8 (not on the connectors above; the RP2040 expander is easier) | SDA, SCL |
| 5 V supply | VIN of F1 (at most 5.5 V) | 5V pins |

Connectors of the S3: **P2** has IO5, IO6, IO7, IO15, IO16, IO46, IO9, IO14 in this order; **P3** and **P4** have GND, 3.3 V, IO17, IO18; **F1** has VIN, TXD, RXD, GND.
Leave IO46 (S3) and IO35 (P4) free, they decide how the chip starts.

### 2.1 ELRS module

*System › Output setup › Wiring* tells AnyTx how the module is connected:

| Wiring | How to connect |
|---|---|
| **2 pin 1-wire** (default) | both pins joined on the board, one signal wire to the module (JR bay / S.Port style) |
| **2 pin TX/RX** | separate transmit and receive wires |
| **1 pin** | only the CRSF TX pin, straight to the signal wire of the module |

If the module does not answer with one wire, join the two pins through a 100 Ω resistor to the signal. Leave *Auto polarity* on.

### 2.2 SBUS and PPM

- SBUS goes straight from the receiver to the pin, no inverter is needed.
- A 5 V SBUS or PPM signal needs a voltage divider, for example 10 kΩ and 20 kΩ.

### 2.3 USB

**P4.** The controller goes into the *High speed* USB-C with an OTG adapter. The *Full speed* USB-C is for the PC: firmware upload, log and power. Both can be used at the same time.

**S3.** There is only one USB-C, so *System › USB port* decides what it does:

| Setting | The USB-C is used for |
|---|---|
| **Input** (default) | the USB controller. The PC does not see the board in this mode |
| **PC** | firmware upload and log. USB controllers do not work |

<p align="center"><img src="manual/s3_79_usb_port_ask.png" width="420" alt="S3: usb port ask"><br><i>Changing the USB port on the S3 saves everything and restarts.</i></p>

- In *Input* mode power the board from the VIN pin of F1. Whether the USB-C passes power on to the controller has not been measured; if the controller stays dark, use a powered OTG adapter.
- **To get the S3 back to the PC** without the menu: press the BOOT button right **after** power-on and hold it for 2 seconds. *System › Device › Safe mode* does the same.

### 2.4 RP2040 I/O expander (optional)

A Waveshare RP2040-Zero adds 14 buttons and 4 potentiometers to either board.

| RP2040-Zero | Connect to |
|---|---|
| GP0 | S3: RXD on F1. P4: IO31 |
| GND | GND |
| 5V | 5 V, but **not** if the Zero is powered from its own USB |
| GP2 – GP15 | buttons or switches, the other side to GND |
| GP26 – GP29 | wipers of potentiometers; their ends to the **3V3** and GND of the Zero |

To install its firmware, hold BOOT on the Zero while plugging it into a PC, then copy `bin/anytx_io_expander_rp2040_zero.uf2` onto the drive that appears.
Its LED blinks slowly when it runs, and changes colour while a button is pressed.

## 3 Using the touch interface

### 3.1 Status bar and tabs

The status bar at the top shows the running model, the status, a **Save** button when something has changed, and the link quality or the battery voltage.
The four tabs at the bottom are **Home**, **Channels**, **Model** and **System**.

| Status | Meaning |
|---|---|
| READY | everything works |
| ENGINE STARTING / LOADING CONFIG | start-up, wait a moment |
| FAILSAFE | the input (controller, receiver or expander) is lost, the channels are at their failsafe values |
| TX CUT | the input is lost and AnyTx has stopped sending, so the receiver goes to its own failsafe |
| THROTTLE HIGH | the throttle was not at rest at start-up, see 9.2 |
| NO ELRS MODULE | the module does not answer: wiring, power, polarity |
| NO PC (USB) | USB joystick output, but no PC has recognised the board |
| PPM OUT | PPM output is running |
| LOW BATTERY / BATTERY CRITICAL | see 10.3 |

### 3.2 Controls

| Control | How it works |
|---|---|
| **−  value  +** | tap to step, hold to repeat. Tap the number itself for the keypad, which also shows the allowed range |
| Field with an arrow | opens a list; the current choice has a check mark |
| **Learn** | waits until you move a stick or press a button, and uses that |
| **Hold to …** | dangerous actions need the button held down until its bar fills |
| Lists | scroll by finger |
| Home pages | swipe sideways, or tap the dots |

<p align="center"><img src="manual/s3_05_keypad.png" width="420" alt="S3: keypad"> <img src="manual/p4_05_keypad.png" width="190" alt="P4: keypad"><br><i>The numeric keypad.</i></p>

### 3.3 What is saved, and when

- Every change works at once. AnyTx stores the running settings by itself about 2 seconds after the last change; **Save** in the status bar does it immediately. The transmitter keeps working while it saves.
- To keep a setup as a **model in the library**, use *Model › Models › Save*. Loading another model replaces the running one, so save first.

### 3.4 Buttons and rotary encoder (optional)

The menus can also be used with UP / DOWN / OK / BACK buttons, a rotary encoder, or both. This is off by default: the pins have to be set in `board_pins.h`
or with build flags such as `-DPIN_ENC_A=…`, and the firmware rebuilt. Do not use a pin that is already used in *Panel I/O*.

| Control | Normal | On a number |
|---|---|---|
| UP / DOWN, turning | previous / next item | change the value |
| OK, pressing the encoder | press the item | start or finish editing; hold 0.6 s for the keypad |
| BACK | back, cancel or close | finish editing |
| Hold BACK for 0.8 s | Home | Home |

## 4 First setup

1. Insert the SD card, connect the controller and the module, and switch on.
2. *System › Input devices › Input type*: choose what you steer with (USB controller, SBUS, PPM, ELRS repeater, Pot/Btn UART). Changing it restarts AnyTx; your settings and models are kept.
3. *System › Calibration*: calibrate the sticks (4.1).
4. *System › Controls*: teach the sticks and buttons (4.2). Recommended, but not required.
5. *Model › Setup wizard*: create the model (4.3).
6. *System › ELRS Setup*: check the packet rate and the power, and bind the receiver (chapter 8).
7. *Channels*: move every control and check each channel, with the propellers removed.
8. *Model › Models › Save*.

### 4.1 Calibration

*Calibrate sticks* has two steps: move every stick and slider to all of its ends, then let go and save. *Deadband* (0–25 %) hides small jitter around the centre.

### 4.2 Teaching the controls

*System › Controls › Teach wizard* asks you to move a stick over its full travel or press a button, then to name it, and whether it should have trim buttons.
From then on the names appear in every list, for example *Aileron (Axis 1)*. Up to 24 controls can be taught.
The board's own buttons and pots and the expander are recognised as well; set a pot to *Pot / axis* in *Panel I/O* first.

<p align="center"><img src="manual/s3_D1_controls.png" width="420" alt="S3: controls"> <img src="manual/p4_D1_controls.png" width="190" alt="P4: controls"><br><i>Taught controls and trim buttons.</i></p>

**Inputs from controls › Create** makes one input and one channel from each taught stick and pot. It replaces the current inputs and mixes.

### 4.3 Setup wizard

*Model › Setup wizard* builds the inputs, mixes, failsafe and motor curve from a few questions. **Skip** leaves a page unchanged. Nothing is written until **Apply** on the last page.

<p align="center"><img src="manual/s3_20_wizard.png" width="420" alt="S3: wizard"> <img src="manual/p4_20_wizard.png" width="190" alt="P4: wizard"><br><i>First step: the vehicle, its type and the channel order.</i></p>

| Vehicle | Types |
|---|---|
| Aircraft | quad / multirotor, airplane, V-tail, flying wing, twin motor with differential thrust |
| Car / truck | steering + ESC, or tank / skid steer |
| Boat | rudder + motor, twin motor, sailboat |

The steps, depending on the vehicle:

1. **Model type** and channel order. Cars and boats also have a driving style, which only pre-fills the values that follow.
2. **Your sticks**: learn each stick.
3. **Stick direction**: move each stick and watch its value. On an aircraft right, back and throttle up should read positive; on a car or boat steering right and throttle forward. Flip *Reverse* if not.
4. **Mixer**: shares of the mixed surfaces or motors (V-tail, wing, two motors).
5. **Motor and ESC** (car, boat): see below.
6. **Feel and safety**: expo, steering travel and failsafe.
7. **Switches**: up to 4 extra channels for arming, lights, winch and so on.
8. **Trim buttons**.
9. **Review**, then **Apply**. Save the model afterwards.

<p align="center"><img src="manual/s3_92_wizard_car_motor.png" width="420" alt="S3: wizard car motor"> <img src="manual/p4_92_wizard_car_motor.png" width="190" alt="P4: wizard car motor"><br><i>The Motor and ESC step.</i></p>

- **ESC type**: *Neutral in the middle* for car ESCs and most boat ESCs (forward / brake / reverse), *Neutral at the bottom* for airplane-type ESCs (forward only).
- **Throttle control**: *Springs to centre* for a trigger or a sprung stick, *Stays where left* for a lever without a spring.
- **Forward limit**, **Brake / reverse** and **Throttle expo** shape the motor curve.

Calibrate the end points and the neutral of the ESC with this setup, following the manual of the ESC.

## 5 The model: from stick to channel

A control goes through three layers, as in EdgeTX: **Inputs → Mixes → Outputs**.

| Layer | Where | What it does |
|---|---|---|
| Inputs (I1–I16) | *Model › Inputs* | rates, expo, curve and trim of a stick |
| Mixes | *Model › Mixes* | which inputs drive which channel, and how much |
| Outputs (CH1–CH16) | *Channels* tab | limits, subtrim, direction and failsafe of the servo |

### 5.1 Inputs

<p align="center"><img src="manual/s3_94b_input_lines.png" width="420" alt="S3:  input lines"> <img src="manual/p4_94b_input_lines.png" width="190" alt="P4:  input lines"><br><i>An input with two lines: 50 % while Button 1 is on, otherwise 100 %.</i></p>

An input can have several lines. **The first line whose switch is on is used**; a line without a switch is always on. This is how dual rates are made:
put the low-rate line with a switch at the top, and the full-rate line without a switch below it.

Each line has a source, weight and offset (−100…+100 %, or a global variable), curve, switch (can be inverted) and trim (T1–T8).
All inputs together can have 64 lines.

The source and the switch can be picked from the list or **learned**: tap **Learn**, then move the stick or press the button. On the page of the
input, *Add a line › Learn* makes a new line from what you moved; in the line, *Learn source* and *Learn switch* replace the current one. Panel pots
and buttons and those of the RP2040 expander are recognised too, once set up in *Panel I/O*. If a latching switch is already on, flip it off and on again.

<p align="center"><img src="manual/s3_94c_input_learn_new.png" width="420" alt="S3: Learn on an empty input"> <img src="manual/p4_94e_input_learned.png" width="190" alt="P4: a learned line"><br><i>Learn on an empty input, and the line it made.</i></p>

### 5.2 Mixes

<p align="center"><img src="manual/s3_C1_mix_lines.png" width="420" alt="S3: mix lines"> <img src="manual/p4_C1_mix_lines.png" width="190" alt="P4: mix lines"><br><i>The mix lines of a channel, with its live value at the top.</i></p>

The lines of a channel run from top to bottom:

- **Add** adds to the result so far, **Multiply** scales it, **Replace** takes over.
- Weight and offset go from −500 to +500 %, or come from a global variable. A negative weight reverses.
- **Switch**: the line works only while it is on. **Toggle** makes every press of a button flip it.
- **Delay up / down** and **Slow up / down**: 0–25 seconds, for retracts, flaps or a soft motor start.
- **Include trim**: whether the trim of the input is added.

Up to 64 mix lines in total.

### 5.3 Channels (outputs)

<p align="center"><img src="manual/s3_03_channels.png" width="420" alt="S3: channels"> <img src="manual/p4_03_channels.png" width="190" alt="P4: channels"><br><i>The Channels tab: all 16 channels live. Tap one to edit it.</i></p>

<p align="center"><img src="manual/s3_04_edit.png" width="420" alt="S3: edit"> <img src="manual/p4_04_edit.png" width="190" alt="P4: edit"><br><i>The settings of a channel.</i></p>

| Setting | What it does |
|---|---|
| Mixes | opens the mix lines of this channel |
| Name | shown in the channel list and in the widgets |
| Reverse | direction of the servo |
| Min / Max | travel at −100 % and +100 %. This **scales** the travel, it does not cut it off |
| Subtrim | shifts the centre, ±100.0 % in 0.1 % steps |
| Curve | one of CV1–CV16 |
| Failsafe | *Hold last* or *Fixed value*, used when the **input** is lost (chapter 9) |
| Capture failsafe | stores the present output as the failsafe value |
| Reset output | full travel, no subtrim, normal direction |

A channel shown with an override is being forced by a special function.

### 5.4 Curves

<p align="center"><img src="manual/s3_26_curve.png" width="420" alt="S3: curve"> <img src="manual/p4_26_curve.png" width="190" alt="P4: curve"><br><i>The curve editor. The page can be scrolled by finger in the free strip next to the graph.</i></p>

An input, mix or output can use a curve: *Expo* (softer centre), *Diff* (less travel on one side), *Function* (for example only the positive half), or your own *Curve* CV1–CV16.

- Tap a point or use the arrows, then drag it or type its value. Dragging the graph never scrolls the page.
- *Points*: 2–17. *Type*: evenly spaced, or with movable x. *Smooth* rounds the line between the points.
- *!CVn* uses the curve mirrored.

### 5.5 Trims

*Model › Trims* holds the trims T1–T8 and the step (1–25 %). The **values** belong to the model; the **trim buttons** belong to the input device, so all of its models use the same buttons.
A held trim button stops at the centre for about 0.8 s before it moves on. *Centre all trims* sets all of them to 0.

### 5.6 Global variables

GV1–GV9 are numbers you can use as a weight or offset in many places at once, for example one common rate. The special function *Adjust GV* changes them from a switch or a stick.

### 5.7 Logic switches

<p align="center"><img src="manual/s3_A1_logic_edit.png" width="420" alt="S3: logic edit"> <img src="manual/p4_A1_logic_edit.png" width="190" alt="P4: logic edit"><br><i>A logic switch that turns on below 10.5 V.</i></p>

L1–L16 are conditions that can be used wherever a switch can be chosen. They can compare a value with a number or with another value, combine two switches (AND, OR, XOR), latch (*Sticky*), or pulse (*Timer*).
An extra AND condition, a delay and a duration can be added. The green dot in the list shows that it is on.

### 5.8 Special functions

Up to 12 functions, each with a trigger (button, axis level, channel, virtual button, panel button or logic switch) and an action:

| Function | What it does |
|---|---|
| Override CH | forces a channel to a value |
| Adjust GV | sets or steps a global variable, or makes it follow a source |
| Play sound | plays a file from the SD card |
| Say value | reads out a telemetry value, once or repeatedly (EdgeTX sound pack) |
| Set / Run / Start / Stop / Reset timer | controls a timer |
| Volume | sets the volume from an axis |

### 5.9 Timers

Four timers, *Countdown* or *Count up*, up to 99:59, with an optional spoken *Minute call*.
**A timer does not start by itself**: add a special function such as *Run timer* or *Start timer*.

## 6 Input devices and models

The library has two levels:

- An **input device** is what you steer with: its taught controls, calibration and trim buttons. *System › Input devices*.
- A **model** belongs to an input device and holds everything else, including its own Home screen. *Model › Models*.

<p align="center"><img src="manual/s3_91b_models_thumbnail.png" width="420" alt="S3:  models thumbnail"> <img src="manual/p4_91b_models_thumbnail.png" width="190" alt="P4:  models thumbnail"><br><i>The Models page. The picture of the model is shown next to its name.</i></p>

- **New › USB controller** adds an input device for a USB controller without switching to it: the one in use stays loaded, and the controller does not have to be plugged in. The list then shows *waits for its device*, and the next new controller you plug in is bound to it.
- **Bind to USB device** links an input device to the controller that is plugged in, or to the next new one if there is none. When you plug it in again, AnyTx loads that input device with its last model.
- **New model** makes an empty model or a copy of the running one. The copy also gets its Home screen.
- A model can have its own **output** (*Model settings › Output*). If it differs from the running one, loading the model restarts AnyTx.
- **Model ID** (*Model settings*) is for ELRS Model Match; 0 switches it off.
- Deleting an input device deletes **all of its models**.

### 6.1 Model picture

1. Copy PNG or baseline JPEG files into the `/anytx/images/` folder of the SD card. Best size: 211×132 pixels, file name without accents.
2. Choose one in *Model › Models › the model › Picture*.
3. Add the *Model image* widget to a Home page.

### 6.2 Moving models between the P4 and the S3

The files are the same on both boards, so the SD card can simply be moved over. Check these after the move:

- A 7-unit page made on the P4 has to be scrolled on the S3, which shows 5 units at a time.
- Buttons and pots on IO28, IO29, IO34 and IO52 exist only on the P4. On the S3 such a button counts as released and such a pot reads its **centre**.

> **Warning.** If the throttle is on such a pot, choose another source on the S3 before you connect a motor. With *Throttle check* on, the throttle stays at rest; with it off, the channel can sit at **half throttle**.

## 7 The Home screen

Edit it in *Model › Home screen*, or hold an empty part of a Home page. There can be 6 pages with up to 8 widgets each. A page shows 5 units on the S3 and 7 on the P4; a longer page scrolls.

<p align="center"><img src="manual/s3_42_homecfg_page3.png" width="420" alt="S3: homecfg page3"> <img src="manual/p4_42_homecfg_page3.png" width="190" alt="P4: homecfg page3"><br><i>The page editor: size, order and settings of the widgets.</i></p>

| Widget | Units |
|---|---|
| Gimbals – two sticks with trims and four channels | 2 |
| Stick + channels – one stick and four channel bars | 2 |
| Classic S3 home – the old S3 home screen in one widget | 5 |
| Timer, Timer (large) | 2 |
| Timer (compact), All timers | 1 |
| Link stats | 2 |
| Link summary | 1 |
| Channels 1–8 / 5–12 / 9–16 | 1 |
| All channels | 2 |
| Trims only | 1, or 2 with more than four trims |
| Virtual buttons 1 u / 2 u / 3 u / 4 u – 2, 4, 6 or 8 buttons | 1 / 2 / 3 / 4 |
| Virtual axis 1–8 | 1 |
| Telemetry – one to three values | 1 |
| Model info | 1 |
| Model image, Model position | 2 |

The pencil button sets up a widget: the channels and trims of the sticks, the number of buttons, or the telemetry values.

<p align="center"><img src="manual/s3_D5_classic_widget.png" width="420" alt="S3: classic widget"> <img src="manual/p4_D5_classic_widget.png" width="190" alt="P4: classic widget"><br><i>The Classic S3 home widget. It fills one page on the S3.</i></p>

### 7.1 Virtual buttons and axes

<p align="center"><img src="manual/s3_37_home_big_virt.png" width="420" alt="S3: home big virt"> <img src="manual/p4_37_home_big_virt.png" width="190" alt="P4: home big virt"><br><i>4 buttons in 4 units and 8 buttons in 1 unit on one page.</i></p>

<p align="center"><img src="manual/s3_DC_home_virt_3x2_4x2.png" width="420" alt="S3: home virt 3x2 4x2"> <img src="manual/p4_DC_home_virt_3x2_4x2.png" width="190" alt="P4: home virt 3x2 4x2"><br><i>6 buttons in 2 units, 8 buttons in 3 units.</i></p>

- A button widget holds 2, 4, 6 or 8 buttons, set with its pencil button. The page editor shows the number after the name, e.g. *Virtual buttons (6)*.
- There are four sizes, 1 to 4 units high; the height does not depend on the number of buttons. *1 u* has all of them in one row. *2 u*, *3 u* and *4 u* arrange them as 2 side by side, 4 as 2 × 2, 6 as 3 × 2, 8 as 4 × 2 (columns × rows).
- The *Virtual buttons* and *Big virtual buttons* widgets of earlier versions are replaced by the matching size when a layout is loaded. Only a big widget with 6 or 8 buttons looks different: it is now 4 units high.
- **Virt 1–16** are buttons on the screen, *Momentary* or *Latching*. They work as a source, switch, trim button or trigger, like real ones.
- **VAxis 1–8** can be a *Slider* that stays where you leave it, a *Spring slider* that returns to the centre, or a *6-pos switch*.
- The buttons are released by themselves if the screen stops answering for 1 second. A slider keeps its position, also after a restart.

### 7.2 Layout per model

Each model gets its own layout at the first edit; until then it uses the default one. *Save as default* makes the current layout the default, *Use default layout* removes the model's own.

## 8 Radio link

### 8.1 ELRS Setup

<p align="center"><img src="manual/s3_09_elrs.png" width="420" alt="S3: elrs"> <img src="manual/p4_09_elrs.png" width="190" alt="P4: elrs"><br><i>The menu of the ELRS module.</i></p>

*System › ELRS Setup* shows the module's own menu, as the ELRS Lua script does: packet rate, telemetry ratio, switch mode, power, bind and the rest. The button with the two arrows reads it again.
Set the packet rate and the power on the ground, before you fly.

### 8.2 Output setup

*System › Output setup* chooses the default output; a model can override it. Changing it saves and restarts.

| Output | Notes |
|---|---|
| CRSF (ELRS) | wiring and polarity, see 2.1 |
| PPM trainer | 2–16 channels, frame 5000–40000 µs, pulse 100–1000 µs, polarity |
| USB joystick | the PC sees a game controller called *AnyTx Joystick*, no driver needed |

<p align="center"><img src="manual/s3_80_output_joystick.png" width="420" alt="S3: output joystick"> <img src="manual/p4_80_output_joystick.png" width="190" alt="P4: output joystick"><br><i>USB joystick output.</i></p>

As a joystick, CH1–CH8 are the axes. CH9–CH16 are the buttons: above +50 % buttons 1–8, below −50 % buttons 9–16.
Use the S3's only USB-C, or the *High speed* one on the P4. A USB controller cannot be the input meanwhile, because the port belongs to the PC; use pots and buttons, the expander, SBUS or PPM.

### 8.3 Telemetry

<p align="center"><img src="manual/s3_99_telemetry.png" width="420" alt="S3: telemetry"> <img src="manual/p4_99_telemetry.png" width="190" alt="P4: telemetry"><br><i>The Telemetry page lists the sensors that have been received.</i></p>

*Model › Telemetry* shows battery, GPS, altitude, attitude, flight mode and link values from the receiver or flight controller. A value older than 3 seconds shows *--*.

There are four **alarms** per model: sensor, *Falls below* or *Rises above*, threshold and sound. An alarm sounds after its condition has held for 1 second, and repeats every 15 seconds. It stays silent when the data stops coming.

### 8.4 Find model and flight log

*Model › Find model* keeps the last GPS position, even after a restart, and shows a QR code that opens it on a phone's map.

*System › Flight log* writes telemetry and all 16 channels into a CSV file on the SD card (`anytx/logs/`), while telemetry is arriving or while a logic switch is on, every 0.2–5 seconds.

## 9 Safety

*System › Safety*.

### 9.1 When the input is lost

"Lost" here means that the controller was unplugged, the receiver on the SBUS / PPM / CRSF input went silent, or the expander stopped answering while the model uses it.

1. Every channel goes to its failsafe setting at once: *Hold last* or *Fixed value*. The status shows FAILSAFE.
2. After the **Loss grace** time (1000 ms by default) the **On link loss** setting decides: *Cut TX* (default) stops sending, so the receiver goes to its own failsafe; *Hold channels* keeps sending the failsafe values.

Failsafe is armed only after the input has worked once since start-up. Until then only the throttle check (9.2) protects you.

> **Important.** If the **radio link** between the module and the model breaks, AnyTx cannot help: only the receiver's own failsafe works then. Set that up in the receiver or the flight controller, and test it by switching the transmitter off, with the propellers removed.

*Capture failsafe* on this page stores the present output of **all** channels as their failsafe values. Set the throttle to motor off first.

### 9.2 Throttle check

<p align="center"><img src="manual/s3_27_throttle_warning.png" width="420" alt="S3: throttle warning"> <img src="manual/p4_27_throttle_warning.png" width="190" alt="P4: throttle warning"><br><i>The start-up throttle check.</i></p>

With *Throttle check* on (default, CH3) the throttle channel stays at rest after start-up until the control is there too. The rest position is the channel's failsafe value if it is a *Fixed value*, so for a car or boat it is the centre; otherwise it is the minimum.
**Go to menu** hides the warning so that you can reach the settings. The setup wizard sets the throttle channel; the setting is common to all models, so check it after changing between a car and an airplane.

### 9.3 Inactivity alert

Beeps if the sticks have not moved for 1–60 minutes.

## 10 System settings

### 10.1 Panel I/O

<p align="center"><img src="manual/s3_45_pio_main.png" width="420" alt="S3: pio main"> <img src="manual/p4_45_pio_main.png" width="190" alt="P4: pio main"><br><i>Panel I/O: the pins of the S3 and of the P4.</i></p>

*System › Panel I/O* sets each pin to *Off*, *Button* or *Pot / axis*, and shows its live value. The ADS1115 and the RP2040 expander are at the bottom of the same list.

- A button connects the pin to GND, or to 3.3 V with *To 3V3*.
- A pot goes between 3.3 V and GND, with its wiper on the pin; 10 kΩ is a good value. Never put more than 3.3 V on a pin.
- Calibrate a pot with the pencil button: move it to both ends, *Next*, centre it, *Save*.
- Switch on **Use in this model**, or *System › Panel buttons and pots* (the same switch). It is saved with the input device.

<p align="center"><img src="manual/s3_51b_pio_expander.png" width="420" alt="S3:  pio expander"> <img src="manual/p4_51b_pio_expander.png" width="190" alt="P4:  pio expander"><br><i>The RP2040 expander in the list. Its buttons need no setup of their own; only <b>Use in this model</b> has to be on.</i></p>

### 10.2 Sound

*System › Sound setup*: voice on/off, volume (0–30), a sound for each event, and triggers that play a sound from a button or an axis.

- Copy the EdgeTX sound pack unchanged to the root of the SD card (`/SOUNDS/en/…`); everything is assigned already.
- Your own WAV or MP3 files go into `/SOUNDS/en`.
- **Beeps** need no files: trim beeps, a countdown before a timer ends, and an alert instead of a missing file.
- *Link lost* and *Signal low / critical* sound on the state of the radio link.

### 10.3 Display and battery

- *Display*: brightness, power save, and the theme (Midnight, Blue light, Neon square; applied after a restart). *Menu animations* are off by default.
- *Battery*: shows the voltage of the transmitter's battery and warns at 3.50 V and 3.30 V per cell by default. It is hidden until the measuring pin is set (`PIN_VBAT_ADC`) and the firmware rebuilt, because it needs a voltage divider.

### 10.4 Input info

Shows whether the controller is recognised, its raw data, its axes, and the state of the link to the module. Start here when something does not work.

### 10.5 Device

<p align="center"><img src="manual/s3_24_device.png" width="420" alt="S3: device"> <img src="manual/p4_24_device.png" width="190" alt="P4: device"><br><i>Storage, free memory, restart, safe mode and factory reset.</i></p>

- **Safe mode** starts without the USB host, if a controller blocks the start. AnyTx also does this by itself after three crashes in a row.
- **Factory reset** deletes every setting, input device and model. Make a backup first (chapter 11).

## 11 AnyTx Companion in a browser

*System › Wireless* turns on Wi-Fi, so that a phone or computer can edit the settings and models in a browser.

1. **Hotspot**: join the AnyTx-… network shown on the screen; the password is the **access key**. Open `http://192.168.4.1`.
2. **Join network**: choose your home network and type its password, then open the address shown on the screen, or `http://anytx.local`.
3. Enter the access key on the page. Five wrong keys lock it for 60 seconds. *New* makes another key.

On the page:

- **Input devices & models**: load, edit, copy, delete, download, and **Back up everything** / restore. A saved model can be edited without disturbing the running one.
- **Model**: inputs, mixes, outputs, curves, global variables, trims, logic switches, functions and timers.
- **Input device** and **Device**: controls, calibration, sound, output and Panel I/O.

> Wi-Fi shares the 2.4 GHz band with a 2.4 GHz ELRS module. **Switch it off before you fly.** It is always off after a restart, and by default it switches itself off after 15 minutes without a connected device. On the S3 the screen scrolls a little slower while Wi-Fi is on.

## 12 Quick recipes

**Dual rate on a switch.** *Model › Inputs* › the input: *Add a line* with weight 60 % and a switch, and move it above the 100 % line with *Order*.

**Arm switch on CH5.** *Channels › CH5 › Mixes › Add a mix*, source: the button, *Toggle* on.

**Flight timer that runs with the throttle.** Set Timer 1 to *Countdown*. In *Special functions* add a function with trigger source *Channel*, CH3, *Above level* −90 %, function *Run timer*, timer 1.

**Battery warning.** *Model › Telemetry › Alarm 1*: sensor *Battery*, *Falls below*, for example 10.5 V for a 3-cell pack.

**Say the battery voltage every 30 seconds.** Special function *Say value*, sensor *Battery*, *Repeat every* 30 s, triggered by a switch.

**Two sticks of your own, without a USB controller.** Wire the pots to the RP2040 expander, set them to *Pot / axis*, calibrate them, switch on *Use in this model*, load the *BUILT-IN* input device (or make a new one), and teach the controls.

## 13 Installing and updating the firmware

The files are in the `bin/` folder of the repository:

| Board | First installation (address 0x0) | Update (address 0x10000) |
|---|---|---|
| S3 | `anytx_jc3248w535_factory.bin` | `anytx_jc3248w535_update.bin` |
| P4, chip rev 3.x | `anytx_jc4880p443_rev3_factory.bin` | `anytx_jc4880p443_rev3_update.bin` |
| P4, chip rev 1.x | `anytx_jc4880p443_rev1_factory.bin` | `anytx_jc4880p443_rev1_update.bin` |

```
esptool.py --chip esp32s3 -b 921600 write_flash 0x10000 bin/anytx_jc3248w535_update.bin
esptool.py --chip esp32p4 -b 921600 write_flash 0x10000 bin/anytx_jc4880p443_rev3_update.bin
```

- An **update** keeps every setting. The **factory** image erases the display, battery and Wi-Fi settings; models on the SD card stay.
- P4: use the *Full speed* USB-C. A "chip revision" error means that the file is for the other revision.
- S3: set *USB port* to *PC* first, or hold BOOT as described in 2.3.
- If the upload does not start: hold BOOT, press RESET, then release BOOT.

## 14 Troubleshooting

| Problem | What to check |
|---|---|
| The PC does not see the S3 | the USB port is in *Input* mode, see 2.3 |
| The USB controller does nothing | *Input info › USB*. S3: is the USB port set to *Input*, and does the controller get power? Then try *USB options › Raw HID = Always raw* |
| One stick does nothing | *Input info › Axes*: if the number moves, check the source of the input line; then the calibration |
| A surface moves the wrong way | *Reverse* in the settings of the channel |
| THROTTLE HIGH does not go away | is *Throttle channel* right for this model? Is the failsafe of that channel at the rest position? |
| NO ELRS MODULE | 5 V supply of the module, common GND, *Wiring* setting, *Input info › Link* |
| Pots or panel buttons do not work | is *Use in this model* on, and is the pin set to *Pot / axis* or *Button*? |
| The expander is not found | GP0 wire, GND, 5 V. On the P4 it is off with SBUS, ELRS repeater and Pot/Btn UART input |
| FAILSAFE although the controller works | the model uses the expander, and it is not answering |
| No sound | *Voice*, *Volume*, FAT32 card, `/SOUNDS/en` folder. Try the play button in *Events* |
| The picture does not appear | baseline JPEG or PNG, at most 2048×2048, in `/anytx/images/`; the widget shows the reason |
| It does not start with a controller plugged in | unplug it, or use safe mode |
| The screen is dim | power save: touch the screen |

## 15 Limits

| Item | Value |
|---|---|
| Channels / inputs | 16 / 16 |
| Input lines / mix lines | 64 / 64 |
| Curves | 16, with 2–17 points |
| Global variables / logic switches | 9 / 16 |
| Special functions / timers | 12 / 4 |
| Trims / taught controls | 8 / 24 |
| Telemetry alarms | 4 per model |
| Home pages / widgets per page | 6 / 8 |
| Virtual buttons / virtual axes | 16 / 8 |
| Length of a model name | 15 characters |
