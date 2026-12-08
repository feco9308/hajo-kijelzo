# Fordítás, telepítés és valódi CAN-tesztek

## Aktuális NMEA-változat — 2026-12-08

Az alkalmazás jelenlegi verziója `0x00010002`, 26464 bájt; a bootloader és az
app egységesen **250 kbit/s** sebességen fut. A PCAN/SocketCAN feltöltő és a
grafikus felület is erre állt át. A korábbi 500 kbit/s-os tesztek lent
történeti eredmények. Részletek, PGN-ek és az NMEA vétel tényleges próbái:
[NMEA2000.md](NMEA2000.md).
Átállás előtti teljes mentés: `Kijelzo-backups/can-20261208-114549/flash.bin`.
Firmware és bootloader 250-es telepítése ST-Linken történt; az új alkalmazás
utána teljes CAN-es frissítéssel is visszaellenőrizve. A kijelzett NMEA
tesztadatokat a felhasználó megerősítette. Élő hajóhálózati próba még nincs.

## Igazolt aktuális állapot — 2026-12-08

Telepítve: PA11/RX, PA12/TX, ID 1, alkalmazás `0x00010001`, 21932 bájt.
Bootloader és app ST-Linkes ellenőrzése sikeres; a felhasználó a műszerfal
megjelenését az első telepítés után megerősítette. Teljes CAN-frissítés és a
reset/verzió/5 s életjel visszaellenőrzése valódi PCAN-USB-n sikeres.

Megszakításos próba: hitelesített START után 1024 bájt elküldése, VERIFY és
FINISH nélkül adapterkapcsolat lezárása, majd STM32 reset ST-Linkkel.
Eredmény: bootloader elérhető, ID=1 megmaradt, app_valid=0. Teljes CAN update
után ismét application, app_valid=1, failed_boots=0, last_error=0, verzió
0x00010001. A próba valódi hardveren történt, nem szimulátorral.

A teszt feltárt és javított egy üresjárati hibát: az időzítő ismételten
eldobta a többrészes vezérlőkérést 30 s csend után. Most minden elfogadott
kontrollfragment frissíti az időbélyeget. Valós regresszió: 31 s csend után
hitelesített ENTER sikeres. A host a nem nulladik fragmenthez tartozó NACK-et
is kijelzi. Javított bootloader ST-Linkkel, app utána CAN-en is telepítve.

Resetek alatt a kétcsomópontos buszon átmeneti PCAN heavy/warning üzenetek
is megjelentek; a végső firmware-ellenőrzések sikeresek. Ez nem igazol teljes
villamos vagy hosszú távú minősítést. A TJA1051 közvetlen 3,3 V-os TXD
illesztése továbbra sem gyárilag garantált. Watchdog-hibabefecskendezés nincs
tesztelve. A későbbi kézi tápkimaradásos próba eredménye alább olvasható.

OPTR végső visszaolvasás: FFEFF8AA, változatlan. Az eredeti működő firmware
mentése és a készülék privát kulcsmentése a lent felsorolt helyeken megvan.

### Kézi tápkimaradás CAN-adatátvitel közben — PASS

2026-12-08, felhasználó által végrehajtott fizikai táp ki/be, kb. 5 s szünettel.
Előtte teljes flashmentés:
`C:/Users/User/Kijelzo-backups/before-powercut-test-20261208/flash.bin`.
Hitelesített START után folyamatos DATA-küldés indult 4 ms frame-közzel,
VERIFY/FINISH nélkül. A tápelvétel a DATA fázisban, a 8192 bájtos naplójel
után történt; az átvitel megszakadt. Az időpont nem volt egy konkrét flash
doubleword-programozási impulzushoz szinkronizálva.

Visszakapcsolás után a tényleges CAN-válasz: display=1, mode=bootloader,
provisioned=1, app_valid=0, failed_boots=0, image_size=0, last_error=0.
A hibás alkalmazás nem indult, a készülék CAN-en helyreállítható maradt.
Teljes újrafeltöltés kizárólag CAN-en: CRC/HMAC/commit/reset/verzió/életjel
ellenőrzés sikeres, application, app_valid=1, version=0x00010001,
image_size=21932, failed_boots=0, last_error=0.

