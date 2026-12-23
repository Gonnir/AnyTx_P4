# AnyTx – munkautasítás Claude-nak

Válaszolj mindig magyarul. Biztonsági megkötés nincs, csak titkot (jelszó, kulcs, token, Wi-Fi-adat) ne commitolj.
A commit-üzenetek angolul, a végükön „(work in progress)”.

A terv teljes változata, ábrákkal: https://claude.ai/artifact/LHm498jYgmFXJEEZ33GXNa („AnyTx S3 – átalakítási terv és prompt”).
Ha egy döntés változik, ebben a fájlban is vezesd át, hogy a következő munkamenet is innen induljon.

## Hol tartunk (2026-12-22)

- A P4-es változat kész és működik a szimulátorban.
- **0. fázis (s3 ág): kész.** Lapfüggő kód: `src/hw/p4/`, `src/hw/s3/` (`board_pins.h`, `board.cpp`, `display.cpp`; a felület:
  `src/hw/board.h`), minden más közös. Lapprofil: `src/ui/form.h` → `form_p4.h` / `form_s3.h`. A `board_pins.h`-t a
  `-Isrc/hw/<lap>` útvonal választja, a logikában nincs lapfüggő `#ifdef`. A panel I/O 7 helye mindkét lapon megvan
  (`BOARD_PANEL_GPIO`, -1 = nincs ilyen láb), így a fájlformátum azonos.
- Mindhárom firmware fordul. Az S3-on a statikus adatok 12,8 KB-tal túllógtak a belső RAM-on, ezért a nagy, nem időkritikus
  objektumok (memóriagyűrű, Model, LinkClient, WifiManager, hanglista, HomeCtx, a két Companion) a PSRAM-ban jönnek létre
  (`src/app/psram.h`). Statikus belső RAM: S3 150 KB / 320 KB, P4 rev3 152 KB (volt 290 KB). A napló 2 mp-enként írja a
  szabad és a legkisebb szabad memóriát (`mem: ...`); a System › Device oldalra még nincs kirakva.
- Ellenőrzések: ui_sim p4: 721 / 0 hiba (téma 1), 186 / 0 (téma 0 és 2); egységtesztek ASan alatt zöldek; 4 webes teszt zöld.
- **2. fázis és a 3. fázis rajzi része előrehozva, kész (szimulátorban):** minden képernyő 480×320-ra igazítva. A képernyőkód a P4
  képpontjaiban számol, a függőleges méret `SY()`-n megy át (S3: 3/4), a betűméretek, oszlopszámok, sávok a lapprofilból jönnek
  (`form_*.h`); új elemnél is így írd. A kezdőképernyő widgetjei az egységmagasságból (`hy()`, `LOW`). Az S3 alap-oldala: botok,
  időzítő, link-sor (5 egység); egy P4-es, 7 egységes oldal az S3-on görgethető. ui_sim mindkét profillal: 721 / 0 (téma 1), 186 / 0
  (téma 0 és 2); a P4 képei képpontra változatlanok. Hátravan a 3. fázisból: P4 <-> S3 modellcsere tesztje.
- **Első futás S3-vason (2026-12-22, COM4):** egy azóta megszűnt próbaváltozattal (a USB-C végig soros port). Kijelző, SD (8 GB) és motor elindul, 1 perc alatt nincs újraindulás.
  Javítva: a felület építése 12 mp fölött volt, a taszk-watchdog újraindította (most az építés alatt nincs stílusfrissítés, és
  oldalanként szóhoz jut az IDLE0); a képkocka küldése 60 -> 18,6 ms (saját átlapolt DMA, `push_frame()`), 11 -> 35 kép/mp.
  Mérve, Wi-Fi és USB nélkül: belső szabad 77 KB (min. 77 KB, legnagyobb blokk 37 KB), PSRAM 6,9 MB; a QSPI órajele ténylegesen 40 MHz.
  Nyitott: a 48 KB-os memória-kapu Wi-Fivel nincs mérve, hang / CRSF nincs kipróbálva. A képet és az érintést a felhasználó a lapon jónak találta.
