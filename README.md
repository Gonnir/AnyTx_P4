# AnyTx – Guition JC4880P443C-I-W (ESP32-P4, 4,3" 480×800)

Az AnyTx RC-adó (USB-vezérlő / SBUS / PPM / CRSF → ExpressLRS) **egyetlen lapon**, RP2040 nélkül.
A motor (az RP2040-es `AnyTx.ino` logikája) és a kezelőfelület ugyanazon az ESP32-P4-en fut, a menü
teljesen újra van tervezve a 480×800-as álló kijelzőre.

> **Két lap, egy projekt (folyamatban).** Az S3-as lap (Guition JC3248W535, ESP32-S3, 480×320 fekvő) ugyanebből a
> kódból épül. Az S3-on a felület a 480×320-as kijelzőre van igazítva, és a USB-port váltható (lásd *USB*).
> Hátravan: a CRSF valódi modullal, a hang és a Wi-Fi kipróbálása az S3-as lapon. Ahol a leírás nem
> említi az S3-at, ott a P4-es lapra vonatkozik.

## Felépítés

```
src/engine/   a motor: az RP2040-es kód portja (keverő, CRSF, Engine, LinkServer, Companion, HID-elemző…)
              hal.h – a hardverfüggő részek felülete; engine_main.cpp – az AnyTx.ino megfelelője
src/hw/       közös hardverréteg: a motor HAL-ja (hal_esp32.cpp), USB host és joystick, hang, SD-lista, memórián belüli link
src/hw/p4/    a P4-es lap: board_pins.h (minden láb), kijelző (ST7701 MIPI-DSI + GT911), SD (SDMMC), kodek (ES8311)
src/hw/s3/    az S3-as lap: board_pins.h, kijelző (AXS15231B QSPI + érintés), SD (SPI); hw/board.h: amit egy lap megvalósít
src/ui/form_*.h  lapprofilok: képernyőméret, sávok, a kezdőképernyő egységei (p4, s3)
src/ui/       a kezelőfelület (LVGL 9.2), 480×800-ra átalakítva
src/app, src/audio, src/net   a panel-firmware változatlan részei (LinkClient, WAV/MP3, Wi-Fi companion)
shared/       a link-protokoll (anytx_link.h)
sim/          hoston futó teljes rendszer-szimuláció és tesztek
```

**Két FreeRTOS-taszk:**
- *motor* (core 1, prioritás 5, 2 kHz-es ütem): USB-reportok → kiegészítő bemenetek → trim → keverés → override →
  gázzár → linkvesztés → CRSF/PPM kimenet → timerek, Special Functions, hangesemények → LinkServer.
- *kezelőfelület* (core 0): LVGL, érintés, hang az SD-ről, Wi-Fi companion, LinkClient.

A kettő a régi link-protokollon beszél, de UART helyett két zárolásmentes memóriagyűrűn át. Így a motor és a UI
sosem nyúl egymás adataihoz (nincs szálbiztonsági hiba), és a tesztelt szinkronizálási logika változatlan maradt.
A motor a UI nélkül is teljes értékűen működik, ahogy az RP2040 a panel nélkül.

## Bekötés

Minden külső jel a hátoldali **JP1** (2×13, 2,54 mm) tüskesoron van. 3,3 V-os jelszintek.

| Funkció | JP1 láb | Megjegyzés |
|---|---|---|
| CRSF TX → ELRS modul | **IO32** | egyvezetékes (JR/S.Port) bekötésnél ez az egyetlen jelvezeték |
| CRSF RX ← ELRS modul | **IO33** | csak kétvezetékes bekötésnél |
| AUX RX | **IO31** | SBUS (fordított, 8E2), CRSF aux / ELRS-vevő, vagy az **RP2040 I/O-bővítő** (lásd lent) |
| PPM bemenet | **IO30** | felfutó él |
| PPM kimenet (trainer) | **IO32** | a CRSF TX lábon, ha az Output = PPM |
| 5 V, GND | 5V / GND | az ELRS modul tápja |

A lábak egy helyen, az `src/engine/config.h` elején vannak, build flaggel (`-DPIN_CRSF_TX=…`) felülírhatók.
A JP1 szabad lábaira (IO28, IO29, IO34, IO49–52) közvetlenül köthetők gombok és potméterek, lásd lent.
Az IO35 strapping láb, ne használd.

### Közvetlen gombok és potméterek a panelen (Panel I/O)

Egy láb = egy gomb vagy egy tengely, multiplexelés nélkül. A motor 2 kHz-en olvassa őket (kb. 0,5 ms),
ezért ide érdemes kötni azt, aminél a késleltetés számít (botok, gázkar); az RP2040 I/O-bővítőre (200 Hz)
mehetnek a kevésbé időkritikus extra gombok és potméterek. A kettő egyszerre is működik.

| Láb | Lehet |
|---|---|
| IO28, IO29, IO34 | gomb |
| IO49, IO50, IO51, IO52 | gomb vagy potméter (ADC, 12 bit) |

- **Gomb**: alapból a lábat GND-re húzza (belső felhúzó). „To 3V3” irányban a 3,3 V-ra húz (belső lehúzó).
  Pergésmentesítés: az első él azonnal érvényes, utána 15 ms-ig nem vált.
- **Potméter**: két vége 3,3 V és GND, a csúszka a lábra (10 kΩ körüli potméter ajánlott). Kalibrálás: Start →
  min/max kitekerés → Next → középre → Save. Irány fordítható, holtsáv állítható. 3,3 V-nál többet ne kapjon a láb!
- Beállítás: **System › Input device › Panel I/O** (a lábak funkciója és kalibrációja a lapé).
- Bemeneti eszközönként kapcsolható: **System › Input device › Panel buttons and pots**. A beépített bemeneti eszközön be van
  kapcsolva; kikapcsolva a panel-lábak 0 / nyugalmi értéket adnak.
- Forrásként: bemenet- és keverősorban *Panel pots* / *Panel buttons* (a betanított nevükkel); trimgombnak a Trims
  oldalon; Special Function és hang trigger: *Panel button* / *Panel pot*.
- A webes szerkesztőben: **Device › Panel I/O** (élő értékkel, „vedd az élő értéket min/közép/max-nak” gombokkal),
  a *Controls* lapon a bemeneti eszközönkénti kapcsoló, a forrás-, trim- és SF-listákban a panel lábai.
- A link-protokoll verziója 6 (a régi panel-firmware-rel nem keverhető, de itt egy chipen fut minden).

### ADS1115 (4 további potméter I2C-n)

Egy ADS1115 modul a JP1 **SDA / SCL** lábaira kötve (ugyanaz az I2C-busz, mint az érintésé és a hangkodeké;
a címe nem ütközik velük). A Panel I/O lábaiból egyet sem foglal.

| ADS1115 | JP1 |
|---|---|
| VDD | **3V3** (ne 5 V!) |
| GND | GND |
| SDA / SCL | SDA / SCL |
| ADDR | GND → 0x48 (bármelyik 0x48–0x4B jó, a firmware megkeresi) |
| A0–A3 | a potméterek csúszkái (a potméterek két vége 3V3 és GND) |

- Beállítás: **System › Input device › Panel I/O**, a lista alján „ADS1115” rész: állapot (*Found at 0x48* /
  *Not found* / *Not used*), és A0–A3 egyenként *Off* vagy *Pot / axis*, kalibrálással, iránnyal, holtsávval –
  ugyanúgy, mint a JP1-es potméterek (a nyers tartomány itt 0..32767, 3,3 V ≈ 26400).
- Forrásként: *Panel pot* → *ADS A0..A3*; SF és hang trigger potméterként is. Ugyanaz a bemeneti eszközönkénti
  ki/be kapcsoló vonatkozik rá (System › Input device › Panel buttons and pots).
- Időzítés: a chip egyszerre egy bemenetet mér (860 minta/s), egy külön háttértaszk (core 0) sorban
  végigjárja a bekapcsoltakat: bemenetenként ~1,3 ms, tehát 1 bemenet ~1,3 ms, 4 bemenet ~5 ms frissítés.
  A motor 2 kHz-es ciklusa sosem vár az I2C-re. Ezért botra a JP1 IO49–52 a jobb, az ADS másodlagos
  tengelyekre (forgógomb, csúszka) való. A nem használt bemenetet hagyd *Off*-on, attól gyorsabb a többi.
- Ha a chip nem válaszol (vagy menet közben leesik), a bemenetei a nyugalmi (közép) értéken maradnak, a menü és
  a webes szerkesztő *Not found*-ot mutat, a firmware fél másodpercenként újra keresi.
- Webes szerkesztő: **Device › Panel I/O** alján az ADS1115 rész, élő értékkel és állapottal.

### RP2040 I/O-bővítő (14 gomb + 4 potméter)

Egy **Waveshare RP2040-Zero** a saját firmware-jével (`rp2040_io/`), mindkét lapon azonosan. A Zerón nincs mit beállítani.

| RP2040-Zero | Hova |
|---|---|
| **GP0** (TX) | S3: **RXD = IO44** (F1 csatlakozó, a USB-C mellett); P4: **IO31** (JP1) |
| GND | GND (közös) |
| 5V | 5 V. Ha a Zero a saját USB-jéről kap tápot, ezt **ne** kösd be, csak a GND-t és a GP0-t |
| GP2 … GP15 | 14 gomb vagy kapcsoló, a másik érintkező GND-re (belső felhúzó, ellenállás nem kell) |
| GP26 … GP29 | 4 potméter csúszkája; a két vége a Zero **3V3** és GND lábára (5 V-ra soha) |
| GP1 (RX) | nem kell; az S3 **TXD**-jére (IO43) köthető, ott a soros napló megy, a bővítő nem olvassa |
| GP16 | foglalt: a lap LED-je |