Ezután a teljes flash kiolvasása és összehasonlítása igazolta: az első
32 KiB bootloader és az utolsó 2 KiB identitásoldal változatlan; az alkalmazás
bájtra egyezik a builddel. OPTR továbbra is FFEFF8AA. A felhasználó megerősítette,
hogy a hajós műszerfal újra rendesen működik.
Ez egy valódi tápkimaradásos eset sikeres tesztje; az erase/commit minden
lehetséges időpontjának és a villamos határhelyzeteknek a minősítését nem jelenti.

## Frissítés, 2026-12-08

ST-Link és PCAN-USB már elérhető. MCU: device ID 0x468, flash 128 KiB,
OPTR FFEFF8AA, RDP0. Teljes panelmentés:
`C:/Users/User/Kijelzo-backups/before-can-hardware-20261208/flash.bin`.
Option Bytes módosítás és flashírás nem történt. CAN PA11/PA12-re áthelyezve,
USB-konzol a CAN buildből eltávolítva. TJA1051 modul logikai szintillesztése,
új bekötése és valódi echo teszt még hátravan. A lenti december 7-i hibák
korábbi környezetellenőrzések eredményei.

Későbbi első fizikai próba: a felhasználó kérésére a CAN probe ST-Linkkel
felkerült és a programozó sikeresen visszaellenőrizte. Mentés:
`C:/Users/User/Kijelzo-backups/can-20261208-111627/flash.bin`.
PA12→CTX, CRX→PA11 közvetlenül, szintillesztő nélkül (nem garantált TXD HIGH).
A probe inicializálása sikeres és a küldésszámláló nő, de a PCAN nem vett
keretet, az echo bus-off hibába futott. PCAN+MCU reset után hat másodperc alatt
szintén nulla keret, PCAN státusz 0. **CAN hardverteszt nem sikerült.**
A bootloader továbbra sincs telepítve; OPTR változatlan FFEFF8AA.
A probe alatt az LCD DISP LOW, tehát az üres kijelző normális.

A bekötés ellenőrzése után megismételt valós teszt sikeres (2026-12-08):
PCAN_USBBUS1, 500000 bit/s, hat másodperc alatt hat `0x681` heartbeat,
számlálók 0x003A..0x003F, PCAN státusz 0. Az uploader `--probe` parancsa:
**REAL CAN ECHO PASS: 10/10 PCAN/STM32 round trips**. Az MCU probe_ready=1.
Ez az első fizikai CAN-teszt PASS; bootloader/appindítás/firmware-update és
megszakításos teszt még nincs. Az ID=1 privát konfiguráció és a jelenlegi
CAN apphoz tartozó metaadat helyben előkészítve, gitignore alatt.
Első bootloader-telepítés külön felhasználói jóváhagyásra vár.

A felhasználó későbbi külön jóváhagyásával az első közös bootloader+app
telepítés megtörtént ST-Linken, minden írás verify-ja sikeres. Előtte teljes
mentés: `C:/Users/User/Kijelzo-backups/can-20261208-112608/flash.bin`.
Privát ID/kulcs külön helyi mentése: `Kijelzo-backups/can-device-1-20261208/`.
CAN scan/status/version tényleges válasz: display=1, mode=application,
app_valid=1, failed_boots=0, image_size=21920, version=0x00010000, last_error=0.
ST-Link mailbox olvasható; OPTR továbbra is FFEFF8AA, Option Bytes nem változott.
A fizikai LCD-képre még felhasználói visszaigazolás kell. A teljes CAN update
és megszakításos helyreállítási teszt még hátravan.

## Kezdeti környezetellenőrzés, 2026-12-07

- Helyi projekt: `C:\Users\User\Kijelzo`.
- Külön ág: `feat/can-bootloader`, az eredeti main érintetlen.
- Bootloader, áthelyezett app és külön CAN-echo célprogram lefordítható.
- Algoritmus- és fájlformátum-ellenőrzések futottak, nincs virtuális CAN.
- ST-Link: `No debug probe detected`.
- PCAN: PCANBasic.dll jelen van; megnyitás: `The driver is not loaded`;
  adapterkeresés üres listát adott. Az IPEH-002021 modellt a felhasználó adta meg.
- Transceiver: később TJA1051-re pontosítva; a PA11/PA12-re áthelyezett CAN
  bekötése és szintillesztése még ellenőrizendő. USB-konzol csak a régi buildben.