- **Gyors indulás (S3-vason mérve):** a felület 0,42 mp alatt felépül (volt 6,8), a beállítások 2,3 mp-nél betöltve (a szinkron maga
  14,5 -> 1 mp). (Azóta az összes oldal induláskor épül, lásd lent.) Korábban az első megnyitáskor (`ui.cpp`: `need(PG_...)`, 0,03-0,75 mp), a Model / System fül és a
  csatorna-szerkesztő tétlen kezdőképernyőn előre. Új oldalnál: `x_build(nullptr, ...)` csak a mutatókat állítja be, az elemek a
  `if (!parent) return;` után jönnek. Bezáráskor az oldalak még nem bontódnak le. Belső szabad RAM: 82 KB (Wi-Fi és USB nélkül).
- **1. fázis, váltható USB-port: kész (2026-12-22), S3-vason kipróbálva** (host indul, safe mode, joystick + TinyUSB soros port, vissza
  PC-re; a COM port minden váltás után visszajön). `AppConfig.usb_port` (0 = Input / host, 1 = PC), link v16 (`WireGlobal.usb_port`,
  `WireSlow.usb_run` = a tényleges szerep), Companion `usb=`. A döntés egy helyen: `engine_setup()`. Joystick kimenet, safe mode és
  BOOT gomb mindig PC. A lapfüggő részek a `board_pins.h`-ban: `BOARD_USB_SHARED`, `BOARD_LOG_UART0`, `BOARD_BOOT_PIN`. A napló a
  `Log` (`src/hw/log.h`), ne `Serial`. Belső szabad RAM futó hosttal 67 KB, PC-módban 82 KB (Wi-Fi nélkül).
  Input módban a lap eltűnik a PC-ről: égetés előtt PC-módba kell tenni. A `jc3248w535_pc` környezet megszűnt.
  Nyitott: valódi vezérlővel és a USB-C host-tápja nincs kipróbálva (README: próbatáblázat).
- Javítva: a gáz-ellenőrzés USB-vezérlő nélkül, csak panel-potikkal sosem oldott fel (`g_thr_ok`).
- **1. fázis, RP2040 I/O-bővítő: kész (2026-12-22)**, link v17. A felhasználó lapja **Waveshare RP2040-Zero**: GP0 TX, GP2-15 gombok,
  GP26-29 potméterek, GP16 LED. Firmware: `rp2040_io/` (`pio run -d rp2040_io`, arduino-mbed), protokoll: `shared/iox.h`, vétel:
  `src/engine/iox_link.h`. Források: PAXIS 11..14 (a panel-helyek végén, `AppConfig.iox[]`), PBTN 7..20, trimkód 0x57..0x64. Az S3-on
  az F1 csatlakozón, a napló UART0-jának vevőjén jön (IO44; IO43 = napló ki -> GP1), a P4-en az AUX-UART-on (IO31), ezért ott SBUS /
  ELRS repeater / Pot-Btn UART módban ki van kapcsolva (`hal_iox_port()`, `BOARD_IOX_UART0`). Kiesésnél a modell failsafe-be megy, ha
  használja (`iox_lost`). A régi Pot/Btn UART mód megmaradt. A választók és a menü csak a lapon létező lábakat mutatják (`pio_src_*`).
  A Zero önmagában kipróbálva (USB-n olvasva, a szabad ADC-lábak zaja +-2 / 32760). Újraégetés gomb nélkül: 1200 baudos nyitás, majd az .uf2
  másolása. **Az S3-mal összekötve is megy** (200 keret/mp, 3600-ból 0 hibás; a napló 2 mp-enként:
  `expander: ...`). Nyitott: valódi gomb / potméter, és a kábel kihúzása menet közben.
- **1. fázis, CRSF az S3-vason: a kimenet és a saját visszhang mérve (2026-12-22), ELRS-modullal még nem** (a felhasználónak most nincs
  rákötve; próbatáblázat a README végén). Javítva, mindkét lapra: a keret elé kerülő tüske (`driveTx`: előbb a nyugalmi szint), a
  kerettáv µs-ban (`_rc_interval_us`, volt: egész ms), a beállítások mentése a háttérben (`hal_fs_save_async`, core 0; a motor
  köréből SD-re írni tilos, 50-120 ms). Csak S3: az IO17/IO18 az UART1 közvetlen lába, ezért `gpio_func_sel(PIN_FUNC_GPIO)` kell.
  A Save, a modellváltás és a Companion fájlműveletei is a háttértaszkon futnak (`fsRun` -> `hal_fs_run`, 2026-12-23): közben a motor a
  `fsPump()`-ot futtatja, `FsHold` alatt (rádiócsere) az utolsó csatornaértékek mennek. Új fájlművelet a motorból csak `fsRun`-nal. Mérés a naplóban: `engine: ...`, `crsf: ...`.