- Firmware: a BOOT gombot nyomva tartva dugd be a Zerót, majd másold a `bin/anytx_io_expander_rp2040_zero.uf2` fájlt az
  `RPI-RP2` meghajtóra. Fordítás: `pio run -d rp2040_io`.
- Ellenőrzés AnyTx nélkül: a Zero LED-je lassan villog, gombnyomásra színt vált; a USB-soros portján (115200) az élő értékek láthatók.
- Beállítás: **System › Input device › Panel I/O**, a lista alján *RP2040 I/O expander*: állapot, a lenyomott gombok, és a négy
  potméter (Pot / axis, kalibrálás). A gombok maguktól élnek. A forrásválasztókban *Exp GP2…GP15* és *Exp GP26…GP29* a nevük;
  a betanító varázsló is felismeri őket (a potmétert előbb *Pot / axis*-ra kell állítani). A *Use in this model* itt is kell.
- A P4-en a soros bemeneten osztozik az SBUS, az ELRS repeater és a régi Pot/Btn UART móddal: ezeknél a bővítő ki van kapcsolva.
  Az S3-on saját vevője van, bármelyik bemeneti mód mellett él.
- **Kiesés:** ha a bővítő 250 ms-ig nem küld, és a modell bemenete vagy keverősora használja, minden csatorna a failsafe-értékére áll
  (Hold vagy Fixed), így egy rá kötött gáz nem ugrik középre. 3 mp-nél hosszabb kiesés után az indulási gázellenőrzés újra él.
- Protokoll: 115200 8N1, 5 ms-onként 18 bájt, CRC16 (`shared/iox.h`). Pergésmentesítés: 15 ms, a motorban.

**A régi, második RP2040** (Pot/Btn UART csomag) továbbra is használható önálló bemeneti módként: a TX-e az **IO31**-re, közös GND, és a System › Input device › Input type legyen *Pot/Btn UART*.
A csomagformátum változatlan (115200 8N1, `AA 55 n_pot n_btn …`). Ugyanide köthető egy ELRS-vevő CRSF-je
(*ELRS repeater*) vagy SBUS (*SBUS input*).

### SBUS és PPM

| Jel | S3 | P4 |
|---|---|---|
| SBUS be (közvetlenül a vevőről, inverter nélkül) | IO14 | IO31 |
| PPM be | IO14 | IO30 |
| PPM ki (Output = PPM) | IO17 | IO32 |

- A láb 3,3 V-os: 5 V-os PPM- vagy SBUS-jelhez feszültségosztó kell (pl. 10 kΩ + 20 kΩ). Közös GND mindig kell.
- Az SBUS a CRSF skáláját használja (172 / 992 / 1811 = -100 / 0 / +100 %), kalibrálás nélkül 1:1 megy át. Aki a 2026-12-22 előtti
  változatban SBUS-bemenetet kalibrált, kalibrálja újra.
- PPM: 4-16 csatorna, felfutó éltől felfutó élig, 1000-2000 µs. Zavart keretet eldobunk, a csatornák nem csúsznak el.
- S3-vason, a láb saját jelét visszaolvasva mérve: SBUS 647 / 647 keret hibátlan; PPM 8 csatorna µs-ra pontos (előtte +-40 µs ugrálás,
  és az utolsó csatorna hiányzott). Valódi vevővel / másik rádióval még nincs kipróbálva.
- Próba vevővel: 1. kösd be a fentiek szerint; 2. System › Input device › Input type = *SBUS input* (vagy PPM); 3. a naplóban
  `input: SBUS In, ... frames, 0 bad`; 4. a csatornák -100…+100 % között mozognak; 5. a vevő failsafe-je a csatornákat failsafe-be teszi.

### USB
- **„High speed” USB-C** = USB host a vezérlőnek (gamepad, Xbox 360/One, PS3/4/5, EdgeTX-rádió, T8L HID vagy CRSF-CDC).
  USB-C (apa) → USB-A (anya) OTG-adapterrel. A USB-hubokat az ESP-IDF kezeli, de hubbal nem próbáltam.
- **„Full speed” USB-C** = USB-Serial/JTAG: feltöltés, soros napló, táp.
- A lapon a két port VBUS-a közös 5 V-os sín: a vezérlő akkor kap tápot, ha a lap a másik USB-C-ről vagy
  a JP1 5 V-járól van táplálva. (Csak lítium-akkuról a host port 5 V-ja nem biztos.)

### USB port: vezérlő vagy PC (S3: System › Input device › USB port)

A P4-en két USB-C van, ezért ott nincs ilyen menüpont: a „High speed” port a vezérlőé (vagy a joystick kimeneté), a „Full speed” a PC-é.

| Beállítás | S3: az egyetlen USB-C |
|---|---|
| **Input** (alap) | USB host: gamepad, EdgeTX-rádió, CRSF-CDC; a PC ilyenkor nem látja a lapot (nincs COM port) |
| **PC** | napló és feltöltés (USB-Serial/JTAG) |
| Output type = *USB joystick* | joystick és mellette soros port (napló, feltöltés); PID 0x0008 |

- A váltás ment és újraindul. A joystick kimenet mindig elviszi a portot; a sor felirata mutatja, ki használja éppen.
- **Az S3 visszaszerzése a PC-nek** *Input* módból: a menüben *PC*; vagy *System › Device › Safe*; vagy a bekapcsolás
  (RESET) **után** azonnal megnyomott és 2 mp-ig nyomva tartott BOOT gomb. Ha a BOOT már a RESET
  alatt nyomva van, a chip letöltő módba lép: ilyenkor is lehet feltölteni.
- Az S3-on a napló az UART0-n is megy (F1 csatlakozó: IO43 TX, IO44 RX, 115200).

**Próbalépések az S3-hoz (vason még nincs kimérve, ad-e a USB-C hostként tápot):**

| # | Lépés | Jó, ha | Ha nem |
|---|---|---|---|
| 1 | USB port = *Input*, a lapot az F1 VIN-ről (5 V) vagy akkuról tápláld, a USB-C-be semmi | elindul, a felirat *Gamepad, radio, CRSF* | tápellátás |
| 2 | OTG-adapter a USB-C-be, a VBUS mérése multiméterrel, vezérlő nélkül | 4,75–5,25 V | a lap nem ad tápot: tápos OTG-adapter vagy hub kell |
| 3 | Gamepad az adapterbe | a gamepad LED-je ég, *System › Input info* számlálói nőnek | 2. lépés, más adapter |
| 4 | Botok mozgatása | a Channels oldal követi | *USB options › Raw HID* |

### USB joystick kimenet (PC-s szimulátorokhoz)

**System › Output › Output type = USB joystick** (újraindul). Ekkor a „High speed” USB-C nem host, hanem
HID-eszköz: a PC-n **„AnyTx Joystick”** játékvezérlőként jelenik meg (Windows: *Játékvezérlők* / `joy.cpl`,
Linux: `/dev/input/js*`, macOS: HID gamepad), illesztőprogram nélkül. A webes szerkesztőben: Device › Output.

| HID | Csatorna |
|---|---|
| X, Y, Z, Rx, Ry, Rz, Slider, Dial (16 bit, ±32767) | CH1–CH8 (a keverés, trim, görbe, failsafe után, ahogy az ELRS-re menne) |
| gomb 1–8 | CH9–CH16 +50% fölött |
| gomb 9–16 | CH9–CH16 −50% alatt (egy 3 állású kapcsoló így két gomb) |

- Bemenet ebben a módban: Panel I/O, ADS1115, az RP2040 I/O-bővítő, SBUS/PPM in, virtuális gombok
  és tengelyek – **USB-s vezérlő nem**, mert a port most a PC-hez megy.
- A fejlécben „NO PC (USB)”, amíg a PC fel nem ismerte; utána „READY”. Az Output képernyőn: *PC connected*.
- A motor 2 kHz-en számol, a report változáskor azonnal megy (legfeljebb ~1 kHz), a HS végpont 125 µs-onként
  kérdezhető le: a késleltetés ~1–2 ms a PC felé.
- USB azonosító: VID 0x1209 / PID 0x0007 (pid.codes teszt-azonosító, saját használatra).
- A „Full speed” USB-C (napló, feltöltés) ettől független, továbbra is működik.
- Vissza: Output type = CRSF vagy PPM (újraindul, a USB host újra elindul). Modellenként is választható (lásd *Bemeneti eszközök és modellek*).

## Tárolás: SD-kártya vagy belső flash

- **Van SD-kártya** (FAT32): a beállítások, a bemeneti eszközök és a modellek a kártyán vannak:
  `/anytx/settings.bin`, `/anytx/r/RRRR/radio.bin` és `/anytx/r/RRRR/MMMM.bin` (bemeneti eszközönként egy mappa).
  Számítógépen menthetők, másolhatók. Első induláskor, ha a kártyán még nincs AnyTx-adat, de a belső flash-en van,
  egyszer átmásolja őket (a belső példány tartalék marad).