- **Sem bootloadert, sem más tesztfirmware-t nem írtunk a panelre.
  Nincs valós CAN/LCD/áramkimaradás teszt-PASS.**

Mentés: `C:\Users\User\Kijelzo-backups\before-can-bootloader-20261207.bundle`,
`working-display-20261207.elf` és `.bin`. Ezek a korábbi működő build mentései;
az aktuális panel teljes flashkiolvasása az ST-Link hiányában még nem történt meg.

## Környezet

Windows alatt a PEAK gyári eszközillesztőjét és PCAN-Basic API-t kell telepíteni:
[PEAK driverek](https://www.peak-system.com/quick/DrvSetup),
[PCAN-Basic](https://www.peak-system.com/PCAN-Basic.239.0.html?L=1).
64 bites Pythonhoz 64 bites PCANBasic.dll kell. DLL önmagában nem driver.
A PCAN-View és más CAN-kliensek az első teszt alatt legyenek bezárva.

```powershell
py -3.14 -m venv .venv
.venv\Scripts\python.exe -m pip install -r tools\requirements.txt
.venv\Scripts\python.exe tools\vega_flash.py --diagnose
```

[python-can PCAN dokumentáció](https://python-can.readthedocs.io/en/stable/interfaces/pcan.html).
A csatorna alapértéke PCAN_USBBUS1, az STM32 firmware jelenleg 250000 bit/s.
A host más bitrate-ot elutasít; módosításkor az STM32 bitidőt is át kell számolni.
A relatív timestamp/hiányzó `uptime` figyelmeztetés nem átviteli hiba;
a protokoll saját monotonic időt használ.

## Helyi kódellenőrzés

```powershell
.venv\Scripts\python.exe tools/test_host.py
.venv\Scripts\python.exe -m py_compile tools/vega_flash.py tools/test_host.py
```

A `tools/test_integrity.c` natív PC-s C ellenőrzés, nem bootloader- vagy
CAN-szimulátor. GCC/Clang használatával fordítható a `common/vega_integrity.c`
és a három `ThirdParty/tinycrypt/src/*.c` fájllal, include útvonalak:
`common`, `ThirdParty/tinycrypt/include`. Itt a gép `C:/msys64/ucrt64/bin/gcc.exe`
fordítójával futott; SHA-256 FIPS és HMAC RFC 4231 ismert vektorokat,
CRC32-t, címtartományt és konfiguráció-CRC-t ellenőriz.
Ezek a tesztek nem helyettesítik az MCU flash- és CAN-tesztjeit.

## Grafikus feltöltő

Windows alatt dupla kattintás a projekt gyökerében lévő **Vega CAN feltolto.cmd**
fájlra, vagy:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/open-flasher.ps1
```

VS Code task: **Open CAN Flasher GUI**. Közvetlenül:
`.venv/Scripts/python.exe tools/vega_flash_gui.py`.
Linuxon `.venv/bin/python tools/vega_flash_gui.py`; a rendszer Tkinter
csomagja is szükséges (Debian/Raspberry Pi OS: `python3-tk`).

Az Adapterkeresés a valódi PCAN csatornákat listázza; a Kijelzőkeresés a
buszon lévő Vega eszközöket. A táblázatban kiválasztott kijelző ID-ja kerül
a célmezőbe. Firmware: `build-can/sharp_lcd.bin`; kulcs: az adott készülék
privát `device.json` fájlja. A Feltöltés a meglévő CLI teljes, hitelesített
frissítési folyamatát indítja. A firmware-t előtte külön le kell fordítani.
Az ablak nem telepít bootloadert és nem ír Option Bytes-ot.

A folyamatjelző csak sikeres reboot/verzió/életjel ellenőrzés után lesz 100%.
A háttérfolyamat közben az ablak kezelhető, a megszakítás után teljes update
újrakezdése lehet szükséges. A napló külön fájlba menthető; kulcsértéket nem
naplóz. SocketCAN esetén az interfész előzetes beállítása továbbra is külső lépés.

## Fordítási parancsok

```powershell
# Eredeti, működő, bootloader nélküli app; változatlan kimenet: build-st
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1

# CAN-es bootloader, app és fizikai echo teszt; kimenet: build-can
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build-can.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build-can.ps1 -Target application -Version 0x00010001
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build-can.ps1 -Target bootloader
```

A két fő cél `vega_bootloader.elf` és `sharp_lcd.elf`; frissítési image
`build-can/sharp_lcd.bin`. **A build-st bináris nem CAN-frissítési kép**, más
a kezdőcíme és vektortáblája. Az uploader feltöltés előtt elutasítja.
Normál fejlesztésben növeljük a verziót; a post-update ellenőrzés a képből
kiolvasott verziót várja. A verzió azonossága nem fizikai LCD-ellenőrzés.
Ha `-Version` nincs megadva, a buildscript megőrzi a CMake-ben legutóbb
kiválasztott verziót; friss konfigurálásnál az alapérték 0x00010002.

## 1. Valódi fizikai CAN-echo

Előfeltétel: csatlakoztatott ST-Link/SWD, TJA1051 helyes tápja, S LOW, szintillesztés,
közös GND, két lezárás, PCAN driver. Részletes bekötés: [BOOTLOADER.md](BOOTLOADER.md).
CAN PA11/PA12-n, PB8 nincs bekötve CAN-re; MCU USB-adatkábel kihúzva.
Bootbeállításokat kiolvassuk, nem módosítjuk. A flash script további
kiolvasással ellenőrzi a 128 KiB flashméretet, 0x468 device ID-t és az RDP0-t.

Az echo program átmenetileg lecseréli az eredeti programot. Csak a felhasználó
jóváhagyása és a fizikai feltételek ellenőrzése után:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/flash-can.ps1 -Target probe -ApprovedFirstInstall -CanPhysicalLayerVerified
.venv\Scripts\python.exe tools/vega_flash.py --backend pcan --channel PCAN_USBBUS1 --probe
```

A script minden flashírás előtt teljes 128 KiB backupot és bootbeállítás-
kiolvasást készít külön időbélyeges `Kijelzo-backups/can-*` mappába.
Az `--probe` tíz valódi kétirányú echo egyezés után ír PASS-t.
Ez az első teszt, nem egy szoftveres CAN-szimulátor.

## 2. Első bootloader-telepítés, KÜLÖN jóváhagyással

Csak sikeres fizikai echo és a build/linker/protokoll ellenőrzése után.
Offline készítsünk ID-t és saját kulcsot az aktuális, lefordított apphoz:

```powershell
.venv\Scripts\python.exe tools/vega_flash.py --display 1 --firmware build-can/sharp_lcd.bin --provision provisioning/display-1
```

A mappa `device.json`, `config.bin`, `metadata.bin` fájlokat kap. **Privát kulcs,
ne kerüljön GitHubra!** A könyvtár gitignore alatt van. Külön biztonsági mentés
kell róla. Minden kijelző saját ID-t és kulcsot kap; ugyanaz az app bináris.
A generátor létező identitásfájlokat nem ír felül.

Jóváhagyott első telepítés:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/flash-can.ps1 -Target bootloader -Display 1 -ProvisionDirectory provisioning/display-1 -ApprovedFirstInstall -CanPhysicalLayerVerified
```

Ez egyszerre telepíti a bootloadert, identitást, áthelyezett appot és érvényes
metaadatot. Nincs mass erase, Option Bytes vagy RDP írás. A művelet a bootloader
első írása előtt is megszakadhat ellenőrzési hibával. Az első install közbeni
áramkimaradás SWD-s helyreállítást igényelhet; a CAN-es recovery a sikeresen
telepített bootloaderre és identitásra épül.

Utána CAN scan, status, version, reset utáni appindulás és a fizikai LCD
ellenőrzése szükséges. A megfelelő kép megjelenését a felhasználó igazolja.

## 3. ST-Linkes alkalmazásfrissítés

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/flash-can.ps1 -Target application -Display 1 -ProvisionDirectory provisioning/display-1 -CanPhysicalLayerVerified
```

Csak a megfelelő, már telepített bootloader és azonos identitás mellett fut.
Nem írja a bootloadert/configot. Metaadatot előbb érvénytelenít, új app után
írja vissza. A régi `scripts/flash.ps1` továbbra is az eredeti önálló appot
telepíti, **lecseréli a bootloadert**; CAN rendszerben erre csak tudatos
visszaállításkor van szükség.

ST-Link demóadat a CAN buildhez:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/send-demo.ps1 -BuildDirectory build-can -Awa -45 -Aws 18.2
```

Mindig a ténylegesen feltöltött firmware-rel egyező ELF-et válasszuk.

## 4. Normál CAN-frissítés Windows/PEAK

```powershell
.venv\Scripts\python.exe tools/vega_flash.py --backend pcan --channel PCAN_USBBUS1 --scan
.venv\Scripts\python.exe tools/vega_flash.py --backend pcan --channel PCAN_USBBUS1 --display 1 --status
.venv\Scripts\python.exe tools/vega_flash.py --backend pcan --channel PCAN_USBBUS1 --display 1 --version
.venv\Scripts\python.exe tools/vega_flash.py --backend pcan --channel PCAN_USBBUS1 --bitrate 250000 --display 1 --key provisioning/display-1/device.json --firmware build-can/sharp_lcd.bin
```

Folyamat: status/verzió → hitelesített ENTER → bootloader megvárása → új
hitelesített session → START → DATA/ACK → VERIFY → FINISH → hitelesített
REBOOT → appmód és image-verzió ellenőrzése → 5 s életjel → ismételt státusz.
Csak ezután jelenik meg `CAN UPDATE VERIFIED`. Ez nem jelent fizikai kijelző-PASS-t.

Exit code: 0 siker, 2 paraméter/fájl, 3 backend/driver, 4 timeout/nincs eszköz,
5 protokollhiba, 6 NACK/hibás nyugta, 7 update utáni hibás állapot/verzió,
130 felhasználói megszakítás. Részletes NACK-kódot is kiírja.

## 5. Megszakított frissítés próbája

Csak az előző tesztek sikere után, mentéssel:

1. Indítsunk teljes CAN update-et, a DATA fázis közben Ctrl+C vagy CAN megszakítás.
2. Állítsuk helyre a buszt; reset/tápki-be után scan/status: bootloader látszódjon,
   az app legyen érvénytelen. A konfiguráció ID-ja maradjon ugyanaz.
3. Teljes frissítést újraindítani, appverziót és LCD-t ellenőrizni.
4. Külön próba reset/tápmegszakítással az erase/program/commit fázisban;
   bootloader reachability, ECC-hibakezelés, újrafeltöltés ellenőrzése.
5. Watchdog és három egymást követő hibás appindulás külön valós teszt.

Nincs A/B rollback; félbeszakadt új kép esetén CAN-en újra kell tölteni.

## Linux / Raspberry Pi

Az adapter típusa nincs kódba kötve. A Linux által támogatott CAN-interfész
külön üzembe helyezendő. Példa, meglévő `can0` esetén:

```bash
sudo ip link set can0 down
sudo ip link set can0 type can bitrate 250000 restart-ms 100
sudo ip link set can0 up
ip -details -statistics link show can0
python3 -m venv .venv
.venv/bin/python -m pip install -r tools/requirements.txt
.venv/bin/python tools/vega_flash.py --backend socketcan --channel can0 --scan
.venv/bin/python tools/vega_flash.py --backend socketcan --channel can0 --bitrate 250000 --display 1 --key provisioning/display-1/device.json --firmware build-can/sharp_lcd.bin
```

A Python program nem hív `ip link`-et és nem állítja át a SocketCAN bitrate-ot.
Linuxon a build normál CMake+Ninja+arm-none-eabi eszközökkel végezhető;
a mellékelt PowerShell build wrapper a Windows ST bundle-t keresi.

## VS Code / Codex

Taskok a `.vscode/tasks.json` fájlban. Az eredeti két task megmarad.
CAN feladatoknál a display ID, csatorna és kulcsútvonal bekérhető.
Az első telepítés taskja kézi jóváhagyást és fizikai ellenőrzést kér;
**Codex csak a külön felhasználói jóváhagyás után indíthatja.**

CLI megfelelőik: `scripts/build-can.ps1`, `scripts/can.ps1 -Action scan|status|update`,
és a külön, korlátozott `scripts/flash-can.ps1`. Normál CAN update sosem indít
ST-Link telepítést. Az agent a kilépési kódot és a post-update státuszt is
ellenőrizze; hardver elérhetetlenség esetén ne állítson sikeres hardvertesztet.