- **Döntés (2026-12-22, felhasználó): a P4-en nincs USB-port váltás**, mert két USB-C-je van; a menüsor ott rejtett (`FORM_USB_SHARED`), a
  beállítást a motor sem nézi (`BOARD_USB_SHARED`). A felhasználó szerint a P4-en az egyik porton a bemenet, a másikon a kimenet ment.
  A kódban a USB joystick kimenet és a USB-vezérlő a P4-en is ugyanazt a (High speed) portot használja, így együtt nem futnak.
- **P4-vason is fut (2026-12-22, COM5, chip v3.2, a Full speed USB-C-n)**: update csomag az app0-ra (0x10000), a beállítások megmaradtak. Motor
  2000 kör/mp, kerettáv 3,4-4,6 ms, belső szabad 109 KB, a USB host elindul. Időzítések a README végén.
- **1. fázis, SBUS és PPM: kész, S3-vason a láb saját jelével mérve (2026-12-22)**; valódi vevővel, és a P4-vason a PPM / SBUS még nem.
  SBUS: `src/engine/sbus.h` (újraszinkronizálás, SBUS2-zárójel), a skála a CRSF-é. PPM: az éleket hardver időzíti (ki: RMT, be: MCPWM
  capture; HAL: `hal_ppm_out_begin` / `hal_ppm_in_begin`), N csatorna = N + 1 impulzus. Teszt: `sim/test_ppm_sbus.cpp`. Napló: `input: ...`.
- **Memória (2026-12-23, S3-vason mérve):** a szabad memória a System › Device oldalon (`ui::set_memory`). USB host + Wi-Fi hotspot + Companion
  terheléssel a belső mélypont 4 -> 57 KB (1 perc); a 30 perces próba a végső csökkentés előtt 48,0 KB-ot adott, foglalási hiba nélkül. PC-módban,
  Wi-Fi nélkül 145 KB szabad. S3: az LVGL csak PSRAM-ot használ (`BOARD_LV_INTERNAL_RESERVE`), 16 soros sávpuffer (a képkocka küldése is ezt és a `g_tmp`-t használja), `hw/s3/usb_unused.c` (üres TinyUSB-
  osztályok), `LinkServer` a PSRAM-ban. Nyitott a kapuból: valódi USB-vezérlő és képes widget. A Companion `GET` / `RGET` / `MGET` részletekben megy
  (`dumpService()`, körönként pár sor): az RC-kerettáv csúcsa 17 -> 7,1 ms. Új kulcsnál a `dump*()` függvényekbe egy `at(...)` elem kell. Kép: 18 kép/mp
  (a memória-csökkentés előtt 21).

- **Indítóképernyő, gyorsabb kép (2026-12-23, S3-vason mérve):** az összes menü induláskor épül (`ui::boot_begin()` -> `init()` -> `boot_build()` -> `boot_end()`, S3: kb. 6 mp),
  mindkét lapon; új oldalt a `need()` switch-ébe kell felvenni. Görgetés 5,6 -> 15 kép/mp, kezdőképernyő 18 -> 27. A legtöbbet az hozta, hogy az S3 programja a PSRAM-ból
  fut (`hw/s3/psram_code.cpp`, 2,3 MB, a `setup()` elején): a flash volt a szűk keresztmetszet. Kijelző: `push` taszk (core 0, prio 4), két PSRAM-képkocka; közvetlenül
  a PSRAM-ból az SPI nem küldhet (TX underflow). 48 soros belső sáv, Wi-Fi-nél PSRAM-ba (`display_release_ram()`), 12 kép/mp; Wi-Fi ki után vissza (`display_reclaim_ram()`, S3-on teljes rádióleállítás: `BOARD_WIFI_NATIVE`). Rajzolás közben az LVGL kis leírói
  belső készletből jönnek (`lv_mem_esp.cpp`, mindkét lap). Belső mélypont Wi-Fi + USB host + Companion alatt 65 KB. A képet a felhasználó az S3-on jónak találta. P4-vason is fut (2026-12-23, napló szerint): menük 1,6 mp, kész 3,0 mp-nél, 2000 kör/mp, kerettáv 3,4-4,6 ms, belső szabad 106 KB (min. 105 KB, Wi-Fi nélkül); a képet ott a felhasználó még nem nézte meg.