- **Nincs kártya**: a belső flash LittleFS-partíciója (`default_16MB.csv`, „spiffs” címke).
- A hangok: az **EdgeTX hangcsomag** pontosan a zip szerkezetében (`SOUNDS/en/SYSTEM/…`, `SOUNDS/en/…`), lásd lent.
  Ha nincs `SOUNDS` mappa, a régi számozott fájlok működnek tovább a `/sounds` mappából (vagy a gyökérből): `0114_hello.wav`, `114.mp3` stb.

### Hangok: EdgeTX hangcsomag

Az `edgetx-sdcard-sounds-en-*.zip` tartalmát változtatás nélkül az SD-kártya gyökerébe kell másolni
(→ `/SOUNDS/en/SYSTEM/0000.wav …`, `/SOUNDS/en/armed.wav …`). Induláskor a firmware felismeri (ha nincs `en`,
az első nyelvet, amelyben van `SYSTEM`), és mind az 568 fájlhoz sávszámot rendel (`src/audio/edgetx_en.h`,
generálva: `tools/gen_edgetx_sounds.py` a csomag `voices/en-US.csv` leírásából). A 16 kHz-es mono WAV-okat a lejátszó
44,1 kHz-re alakítja (mind az 568 fájlt dekódolva ellenőriztem).

| Esemény / funkció | Hangfájl | Sáv |
|---|---|---|
| Startup | SYSTEM/hello.wav – "Welcome to EdgeTX" | 114 |
| Link up | első kapcsolódás: SYSTEM/telemco.wav – "telemetry connected"; utána SYSTEM/telemok.wav – "telemetry recovered" | 115 |
| Link lost | SYSTEM/telemko.wav – "telemetry lost" | 116 |
| Throttle warning | SYSTEM/thralert.wav | 117 |
| Signal low / critical | SYSTEM/rssi_org.wav / rssi_red.wav – "RF signal low / critical" | 118 / 119 |
| Trim max / min / centre | SYSTEM/maxtrim / mintrim / midtrim.wav | 120 / 121 / 122 |
| Inactivity | SYSTEM/inactiv.wav – "inactivity alarm" | 123 |
| Perc-bemondás | szám: SYSTEM/0000–0099.wav (sáv = 1 + szám), utána SYSTEM/minute0.wav "minute" / minute1.wav "minutes" | 1–100, 111/112 |
| Timer over | Timer 1/2/3: SYSTEM/timovr1/2/3.wav – "timer N elapsed"; Timer 4: warnng.wav – "warning" (a csomagban 3 timer van) | 113 |
| SF „Reset timer" (Timer 1–3) | timrs1/2/3.wav – "timer N reset" | 1412–1414 |
| Akku: alacsony / kritikus | SYSTEM/lowbatt.wav – "transmitter battery low" / clobat.wav – "critical low battery" | 1190 / 1370 |

- A többi hang (zászlók, repülési módok, autó, videó …) sávszáma 1000 + a CSV „String ID"-je; a hangválasztó a
  csomag mondatait mutatja („gear up", „armed") és ezekre is keres. Elöl a saját fájlok, aztán a mondatok, végül a számok.
- Saját hang: tedd a `/SOUNDS/en` mappába (wav vagy mp3); a nevéből számolt, újraindítás után is ugyanolyan
  2000–2999 közötti számot kap.
- Ha egy eseménynél az alapértelmezett hangot sajátra cseréled, azt játssza (a timerek/link fenti finomítása csak
  az alapértékre vonatkozik).
- A régi beállítások változtatás nélkül jók: az eddigi alapértékek (111–123, 1–100) a csomag megfelelő fájljaira mutatnak.
  Az akku-hangok korábban „Off"-ra mentett értéke egyszer az új alapértékre vált.
- Webes szerkesztő: a hangmezőkbe számot vagy mondatot lehet írni (ajánlólista a csomag 568 mondatával), alatta a hang szövege.
- Az aktuális tárhely a System › Device › Storage sorban látszik.
- *System › Device › Free memory*: a szabad belső RAM és PSRAM, zárójelben az indulás óta mért legkisebb érték. Sárga, ha a belső
  RAM mélypontja 48 KB alatt járt.
- A kezelőfelület saját beállításai (fényerő, téma, akku, Wi-Fi) NVS-ben vannak, mint eddig.
- A kezdőképernyő elrendezése a tárolón, modellenként: `/anytx/home.bin` és `/anytx/home/*.bin` (kártya nélkül `/littlefs/...`).

## Fordítás és feltöltés

PlatformIO (pioarduino 55.03.39 = Arduino core 3.3.9, ESP-IDF 5.5):

```
pio run -e jc4880p443_r3 -t upload     # ESP32-P4 rev 3.x (újabb gyártás)  <- alapértelmezett
pio run -e jc4880p443 -t upload        # ESP32-P4 rev 1.x (a 2025-ös lapok)
pio run -e jc3248w535 -t upload        # ESP32-S3, JC3248W535 (készül, lásd fent)
pio device monitor
```

A chip revízióját a soros napló első sorai mutatják (`chip rev …`), vagy `esptool.py chip_id`.
Rossz változatnál a bootloader „chip revision” hibával megáll – ilyenkor a másik környezettel kell feltölteni.
Feltöltéshez a **Full speed** USB-C-t használd. Ha a lap nem lép letöltő módba: BOOT gomb nyomva + RESET.

A soros monitoron ezeknek kell megjelenniük:
`AnyTx (ESP32-P4, JC4880P443) starting`, `SD: … MB card`, `engine fs: …`, `display: ST7701 480x800 MIPI-DSI ready`,
`touch: GT911 …`, `audio: ES8311 ready`, `usb: host started on the high-speed USB-C port`.

## A menü (480×800, álló)

Alul négy fül:
- **Home** – testreszabható, lapozható oldalak (legfeljebb 6), oldalanként legfeljebb 8 widget egymás alatt.
  Alapból egy oldal: a két bot (trimekkel), az időzítő, a teljes link-statisztika és CH5–CH12.
  Több oldalnál vízszintes húzással (vagy az alsó pöttyökre koppintva) lehet lapozni. Lásd lent: *Kezdőképernyő*.
- **Channels** – a 16 **kimenet** (EdgeTX Outputs): érték, sáv, név, és hány keverősor hajtja. Koppintásra a
  kimenet-szerkesztő: *Mixes* (a csatorna keverősorai), név, irány, alsó / felső határ, subtrim, kimeneti görbe,
  failsafe (és a pillanatnyi érték rögzítése), *Reset*.
- **Model** – ami a modellel együtt mentődik:
  - *Active model*: **Models** (a betöltött bemeneti eszköz modelljei: mentés, új, betöltés, átnevezés, törlés), Setup wizard,
    Model settings (kimenet, Model ID);
  - *Mixing*: **Inputs**, **Mixes**, **Curves**, **Global variables**, **Trims**;
  - *Switches and functions*: Logic switches, Special functions, Timers;
  - *Telemetry and screen*: Telemetry, Find model, Home screen.
- **System** – ami a készüléké, illetve a bemeneti eszközé:
  - *Radio link*: ELRS Setup (élő paraméterfa a modulból), Output setup, Wireless;
  - *Input device*: **Input devices** (választás / betöltés, új, átnevezés, USB-kötés, törlés), **Controls** (betanító varázsló), Calibration, a panelgombok / potok be-ki kapcsolója,
    Panel I/O, Input type, USB options;
  - *Sound and alerts*: **Sound setup** (hang, hangerő, Events, Triggers, Beeps), Safety;
  - *Display and power*: Display, Battery;
  - *System*: Flight log, Input info, Device (tárhely, újraindítás, safe mode, gyári visszaállítás).
- Az állapotsoron a futó modell neve látszik (vagy „not saved”, ha még nincs a könyvtárban).
- A Sound setup a System fülre került, mert a hangbeállítás a készüléké, nem profilonkénti. A System fülön
  korábban külön is ott volt a hang kapcsolója és hangereje, ez a duplikáció megszűnt. A Beeps sorai saját
  oldalra kerültek, az akku-riasztások hangjai pedig az Events lista végére.

### Bluetooth-os játékvezérlő

A lapnak nincs saját Bluetooth-kimenete: erre az **ELRS-modul „BLE Joystick” módját** használd (az ESP32-alapú
TX-modulokon, az ELRS Lua menüjéből / System › ELRS Setup-ból indítható). AnyTx ilyenkor is CRSF-et küld a modulnak,
a modul pedig Bluetooth-gamepadként adja tovább a csatornákat – rádiójelet közben nem sugároz.
A C6 rádióját így csak a Wi-Fi (webes szerkesztő) használja.

### Csipogás (hanggenerátor) és trim-középállás

A panel a hangszórón csipogni is tud, külön csipogó és hangfájl nélkül. A hangot a firmware állítja elő
(`src/audio/tone.h`), és a bemondások fölé keveri, így nem szakítja meg őket.

- **Trim-csipogás:** minden lépésnél egy rövid hang, amelynek a magassága a trim helyzetét követi (600–1600 Hz).
  Középen két rövid magas hang szól, a végeken hosszabb magas (felső) vagy mély (alsó) hang. A csatornánkénti
  „trim hang ki” beállítást ez is tiszteletben tartja. Ha egyszerre sok trim változik (profilbetöltés), nem csipog.
- **Visszaszámlálás:** a lefelé számoló időzítő a lejárta előtti utolsó 5 / 10 / 20 / 30 másodpercben
  másodpercenként csipog; az utolsó 3 másodpercben magasabban.
