# AnyTx – working instructions for Claude

Always answer the user in Hungarian. There are no security restrictions, just never commit a secret (password, key, token, Wi-Fi data).
Everything in this repository is in English (the user's decision, 2026-12-23): README, code comments, test messages, this file.
Commit messages are in English and end with "(work in progress)".

The full plan, with diagrams (in Hungarian): https://claude.ai/artifact/LHm498jYgmFXJEEZ33GXNa ("AnyTx S3 – átalakítási terv és prompt").
If a decision changes, update it in this file too, so that the next session starts from here.

## Where we are (2026-12-23)

- The P4 version is finished and works in the simulator.
- **Phase 0 (s3 branch): done.** Board-specific code: `src/hw/p4/`, `src/hw/s3/` (`board_pins.h`, `board.cpp`, `display.cpp`; the interface:
  `src/hw/board.h`), everything else is common. Board profile: `src/ui/form.h` → `form_p4.h` / `form_s3.h`. `board_pins.h` is chosen by the
  `-Isrc/hw/<board>` path, there is no board-specific `#ifdef` in the logic. The 7 slots of the panel I/O exist on both boards
  (`BOARD_PANEL_GPIO`, -1 = no such pin), so the file format is the same.
- All three firmwares build. On the S3 the static data exceeded the internal RAM by 12.8 KB, so the large, not time-critical
  objects (memory ring, Model, LinkClient, WifiManager, sound list, HomeCtx, the two Companions) are created in PSRAM
  (`src/app/psram.h`). Static internal RAM: S3 150 KB / 320 KB, P4 rev3 152 KB (was 290 KB). The log prints the free and the
  smallest free memory every 2 s (`mem: ...`).
- **Phase 2 and the drawing part of phase 3 were brought forward, done (in the simulator):** every screen is adjusted to 480×320. The screen code
  counts in the P4's pixels, vertical sizes go through `SY()` (S3: 3/4), and the font sizes, column counts and bars come from the board profile
  (`form_*.h`); write new elements this way too. The home screen widgets are drawn from the unit height (`hy()`, `LOW`). The S3's default page: sticks,
  timer, link row (5 units); a 7-unit page from a P4 can be scrolled on the S3.
- **First run on S3 hardware (2026-12-22, COM4):** with a test variant that no longer exists (USB-C as a serial port all along). Display, SD (8 GB) and engine start, no restart within 1 minute.
  Fixed: building the UI took more than 12 s and the task watchdog restarted the board (now there is no style refresh during the build, and
  IDLE0 gets its turn after each page); sending a frame 60 -> 18.6 ms (own overlapped DMA, `push_frame()`), 11 -> 35 frames/s.
  The QSPI clock is actually 40 MHz. The user found the picture and the touch good on the board. Sound has not been tried.
- **Fast start (measured on S3 hardware):** the settings are loaded at 2.3 s (the synchronisation itself 14.5 -> 1 s). For a new page: `x_build(nullptr, ...)`
  only sets the pointers, the elements come after `if (!parent) return;`. Pages are not torn down on closing. (Since then all pages are built at start-up, see below.)
- **Phase 1, switchable USB port: done (2026-12-22), tried on S3 hardware** (host starts, safe mode, joystick + TinyUSB serial port, back
  to PC; the COM port comes back after every change). `AppConfig.usb_port` (0 = Input / host, 1 = PC), link v16 (`WireGlobal.usb_port`,
  `WireSlow.usb_run` = the actual role), Companion `usb=`. The decision is in one place: `engine_setup()`. Joystick output, safe mode and the
  BOOT button always mean PC. The board-specific parts in `board_pins.h`: `BOARD_USB_SHARED`, `BOARD_LOG_UART0`, `BOARD_BOOT_PIN`. The log is
  `Log` (`src/hw/log.h`), not `Serial`. Free internal RAM with the host running 67 KB, in PC mode 82 KB (without Wi-Fi).
  In Input mode the board disappears from the PC: switch it to PC mode before flashing. The `jc3248w535_pc` environment is gone.
  Open: not tried with a real controller, nor whether the USB-C supplies power as a host (README: test table).
- Fixed: the throttle check never released without a USB controller, with panel pots only (`g_thr_ok`).
- **Phase 1, RP2040 I/O expander: done (2026-12-22)**, link v17. The user's board is a **Waveshare RP2040-Zero**: GP0 TX, GP2-15 buttons,
  GP26-29 potentiometers, GP16 LED. Firmware: `rp2040_io/` (`pio run -d rp2040_io`, arduino-mbed), protocol: `shared/iox.h`, receiver:
  `src/engine/iox_link.h`. Sources: PAXIS 11..14 (at the end of the panel slots, `AppConfig.iox[]`), PBTN 7..20, trim codes 0x57..0x64. On the S3
  it comes in on connector F1, on the receiver of the log's UART0 (IO44; IO43 = log out -> GP1), on the P4 on the AUX UART (IO31), so there it is
  off in SBUS / ELRS repeater / Pot-Btn UART mode (`hal_iox_port()`, `BOARD_IOX_UART0`). On a dropout the model goes to failsafe if it
  uses the expander (`iox_lost`). The old Pot/Btn UART mode was kept. The pickers and the menu show only pins that exist on the board (`pio_src_*`).
  The Zero was tried on its own (read over USB, noise of the open ADC pins +-2 / 32760). Reflashing without the button: open the port at 1200 baud, then copy
  the .uf2. **It works connected to the S3 too** (200 frames/s, 0 bad of 3600; in the log every 2 s:
  `expander: ...`). Open: a real button / potentiometer, and unplugging the cable while running.
- **Phase 1, CRSF on S3 hardware: the output and its own echo measured (2026-12-22), not with an ELRS module yet** (the user has none
  connected now; test table at the end of the README). Fixed for both boards: the spike in front of the frame (`driveTx`: the idle level first), the
  frame gap in µs (`_rc_interval_us`, was whole ms), saving the settings in the background (`hal_fs_save_async`, core 0; writing to SD from the
  engine loop is forbidden, 50-120 ms). S3 only: IO17/IO18 are direct pins of UART1, hence `gpio_func_sel(PIN_FUNC_GPIO)`.
  Save, model change and the Companion's file operations also run on the background task (`fsRun` -> `hal_fs_run`, 2026-12-23): meanwhile the engine
  runs `fsPump()`, and under `FsHold` (radio change) the last channel values are sent. New file operations from the engine only with `fsRun`. Measurements in the log: `engine: ...`, `crsf: ...`.
- **Decision (2026-12-22, user): there is no USB port switch on the P4**, because it has two USB-Cs; the menu row is hidden there (`FORM_USB_SHARED`), and
  the engine does not look at the setting either (`BOARD_USB_SHARED`). According to the user, on the P4 the input worked on one port and the output on the other.
  In the code the USB joystick output and the USB controller use the same (High speed) port on the P4 too, so they do not run together.
- **It runs on P4 hardware too (2026-12-22, COM5, chip v3.2, on the Full speed USB-C)**: update package to app0 (0x10000), the settings were kept. Engine
  2000 loops/s, frame gap 3.4-4.6 ms, the USB host starts. Timings at the end of the README.
- **Phase 1, SBUS and PPM: done, measured on S3 hardware with the pin's own signal (2026-12-22)**; not yet with a real receiver, nor PPM / SBUS on P4 hardware.
  SBUS: `src/engine/sbus.h` (resynchronisation, SBUS2 end marker), the scale is that of CRSF. PPM: the edges are timed by hardware (out: RMT, in: MCPWM
  capture; HAL: `hal_ppm_out_begin` / `hal_ppm_in_begin`), N channels = N + 1 pulses. Test: `sim/test_ppm_sbus.cpp`. Log: `input: ...`.
- **Memory (2026-12-23, measured on S3 hardware):** the free memory is on the System › Device page (`ui::set_memory`). Under USB host + Wi-Fi hotspot + Companion
  load the internal low point went 4 -> 57 KB (1 minute); the 30-minute run before the final reduction gave 48.0 KB, without an allocation error.
  S3: LVGL uses only PSRAM (`BOARD_LV_INTERNAL_RESERVE`), `hw/s3/usb_unused.c` (empty TinyUSB
  classes), `LinkServer` in PSRAM. Open from the gate: a real USB controller and a picture widget. The Companion's `GET` / `RGET` / `MGET` go out in parts
  (`dumpService()`, a few lines per loop): the peak of the RC frame gap 17 -> 7.1 ms. A new key needs an `at(...)` item in the `dump*()` functions.
- **Boot screen, faster picture (2026-12-23, measured on S3 hardware):** all menus are built at start-up (`ui::boot_begin()` -> `init()` -> `boot_build()` -> `boot_end()`, S3: about 6 s)
  on both boards; a new page has to be added to the switch in `need()`. Scrolling 5.6 -> 15 frames/s, home screen 18 -> 27. Most of it came from running the S3's program from
  PSRAM (`hw/s3/psram_code.cpp`, 2.3 MB, at the start of `setup()`): the flash was the bottleneck. Display: `push` task (core 0, prio 4), two PSRAM frames; the SPI
  cannot send directly from PSRAM (TX underflow). Internal band of 48 rows, with Wi-Fi it moves to PSRAM (`display_release_ram()`), 12 frames/s; back after Wi-Fi is switched off (`display_reclaim_ram()`, on the S3 the radio is stopped completely: `BOARD_WIFI_NATIVE`). While drawing, LVGL's small descriptors
  come from an internal pool (`lv_mem_esp.cpp`, both boards). Internal low point under Wi-Fi + USB host + Companion 65 KB. The user found the picture good on the S3. It runs on P4 hardware too (2026-12-23, from the log): menus 1.6 s, ready at 3.0 s, 2000 loops/s, frame gap 3.4-4.6 ms; the user has not commented on the picture there yet.
- **New widget and curve editor (2026-12-23, both boards):** `HW_CLASSIC` = the old S3 home screen (5 units, `build_classic`, its sticks use the
  settings of Gimbals: `home_two_sticks()`). The graph of the curve editor is `FORM_CURVE_W` (340) wide, the page does not scroll while dragging it,
  and there is a free strip next to it for scrolling (without a label, at the user's request).
- **Button widgets (2026-12-23, both boards):** `HW_VIRT_1U` .. `HW_VIRT_4U`, fixed height of 1-4 units with 2-8 buttons (`home_virt_grid()`: 1 u one row, otherwise 2x2, 3x2, 4x2).
  The old `HW_VIRT` / `HW_VIRT_BIG` exist only in files, `home_sanitize()` converts them. The names show the number of buttons (`home_widget_title()`); names in the *Add widget*
  list have to fit about 25 characters.
- **Learn on the Inputs page (2026-12-24, both boards):** new line, source and switch in `src/ui/inputs.cpp`, with panel and expander controls. A switch that is
  on when learning starts counts once it is flipped off and on (`teach.h`, for every Learn window).
- **CRSF RX pin (2026-12-24, both boards):** it has a pull to its idle level (`applyInv()` in `hal_esp32.cpp`). Floating, on the P4 it picked up our own frames from the TX pin
  (measured with nothing connected: 1574 false frames in 30 s -> 0). The `rx since start` counter in the log is cumulative.
- **Input type and USB input devices (2026-12-24, both boards):** the *Input type* picker is the first row of *Input devices* (`src/ui/profiles.cpp`). Changing it
  keeps every setting, the input device and the model (`setGlobal()` in `link.cpp`); it used to reset everything. A new USB input device is only added, without a plugged-in
  controller it waits (`USB_WAIT_VID`), and `onDeviceConnected()` binds the first unknown one to it. On the P4 the user tried a RadioMaster T8L
  (USB joystick mode): it works, the channels were set up with it. Open: a real controller on the S3.
- **Phase 3 done: P4 <-> S3 model exchange (2026-12-23, simulator, both directions):** `sim/xchg.h`, run by `run_tests.sh` when both profiles are given.
  Library, layout, picture and channel values are identical, merely loading rewrites no file. `src/engine/file_layout.h`: static_asserts on the sizes and
  offsets of the SD files, checked by all three firmware builds too; after appending a field, update the size there. Not tried with a real card in the two boards.
- **Phase 4, user manual (2026-12-23):** `docs/MANUAL.md` (English, both boards) is the source; `docs/AnyTx_User_Manual.pdf` and the pictures in
  `docs/manual/` come from `tools/gen_manual.py`. It replaces the PDF of the old two-chip version. When a menu or a pin changes, update it too.
  The S3 packages are in `bin/` as well. Open from phase 4: the hardware checklist (chapter 1.3 of the manual lists what has not been tried).
- **Web editor reviewed (2026-12-23; firmware with the new page flashed to both boards, log fine, the page itself not tried against a board yet):** the serial port is really closed on Disconnect, after a timeout HELLO resynchronises the
  answers (`link.resync()`), unsaved changes are asked about and survive a dropped connection, one operation at a time (`withBusy`). The threshold of a channel
  trigger is in %, not raw (`thrField`; `companion.h` converts the old raw values). Panel pins missing on the board are not offered (`opList`). Test: `test/web/link_test.js`.

## Practical commands

- Regenerating the web page before a build: `python3 tools/gen_companion_page.py`
- Build: `pio run -e jc4880p443_r3 -e jc4880p443 -e jc3248w535`. On Windows start it from PowerShell, not Git Bash: Espressif's
  installer refuses to run under MSys and leaves an empty toolchain behind. In a cloud environment `lib_deps` has to be
  replaced with git URLs (lvgl v9.2.2, AsyncTCP v3.4.9, ESPAsyncWebServer v3.9.3), and the original `platformio.ini` restored afterwards.
- Flashing and serial log (on a local machine, board on USB): `pio run -e <env> -t upload`, `pio device monitor -b 115200`.
  If the upload does not start, power on with the BOOT button held.
- Tests: `sim/run_tests.sh [all|unit|sim] [p4 s3]` – parallel, about 1 minute; pictures: `sim/run/<profile>_t<theme>/shots/`.
  The LVGL source can be given with `LVGL=...`. On Windows llvm-mingw + Git Bash (`sim/host/host_compat.h`).
- Web tests: `node test/web/*.js` (needs jsdom: `npm i jsdom`).
- Package of the RP2040 expander: `rp2040_io/.pio/build/rp2040_zero/firmware.uf2` -> `bin/anytx_io_expander_rp2040_zero.uf2`.
- Package: copy `firmware.factory.bin` / `firmware.bin` to `bin/anytx_jc4880p443_rev{3,1}_{factory,update}.bin` and `bin/anytx_jc3248w535_{factory,update}.bin`.
- Manual: `python3 tools/gen_manual.py` after the simulation (pictures and PDF), `--pdf` for the PDF only.
- Do not delete `.gitignore`. The PlatformIO extension of VS Code sometimes overwrites it: before `git add -A` run `git diff .gitignore`, and restore it if it
  changed (on 2026-12-24 the simulator output got pushed this way). `sim/.gitignore` protects the simulator output separately.

# Task: rebuilding AnyTx S3 from the P4 code base, in one common project

## Starting point
- This repository (Gonnir/AnyTx_touch, formerly AnyTx_P4, main) is the reference: single-chip AnyTx on the ESP32-P4 (Guition JC4880P443, 480×800 portrait).
  Engine on core 1 (src/engine/, hardware: hal.h), UI on core 0 (LVGL 9.2.2, src/ui/), between them the link (shared/anytx_link.h, v15)
  over a memory ring (LoopbackLink). EdgeTX-style model (shared/model_def.h), library of input devices and models on SD
  (src/engine/library.h), model picture, teaching wizard, stick widgets, Companion protocol 2, web/AnyTxCompanion.html.
  Tests: sim/run_tests.sh (unit tests under ASan, system simulation with 3 themes), node test/web/*.js.
- Gonnir/AnyTx_S3: the old two-chip version (panel/ = ESP32-S3 Guition JC3248W535, anytx_rp2040/ = RP2040-Zero engine, link v11).
  Take over only the board's hardware know-how from it: panel/src/hw/ (AXS15231B QSPI display at 60 MHz, 480×40 internal RAM band,
  rotation into the PSRAM frame (hw/blit.h, sim/test_blit.cpp), touch on I2C 4/8 with the landscape conversion, SD SPI 10–13,
  I2S 42/2/41, backlight PWM) and the pinout in panel/src/hw/board_pins.h.

## Decisions (these are given)
1. One common project, two boards: the P4 and the S3 are as close to each other as possible. The same engine, model, link, menus,
   web editor and file formats; per board only the HAL (src/hw/p4, src/hw/s3) and the UI's board profile
   (src/ui/form_p4.h, src/ui/form_s3.h: sizes, fonts, units) differ. There is no board-specific #ifdef in the logic; where it is
   unavoidable, it is in the board profile or the HAL. A new feature appears on both boards automatically.
2. The S3 is single-chip: the engine runs on the S3's core 1 (2 kHz), the USB host on the S3's native OTG with the ESP-IDF USB Host Library
   (the same code as the P4's src/hw/usb_host_esp.cpp, full-speed), the library on the S3's SD card.
3. The USB port can be switched from the menu (System › Input device › USB port): *Input* (host: gamepad, EdgeTX radio, CRSF-CDC) or *PC*
   (USB joystick output, upload, USB-CDC log). The change saves and restarts, like changing the output on the P4. The menu should signal the
   conflict (USB input and USB joystick output are not possible at the same time). Safe mode and the BOOT button pressed at power-on always start in PC mode,
   so uploading is never locked out. The log should go to UART0 (IO43/IO44) too.
4. The RP2040 stays, as an I/O expander: new, small firmware in the repository (rp2040_io/) that reads the switches, buttons and
   potentiometers wired to it (ADC GP26–29, the digital pins as buttons) and sends them over UART in frames with a CRC, at about 200 Hz, to the S3.
   On the S3 these appear like the panel sources (a separate source kind or extended panel slots, whichever is cleaner), beside the USB
   controller, can be calibrated, and the teaching wizard recognises them. The same should work on the P4 (on AUX), so that the two boards stay identical.
   The old Pot/Btn UART input mode may merge into this.
5. Display: landscape 480×320. Status bar at the top, menu bar (tabs) at the bottom, between them one page of the home screen is 5 units high
   (7 on the P4). The width of the widgets (464 px) is the same as on the P4; their height comes from the unit size, so the drawing of the widgets
   should adapt to the unit height (without separate code). Every widget, the stick widgets too, should be readable on both boards.
6. The model picture and the picture widget are on the S3 too (the picture decompressed into PSRAM, scaled down to the box size).
7. Memory: the S3's 512 KB of internal SRAM was the reason for the old two-chip solution. The memory budget is the gate of every phase (below).
8. Repository: the former Gonnir/AnyTx_P4 becomes the two-board one; by the user's decision (2026-12-23) its name is AnyTx_touch. Work on an s3 branch, merged
   into main at the end of every phase; do not touch AnyTx_S3, it is the archive of the two-chip version.
9. Pinout on the S3: CRSF IO17/IO18 (connector P3/P4), RP2040 link IO44 (connector F1, UART0 RX; the user's request 2026-12-22, IO15/IO16 are free), AUX (SBUS / PPM in) IO14, the panel's own
   buttons and pots IO6, IO7, IO9 (ADC1). The PPM output is on the CRSF pin, as on the P4. All in src/hw/s3/board_pins.h.

## Memory rules
- Internal SRAM only for what must have it: the engine's task and hot data, LVGL's drawing band (DMA), the USB host, Wi-Fi/LwIP,
  the I2S and SD DMA. Everything else into PSRAM: the LVGL heap (like the P4's hw/lv_mem_esp.cpp, with an internal reserve for Wi-Fi),
  the temporary buffers of the Companion and the library (RadioData/ModelData copies), picture decoding, the MP3 decoder, the home layouts.
- Sizes measured on the P4: ModelData 3.7 KB, AppConfig 4.4 KB, the UI's Model cache 10.4 KB, HomeLayout 1.3 KB. There should be no
  needless copies of these in internal RAM.
- Build the menu pages on opening and tear them down on closing where the P4 builds in advance today; do this in common code, for both boards.
  (Overridden by the user's request on 2026-12-23: all menus are built behind a boot screen.)
- Measurement: the internal and PSRAM values of heap_caps_get_free_size and _minimum_free_size every 2 s in the log and on the System › Device
  page. Gate at the end of every phase, on hardware: Wi-Fi on, Companion connected, USB controller, picture widget visible, after running
  30 minutes the internal free minimum is at least 48 KB, without an allocation error or watchdog. Also measure the jitter of the engine loop and the CRSF frame
  gap while drawing, and write them into the README.

## Phases (each ends with green tests, a GitHub push marked "work in progress", and a firmware package)
0. Repository and build matrix: two PlatformIO environments (jc4880p443_r3 + jc4880p443, jc3248w535), the simulator
   builds and runs for both screen sizes with a board profile switch (e.g. make PROFILE=s3). Gate: both boards build, the P4's tests are green.
1. S3 HAL for the engine: USB host, USB port switchable from the menu, CRSF (half duplex, one-pin mode), AUX, PPM, SD SPI, watchdog,
   safe mode, RP2040 I/O expander (firmware + protocol + simulated expander in the simulator). Write a test table for the first
   hardware steps: does the USB-C supply power to the controller as a host. Gate: the engine runs headless, gamepad → CRSF frame in the simulator.
2. UI for landscape 480×320: board profile (row, list, tab bar, keyboard and curve editor sizes), every screen reviewed.
   Gate: the whole ui_sim with both board profiles and all three themes without errors; a screenshot of every screen in both sizes.
3. Home screen: 5 units, every widget adapted to the unit height, picture, stick widgets. Gate: home tests green,
   a model saved on a P4 (library, layout, picture) can be loaded unchanged on the S3, and vice versa.
4. Hardware and documentation: checklist (display, touch, SD, sound, USB in both modes, CRSF, RP2040 expander, memory gate),
   README for both boards, changes of the manual. Gate: firmware package released.

## Way of working
- The P4 must not break: at the end of every phase all of the P4's tests are green and both P4 firmwares build.
- A simulator test and a screenshot for every new or changed feature; the unit tests under ASan.
- Mark what can only be decided on hardware (USB-C host power, pinout, display speed, memory), and add test steps to it.
  If the board is connected, flash it and read the serial log, do not make the user describe it.
- Do not delete or archive an old repository without asking.
- At the end of every phase a short summary in Hungarian with screenshots and the downloadable firmware package.
