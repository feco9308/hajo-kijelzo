# STM32G431CBU6 CAN bootloader

Jelenlegi buszsebesség **250 kbit/s**, NMEA vevő alkalmazással. A bootloader
továbbra is a saját hitelesített frissítési protokollt kezeli; NMEA PGN-eket
nem dekódol. [NMEA-vétel](NMEA2000.md).

Fejlesztőág: `feat/can-bootloader`. Valós CAN/boot/app/update és megszakított
átvitel utáni resetes helyreállítás tesztelve; eredmények: [FLASHING.md](FLASHING.md).
Fizikai tápkimaradás a CAN DATA fázisban és utána teljes CAN-es helyreállítás
szintén sikeres. Watchdog-hibabefecskendezés még nincs tesztelve.
A működő, közvetlenül a flash elejéről induló LCD-program továbbra is az
eredeti `scripts/build.ps1` paranccsal készül. A Sharp driver időzítése és
bekötése változatlan. Az új változatot külön `build-can` könyvtárba fordítjuk.

## Memóriakiosztás

Az STM32G431CBU6 category 2, 128 KiB, egy bank, 2 KiB törlési oldalak.
Ne alkalmazzuk a G474 category 3 single-bank 4 KiB-os kiosztását!

| Terület | Kezdőcím | Méret | Oldalak |
|---|---|---:|---|
| Bootloader | `08000000` | 32 KiB | 0–15 |
| Alkalmazás | `08008000` | 92 KiB | 16–61 |
| Metaadat/érvényesség | `0801F000` | 2 KiB | 62 |
| ID és titkos kulcs | `0801F800` | 2 KiB | 63 |

A programozó rutin minden törlés/írás előtt önállóan ellenőrzi a címet.
CAN-en a bootloader, a konfiguráció és az Option Bytes nem írható.
Az alkalmazás vektortáblája `08008000`, `SystemInit` is ezt a VTOR-t állítja.
Kezdő SP `20005700`, SRAM 22 KiB felső 256 bájtja közös NOLOAD resetállapot,
nem kerül .bss törlés alá. Külön 10 KiB CCM nincs használatban.

Konfiguráció (48 bájt): magic `31474656`, ID u32, key[32], CRC32 az első
40 bájtról, reserved u32. Metaadat (64 bájt): magic `314D4656`, reserved,
48 bájtos manifest, CRC32 az első 56 bájtról, pad. További részletek:
[CAN_PROTOCOL.md](CAN_PROTOCOL.md).

## Indulás és helyreállítás

1. HSI16 alapórajel, LCD vezérlőlábak LOW, DISP LOW.
2. Resetforrás és megőrzött SRAM-állapot ellenőrzése, IWDG indítása.
3. CAN és RNG inicializálása, majd teljes appellenőrzés.
4. Legalább 500 ms CAN-figyelés. Hitelesített ENTER esetén recovery.
5. Érvényes app és recovery ok hiányában ugrás; különben CAN-várakozás.

Az IWDG névleges periódusa 32,768 s (LSI-toleranciával változik). Az app a
normál főciklusban frissíti, ezért a hibakezelőben megakadó app újraindul.
Bootloader ugrás előtt `pending=1`. Ha resetkor ez megmaradt, vagy watchdog
reset történt, a hibaszámláló növekszik; három hibánál recovery. A működő
app öt másodperc főciklus-futás után törli a pendinget és hibaszámlálót.
Sikeres új firmware-commit szintén törli a hibaszámlálót, hogy az új app
ismét elindulhasson. Három hibánál a startup kihagyja a régi app flasholvasását
is; a státusz cache-elt érvényességet közöl, így egy hibás kép újraolvashatósága
nem akadályozza a CAN-helyreállítást.
Ez szoftveres életjel, a fizikai LCD-képet nem bizonyítja. A számláló normál
reseteket túlél, hideg tápindítás/BOR törli; nem kopik miatta a flash.

Az app ENTER után SRAM-jelzőt ír és NVIC resetet kér. A jelző csak recovery
belépést kér, nem töröl. Jogosultságot reset után új nonce-szal kell szerezni.
Érvénytelen app vagy félbehagyott update esetén a bootloader nem ugrik.
App indulás előtt leállítja a SysTicket, NVIC IRQ-kat/pending biteket, reseteli
az FDCAN/RNG-t, visszaállítja az órát, áthelyezi a VTOR-t és beállítja az MSP-t.

START törli a metaadatoldalt, majd az új app érintett oldalait. FINISH a
metaadat törzsét írja előbb, az első doubleword érvényességi jelölését utoljára.
Reset után a metaadat CRC-je és a teljes app-HMAC is kötelező. ECCD/NMI esetén
a bootloader elutasítja a sérült flashképet. A reset közbeni flash/ECC
viselkedést a valódi megszakításos tesztben külön ellenőrizni kell.