- **Tartalék riasztás:** ha egy hangfájl hiányzik, vagy nincs SD-kártya, egy kéthangú riasztás szól helyette. Így
  az akku- és kapcsolatriasztás hangcsomag nélkül is hallatszik.
- Beállítás: **System › Sound setup › Beeps**:
    - főkapcsoló;
    - csipogás hangereje a fő hangerőhöz képest, próbagombbal;
    - trim-csipogás;
    - visszaszámlálás;
    - hiányzó fájl.

  Ezek a panel saját beállításai, a panelmentés (`u.beep`, `u.beepfb`) is viszi őket.

**Trim-középállás:** nyomva tartott trimgombnál (fizikai, virtuális vagy panelgomb) a trim a közepén megáll. Ez
akkor is így van, ha a lépésköz átugorná a nullát. A trim **0,8 másodperc** múlva, ha a gomb még mindig nyomva
van, lassan (100 ms-os lépésekkel) megy tovább. Egy új gombnyomás azonnal továbbviszi.

### Háromrétegű modell (EdgeTX-stílus): Inputs → Mixes → Outputs

A keverés az EdgeTX-ét követi, a számolás is ugyanaz (−1024…+1024 belső egységben, `shared/model_def.h`, ezt a motor,
a kijelző és a webes szerkesztő előnézete is használja). Repülési módok nincsenek, globális változók vannak.

**1. Inputs (Model › Mixing › Inputs)** – I1–I16, mindegyiknek neve és több sora lehet (összesen 64 sor).
- A bemenet értéke az **első olyan sor**, amelynek a kapcsolója be van kapcsolva (vagy nincs kapcsolója). Így lesz
  például dual rate: felül egy 70 %-os sor egy kapcsolóra, alatta a 100 %-os sor kapcsoló nélkül.
- Soronként: **forrás** (betanított bot / pot / gomb, virtuális tengely és gomb, panelpot és -gomb, MAX, trim, GV,
  logikai kapcsoló), **súly** és **eltolás** (±100 % vagy ±GVn), **görbe** (Expo / Diff / Function / Curve CVn vagy
  tükrözött !CVn), **kapcsoló** (tagadható), **trim** (ki vagy T1–T8).
- Sorrend: forrás → görbe → súly → eltolás, a végén a trim.

**2. Mixes (Model › Mixing › Mixes)** – legfeljebb 64 sor, csatornánként sorrendben futnak.
- Forrás: bemenet (I1–I16), bármely betanított vagy virtuális vezérlő, MAX, trim, GV, csatorna (az előző ciklus
  értéke), logikai kapcsoló.
- **Súly és eltolás ±500 %** (vagy ±GVn), görbe, kapcsoló (tagadható), **Add / Multiply / Replace**, *Include trim*,
  kapcsoló-forrásnál *Toggle* (minden nyomásra vált), **delay up/down** és **slow up/down** (0,1 s egységben).
- Kapcsoló-forrás (gomb, logikai kapcsoló) értéke −100 / +100 %.
- A csatorna soraiban és a sor szerkesztőjében a fejléc jobb oldalán **élő sáv** mutatja a csatorna pillanatnyi
  kimenetét (%), így szerkesztés közben látszik a hatás.
- Ha a sornak van görbéje, a szerkesztőben **görbe-előnézet** jelenik meg: a görbe kicsiben, rajta egy pont, amely
  élőben a forrás pillanatnyi értékét mutatja (be → ki %). CVn görbénél a kártyára koppintva a görbe szerkesztője nyílik,
  a Vissza onnan ugyanehhez a sorhoz tér.

**3. Outputs (Channels fül)** – a végső 16 csatorna. Sorrend, mint az EdgeTX `applyLimits`-ben:
kimeneti görbe → **subtrim** (±100,0 %, 0,1 %-os lépés) → **min / max** (ez *skáláz*: −100 % adja az alsó határt,
+100 % a felsőt, nem vág) → **irány** → CRSF. Failsafe soronként: tartás vagy érték.

**Curves (Model › Mixing › Curves)** – CV1–CV16, 2–17 pont, egyenletes vagy egyedi x, opcionálisan sima (Hermite).
A szerkesztőben a pontok húzhatók (közben a lap nem görög); a grafikon keskenyebb a képernyőnél, mellette ujjal görgethető a lap; pontszám-váltáskor a görbe újramintavételeződik.

**Global variables (Model › Mixing › Global variables)** – GV1–GV9: név, érték, min / max, 0 vagy 1 tizedes.
- Súlyként / eltolásként ±GVn (egy tizedesnél kerekítve %-ban), keverősor- és logikai-kapcsoló-forrásként a saját értéke.
- Speciális funkció: **Adjust GV** – értékre állít, egy forrást követ, vagy minden aktiváláskor léptet.

**Trims (Model › Mixing › Trims)** – T1–T8 értéke és a lépés a modellé. A trimgombokat a bemeneti eszköz adja (a betanításkor
vagy a Trims oldalon), így a bemeneti eszköz minden modellje ugyanazokat a gombokat használja. A kezdőképernyő
trim-kijelzője a T1–T4-et mindig, a T5–T8-at csak akkor mutatja, ha gombjuk van, a vezérlő nevével.

### Bemeneti eszközök (System › Input device › Input devices) és modellek (Model › Models)

A könyvtár az SD-kártyán van (`/r/RRRR/radio.bin` és `/r/RRRR/MMMM.bin`), gyakorlatilag korlátlan számú bejegyzéssel.
- **Bemeneti eszköz (Input device)**: a betanított vezérlők (név, fajta, trim), a kalibráció, a trimgombok és a panelgombok
  be-ki kapcsolója. Lehet **USB-eszközhöz kötve** (VID:PID), **beépített** (a panel saját gombjai és potjai,
  külső bemenet nélkül), vagy **kézi** (a futó bemeneti eszköz másolata).
- **Modell**: minden egyéb (inputs, mixes, outputs, curves, GV-k, trimek, logikai kapcsolók, funkciók, időzítők,
  telemetria-riasztások, Model ID, kimenet), és a saját kezdőképernyője.
- A két képernyő külön van: a **System › Input device › Input devices** a bemeneti eszközöket kezeli (melyik legyen
  betöltve, új, átnevezés, USB-kötés, törlés), a **Model › Models** pedig mindig a betöltött bemeneti eszköz modelljeit
  (mentés, új üres vagy másolt modell, betöltés, átnevezés, törlés). Ha közben másik eszköz töltődik be (például
  USB-bedugásra), a Models képernyő azonnal annak a modelljeit mutatja.
- Egy modell oldalán (koppintás a sorára): *Load*, *Rename*, **Picture** (a modell képe az SD-ről) és *Delete*.
  A modell képe a Models listában a neve előtt kicsiben is látszik.
- Üres könyvtárnál induláskor létrejön a **BUILT-IN** bemeneti eszköz egy *MODEL 1*-gyel.
- Egy kötött USB-vezérlő bedugásakor betöltődik a bemeneti eszköze, a legutóbb használt modelljével. Ha a vezérlőhöz nincs
  kötött bemeneti eszköz, a futó marad.
- A modell kimenete (*Model settings › Output*: Device default / CRSF / PPM / USB joystick) eltérhet a futótól:
  ilyenkor a betöltés elment és újraindít; azonos kimenetnél nincs újraindítás.
- Mentés: *Save* a Models oldalon, vagy a webes szerkesztő *Also save into the active input device and model* kapcsolója.

**Webes szerkesztő (AnyTxCompanion).** *Input devices & models*: a könyvtár (betöltés, szerkesztés, másolás, átnevezés,
törlés, új bemeneti eszköz USB-kötéssel, letöltés, teljes mentés és visszaállítás – a modellek kezdőképernyőjével). A *Model*
csoport lapjai: Inputs, Mixes, Outputs, Curves (grafikonnal), Global variables, Trims, Logic switches, Functions & timers,
Model settings; az *Input device* csoport: Controls (a betanított vezérlők nevei, fajtája, trimje; a panelgombok kapcsolója)
és Calibration. Egy mentett modell a futó megzavarása nélkül is szerkeszthető (*Edit* a modell sorában). A régi
(1-es verziójú, profilos) mentésfájlok nem tölthetők vissza.
- Companion-protokoll (2-es verzió): bemeneti-eszköz-kulcsok `pio tbtn ctl.N cal.N`; modell-kulcsok `mid tso pout trim in.N.name
  ex.N mx.N out.N out.N.name cv.N cv.N.name gv.N gv.N.name sf.N ta.N ls.N tm.N`; könyvtár-parancsok `RLIST MLIST RGET MGET
  RBEGIN/RSET/REND MBEGIN/MSET/MEND RLOAD MLOAD RDEL MDEL RREN MREN`, kezdőképernyő `HGET/HBEGIN/HDATA/HEND/HDEL rrrr mmmm`.

### Betanító varázsló (System › Input device › Controls)

Minden botot, potot, gombot és trimgombot egyszer kell betanítani: *Teach a control* → mozgasd meg (a tengelyt
végig, a gombot nyomd meg) → név → van-e trimje (ha igen, a fel- és lefelé gombot is meg kell nyomni) → következő.
A panel saját potjai és gombjai is felismerhetők. Ezek után minden forráslistában a nevük látszik (pl. „Aileron
(Axis 1)”). A *Make inputs* a betanított botokból bemeneteket és keverősorokat készít.