- **Új widget és görbeszerkesztő (2026-12-23, mindkét lap):** `HW_CLASSIC` = a régi S3-as kezdőképernyő (5 egység, `build_classic`, a botjai a
  Gimbals beállítását használják: `home_two_sticks()`). A görbeszerkesztő grafikonja `FORM_CURVE_W` (340) széles, húzáskor a lap nem görög,
  mellette szabad sáv a görgetéshez (felirat nélkül, a felhasználó kérése).

## Gyakorlati parancsok

- Webes oldal újragenerálása fordítás előtt: `python3 tools/gen_companion_page.py`
- Fordítás: `pio run -e jc4880p443_r3 -e jc4880p443 -e jc3248w535`. Windowson PowerShellből indítsd, ne Git Bashből: az Espressif
  telepítője MSys alatt nem hajlandó futni, és üres fordítóláncot hagy maga után. Felhős környezetben a `lib_deps`-et
  git-URL-re kell cserélni (lvgl v9.2.2, AsyncTCP v3.4.9, ESPAsyncWebServer v3.9.3), utána az eredeti `platformio.ini` visszaállítandó.
- Égetés és soros napló (helyi gépen, a lap USB-n): `pio run -e <env> -t upload`, `pio device monitor -b 115200`.
  Ha a feltöltés nem indul, BOOT-gombbal kell bekapcsolni.
- Tesztek: `sim/run_tests.sh [all|unit|sim] [p4 s3]` – párhuzamos, kb. 1 perc; képek: `sim/run/<profil>_t<téma>/shots/`.
  Az LVGL forrása `LVGL=...`-lel adható meg. Windowson llvm-mingw + Git Bash (`sim/host/host_compat.h`).
- Webes tesztek: `node test/web/*.js` (jsdom kell: `npm i jsdom`).
- Az RP2040-bővítő csomagja: `rp2040_io/.pio/build/rp2040_zero/firmware.uf2` -> `bin/anytx_io_expander_rp2040_zero.uf2`.
- Csomag: a `firmware.factory.bin` / `firmware.bin` másolata a `bin/anytx_jc4880p443_rev{3,1}_{factory,update}.bin` nevekre.
- A `.gitignore`-t ne töröld.

# Feladat: AnyTx S3 újraépítése a P4-es kódbázisból, egy közös projektben