## CAN és kapcsolódó hardver

PA11 AF9 = FDCAN1_RX, PA12 AF9 = FDCAN1_TX. PB8/PB9 nincs CAN-re használva.
Az Option Bytes változatlan marad; PB8/BOOT0 ne legyen a transceiverre kötve.
A CAN build nem linkeli és nem inicializálja az USB-konzolt. ST-Linkes
vezérlés megmarad. A régi build-st változat továbbra is USB-s.
**Az MCU USB-adatkábelét húzzuk ki CAN használatkor**, mert a D-/D+ ugyanazon
PA11/PA12 vezetékeken van. Táp külön 5 V-ról vagy adatvezeték nélküli kábellel.

TJA1051 modul, feliratok: VCC/GND/CTX/CRX/CANH/CANL/S/NC.
NC és külön VIO hiánya a TJA1051T változatra utal; pontos IC-verzió még
nem igazolt. A VIO nélküli változat 5 V-os logikai tartományú: TXD VIH
minimum 0,7×VCC, ezért 3,3 V közvetlenül nem garantált. Megfelelő gyors,
irányhelyes 3,3↔5 V szintillesztő vagy VIO-s transceiver szükséges.
Ne használjunk ellenőrzés nélkül általános kétirányú I2C-szintillesztőt CAN
TXD/RXD jelekhez. A szoftver nem oldja meg a feszültségszinteket.

| Modul jel | Bekötés |
|---|---|
| CTX | PA12 → 3,3→5 V illesztés → CTX |
| CRX | CRX → 5→3,3 V illesztés → PA11 |
| GND | Közös GND |
| VCC | 5 V |
| CANL | PCAN CANL |
| CANH | PCAN CANH |
| S | GND, normál mód |
| NC | Bekötetlen |

VCC mellé 100 nF kerámia kondenzátor, közel a chiphez.
A szintillesztő TXD kimenete resetkor is recesszív HIGH legyen. CANH–CANL között
120 Ω a busz mindkét fizikai végén; kikapcsolt buszon kb. 60 Ω mérhető.
Modulon meglévő lezárást számoljuk bele. Rövid, sodrott érpár, közös jel-GND.
PCAN-USB IPEH-002021 klasszikus, nem galvanikusan leválasztott adapter.
DB9 CANL=2, GND=3, CANH=7; a csatlakozó nézetét a gyári rajz szerint nézzük.
DB9 9-es lábat ne használjuk tápforrásként.

## Flashvédelem

Javasolt későbbi WRP: bank1 oldalak 0–15 (bootloader), második tartományban
63 (identitás). A 16–62 tartomány maradjon írható. Ez a hibás alkalmazáskód
vagy téves írás ellen további fizikai védelmet ad; a jelenlegi kódbeli
címellenőrzés önmagában nem akadályoz meg rosszindulatú natív appkódot.

WRP alkalmazása **külön jóváhagyás, gyári RM és aktuális Option Bytes
kiolvasása után**, külön művelet. A projekt nem állít WRP-t és nem módosít
Option Bytes-ot. RDP marad 0, SWD elérhető. **RDP Level 2 tilos.**
Nincs CAN-es bootloader-önfrissítés. Nincs automatikus RDP-váltás.

## Elsődleges referenciák

- [ST DS12589 STM32G431 adatlap](https://www.st.com/resource/en/datasheet/stm32g431cb.pdf): memória, RNG, PA11/PA12 AF9.
- [ST RM0440](https://www.st.com/resource/en/reference_manual/rm0440-stm32g4-series-advanced-armbased-32bit-mcus-stmicroelectronics.pdf): category 2 flash, ECC, WRP, FDCAN.
- [ST AN5094](https://www.st.com/resource/en/application_note/dm00442720-migrating-between-stm32f334303-lines-and-stm32g474xxg431xx-microcontrollers-stmicroelectronics.pdf): BOOT0/nSWBOOT0 táblázat.
- [Microchip MCP2561/2 adatlap](https://www.microchip.com/content/dam/mchp/documents/OTH/ProductDocuments/DataSheets/20005167C.pdf): VIO, STBY, lábsorrend.
- [NXP TJA1051 adatlap](https://www.nxp.com/docs/en/data-sheet/TJA1051.pdf): VCC, S, NC/VIO és logikai küszöbök.
- [PEAK PCAN-USB](https://www.peak-system.com/products/hardware/external-pc-interfaces/pcan-usb/?L=1).