A **Setup wizard** is ebben a szerkezetben dolgozik: bemeneteket (a trimekkel), keverősorokat és kimeneteket hoz
létre, a motorgörbét CV1-be teszi kimeneti görbeként.

### Telemetria (Model › Telemetry)

Az ELRS-modul a vevő és a repülésvezérlő (Betaflight/INAV/ArduPilot) CRSF-telemetriáját is továbbadja, és az AnyTx
ezeket feldolgozza:

| Keret | Szenzorok |
|---|---|
| 0x08 Battery | akkufeszültség, áram, fogyasztás (mAh), töltöttség % |
| 0x02 GPS | pozíció, sebesség, irány, GPS-magasság, műholdak |
| 0x09 Baro / 0x07 Vario | barometrikus magasság, emelkedés (m/s) |
| 0x1E Attitude | pitch, roll, yaw |
| 0x0A Airspeed | légsebesség |
| 0x21 Flight mode | repülési mód szövege (pl. ACRO, ANGLE, !FS!) |
| 0x14 Link statistics | LQ, RSSI, SNR |

- **A Telemetry oldal** csak a már látott szenzorokat sorolja fel, élő értékkel. Ha egy szenzor 3 s-ig nem
  frissül, halványan „--” jelenik meg (a vevő elhallgatott vagy a modell ki van kapcsolva).
- **Riasztások**: profilonként 4 darab. Egy riasztásnak van szenzora (csak szám), feltétele (*Falls below* /
  *Rises above*), küszöbe (a szenzor egységében) és hangja (alapból riasztó csipogás, vagy egy SD-s hangsáv). A
  riasztás akkor szólal meg, ha a feltétel 1 s-ig fennáll, majd 15 s-onként ismétlődik, amíg fennáll. Elavult
  adatra nem riaszt. Az új riasztás alap-küszöbe a szenzortól függ (akku 10,5 V, töltöttség 20 %, LQ 50 %, RSSI
  −100 dBm, műholdak 6 stb.).
- **Telemetry widget** a kezdőképernyőn (Home screen › Add widget › Telemetry), 1 egység magas, és 1–3 értéket
  mutat egy sorban. A widget sorában a ✎ gomb a beállító nézetet nyitja: *First / Second / Third value*, mindegyik
  bármelyik szenzor vagy *None*.
  - Egy érték esetén balra a név, jobbra nagy számmal az érték.
  - Két vagy három érték egymás mellé kerül, mindegyik fölött a nevével, vékony elválasztóval. A GPS-pozíció
    keskeny oszlopban két sorba törik.
  - Friss adat nélkül „--” látszik.
  - A régebbi elrendezés-fájlokban csak az első érték van meg, a másik kettő üres.
- Webes szerkesztő: a *Functions & timers* lap alján, a *Telemetry alarms* részben. Companion-kulcs:
  `ta.N=szenzor,felett(0/1),küszöb,hangsáv`. A küszöb a szenzor tizedeseivel egész szám, például 105 = 10,5 V.
- A belső link-protokoll verziója 13 (12: logikai kapcsolók, 13: keverősorok és Say value). A motor és a kijelző ugyanabban a firmware-ben van, ezért ez csak a
  fejlesztésnél számít.

### Logikai kapcsolók (Model › Switches and functions › Logic switches)

16 feltétel (L1–L16), amelyek kapcsolóként használhatók: bemenet- és keverősor kapcsolójaként vagy forrásaként,
speciális funkció és hang triggereként, és a repülési napló indítójaként is.

| Függvény | Jelentés |
|---|---|
| a > x, a < x | analóg forrás egy értékhez képest |
| \|a\| > x, \|a\| < x | ugyanez abszolút értékkel |
| a > b, a < b | két analóg forrás egymáshoz képest |
| a AND b, a OR b, a XOR b | két kapcsoló-forrás, mindkettő tagadható |
| Sticky | az *a* bekapcsolja, a *b* kikapcsolja; a kikapcsoló az erősebb |
| Timer | *x* ideig be, *x2* ideig ki, ismétlődve, amíg az ÉS-feltétel áll |

- **Analóg forrás:** bemenet (I1–I16), bot / tengely, csatornakimenet, virtuális tengely, panelpot, trim (%),
  globális változó (a saját értéke), telemetria-szenzor (a szenzor egységében, pl. 10,5 V), időzítő (másodperc).
- **Kapcsoló-forrás:** bemeneti gomb, virtuális gomb, panelgomb, másik logikai kapcsoló.
- **ÉS-feltétel:** minden kapcsolóhoz adható egy további feltétel (tagadható).
- **Delay:** ennyi ideig kell fennállnia a feltételnek a bekapcsoláshoz; kikapcsolni azonnal kapcsol.
- **Duration:** a bekapcsolás után csak ennyi ideig marad be (impulzus). Újra csak akkor jön, ha a feltétel
  előbb megszűnik.
- A kiértékelés a motorban fut, ciklusonként egyszer, a keverés előtt. Egy kapcsoló a kisebb sorszámúakat frissen,
  a nagyobbakat az előző ciklusból látja.
- A listában zöld pötty jelzi a bekapcsolt állapotot, a szerkesztőben „Now: ON / off”.
- Webes szerkesztő: *Logic switches* lap (`ls.N` kulcs).

### Telemetria felolvasása (speciális funkció: Say value)

- A kiválasztott szenzor értékét az EdgeTX hangcsomag szám- és mértékegység-fájljaiból mondja be, pl.
  „eleven point eight volts” vagy „one thousand two hundred thirty-four milliamp-hours”.
- **Repeat every:** amíg a trigger áll, ennyi másodpercenként ismétli (0 = csak egyszer, az élre).
- Friss adat nélkül „telemetry lost” szól.
- A hangsor egymás után játszódik le (a sor 12 elem hosszú).

### Repülési napló (System › Flight log)

- **Record:** *Off*, *While telemetry* (amíg a vevő vagy az FC adatot küld) vagy *While a logic switch* (pl.
  élesítéskor).
- **Interval:** 0,2 / 0,5 / 1 / 2 / 5 s.
- **Fájl:** `anytx/logs/<modell>-001.csv`, minden rögzítés új sorszámot kap.
- **Oszlopok:** idő, GPS-pozíció, sebesség, irány, műholdak, akku (V, A, mAh, %), magasság, emelkedés, pitch / roll
  / yaw, légsebesség, LQ / RSSI / SNR, repülési mód, mind a 16 csatorna (%).
- Rövid, 5 s-nál rövidebb kimaradás nem bontja két fájlra a naplót.

### Find model (Model › Telemetry and screen › Find model) és a Model position widget

- **Utolsó pozíció:** az utolsó érvényes GPS-pozíciót (műholdakkal, nem 0,0) a kijelző folyamatosan tárolja. Akkor
  is megvan, ha a widget nincs kint.
- **Mentés:** az `anytx/lastpos.txt` fájlba kerül, ha 10 s-nál régebben mentett és változott, és azonnal, amikor a
  jel elvész. Így újraindítás után is megmarad.
- **Az oldal tartalma:** koordináták, kor („Live”, „35 s ago”, „Before the last restart”), GPS-magasság,
  műholdak, sebesség.
- **QR-kód:** `https://maps.google.com/?q=<lat>,<lon>` linket tartalmaz. A telefon kamerájával beolvasva térképen
  nyílik meg a pozíció.
- **Model position widget:** 2 egység, balra a koordináták és a kor, jobbra a QR-kód. Koppintásra a Find model
  oldalt nyitja.

### Beállító varázsló (Model › Setup wizard)

Az első lépésben kell kiválasztani a járművet:

- **Aircraft**: quad, repülő, V-tail, nurirepülő (elevon), kétmotoros, differenciális tolóerővel (ahogy eddig).
- **Car / truck**:
  - *Car / truck*: kormányszervó és egy szabályzó (ESC);
  - *Tank / skid steer*: két motor, a kormányzás a két oldal sebességkülönbségéből jön.

  Vezetési stílusok: *All-round / basher*, *On-road*, *Drift*, *Crawler / scale*, *Beginner / kids*.
- **Boat**:
  - *rudder + motor*;
  - *twin motor*: kormánylapát és két motor, a kormány a motorokat is differenciálisan vezérli;
  - *Sailboat*: kormánylapát és vitorlacsörlő.

  Stílusok: *Fast / racing*, *Scale / cruising*, *Beginner / kids*.

A stílus csak előre kitölti az értékeket; mindegyik átírható a következő lépésekben:

| Stílus | Kormány-expo | Kormánykitérés | Gáz-expo | Előre | Fék / hátra |
|---|---|---|---|---|---|
| All-round / basher | 20% | 100% | 15% | 100% | 100% |
| On-road / touring | 30% | 90% | 10% | 100% | 60% |
| Drift | 10% | 100% | 30% | 100% | 50% |
| Crawler / scale | 0% | 100% | 45% | 100% | 100% |
| Beginner / kids (autó) | 25% | 80% | 20% | 40% | 30% |
| Fast / racing (hajó) | 30% | 90% | 20% | 100% | 50% |
| Scale / cruising (hajó) | 15% | 100% | 30% | 100% | 100% |
| Beginner / kids (hajó) | 25% | 80% | 20% | 40% | 40% |

A **Motor and ESC** lépés beállítja a gázcsatorna görbéjét (5 pont):

- **ESC type**:
  - *Neutral in the middle*: előre / fék / hátra, autós és a legtöbb hajós szabályzó;
  - *Neutral at the bottom*: csak előre, repülős típusú szabályzó, gyors hajókban gyakori.