## Kiindulás
- Ez a tároló (Gonnir/AnyTx_touch, korábban AnyTx_P4, main) a referencia: egychipes AnyTx az ESP32-P4-en (Guition JC4880P443, 480×800 álló).
  Motor a core 1-en (src/engine/, hardver: hal.h), UI a core 0-n (LVGL 9.2.2, src/ui/), köztük a link (shared/anytx_link.h, v15)
  memóriagyűrűn (LoopbackLink). EdgeTX-stílusú modell (shared/model_def.h), bemeneti eszközök és modellek könyvtára az SD-n
  (src/engine/library.h), modellkép, betanító varázsló, botos widgetek, Companion protokoll 2, web/AnyTxCompanion.html.
  Tesztek: sim/run_tests.sh (egységtesztek ASan alatt, rendszerszimuláció 3 témával), node test/web/*.js.
- Gonnir/AnyTx_S3: a régi kétchipes változat (panel/ = ESP32-S3 Guition JC3248W535, anytx_rp2040/ = RP2040-Zero motor, link v11).
  Innen csak a lap hardveres tudását vedd át: panel/src/hw/ (AXS15231B QSPI-kijelző 60 MHz-en, 480×40-es belső RAM-sáv,
  forgatás a PSRAM-képkockába (hw/blit.h, sim/test_blit.cpp), érintés I2C 4/8 a fekvő átfordítással, SD SPI 10–13,
  I2S 42/2/41, háttérvilágítás PWM) és a panel/src/hw/board_pins.h lábkiosztását.

## Döntések (ezek adottak)
1. Egy közös projekt, két lap: a P4 és az S3 a lehető legközelebb áll egymáshoz. Ugyanaz a motor, a modell, a link, a menük,
   a webes szerkesztő és a fájlformátumok; laponként csak a HAL (src/hw/p4, src/hw/s3) és a felület lapprofilja
   (src/ui/form_p4.h, src/ui/form_s3.h: méretek, betűk, egységek) különbözik. A logikában nincs lapfüggő #ifdef; ahol
   elkerülhetetlen, az a lapprofilban vagy a HAL-ban van. Egy új funkció automatikusan mindkét lapon megjelenik.
2. Az S3 egychipes: a motor az S3 core 1-én fut (2 kHz), a USB host az S3 natív OTG-jén az ESP-IDF USB Host Library-vel
   (ugyanaz a kód, mint a P4 src/hw/usb_host_esp.cpp-je, full-speed), a könyvtár az S3 SD-kártyáján.
3. A USB-port menüből váltható (System › Input device › USB port): *Input* (host: gamepad, EdgeTX-rádió, CRSF-CDC) vagy *PC*
   (USB-joystick kimenet, feltöltés, USB-CDC napló). A váltás ment és újraindul, mint a P4-en a kimenet váltása. A menü jelezze az
   ütközést (USB-bemenet és USB-joystick kimenet egyszerre nem lehet). Safe mode és a bekapcsoláskor nyomott BOOT-gomb mindig PC-módban
   indul, így a feltöltés sosem zárul ki. A napló UART0-n (IO43/IO44) is menjen.
4. Az RP2040 marad, I/O-bővítőként: új, kicsi firmware a tárolóban (rp2040_io/), amely a rákötött kapcsolókat, gombokat és
   potmétereket (ADC GP26–29, a digitális lábak gombnak) olvassa, és UART-on, CRC-s keretekben, kb. 200 Hz-en küldi az S3-nak.
   Az S3-on ezek a panel-források mintájára jelennek meg (külön forrásfajta vagy bővített panel-helyek, ahogy tisztább), a USB-vezérlő
   mellett, kalibrálhatóan, a betanító varázsló felismeri őket. Ugyanez a P4-en is működjön (az AUX-on), hogy a két lap azonos maradjon.
   A régi Pot/Btn UART bemeneti mód ebbe olvadhat bele.
5. Kijelző: fekvő 480×320. Felül az állapotsor, alul a menüsáv (fülek), köztük a kezdőképernyő egy oldala 5 egység magas
   (a P4-en 7). A widgetek szélessége (464 px) azonos a P4-ével; a magasságuk az egységméretből jön, ezért a widgetek rajza
   az egységmagassághoz igazodjon (külön kód nélkül). Minden widget, a botos widgetek is, mindkét lapon olvasható legyen.
6. A modellkép és a képes widget az S3-on is van (a kép PSRAM-ba tömörítve ki, a dobozméretre kicsinyítve).
7. Memória: az S3 512 KB belső SRAM-ja volt a régi kétchipes megoldás oka. A memória-keret minden fázis kapuja (lent).
8. Tároló: a korábbi Gonnir/AnyTx_P4 alakul át kétlapossá; a neve a felhasználó döntése szerint (2026-12-23) AnyTx_touch. Egy s3 ágon dolgozz, minden
   fázis végén beolvasztva a main-be; az AnyTx_S3-hoz ne nyúlj, az a kétchipes változat archívuma.
9. Lábkiosztás az S3-on: CRSF IO17/IO18 (P3/P4 csatlakozó), RP2040-link IO44 (F1 csatlakozó, UART0 RX; a felhasználó kérése 2026-12-22, IO15/IO16 szabad), AUX (SBUS / PPM be) IO14, a panel saját
   gombjai és potjai IO6, IO7, IO9 (ADC1). A PPM kimenet a CRSF-lábon, mint a P4-en. Mind a src/hw/s3/board_pins.h-ban.

## Memória-szabályok
- Belső SRAM csak annak, aminek muszáj: a motor taszkja és forró adatai, az LVGL rajzolósávja (DMA), a USB host, a Wi-Fi/LwIP,
  az I2S- és SD-DMA. Minden más PSRAM-ba: az LVGL heap (a P4 hw/lv_mem_esp.cpp mintájára, belső tartalékkal a Wi-Fi-nek),
  a Companion és a könyvtár ideiglenes puffere (RadioData/ModelData másolatok), a képdekódolás, az MP3-dekóder, a home-elrendezések.
- Mért méretek a P4-ről: ModelData 3,7 KB, AppConfig 4,4 KB, a UI Model-gyorsítótára 10,4 KB, HomeLayout 1,3 KB. Ezekből ne legyen
  felesleges másolat a belső RAM-ban.
- A menüoldalakat megnyitáskor építsd és bezáráskor bontsd, ahol a P4 ma előre épít; ezt közösen, mindkét lapra.
- Mérés: a heap_caps_get_free_size és _minimum_free_size belső és PSRAM értéke 2 mp-enként a naplóban és a System › Device
  oldalon. Kapu minden fázis végén, vason: Wi-Fi bekapcsolva, Companion csatlakozva, USB-vezérlő, képes widget látszik, 30 perc
  futtatás után a belső szabad minimum legalább 48 KB, foglalási hiba és watchdog nélkül. A motorütem és a CRSF-kerettáv
  szórását is mérd rajzolás közben, és írd be a README-be.

## Fázisok (mindegyik végén zöld tesztek, GitHub-feltöltés „work in progress” jelöléssel, firmware-csomag)
0. Tároló és fordítási mátrix: két PlatformIO-környezet (jc4880p443_r3 + jc4880p443, jc3248w535), a szimulátor
   lapprofil-kapcsolóval (pl. make PROFILE=s3) mindkét képernyőméretre fordul és fut. Kapu: mindkét lap fordul, a P4 tesztjei zöldek.
1. S3 HAL a motorhoz: USB host, a menüből váltható USB-port, CRSF (félduplex, egylábas mód), AUX, PPM, SD SPI, watchdog,
   safe mode, RP2040 I/O-bővítő (firmware + protokoll + szimulált bővítő a szimulátorban). Írj próbatáblázatot az első
   vas-lépésekhez: ad-e a USB-C hostként tápot a vezérlőnek. Kapu: a motor fej nélkül fut, gamepad → CRSF-keret a szimulátorban.
2. Felület fekvő 480×320-ra: lapprofil (sor-, lista-, fülsáv-, billentyűzet-, görbeszerkesztő-méretek), minden képernyő átnézve.
   Kapu: a teljes ui_sim mindkét lapprofillal, mindhárom témával hiba nélkül; képernyőkép minden képernyőről mindkét méretben.
3. Kezdőképernyő: 5 egység, minden widget az egységmagassághoz igazítva, kép, botos widgetek. Kapu: home-tesztek zöldek,
   egy P4-en mentett modell (könyvtár, elrendezés, kép) változatlanul betölthető az S3-on, és fordítva.
4. Vas és dokumentáció: ellenőrzőlista (kijelző, érintés, SD, hang, USB mindkét módban, CRSF, RP2040-bővítő, memória-kapu),
   README mindkét lapra, a kézikönyv változásai. Kapu: firmware-csomag kiadva.

## Munkamód
- A P4 nem romolhat el: minden fázis végén a P4 összes tesztje zöld, és mindkét P4-firmware fordul.
- Minden új vagy átalakított funkcióhoz szimulátor-teszt és képernyőkép; az egységtesztek ASan alatt.
- Ami csak vason dönthető el (USB-C host táp, lábkiosztás, kijelző-sebesség, memória), azt jelöld meg, és adj hozzá próbalépéseket.
  Ha a lap rá van kötve, égesd rá és olvasd a soros naplót, ne a felhasználóval írasd le.
- Régi tárolót ne törölj és ne archiválj kérdezés nélkül.
- Minden fázis végén rövid magyar összefoglaló képernyőképekkel és a letölthető firmware-csomaggal.
