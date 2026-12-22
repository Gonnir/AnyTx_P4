# AnyTx – Guition JC4880P443C-I-W (ESP32-P4, 4,3" 480×800)

Az AnyTx RC-adó (USB-vezérlő / SBUS / PPM / CRSF → ExpressLRS) **egyetlen lapon**, RP2040 nélkül.
A motor (az RP2040-es `AnyTx.ino` logikája) és a kezelőfelület ugyanazon az ESP32-P4-en fut, a menü
teljesen újra van tervezve a 480×800-as álló kijelzőre.

## Felépítés

```
src/engine/   a motor: az RP2040-es kód portja (keverő, CRSF, Engine, LinkServer, Companion, HID-elemző…)
              hal.h – a hardverfüggő részek felülete; engine_main.cpp – az AnyTx.ino megfelelője
src/hw/       a lap: kijelző (ST7701 MIPI-DSI + GT911), hang (ES8311), SD (SDMMC), USB host,
              a motor HAL-ja (hal_esp32.cpp), memórián belüli link (loopback_link.h)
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
| AUX RX | **IO31** | SBUS (fordított, 8E2), CRSF aux / ELRS-vevő, vagy a **második RP2040** Pot/Btn csomagja |
| PPM bemenet | **IO30** | felfutó él |
| PPM kimenet (trainer) | **IO32** | a CRSF TX lábon, ha az Output = PPM |
| 5 V, GND | 5V / GND | az ELRS modul tápja |

A lábak egy helyen, az `src/engine/config.h` elején vannak, build flaggel (`-DPIN_CRSF_TX=…`) felülírhatók.
A JP1 szabad lábaira (IO28, IO29, IO34, IO49–52) közvetlenül köthetők gombok és potméterek, lásd lent.
Az IO35 strapping láb, ne használd.

### Közvetlen gombok és potméterek a panelen (Panel I/O)

Egy láb = egy gomb vagy egy tengely, multiplexelés nélkül. A motor 2 kHz-en olvassa őket (kb. 0,5 ms),
ezért ide érdemes kötni azt, aminél a késleltetés számít (botok, gázkar); a második RP2040-re (IO31)
mehetnek a kevésbé időkritikus extra gombok. A kettő egyszerre is működik.

| Láb | Lehet |
|---|---|
| IO28, IO29, IO34 | gomb |
| IO49, IO50, IO51, IO52 | gomb vagy potméter (ADC, 12 bit) |

- **Gomb**: alapból a lábat GND-re húzza (belső felhúzó). „To 3V3” irányban a 3,3 V-ra húz (belső lehúzó).
  Pergésmentesítés: az első él azonnal érvényes, utána 15 ms-ig nem vált.
- **Potméter**: két vége 3,3 V és GND, a csúszka a lábra (10 kΩ körüli potméter ajánlott). Kalibrálás: Start →
  min/max kitekerés → Next → középre → Save. Irány fordítható, holtsáv állítható. 3,3 V-nál többet ne kapjon a láb!
- Beállítás: **System › Input › Panel I/O** (a lábak funkciója és kalibrációja a lapé, nem profilonkénti).
- Profilonként kapcsolható: **Model › Model settings › Panel buttons and pots** (vagy a Panel I/O képernyő tetején).
  Kikapcsolva a panel-lábat használó csatornák nyugalmi értéken maradnak; régi profilokban alapból ki.
- Forrásként: csatorna Input type = *Panel pot* / *Panel button*; trim +/− gombnak a „More” listában *Panel IOxx*;
  Special Function és hang trigger: *Panel button* / *Panel pot*.
- A webes szerkesztőben: **Device › Panel I/O** (élő értékkel, „vedd az élő értéket min/közép/max-nak” gombokkal),
  a Model lapon a profilonkénti kapcsoló, a forrás-, trim- és SF-listákban a panel lábai.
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

- Beállítás: **System › Input › Panel I/O**, a lista alján „ADS1115” rész: állapot (*Found at 0x48* /
  *Not found* / *Not used*), és A0–A3 egyenként *Off* vagy *Pot / axis*, kalibrálással, iránnyal, holtsávval –
  ugyanúgy, mint a JP1-es potméterek (a nyers tartomány itt 0..32767, 3,3 V ≈ 26400).
- Forrásként: *Panel pot* → *ADS A0..A3*; SF és hang trigger potméterként is. Ugyanaz a profilonkénti
  ki/be kapcsoló vonatkozik rá (Model › Model settings › Panel buttons and pots).
- Időzítés: a chip egyszerre egy bemenetet mér (860 minta/s), egy külön háttértaszk (core 0) sorban
  végigjárja a bekapcsoltakat: bemenetenként ~1,3 ms, tehát 1 bemenet ~1,3 ms, 4 bemenet ~5 ms frissítés.
  A motor 2 kHz-es ciklusa sosem vár az I2C-re. Ezért botra a JP1 IO49–52 a jobb, az ADS másodlagos
  tengelyekre (forgógomb, csúszka) való. A nem használt bemenetet hagyd *Off*-on, attól gyorsabb a többi.
- Ha a chip nem válaszol (vagy menet közben leesik), a bemenetei a nyugalmi (közép) értéken maradnak, a menü és
  a webes szerkesztő *Not found*-ot mutat, a firmware fél másodpercenként újra keresi.
- Webes szerkesztő: **Device › Panel I/O** alján az ADS1115 rész, élő értékkel és állapottal.

**A második, kiegészítő RP2040** (potméterek/gombok) ugyanúgy illeszthető, mint eddig:
a TX-e az **IO31**-re, közös GND, és a System › Input › Input device legyen *Pot/Btn UART*.
A csomagformátum változatlan (115200 8N1, `AA 55 n_pot n_btn …`). Ugyanide köthető egy ELRS-vevő CRSF-je
(*ELRS repeater*) vagy SBUS (*SBUS input*).

### USB
- **„High speed” USB-C** = USB host a vezérlőnek (gamepad, Xbox 360/One, PS3/4/5, EdgeTX-rádió, T8L HID vagy CRSF-CDC).
  USB-C (apa) → USB-A (anya) OTG-adapterrel. A USB-hubokat az ESP-IDF kezeli, de hubbal nem próbáltam.
- **„Full speed” USB-C** = USB-Serial/JTAG: feltöltés, soros napló, táp.
- A lapon a két port VBUS-a közös 5 V-os sín: a vezérlő akkor kap tápot, ha a lap a másik USB-C-ről vagy
  a JP1 5 V-járól van táplálva. (Csak lítium-akkuról a host port 5 V-ja nem biztos.)

### USB joystick kimenet (PC-s szimulátorokhoz)

**System › Output › Output type = USB joystick** (újraindul). Ekkor a „High speed” USB-C nem host, hanem
HID-eszköz: a PC-n **„AnyTx Joystick”** játékvezérlőként jelenik meg (Windows: *Játékvezérlők* / `joy.cpl`,
Linux: `/dev/input/js*`, macOS: HID gamepad), illesztőprogram nélkül. A webes szerkesztőben: Device › Output.

| HID | Csatorna |
|---|---|
| X, Y, Z, Rx, Ry, Rz, Slider, Dial (16 bit, ±32767) | CH1–CH8 (a keverés, trim, görbe, failsafe után, ahogy az ELRS-re menne) |
| gomb 1–8 | CH9–CH16 +50% fölött |
| gomb 9–16 | CH9–CH16 −50% alatt (egy 3 állású kapcsoló így két gomb) |

- Bemenet ebben a módban: Panel I/O, ADS1115, a második RP2040 (Pot/Btn UART), SBUS/PPM in, virtuális gombok
  és tengelyek – **USB-s vezérlő nem**, mert a port most a PC-hez megy.
- A fejlécben „NO PC (USB)”, amíg a PC fel nem ismerte; utána „READY”. Az Output képernyőn: *PC connected*.
- A motor 2 kHz-en számol, a report változáskor azonnal megy (legfeljebb ~1 kHz), a HS végpont 125 µs-onként
  kérdezhető le: a késleltetés ~1–2 ms a PC felé.
- USB azonosító: VID 0x1209 / PID 0x0007 (pid.codes teszt-azonosító, saját használatra).
- A „Full speed” USB-C (napló, feltöltés) ettől független, továbbra is működik.
- Vissza: Output type = CRSF vagy PPM (újraindul, a USB host újra elindul). Profilonként is választható (lásd *Profilok és kimenet*).

## Tárolás: SD-kártya vagy belső flash

- **Van SD-kártya** (FAT32): a beállítások és a modellek (profilok) a kártyán vannak:
  `/anytx/settings.bin` és `/anytx/p/VVVVPPPP` (USB-eszközönként / slotonként egy fájl).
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
- A kezelőfelület saját beállításai (fényerő, téma, akku, Wi-Fi) NVS-ben vannak, mint eddig.
- A kezdőképernyő elrendezése a tárolón, profilonként: `/anytx/home.bin` és `/anytx/home/*.bin` (kártya nélkül `/littlefs/...`).

## Fordítás és feltöltés

PlatformIO (pioarduino 55.03.39 = Arduino core 3.3.9, ESP-IDF 5.5):

```
pio run -e jc4880p443 -t upload        # ESP32-P4 rev 1.x (a 2025-ös lapok)  <- alapértelmezett
pio run -e jc4880p443_r3 -t upload     # ESP32-P4 rev 3.x (újabb gyártás)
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
- **Channels** – mind a 16 csatorna egyszerre (érték, sáv, forrás-összefoglaló). Koppintásra nyílik a
  csatornaszerkesztő, amely egy képernyőn elfér: nyugalmi helyzet, források, majd almenük összegzéssel:
  **Rates** (súly, expo, görbe, dual rate), **Trim**, **Failsafe**, **Servo**, végül *Clear channel*.
  A görbeszerkesztő nagy, ujjal húzható grafikonnal dolgozik, és oda tér vissza, ahonnan nyílt.
- **Model** – ami a modellel/profillal együtt mentődik:
  - *Active model*: Profiles, Setup wizard, **Model settings** (kimenet, Model ID, panelgombok be/ki);
  - *Controls*: Calibration, Logic switches, Mixes, Special functions, Timers;
  - *Telemetry and screen*: Telemetry, Find model, Home screen.
- **System** – ami a készüléké:
  - *Radio link*: ELRS Setup (élő paraméterfa a modulból), Output setup, Wireless;
  - *Input*: Input device, USB options, Panel I/O;
  - *Sound and alerts*: **Sound setup** (hang, hangerő, Events, Triggers, Beeps), Safety;
  - *Display and power*: Display, Battery;
  - *System*: Flight log, Input info, Device (tárhely, újraindítás, safe mode, gyári visszaállítás).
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

### Dual rate (második rate-készlet csatornánként)

Minden csatornának lehet egy második **súlya, expója vagy 5 pontos görbéje**, amelyet egy kapcsoló vagy gomb
kapcsol be.

1. **Channels › CHn › Rates › Dual rate** kapcsoló. Kikapcsolva a csatornán semmi nem változik, és a rate 2 sorai sem
   látszanak. Bekapcsolva megjelenik a *Rate 2 weight*, a *Rate 2 expo* és a *Rate 2 curve* (saját
   görbeszerkesztő). Ha a rate 2 görbéje be van kapcsolva, az expo helyett az számít.
2. **Model › Special functions › Add function › Function: Dual rate**. Itt kell megadni a triggert (gomb,
   kapcsoló, tengelyállás, virtuális gomb, panelgomb, csatornaszint), és hogy melyik csatornát kapcsolja:
   egy csatornát vagy *All channels*-t.

Amíg a feltétel teljesül, a kiválasztott csatornák a rate 2-t használják. *All channels* esetén ez csak azokra
vonatkozik, amelyeken a Dual rate be van kapcsolva. Több Dual rate függvény is lehet, például csatornánként más
gombbal.
- A **Channels** listában a rate 2-n járó csatorna neve mellett **R2** látszik, a forrás-összegzés végén pedig a
  „DR” jelzi, hogy a csatornán van dual rate.
- Failsafe alatt a dual rate nem él (a failsafe-érték számít).
- A beállítás a profillal együtt mentődik. A régebbi profilokban nincs benne, ezeknél kikapcsolva töltődik be.
- A webes szerkesztőben ugyanez a *Channels* (Dual rate) és a *Special functions* (Dual rate) részben
  érhető el. A companion-protokoll új kulcsai: `ch.N.dr=be,súly,expo,görbe-be` és `ch.N.dcv=5 pont`.
- Az SF-sorban az `override_ch` a cél: 0–15 egy csatorna, 16 az összes.

### Szervó-végkitérés, subtrim és lassítás (Channels › CHn › Servo)

Ez a csatorna utolsó lépése. A súly, expo/görbe, dual rate és trim után fut, így semmilyen keverés nem viheti túl
a szervót a megadott határon.
- **Lower limit / Upper limit**: −100…0 % és 0…+100 %. A kimenet ezen a tartományon belül marad. A határ vágás,
  a lépték nem változik, tehát a középpont sem mozdul. Alapérték: −100 / +100, ez ugyanaz, mint a korábbi viselkedés.
- **Subtrim**: ±50,0 % fix középpont-eltolás, 0,1 %-os lépésben. A trimmel összeadódik, és a végkitérés vágja.
- **Slow up / Slow down**: 0–10,0 s, a teljes út (−100 → +100 %) ideje az adott irányban. 0 esetén a csatorna
  azonnal követi a bemenetet. Ez a futómű, a fékszárny és a gáz finom indítására való.
- **Reset servo**: mindent alapértékre állít.
- A *Servo* sor alatt rövid összegzés látszik (pl. „-40 / +60%, slow 1.0/0.0 s”, alapértéken „Full travel, no subtrim”). A webes kártya fejlécén a
  „servo” jelzi, ha valami eltér az alapértéktől.
- Profilonként mentődik. A régebbi profilok alapértékkel töltődnek be. A varázsló nem írja felül a meglévő
  szervóbeállítást.
- Webes szerkesztő: a csatornakártya *Servo* része. Companion-kulcs:
  `ch.N.out=min,max,subtrim(0,1 %),slowup(0,1 s),slowdn(0,1 s)`.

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
- Webes szerkesztő: a *Special functions* lap alján, a *Telemetry alarms* részben. Companion-kulcs:
  `ta.N=szenzor,felett(0/1),küszöb,hangsáv`. A küszöb a szenzor tizedeseivel egész szám, például 105 = 10,5 V.
- A belső link-protokoll verziója 13 (12: logikai kapcsolók, 13: keverősorok és Say value). A motor és a kijelző ugyanabban a firmware-ben van, ezért ez csak a
  fejlesztésnél számít.

### Logikai kapcsolók (Model › Controls › Logic switches)

16 feltétel (L1–L16), amelyek kapcsolóként használhatók. Választható speciális funkció triggereként, hang-triggerként,
csatornaforrásként (be = a cél-érték, mint egy gomb), keverősor feltételeként, és a repülési napló indítójaként is.

| Függvény | Jelentés |
|---|---|
| a > x, a < x | analóg forrás egy értékhez képest |
| \|a\| > x, \|a\| < x | ugyanez abszolút értékkel |
| a > b, a < b | két analóg forrás egymáshoz képest |
| a AND b, a OR b, a XOR b | két kapcsoló-forrás, mindkettő tagadható |
| Sticky | az *a* bekapcsolja, a *b* kikapcsolja; a kikapcsoló az erősebb |
| Timer | *x* ideig be, *x2* ideig ki, ismétlődve, amíg az ÉS-feltétel áll |

- **Analóg forrás:** bemeneti tengely, csatornakimenet, virtuális tengely, panelpot (%), telemetria-szenzor (a
  szenzor egységében, pl. 10,5 V), időzítő (másodperc).
- **Kapcsoló-forrás:** bemeneti gomb, virtuális gomb, panelgomb, másik logikai kapcsoló.
- **ÉS-feltétel:** minden kapcsolóhoz adható egy további feltétel (tagadható).
- **Delay:** ennyi ideig kell fennállnia a feltételnek a bekapcsoláshoz; kikapcsolni azonnal kapcsol.
- **Duration:** a bekapcsolás után csak ennyi ideig marad be (impulzus). Újra csak akkor jön, ha a feltétel
  előbb megszűnik.
- A kiértékelés a motorban fut, ciklusonként egyszer, a keverés előtt. Egy kapcsoló a kisebb sorszámúakat frissen,
  a nagyobbakat az előző ciklusból látja.
- A listában zöld pötty jelzi a bekapcsolt állapotot, a szerkesztőben „Now: ON / off”.
- Webes szerkesztő: *Special functions* lap, *Logic switches* rész (`ls.N` kulcs).

### Szabad keverők (Model › Controls › Mixes)

16 keverősor. Mindegyik egy forrást súllyal és eltolással **hozzáad** egy csatornához, vagy **lecseréli** annak
értékét, opcionálisan egy kapcsolóhoz kötve (tagadható).
- **Forrás:** fix 100 %, bemeneti tengely, csatorna, virtuális tengely, panelpot, vagy egy gomb / logikai
  kapcsoló (−100 / +100 %).
- **Sorrend:** a sorok a csatorna saját forrásai, görbéje, súlya és trimje után futnak, sorrendben, a
  szervó-réteg (subtrim, végkitérés, lassítás) előtt.
- **Csatorna mint forrás:** a csatorna keverés előtti értéke számít, így két sor nem hivatkozhat körbe.
- **Példák:** csűrő a fékszárny-csatornába, gáz a magassági kormányba, vagy fix eltolás egy kapcsolóra.
- A Channels listában a „+N mix” jelzi, hány sor keveri az adott csatornát.
- Webes szerkesztő: *Channels* lap alja, *Mixes* rész (`mx.N` kulcs).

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

### Profilok és kimenet

- **A profilok nem töltődnek be maguktól** – a vezérlő bedugására sem. Induláskor az utoljára használt profil jön
  vissza; profilt csak te választasz (Model › Profiles › Load, vagy a webes szerkesztő).
- **Kimenet profilonként**: Model › Model settings › **Output** = *Device default* / *CRSF (ELRS)* / *PPM trainer* / *USB joystick*.
  A *Device default* a System › Output beállítását követi (a régi profilok így változatlanok).
- A kimenet csak induláskor állítható be (a port vagy USB host, vagy USB eszköz; a CRSF-láb (IO32) CRSF vagy PPM). Ha egy profil
  más kimenetet kér, mint ami fut – betöltéskor, vagy ha a Model › Model settings › Output-ot átállítod –, AnyTx elmenti és
  újraindul (pár mp), és a profil az új kimenettel jön vissza. **Ugyanolyan kimenetű profil betöltésekor nincs
  újraindítás.** A profil-listában a saját kimenetű profiloknál ott a kimenet neve, a Load sor jelzi, ha újraindul.
- Újraindításkor a profil fájljába csak a kimenet íródik; a profil többi, mentetlen módosítása (mint bármely
  újraindításnál) elvész – előtte *Save*.
- System › Output: *Running now* mutatja a futó kimenetet és hogy a profilé vagy a készülék-alapé.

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

**Profilonként (modellenként) mentődik.** Minden profilnak lehet saját kezdőképernyője: oldalak, widgetek,
a virtuális gombok és tengelyek beállítása, a csúszkák állása.
- Amíg egy profilnak nincs sajátja, az **alapelrendezést** használja. Az első szerkesztéskor saját elrendezést kap,
  és onnantól a profil betöltésekor az töltődik be. (A csúszkák / kapcsolók mozgatása ehhez nem elég, az állás oda
  mentődik, ahonnan az elrendezés jött.)
- *Save as default*: a mostani elrendezés lesz az alap. *Use default layout*: a profil saját elrendezése törlődik,
  és az alapot kapja.
- *Profiles › Save as new*: az új profil a mostani elrendezést kapja. Profil törlésekor az elrendezése is törlődik.
- Profil nélkül minden az alapelrendezésbe megy.
- Fájlok: `/anytx/home.bin` (alap) és `/anytx/home/VVVVPPPP.bin` (profilonként, a profil azonosítójával).
- **Oldalak**: új oldal, oldalanként a widgetek sorrendje (fel / le), törlés, új widget, az oldal törlése.
- **Widgetek**: Gimbals (botok + trimek + AETR), Trims only (CH1–4 és minden csatorna, amelynek trim-gombja van),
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
  - csatorna-forrás: Channels › csatorna › Source › Input type = *Virtual* (súly, irány, Momentary / Sticky, mint a gomboknál);
  - trim-gomb: Channels › csatorna › Trim › Trim up/down button › **Virt** (ugyanaz az ismétlés, mint a fizikai gomboknál);
  - Special Functions trigger: Trigger source = *Virtual button* (pressed / released);
  - (a companion-fájlformátum a hang-triggerekben is elfogadja).
- A szerkesztő főnézete csak a kirakott virtuális gombokat és tengelyeket listázza.
- **Virtuális tengelyek (VAxis 1–8)**: mindegyik külön widget (*Virtual axis 1…8*). Fajtájuk a Model › Home screen ›
  Virtual axes alatt állítható, a nevükkel együtt:
  - *Slider* – vízszintes csúszka, a helyén marad (mint egy potméter; az állása újraindítás után is megmarad);
  - *Spring slider* – elengedve középre ugrik;
  - *6-pos switch* – egy sorban 6 gomb, egyszerre egy aktív: -100 / -60 / -20 / +20 / +60 / +100 %.
  Csatornához: Channels › csatorna › Source › Input type = *Virtual axis* › VAxis N (súllyal, mint egy valódi tengely).
  A csúszka húzása nem lapoz. Ha a kijelző elhallgat, a tengely a helyén marad (a gombokkal ellentétben nem enged el).
- Biztonság: a kijelző 250 ms-onként ismétli az állapotot; ha 1 s-ig nem jön, a motor minden virtuális gombot
  elengedettnek vesz. Lapozás / húzás közben a momentán gomb elenged.
- A trim-gombokkal (fizikai vagy virtuális) állított trimet a motor most visszaküldi a kijelzőnek, így a trim-sávok
  azonnal követik (korábban csak a következő szinkronnál frissültek).
- A link-protokoll verziója 4 lett (`MSG_VIRT` = 16 bites gombmaszk + 8 tengely, `SRC_VIRT`, `SRC_VAXIS`, virtuális trim-kódok `0x40–0x4F`).
  A `home.bin` 3-as verziójú; a régebbi (1-es, 2-es) fájlt automatikusan átveszi.

Felül állapotsor: logó, aktív profil (koppintásra a profilok), állapot (READY / FAILSAFE / TX CUT /
THROTTLE HIGH / NO ELRS MODULE / akku), Save gomb, linkminőség vagy akkufeszültség.
Mindhárom téma (Neon square, Midnight, Blue light) megmaradt; a betűk a sűrűbb kijelzőhöz igazítva egy fokkal nagyobbak.

### Képes widget (Model image)

A **Model › Home screen › Add widget › Model image** widget egy nagy virtuális gomb méretű képet mutat
az SD-kártyáról, mellette az aktív preset nevével. A kép **szabadon választható**, nem függ a preset nevétől:

1. másold a képeket az SD-kártya **`/anytx/images/`** mappájába (a mappát a firmware indításkor létrehozza);
2. Model › Home screen › *Edit* az oldalnál › a widget sorában a **✎** gomb › válaszd ki a fájlt a listából
   (a lista elején a *No image* kiveszi a képet).

A választás az elrendezéssel együtt mentődik (profilonként, a mentés/visszaállítás is viszi). Egy elrendezésben
legfeljebb 8 különböző kép lehet; ugyanaz a kép több widgeten is szerepelhet (akkor csak egyszer foglal helyet).

Formátum: PNG (átlátszóság is) vagy **baseline** JPEG (a progresszív JPEG-et hibaüzenettel elutasítja);
legfeljebb 2048×2048 pixel és 8 MB; a fájlnév legfeljebb 47 karakter, ékezet nélkül (a listában csak ilyenek
jelennek meg). A kép az oldalarány megtartásával belesimul a 211×132-es keretbe, ezért a legszebb eredmény
kb. **211×132** (vagy 422×264) méretnél születik. A kitömörített képek a PSRAM-ban vannak (képenként ~110 KB).
Ha a választott fájl hiányzik, a widget kiírja a nevét, és 5 másodpercenként újra keresi. Egy már látszó kép
**cseréje** (ugyanazzal a névvel) a ✎ listából újra kiválasztva, vagy újraindítás után látszik.

### Menüváltási effektek ("glitch scan")

- **Fülváltás**: az új oldal azonnal a helyén van, a régi képet egy neon pásztázó vonal söpri le fentről lefelé
  (fénycsík, színeltolt kísérővonal, "adat-villanások", elcsúszó glitch-szeletek a régi képen), 190 ms.
- **Almenübe be**: függőleges vonal balról jobbra, **kilépés (vissza)**: jobbról balra (170 ms).
- Közben az oldal címe véletlen jelekből "dekódolódik", a fül-jelző rugózva átcsúszik, az új fül ikonja felvillan.
- Gyors marad: a régi kép a kijelző framebufferéből jön (nem rajzolódik újra), és képkockánként csak a vonal által
  átsöpört sáv frissül (a szimulátorban mérve a képernyő ~10%-a képkockánként; átlátszósági réteg nincs).
- **Alapból kikapcsolva**; bekapcsolás: **System › Display › Menu animations** (kikapcsolva azonnali a váltás). Kód: `src/ui/fx.cpp`.
- Bemutató a szimulátorból: `docs/screens/menu_fx.gif` (valós sebesség) és `menu_fx_slow.gif` (4× lassítva);
  újragenerálás: `cd sim && ANYTX_FX_FRAMES=1 ./ui_sim 1 && python3 fx_gif.py`.

## Ami változott az RP2040 + panel változathoz képest

- Nincs RP2040 és nincs panel-UART: a motor a P4-en fut (az eredeti logika szinte szó szerint, `src/engine/`).
- USB host: TinyUSB/PIO-USB helyett az ESP-IDF USB Host Library a P4 nagysebességű OTG portján
  (`src/hw/usb_host_esp.cpp`): HID (saját leíró-elemzővel), Xbox 360/One, PS3 engedélyező report, CDC-ACM.
- CRSF: ESP32 UART1, hardveres polaritás-fordítás; félduplexben a TX meghajtó csak adás idejére él;
  egylábas módban a GPIO-mátrix a vételt is a TX lábról veszi (a saját visszhang kezelése az eredeti).
- AUX: UART2; az SBUS most valódi 8E2-vel megy. PPM ki: gptimer; PPM be: GPIO-megszakítás.
- Watchdog: ESP-IDF task watchdog (5 s), és ha a USB-taszk leáll, a motor nem eteti (mint a Core1-figyelés).
  Safe mode és a 3 összeomlás utáni automatikus safe mode RTC-memóriával, változatlan logikával.
- Új: az ELRS-paraméter írása után a motor visszaolvassa a mezőt (mint az elrs.lua) – a több darabban érkező
  mezők (pl. Packet Rate) új értéke így azonnal látszik. Az ELRS Setup az olvasási állapotot élőben mutatja.
- A `MixTarget::LOW/HIGH` neve `LO/HI` lett (az ESP32 Arduino-magban a LOW/HIGH makró); a fájlformátum nem változott.

## Tesztek (hoston)

```
sim/run_tests.sh
```
- Egységtesztek (akku, enkóder, link-protokoll, panel-beállítások, hang) – ASan/UBSan alatt.
- **Teljes rendszer-szimuláció** (`sim/ui_sim.cpp`): a VALÓDI motor és a VALÓDI UI fut a memórián belüli linken,
  szimulált ELRS TX modullal (DEVICE_INFO, darabolt paraméterfa, írás, Bind, link-statisztika, egyvezetékes
  visszhang) és szimulált USB gamepaddal (valódi HID-leíró a motor saját elemzőjén át). 362 ellenőrzés:
  indulás és szinkron, CRSF-keretek a modul felé, botok → csatornák, súly-módosítás a motorban,
  ELRS-fa és írás, timer, profil mentése fájlba, mentés, gázzár, failsafe, valamint a kezdőképernyő-szerkesztő
  (4 virtuális gomb, átnevezés, reteszelő mód, második oldal 6 widgettel, átrendezés), Virt 1 → CH5 forrásként
  (lenyomva +100%, elengedve vissza), Virt 3 mint trim-fel gomb (2 koppintás = +2), reteszelő gomb a motorig,
  lapozás húzással, profilonkénti kezdőképernyő (új profil örököl, alap mentése / visszaállítása, profilváltás), nagy virtuális gombok, 6 állású kapcsoló (CH6 pontosan a hat állásban) és csúszka (CH7, húzás nem lapoz), Panel I/O (potméter kalibrálása, gomb pergéssel, trim panel-gombbal, profilonkénti ki/be), valamint a webes szerkesztő parancsai a Wi-Fi-csatornán át (pin.N, pio, panel-források, élő LP-sor), és az ADS1115 (hiányzó chip, megtalálás 0x49-en, kalibrálás, CH11 forrásként, kihúzás menet közben). A webes oldal JS-ét jsdom alatt is teszteltem. ASan/UBSan alatt is hibátlan. A `test_home` az elrendezés-fájl tisztítását ellenőrzi.
  Képernyőképeket ment mindhárom témával (`sim/shots/`).

## Amit NEM tudtam ellenőrizni (nem futott valódi lapon)

A firmware mindkét környezettel hibátlanul lefordul és linkel, de vason nem futott. Ha valami nem megy,
ezek a gyanús pontok (mindegyik egy fájlban javítható):

1. **Kijelző** (`src/hw/display.cpp`): a gyártói ST7701-inicializálás és DPI-időzítés (`src/hw/st7701/`), DMA2D-s
   frissítés egy képkocka-pufferrel. Ha a kép elcsúszik vagy villog: a DPI-időzítés az `esp_lcd_st7701.h`-ban.
2. **Érintés**: GT911 közvetlen regiszterolvasással, tükrözés nélkül (a közösségi konfigok szerint). Ha az érintés
  tükrözött, a `touch_read()` koordinátáit kell megfordítani.
3. **Hang**: az ES8311 regiszterei az Espressif driveréből, szolga módban, 44,1 kHz, MCLK = 256·fs; erősítő: IO11.
4. **USB host**: az ESP-IDF API-ja ellenőrzött (fordul), de valódi gamepaddal nem futott. Az Input info képernyő
  számlálói megmutatják, meddig jut egy eszköz.
5. **CRSF félduplex lábkapcsolás** (`hal_esp32.cpp`, `CrsfPortEsp::driveTx`): az ESP32 GPIO-mátrixával.
  Ha egyvezetékes modul nem válaszol, próbáld a kétvezetékes bekötést (IO32 + IO33 összekötve egy 100 Ω-on át a modul jelére).
6. **Wi-Fi**: a C6 esp-hosted firmware-je (gyári v2.x) és az Arduino core 3.3.9 hosted-verziója egyezzen;
  ha a Wi-Fi nem indul, a C6 firmware-ét kell frissíteni.
7. **Akku**: alapból ki (`-DPIN_VBAT_ADC=53` a lap saját egycellás akkucsatlakozójához, 68k/100k osztó).
8. Az SD-kártyára írás egy beállítás-mentésnél néhány tíz ms-ra megállíthatja a motor ciklusát (a régi flash-írás is ezt tette);
   a mentés csak 2 s tétlenség után vagy a Save gombra történik.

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
(A böngészős esptool-js-ben: a fájl mellé a cím 0x10000.) A modellek és profilok az SD-kártyán vannak, ezeket a gyári
kép sem törli. A webes szerkesztő mentése (Profiles › Back up everything) a panel beállításait és a kezdőképernyőket is
tartalmazza – Wi-Fi-n át (a panelhez kapcsolódva) készítve.
Képernyőképek a szimulátorból: `docs/screens/`.

---

**Work in progress.** A firmware folyamatos tesztelés alatt áll, a repót rendszeresen frissítem.