- **Throttle control**:
  - *Springs to centre*: pisztolymarkolat vagy rugós bot. Alul-semleges szabályzónál ilyenkor csak a kar felső fele hajt.
  - *Stays where left*: rugó nélküli gázkar.
- **Forward limit**: végsebesség.
- **Brake / reverse**: fék és hátramenet aránya.
- **Throttle expo**: finomabb lassú haladás.

A kormány expóját és kitérését a *Feel and safety* lépés állítja. Itt van a failsafe is: a motor semlegesbe
áll, a kormány középre.

A csatornasorrend alapból CH1 kormány, CH2 gáz; ez megfordítható. A kapcsoló-csatornák a fő csatornák után
következnek (autónál CH3-tól). A lépés javaslatokat is ad: világítás, 2 sebességes váltó, difizár, csörlő,
drift-gyro erősség, szivattyú, kürt.

**Induláskori gázellenőrzés:** a varázsló a gázcsatornára állítja (System › … › Throttle channel). A „nyugalmi
állás” mostantól a gázcsatorna failsafe-értéke, ha van ilyen; különben a csatorna alja, mint eddig.
- Autónál vagy hajónál, ahol a semleges középen van, a kimenet addig nem indul, amíg a gáz nincs középen. Addig a csatorna
  a **semlegesen** marad, és nem a minimumon, ami teljes féket vagy tolatást jelentene.
- Repülőnél (failsafe −100%) minden a régi.

Az ellenőrzés globális beállítás: ha váltogatod a profilokat, a gázcsatorna a legutóbb futtatott varázslóé.

### Kezdőképernyő és virtuális gombok

Szerkesztő: **Model › Home screen** (vagy hosszan nyomva a Home egy üres részén).

**Szabványos widget-méret.** Egy oldal pontosan **7 egység** magas: hét 1 egységes widget görgetés nélkül
kitölti (lapozó pöttyökkel együtt is). Minden widget egész számú egység magas (1 egység = 86 px, köztük 6 px):

| Méret | Widgetek |
|---|---|
| 1 egység | Timer (slim), All timers, Link summary, Channels 1–8 / 5–12 / 9–16, Model info, Telemetry, Virtual axis, Trims (legfeljebb 4 trim), Virtual buttons (egy sor, 1–4 gomb), üres gomb-widget |
| 2 egység | Model position (GPS + QR), Gimbals, Timer, Timer (huge), Link stats, Channels (all 16), Model image, Trims (5–8 trim), Virtual buttons (két sor, 5–8 gomb), Big virtual buttons (soronként) |
| 4 egység | Big virtual buttons, 3–4 gomb (2 × 2) |

- Az alapoldal (Gimbals 2 + Timer 2 + Link stats 2 + Channels 5–12 1) pont 7 egység.
- A szerkesztőben az oldal fejléce mutatja a foglaltságot (pl. *Widgets – 6 / 7 units*), a widgetek sorai pedig
  a saját méretüket. 7 egység fölött a fejléc „scrolls”-t ír, és az oldal görgethető marad.
- A csatorna-widgetek 4 oszlopba rendezik a csatornákat (név és érték, alatta a sáv). A Model image képdoboza
  2 egységes lett (211 × 162 px).

**Modellenként mentődik.** Minden modellnek lehet saját kezdőképernyője: oldalak, widgetek,
a virtuális gombok és tengelyek beállítása, a csúszkák állása.
- Amíg egy modellnek nincs sajátja, az **alapelrendezést** használja. Az első szerkesztéskor saját elrendezést kap,
  és onnantól a modell betöltésekor az töltődik be. (A csúszkák / kapcsolók mozgatása ehhez nem elég, az állás oda
  mentődik, ahonnan az elrendezés jött.)
- *Save as default*: a mostani elrendezés lesz az alap. *Use default layout*: a modell saját elrendezése törlődik,
  és az alapot kapja.
- *Models › Save as new*: az új modell a mostani elrendezést kapja. Modell törlésekor az elrendezése is törlődik.
- Mentett modell nélkül minden az alapelrendezésbe megy.
- Fájlok: `/anytx/home.bin` (alap) és `/anytx/home/RRRRMMMM.bin` (modellenként, a bemeneti eszköz és a modell számával).
- **Oldalak**: új oldal, oldalanként a widgetek sorrendje (fel / le), törlés, új widget, az oldal törlése.
- **Widgetek**: Gimbals (két bot + trimek + a 4 csatorna értéke; ✎: tengelyenként a csatorna, fordítva, a trim),
  **Stick + channels** (egy bot a két trimjével, mellette 4 választott csatorna sávja; ✎: a bot csatornái fordíthatóan, a trimjei,
  a 4 sáv csatornája), **Classic S3 home** (a régi S3-as kezdőképernyő, 5 egység), Trims only (CH1–4 és minden csatorna, amelynek trim-gombja van),
  Timer (ív, választható), Timer (compact) – egy vékony sor, Timer (large) – nagyon nagy számok, messziről is olvasható,
  All timers, Link stats (9 érték), Link summary (LQ, RSSI, SNR, TX power),
  Channels 1-8 / 5-12 / 9-16 / All channels, Virtual buttons, Big virtual buttons
  (kétszeres méret, 2 oszlop, nagy felirat), Virtual axis 1–8, Model info.
- **Virtuális gombok (Virt 1–16)**: a „Virtual buttons” és a „Big virtual buttons” widgetnek saját darabszáma van
  (2 / 4 / 6 / 8, a page-szerkesztőben a widget ✎ gombjával). A számozás widgetről widgetre **folytatódik**
  (oldalak sorrendjében, fentről lefelé): pl. 4 nagy (Virt 1–4), alatta 8 kicsi (Virt 5–12).
  A *First button* beállítással egy widget rögzített Virt-től is indulhat (pl. ugyanaz a készlet egy másik oldalon is),
  utána onnan folytatódik a számozás. Összesen 16 gomb van; ami nem fér el, az elmarad (a szerkesztő kiírja).
  Gombonként név (max. 9 karakter) és mód: *Momentary* (amíg nyomod) vagy *Latching* (koppintásra be, újabb koppintásra ki).
  A régi beállítás (közös darabszám) átjön: a meglévő gomb-widgetek a Virt 1-től indulnak, mint eddig.
- Felhasználás a motorban **Virt 1–16** néven:
  - forrás vagy kapcsoló egy bemenet- vagy keverősorban (*Virtual buttons*; keverősorban *Toggle*-lel reteszelhető);
  - trim-gomb: Model › Mixing › Trims, vagy a betanító varázslóban (ugyanaz az ismétlés, mint a fizikai gomboknál);
  - Special Functions trigger: Trigger source = *Virtual button* (pressed / released);
  - (a companion-fájlformátum a hang-triggerekben is elfogadja).
- A szerkesztő főnézete csak a kirakott virtuális gombokat és tengelyeket listázza.
- **Virtuális tengelyek (VAxis 1–8)**: mindegyik külön widget (*Virtual axis 1…8*). Fajtájuk a Model › Home screen ›
  Virtual axes alatt állítható, a nevükkel együtt:
  - *Slider* – vízszintes csúszka, a helyén marad (mint egy potméter; az állása újraindítás után is megmarad);
  - *Spring slider* – elengedve középre ugrik;
  - *6-pos switch* – egy sorban 6 gomb, egyszerre egy aktív: -100 / -60 / -20 / +20 / +60 / +100 %.
  Forrásként: bemenet- vagy keverősorban *Virtual axes* › VAxis N (súllyal, görbével, mint egy valódi tengely).
  A csúszka húzása nem lapoz. Ha a kijelző elhallgat, a tengely a helyén marad (a gombokkal ellentétben nem enged el).
- Biztonság: a kijelző 250 ms-onként ismétli az állapotot; ha 1 s-ig nem jön, a motor minden virtuális gombot
  elengedettnek vesz. Lapozás / húzás közben a momentán gomb elenged.
- A trim-gombokkal (fizikai vagy virtuális) állított trimet a motor most visszaküldi a kijelzőnek, így a trim-sávok
  azonnal követik (korábban csak a következő szinkronnál frissültek).
- A link-protokoll verziója 4 lett (`MSG_VIRT` = 16 bites gombmaszk + 8 tengely, `SRC_VIRT`, `SRC_VAXIS`, virtuális trim-kódok `0x40–0x4F`).
  A `home.bin` 3-as verziójú; a régebbi (1-es, 2-es) fájlt automatikusan átveszi.

Felül állapotsor: logó, a futó modell (koppintásra a Models oldal), állapot (READY / FAILSAFE / TX CUT /
THROTTLE HIGH / NO ELRS MODULE / akku), Save gomb, linkminőség vagy akkufeszültség.
Mindhárom téma (Neon square, Midnight, Blue light) megmaradt; a betűk a sűrűbb kijelzőhöz igazítva egy fokkal nagyobbak.

### Képes widget (Model image)

A kép **a modellé**: a **Model › Models › a modell sora › Picture** mezőben kell kiválasztani (ugyanott, ahol a
modell átnevezhető). A **Model image** widget (Model › Home screen › Add widget) mindig a betöltött modell képét mutatja,
mellette a modell nevével (*MODEL*), alatta a bemenettel (a bemeneti eszköz neve és a bemenet fajtája); modellváltáskor
a kép is vált.

