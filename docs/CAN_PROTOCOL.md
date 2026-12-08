# Vega CAN protokoll, 1. változat

Állapot: fejlesztői implementáció, valódi PCAN-USB/STM32 hardveren kipróbált
frissítéssel és megszakított átvitel utáni helyreállítással. Részletek: FLASHING.md.
Classic CAN, 11 bites azonosítók, 500000 bit/s, kizárólag 8 adatbájtos DATA
frame-ek. A firmware bitideje HSI16/PCLK1-ről: prescaler 2, TSEG1 13,
TSEG2 2, SJW 2, mintavétel 87,5%. CAN FD és RTR nincs.

## Azonosítók és keretezés

| CAN ID | Jelentés |
|---|---|
| `0x600` | Csak olvasható DEVICE_DISCOVERY broadcast |
| `0x600 + display_id` | Karbantartási kérés |
| `0x680 + display_id` | Karbantartási válasz |
| `0x400 + display_id` | Normál műszeradat, külön formátummal |

`display_id=1..63`; egy buszon minden azonosító különböző legyen.
Az ID és a készülék saját 256 bites kulcsa a konfigurációs flasholdalon van.
A broadcast felismerés válaszát az ID × 2 ms késleltetés szórja szét.
A firmware binárisa nem tartalmaz készülékazonosítót vagy közös alapkulcsot.

Karbantartási frame: `[version=1:u8, opcode:u8, sequence:u16LE, payload:4]`.
Többbájtos egészek little endian. Kontrollüzeneteknél a sequence a négybájtos
darab sorszáma, nullától. A fogadó csak hiánytalan, sorrendben érkező
kontrollüzenetet hajt végre. Újrakezdés sequence=0-val. Kontrollframe-ek között
a host 5 ms szünetet tart az alkalmazás polling RX-kezelése miatt.
Egy kijelzőt egy időben egy feltöltő kezelhet.

## Parancsok

| Opcode | Parancs | Kérés payload összesen | Válasz |
|---|---|---:|---|
| 1 | DEVICE_DISCOVERY | 0 | 16 bájt állapot, opcode 1 |
| 2 | GET_STATUS | 0 | 16 bájt állapot, opcode 2 |
| 3 | GET_VERSION | 0 | 4 bájt futó programverzió |
| 4 | CHALLENGE | 0 | 16 bájt hardveres RNG nonce |
| 5 | ENTER_BOOTLOADER | 32 bájt HMAC | ACK, majd app esetén reset |
| 6 | START_UPDATE | 48 bájt manifest + 32 bájt HMAC | ACK, csak törlés után |
| 7 | DATA | 4 bájt firmware | ACK, következő sequence u32 |
| 8 | VERIFY | 0 | ACK/NACK, teljes flash CRC+HMAC |
| 9 | FINISH_UPDATE | 0 | ACK/NACK, végleges metaadat commit |
| 10 | REBOOT | 32 bájt HMAC | ACK, majd reset |
| 112 | ACK | — | 4 bájt eredmény, DATA esetén következő sorszám |
| 113 | NACK | — | 4 bájt hibakód |

Payload nélküli kérésekben a frame négy payload bájtja nulla, sequence=0.
A többframe-es válasz darabjainak sequence-e 0..N-1. ACK/NACK sequence=0;
DATA ACK/NACK sequence-e a beérkezett DATA sequence értéke.

Állapot: `mode:u8 (1 bootloader,2 app), provisioned:u8, app_valid:u8,
failed_boots:u8, image_size:u32, running_version:u32, last_error:u32`.
A futó appot a bootloader már ellenőrizte; app módban nincs minden
állapotlekérdezésnél ismételt teljes flashhash. Verzió numerikus uint32,
alapérték `0x00010000`. Alkalmazásban a `VEGA_APP_VERSION` CMake paraméter
állítja, a bináris `+0x200` offsetjén magic+verzió mező van.

Manifest: `address:u32, size:u32, crc32:u32, version:u32, image_hmac:32`.
`address` kizárólag `0x08008000`, `size` legfeljebb 94208 bájt.
CRC32: IEEE/reflected, polinom `0xEDB88320`, init/final XOR `0xFFFFFFFF`,
ellenőrzővektor `123456789 → CBF43926`. Csak a tényleges image bájtjai számítanak.

Hibakódok: 1 hibás frame, 2 hitelesítési hiba, 3 hibás állapot,
4 cím/méret, 5 flashírás, 6 integritás, 7 sorszám, 8 timeout,
9 nincs készülékkonfiguráció. A hibátlan ACK értéke nulla, kivéve DATA.

## Hitelesítés

HMAC-SHA256, minden eszközhöz külön, véletlen 32 bájtos kulccsal.
A kulcsot az első, ST-Linkes konfiguráláskor telepítjük, CAN-en nem olvasható.
A Python kulcsfájl privát, verziókezelésből kizárt könyvtárban marad.

Kérés-HMAC bemenete az alábbi bájtok összefűzése:

```
ASCII("VEGA1") || display_id:u8 || opcode:u8 || nonce:16 || payload
```

ENTER és REBOOT payloadja üres. START esetén a teljes 48 bájtos manifest.
Nonce a CHALLENGE válasza, öt másodpercig él, az első hitelesítési
kísérlet elfogyasztja. Újraküldött hitelesített kontrollüzenet előtt új
nonce kell. A nonce az STM32 RNG-ből jön, hibás RNG esetén nincs belépés.

Image-HMAC:

```
HMAC-SHA256(key, ASCII("VEGAIMG1") || manifest_első_16_bájt || firmware)
```

START csak hitelesített ENTER utáni bootloaderben írhat flash-t, és maga is
hitelesített. DATA/VERIFY/FINISH csak az így létrejött munkameneten belül
érvényes. Sorszám- és CRC-ellenőrzés mellett az image-HMAC végleges ellenőrzése
megakadályozza módosított kép érvényesítését. A kérés-HMAC és az image-HMAC
eltérő tartományjelölést használ. CRC önmagában nem hitelesítés.

Ez buszos kérés-hitelesítés, nem fizikai támadás elleni védelem: RDP0 mellett
SWD-n a kulcs olvasható. Nincs titkosítás, válasz-MAC, antirollback vagy
buszos DoS-védelem. A jogosult kulcs birtokosa korábbi aláírt verziót is
telepíthet. Produkció előtt külön biztonsági felülvizsgálat szükséges.

## Átvitel, timeout és megszakítás

DATA négy bájtonként stop-and-wait. A sequence `offset/4`, max. 23551,
így a teljes alkalmazás elfér uint16-ban. Az utolsó frame hiányzó bájtjai FF.
Flashírás 8 bájtos doublewordönként történik. Az utolsó négybájtos fél
VERIFY során kap FF kitöltést; CRC/HMAC a kitöltést nem tartalmazza.

Elveszett DATA ACK esetén ugyanaz a frame újraküldhető; a készülék az utolsó
már fogadott frame-et újra nyugtázza, újabb írás nélkül. Eltérő vagy régi
sorszám NACK. Sikeres VERIFY/FINISH ismétlése szintén nem ír újra.
Host timeout alapérték 3 s, retry 3; START esetén ez magában foglalja az
érintett flasholdalak törlését is. Hitelesített parancs timeoutja után a host
friss nonce-szal ismétel. START ismétlése újrakezdi a teljes frissítést.

30 s munkamenet-inaktivitás megszünteti az írási jogosultságot és az átvitel
állapotát. A bootloader helyreállítási módban marad. Folytatás helyett új,
teljes START+DATA átvitel kell. ENTER önmagában nem töröl. START először a
metaadatoldalt törli; FINISH csak a teljes flashkép ellenőrzése után commitol.

Minden resetnél a flashben lévő méret, vektorok, info/verzió, CRC és HMAC
újra ellenőrződik. Félig írt alkalmazás nem indul. Áramvesztés után az új
ENTER+START biztonságosan elölről kezdi az átvitelt. Ez a viselkedés még
valós megszakításos hardvertesztet igényel.

## Műszeradatok

Külön ID `0x400+display_id`. Nyolcbájtos frame:
`[version=1, cycle:u8, field:u8, reserved=0, value:i32/u32LE]`.
Mind a nyolc mező azonos cycle értékkel, egy másodpercen belül érkezzen.
Csak teljes, érvényes adathalmaz rajzolódik ki. A mezősorrend a meglévő
`BoatDemoData`: AWA fok (signed), AWS tized knot, TWS tized knot, SOG tized
knot, COG fok, XTE század NM (signed), távolság tized NM, waypoint szám.
Tartományok a meglévő kijelzőkódban. Nincs ACK és nincs hitelesítés;
ezek a frame-ek nem vezérelhetnek flashírást/resetet.
A jelenlegi teljes képernyős SPI-rajzolás blokkoló: kezdetben legfeljebb
1 teljes adatciklus/s és legalább 5 ms frame-köz ajánlott. Nagy forgalmú
hajóhálózatra csak külön terhelési teszt után köthető.

## Első fizikai teszt

`vega_can_probe.elf`: nem bootloader, a flash elején futó külön echo teszt.
ID 1, kérés `0x601`, válasz `0x681`, opcode `0x20`, sequence 0, négy
tetszőleges payload bájt visszhangja. Nem kezel frissítést és nem ír flash-t.
A host `--probe` tíz véletlen echo kört ellenőriz valódi adapteren.

A probe automatikusan másodpercenként küld egy saját tesztkeretet is:
standard ID `0x681`, DLC 8, `01 21 countLO countHI 43 41 4E 21`.
Az utolsó négy bájt ASCII `CAN!`, a 16 bites számláló minden kísérletnél nő.
Ez saját diagnosztikai keret, nem NMEA2000 üzenet. Bus-off esetén a probe
másodpercenként megpróbálja újraindítani a CAN-t. Ez csak a probe célban van,
az app és a bootloader nem küld ilyen periodikus tesztforgalmat.