1. másold a képeket az SD-kártya **`/anytx/images/`** mappájába (a mappát a firmware indításkor létrehozza);
2. Model › Models › a modell › **Picture** › válaszd ki a fájlt (a lista elején a *No picture* kiveszi a képet).
   A mező mellett kicsiben látszik a kép, a Models listában pedig a modell neve előtt.

A kép neve a modell fájljában van: a modell másolata viszi, a mentés / visszaállítás is (companion-kulcs: `img=`;
a webes szerkesztőben *Model settings › Picture*). Ugyanaz a kép több widgeten is szerepelhet (egyszer töltődik be).

Formátum: PNG (átlátszóság is) vagy **baseline** JPEG (a progresszív JPEG-et hibaüzenettel elutasítja);
legfeljebb 2048×2048 pixel és 8 MB; a fájlnév legfeljebb 47 karakter, ékezet nélkül (a listában csak ilyenek
jelennek meg). A kép az oldalarány megtartásával belesimul a 211×132-es keretbe, ezért a legszebb eredmény
kb. **211×132** (vagy 422×264) méretnél születik. A kitömörített képek a PSRAM-ban vannak (képenként ~110 KB).
Ha a választott fájl hiányzik, a widget kiírja a nevét, és 5 másodpercenként újra keresi. Egy már látszó kép
**cseréje** (ugyanazzal a névvel) a Picture listából újra kiválasztva, vagy újraindítás után látszik.

**Botos widgetek beállítása** (Model › Home screen › oldal › a widget ✎ gombja):
- *Gimbals*: a bal és a jobb bot X és Y tengelye egy-egy választott csatornát mutat (alapból Mode 2: CH4 / CH3, CH1 / CH2),
  mindegyik **fordítható** (csak a kép, a csatorna nem változik), és mindegyikhez választható trim (T1–T8 vagy nincs).
  A két bot között a négy csatorna neve és értéke.
- *Stick + channels*: egy bot (alapból CH1 / CH2, fordítható, a T1 / T2 trimmel), mellette 4 választott csatorna
  (alapból CH5–CH8) névvel, sávval és értékkel. 2 egység magas.
- *Classic S3 home*: a régi, kétchipes S3-as változat kezdőképernyője egy widgetben: két bot a trimekkel, köztük az időzítő-gyűrű,
  LQ / RSSI / SNR, alul CH5–CH8. 5 egység magas (az S3-on pont egy oldal); a botok beállítása a *Gimbals* widgetével azonos.
- A beállítás az elrendezéssel együtt mentődik (modellenként).

### Menüváltási effektek ("glitch scan")

- **Fülváltás**: az új oldal azonnal a helyén van, a régi képet egy neon pásztázó vonal söpri le fentről lefelé
  (fénycsík, színeltolt kísérővonal, "adat-villanások", elcsúszó glitch-szeletek a régi képen), 190 ms.
- **Almenübe be**: függőleges vonal balról jobbra, **kilépés (vissza)**: jobbról balra (170 ms).
- Közben az oldal címe véletlen jelekből "dekódolódik", a fül-jelző rugózva átcsúszik, az új fül ikonja felvillan.
- Gyors marad: a régi kép a kijelző framebufferéből jön (nem rajzolódik újra), és képkockánként csak a vonal által
  átsöpört sáv frissül (a szimulátorban mérve a képernyő ~10%-a képkockánként; átlátszósági réteg nincs).
- **Alapból kikapcsolva**; bekapcsolás: **System › Display › Menu animations** (kikapcsolva azonnali a váltás). Kód: `src/ui/fx.cpp`.
- Bemutató a szimulátorból: `docs/screens/menu_fx.gif` (valós sebesség) és `menu_fx_slow.gif` (4× lassítva);
  újragenerálás: egy üres mappában `ANYTX_FX_FRAMES=1 <repo>/sim/build/p4/ui_sim 1 && python3 <repo>/sim/fx_gif.py`.

## Ami változott az RP2040 + panel változathoz képest

- Nincs RP2040 és nincs panel-UART: a motor a P4-en fut (az eredeti logika szinte szó szerint, `src/engine/`).
- USB host: TinyUSB/PIO-USB helyett az ESP-IDF USB Host Library a P4 nagysebességű OTG portján
  (`src/hw/usb_host_esp.cpp`): HID (saját leíró-elemzővel), Xbox 360/One, PS3 engedélyező report, CDC-ACM.
- CRSF: ESP32 UART1, hardveres polaritás-fordítás; félduplexben a TX meghajtó csak adás idejére él;
  egylábas módban a GPIO-mátrix a vételt is a TX lábról veszi (a saját visszhang kezelése az eredeti).
- AUX: UART2; az SBUS most valódi 8E2-vel megy. PPM ki: RMT; PPM be: MCPWM capture (az éleket hardver időzíti).
- Watchdog: ESP-IDF task watchdog (5 s), és ha a USB-taszk leáll, a motor nem eteti (mint a Core1-figyelés).
  Safe mode és a 3 összeomlás utáni automatikus safe mode RTC-memóriával, változatlan logikával.
- Új: az ELRS-paraméter írása után a motor visszaolvassa a mezőt (mint az elrs.lua) – a több darabban érkező
  mezők (pl. Packet Rate) új értéke így azonnal látszik. Az ELRS Setup az olvasási állapotot élőben mutatja.
- A `MixTarget::LOW/HIGH` neve `LO/HI` lett (az ESP32 Arduino-magban a LOW/HIGH makró); a fájlformátum nem változott.

## Tesztek (hoston)

```
sim/run_tests.sh              # minden: egységtesztek + szimuláció, mindkét lapprofil
sim/run_tests.sh unit         # csak az egységtesztek
sim/run_tests.sh sim p4       # csak a szimuláció, a P4 profiljával
```
- Egységtesztek ASan/UBSan alatt: akku, enkóder, link-protokoll, panel-beállítások, hang, logikai kapcsolók, telemetria,
  **`test_model`** (az EdgeTX-görbék, az érvényesség, a GV-hivatkozás és a háromrétegű keverő: első aktív bemenet-sor,
  trim, Add / Multiply / Replace, delay, slow, toggle, min / max skálázás, subtrim, irány, failsafe, trimgombok, alapmodellek)
  és **`test_bools`** (a könyvtár: bemeneti eszköz és modell mentése / betöltése / lapozása / átnevezése / kötése / törlése, a sérült
  fájlok javítása).
- **Teljes rendszer-szimuláció** (`sim/ui_sim.cpp`): a VALÓDI motor és a VALÓDI UI fut a memórián belüli linken,
  szimulált ELRS TX modullal (DEVICE_INFO, darabolt paraméterfa, írás, Bind, link-statisztika, egyvezetékes
  visszhang) és szimulált USB gamepaddal (valódi HID-leíró a motor saját elemzőjén át). 874 ellenőrzés (a másik két témával 230-230):
  indulás és szinkron, CRSF-keretek a modul felé, botok → csatornák, súly-módosítás a motorban,
  ELRS-fa és írás, timer, a bemeneti eszközök és modellek könyvtára (beépített bemeneti eszköz, új / másolt / törölt bemeneti eszköz és modell, USB-kötés), a betanító varázsló, a bemenetek / keverősorok / kimenetek / görbék / GV-k szerkesztői, mentés, gázzár, failsafe, valamint a kezdőképernyő-szerkesztő
  (4 virtuális gomb, átnevezés, reteszelő mód, második oldal 6 widgettel, átrendezés), Virt 1 → CH5 forrásként
  (lenyomva +100%, elengedve vissza), Virt 3 mint trim-fel gomb (2 koppintás = +2), reteszelő gomb a motorig,
  lapozás húzással, modellenkénti kezdőképernyő (új modell örököl, alap mentése / visszaállítása, modellváltás), nagy virtuális gombok, 6 állású kapcsoló (CH6 pontosan a hat állásban) és csúszka (CH7, húzás nem lapoz), Panel I/O (potméter kalibrálása, gomb pergéssel, trim panel-gombbal, bemeneti eszközönkénti ki/be), valamint a webes szerkesztő parancsai a Wi-Fi-csatornán át (pin.N, pio, panel-források, élő LP-sor), és az ADS1115 (hiányzó chip, megtalálás 0x49-en, kalibrálás, CH11 forrásként, kihúzás menet közben). A webes oldal JS-ét jsdom alatt is teszteltem (`test/web/*.js`: könyvtár, mentés / visszaállítás, a három réteg, görbék, GV-k, logikai kapcsolók, telemetria). ASan/UBSan alatt is hibátlan. A `test_home` az elrendezés-fájl tisztítását ellenőrzi.
  Képernyőképeket ment mindhárom témával (`sim/run/<profil>_t<téma>/shots/`).

## Amit NEM tudtam ellenőrizni (nem futott valódi lapon)

A firmware mindkét környezettel hibátlanul lefordul és linkel, de vason nem futott. Ha valami nem megy,
ezek a gyanús pontok (mindegyik egy fájlban javítható):

1. **Kijelző** (`src/hw/p4/display.cpp`): a gyártói ST7701-inicializálás és DPI-időzítés (`src/hw/p4/st7701/`), DMA2D-s
   frissítés egy képkocka-pufferrel. Ha a kép elcsúszik vagy villog: a DPI-időzítés az `esp_lcd_st7701.h`-ban.
2. **Érintés**: GT911 közvetlen regiszterolvasással, tükrözés nélkül (a közösségi konfigok szerint). Ha az érintés
  tükrözött, a `touch_read()` koordinátáit kell megfordítani.
3. **Hang**: az ES8311 regiszterei az Espressif driveréből, szolga módban, 44,1 kHz, MCLK = 256·fs; erősítő: IO11.
4. **USB host**: az ESP-IDF API-ja ellenőrzött (fordul), de valódi gamepaddal nem futott. Az Input info képernyő
  számlálói megmutatják, meddig jut egy eszköz.
5. **CRSF félduplex lábkapcsolás** (`hal_esp32.cpp`, `CrsfPortEsp::driveTx`): az ESP32 GPIO-mátrixával.
  Ha egyvezetékes modul nem válaszol, próbáld a kétvezetékes bekötést (IO32 + IO33 összekötve egy 100 Ω-on át a modul jelére).
   Az S3-vason, egylábas módban mérve: a saját keretek hibátlanul visszaolvashatók (508 / 508). A keret elé kerülő tüske
   (plusz bájt) és az S3 közvetlen UART-lábainak (IO17 / IO18, IOMUX) elengedése javítva.
6. **Wi-Fi**: a C6 esp-hosted firmware-je (gyári v2.x) és az Arduino core 3.3.9 hosted-verziója egyezzen;
  ha a Wi-Fi nem indul, a C6 firmware-ét kell frissíteni.
7. **Akku**: alapból ki (`-DPIN_VBAT_ADC=53` a lap saját egycellás akkucsatlakozójához, 68k/100k osztó).
8. Az SD-kártya műveletei (mentés, modellváltás, könyvtár) egy háttértaszkon futnak, közben a vezérlés tovább megy (`hal_fs_run`);
   bemeneti eszköz váltásakor addig az utolsó csatornaértékek mennek ki. A beállítások mentése 2 s tétlenség után vagy a Save gombra történik.

## Kész binárisok

**Első feltöltés** – a teljes képfájl a 0x0 címre (bootloader + partíciók + alkalmazás). **Figyelem: ez az NVS-t is
törli** (mentett Wi-Fi-hálózat és jelszó, hozzáférési kulcs, a panel beállításai: fényerő, téma, akku…):
```
esptool.py --chip esp32p4 -b 921600 write_flash 0x0 bin/anytx_jc4880p443_rev1_factory.bin   # P4 rev 1.x
esptool.py --chip esp32p4 -b 921600 write_flash 0x0 bin/anytx_jc4880p443_rev3_factory.bin   # P4 rev 3.x
```
**Frissítés** – csak az alkalmazás a **0x10000** címre; a beállítások (NVS) és az SD-kártya tartalma megmarad:
```
esptool.py --chip esp32p4 -b 921600 write_flash 0x10000 bin/anytx_jc4880p443_rev1_update.bin   # P4 rev 1.x
esptool.py --chip esp32p4 -b 921600 write_flash 0x10000 bin/anytx_jc4880p443_rev3_update.bin   # P4 rev 3.x
```
(A böngészős esptool-js-ben: a fájl mellé a cím 0x10000.) A bemeneti eszközök és modellek az SD-kártyán vannak, ezeket a gyári
kép sem törli. A webes szerkesztő mentése (Input devices & models › Back up everything) a panel beállításait és a kezdőképernyőket is
tartalmazza – Wi-Fi-n át (a panelhez kapcsolódva) készítve.
Képernyőképek a szimulátorból: `docs/screens/`.

---

**Work in progress.** A firmware folyamatos tesztelés alatt áll, a repót rendszeresen frissítem.

### Szabad belső RAM az S3-on (vason mérve, 2026-12-23)

Terhelés: USB host fut (vezérlő nélkül), Wi-Fi hotspot, a P4 mint kliens körönként kétszer letölti az oldalt, belép, `GET`-tel beolvassa
a beállításokat, és élő adatot kér.

| Állapot | Szabad / mélypont |
|---|---|
| A módosítások előtt, 1 perc terhelés | 5,7 / 4,3 KB, a kliens nem tudott csatlakozni |
| 30 perc terhelés (a végső csökkentés előtt) | 56 / 48,0 KB, 0 sikertelen foglalás, nem volt újraindulás |
| **Végleges beállítás**, 1 perc terhelés | 64 / **57 KB** (ugyanez a végső csökkentés előtt: 51 KB) |
| Végleges beállítás, PC-mód, Wi-Fi nélkül | 145 KB |

Mitől lett több: az LVGL objektumai csak a PSRAM-ba mennek (`BOARD_LV_INTERNAL_RESERVE`), két 15 KB-os kijelzőpuffer 37,5 KB-osak helyett (`hw/s3/display.cpp`), a TinyUSB
nem használt osztályai kimaradnak (`hw/s3/usb_unused.c`), a `LinkServer` a PSRAM-ban van, a webszerver verme 6 KB.
Nincs kipróbálva: valódi USB-vezérlővel és látható képes widgettel. A Companion beállítás-beolvasása (`GET`) régen
14 ms-ra megállította az S3 motorkörét; most körönként pár sort küld, így ugyanebben a próbában a leghosszabb RC-kerettáv 17 helyett 7,1 ms.
### Kép és indulás (S3, 2026-12-23, a lapon mérve)

| | előtte | most |
|---|---|---|
| Menü görgetése (System, Model) | 5,6 kép/mp | **15 kép/mp** |
| Kezdőképernyő | 18 kép/mp | **27 kép/mp** |
| Fül megnyitása (az összes menü kész) | 0,03-1,5 mp az első alkalommal | 2-28 ms + az első kép (49-79 ms) |
| Indulás a kezdőképernyőig | menük nélkül 2-3 mp | kb. 6 mp, indítóképernyővel |
| Motor | kb. 1100-1250 kör/mp | kb. 1650 kör/mp |

Az "előtte" görgetés már az új küldéssel, 16 soros sávval mért érték. Mi hozta: a program a PSRAM-ból fut (`hw/s3/psram_code.cpp`), 48 soros belső rajzolósáv, a kép
küldése külön taszkban DMA-val, két képkockával (`hw/s3/display.cpp`), közvetlen forgatás (`blit.h`), stílus-gyorsítótár.
Wi-Fi bekapcsolásakor a sáv a PSRAM-ba költözik (`display_release_ram()`): ekkor a görgetés kb. 12 kép/mp, amíg a Wi-Fi be van kapcsolva. Kikapcsoláskor az S3 a rádiót teljesen
leállítja (`BOARD_WIFI_NATIVE`), és a kijelző fél-egy másodpercen belül visszakapja a belső sávját (`display_reclaim_ram()`): mérve, négy be / ki kör után is
14-15 kép/mp, 77 KB szabad belső RAM, szivárgás nélkül. A P4-en a rádió (C6) továbbra is csak alszik, ott a kijelző nem használ belső sávot.

Szabad belső RAM mélypontja (1 perc, USB host + Wi-Fi hotspot + a lap saját magához csatlakozó Companion-kliens): **65 KB**, foglalási hiba nélkül, a leghosszabb
RC-kerettáv 6,0 ms. Wi-Fi nélkül, USB hosttal 74 KB, PC-módban kb. 100 KB.

### CRSF-időzítés (vason mérve, 2026-12-22, modul nélkül)

| | S3 | P4 (rev3) |
|---|---|---|
| RC-kerettáv 250 Hz-en, rajzolás közben | átlag 4,00 ms, jellemzően 3,2–4,7 ms, a legnagyobb 5,6 ms | átlag 4,00 ms, 3,4–4,6 ms |
| Motorciklus | kb. 1250 kör/mp, egy kör átlag 0,7 ms, a leghosszabb szünet 3 ms alatt | 2000 kör/mp, átlag 0,15 ms, a leghosszabb szünet kb. 0,8 ms |
| Beállítás mentése az SD-re | 116–123 ms, a háttérben (előtte a motor köre 45–91 ms-ra megállt, és addig nem ment RC-keret) | nem mérve |
| Leghosszabb szünet két RC-keret között *Save* / modell betöltése közben (előtte -> most) | 30-31 / 168-406 ms -> 4,6 / 5,0 ms | 5 / 133-521 ms -> 4,5 / 4,5 ms |

A kerettávot a modul kéri, és µs-ban pontosan követjük (150 Hz = 6666 µs, régen 6 ms-ra kerekítve 167 Hz lett).
Kétvezetékes módban, modul nélkül a szabadon lógó RX láb a saját adást is felszedheti (a P4-en `rx ... ok` nő, de a modul `NOT FOUND`): ártalmatlan.
A napló 2 mp-enként írja: `engine: ...` és `crsf: ...` (ütem min / átlag / max, saját visszhang, vett keretek).

**Próba ELRS-modullal (még hátravan):**

| Lépés | Teendő | Jó, ha |
|---|---|---|
| 1 | Egyvezetékes modul: jel az IO17-re, közös GND, a modulnak saját táp; System › Output: *1 pin* | a naplóban `module found`, a fejlécben megjelenik a modul |
| 2 | Kétvezetékes: modul RX -> IO17, modul TX -> IO18; System › Output: *2 pin TX/RX* | ugyanaz, `rx ... ok` nő, a `bad` nem |
| 3 | System › ELRS Setup | a modul menüje végigtöltődik |
| 4 | Packet rate átállítása 150 / 250 / 500 Hz-re | az `RC gap` átlaga 6666 / 4000 / 2000 µs |
| 5 | Trim nyomkodása vevővel összekötve | az LQ nem esik mentéskor |
