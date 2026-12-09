# LON-kommunikation med BioWIN

Standardadressen är domän `0x54`, subnät `1`, pannnod `60`. En giltig datapunkt uppdaterar samma visning, MQTT-värde eller larmhistorik oavsett om den kom från ett spontant NV-telegram, ett svar på en NV-poll, ett NV Fetch-svar eller ett känt InfoWIN-svar. NV Fetch-svaret bär sitt index och InfoWIN-svaret bär sitt DAP-ID. Båda kan därför avkodas även om själva förfrågan saknas i inspelningen.

## Webbvisning

Öppna `http://biowin-core2.local` från samma lokala nätverk som Core2. Sidan visar översikt, larmlogg och systemstatus och uppdateras automatiskt. Webbvisningen har läsbehörighet. Manuell synk av pannans klocka görs på Core2:s pekskärm.

Fliken **Parametrar** listar alla 51 dokumenterade NV-index för pannans firmware 3.22. Core2 läser dem i tur och ordning medan fliken används, med högst ett LON-lästelegram per sekund totalt. Variabler utan svar visas med streck. Värden med odokumenterat format visas i hex. Skärmen på Core2 släcks efter en minut och väcks av första trycket. LON och webbvisningen fungerar även när skärmen är släckt.

### Pelletsnivå med TF-Luna

Anslut sensorn till Core2:s röda Grove-port A. Koppla TF-Luna TX till GPIO32, TF-Luna RX till GPIO33 och anslut 5 V och gemensam GND. Core2 läser via UART1 med 115200 baud, 8N1. Översikten visar beräknad pelletshöjd i centimeter och procent. Höjden räknas från ett tomavstånd på 55 cm, vilket ger 49 cm pellets vid 6 cm uppmätt avstånd. Procenten visar höjden som andel av 55 cm.

I Home Assistant kan du byta värddelen i den befintliga REST-adressen till Core2:s adress och behålla sökvägen `/distance`. Fälten `distance_cm`, `strength`, `temperature_c`, `ow_temp_c`, `lidar_present`, `fresh` och `last_update_ms` kommer från originalsketchen. `distance_cm` blir `null` när ett värde saknas eller är minst fem sekunder gammalt. Signalstyrkan och TF-Lunas interna temperatur behåller senaste värdet. `ow_temp_c` är alltid `null`.

### Larmlagring

Core2 använder LittleFS i den interna flashen för larmloggen. Ett nytt eller avslutat larm sparas när loggen ändras. Tidigare larmposter läses även från äldre sparfiler. Pelletsunderlag och datatäckning byggs upp på nytt i arbetsminnet efter omstart.

**System → Formatera lagring → Radera och formatera** på Core2:s pekskärm raderar innehållet i lagringspartitionen, inklusive larmloggen. Knappen **Avbryt** lämnar filerna kvar. En tom partition kan initialiseras automatiskt vid start.

## Aktiv läsning och tidssättning

`ENABLE_TX=true` använder den testade **M5 Commu Modified**-kopplingen med RX på GPIO13, TX på GPIO19 och DIR på GPIO14. DIR är låg vid sändning och hög vid mottagning. `ENABLE_TX=false` ger passivt läge. Under **System** visar Core2 antalet skickade telegram.

Core2 använder sin egen nodadress `126` och frågar pannnoden efter värden som saknar ett tillräckligt färskt telegram. Den skickar högst en begäran i sekunden, med en begäran i taget, och återanvänder den passiva avkodningen. Sändningen startar när Core2 har sett giltig busstrafik.

Med `AUTO_CLOCK=true` kontrollerar Core2 pannans klocka efter första NTP-synken, en gång per lokal kalenderdag och vid växling mellan sommar- och vintertid. Vid ett misslyckat försök kontrollerar den klockan på nytt tidigast efter 30 minuter. Det går också att välja **Synka pannans klocka** på fliken **System**. Core2 skickar svensk lokal tid enligt `TZ_RULE`.

Core2 läser först pannans `nvoTime` på index `0x04`. Vid en avvikelse större än fem sekunder eller en tom tidsstämpel läser den konfigurationen för tidsingången `nviTimeSet` på index `0x02`. Skrivningen sker om pannan bekräftar att ingången använder selector `0x0100` utan autentisering. Telegrammet riktas till pannnoden. Därefter verifierar Core2 tiden med ett nytt svar från `nvoTime`. Fliken **System** skiljer på redan korrekt tid, verifierad skrivning och utebliven verifiering. InfoWIN har en egen klocka. [LonScans riktade NV-skrivning](https://github.com/g3gg0/LonScan/blob/master/LonScan/DeviceForm.cs) · [Windhagers tidssättningsselector i praktiken](https://www.mikrocontroller.net/topic/353671#6948157)

## Selectorer och InfoWIN

| Datapunkt | Selector på bussen | InfoWIN DAP-ID | Format |
| --- | --- | --- | --- |
| Panntemperatur | `0x0110` | Okänt | Signerat 16-bitars värde i 0,01 °C |
| Rökgastemperatur | Lärs från pannans NV-konfiguration | `0x09` | 16 bitar i 0,1 K enligt Windhager-observationerna |
| Aktuell effekt | Lärs från pannans NV-konfiguration | `0x0A` | 1 byte i 0,5 % |
| Pelletsmatning | Lärs från pannans NV-konfiguration | Okänt | 16 bitar i 0,1 kg/h |
| Larmkod | `0x0101` | Okänt | 16 bitar, `0xFFFF` hanteras som larmfritt enligt befintligt Windhager-stöd |
| Driftstatus | Lärs från pannans NV-konfiguration | Okänt | Råa statusbyte för BioWIN, displaykod för PMX 2.70 |
| Pannans interna klocka | Lärs från pannans NV-konfiguration | Okänt | `SNVT_time_stamp`, 7 byte |

Ett observerat `Query NV Configuration`-svar (`0x28`) ger riktning och selector. Begäran (`0x68`) ger NV-index. Core2 parar ihop dem på domän, båda nod- och subnätsadresserna, prioritet och transaktionsnummer inom tre sekunder. En okänd eller tvetydig selector ger ingen uppdatering. En bunden pelletsmatningsvariabel kan också avkodas från en uppdatering som adresserar pannan direkt. En sådan uppdatering via gruppadress kräver en verifierad gruppbindning, vilket mottagaren saknar stöd för. `0x0100` är en tidssättning och räknas aldrig som återläst panntid.

Pelletsförbrukning senaste 24 h beräknas som tidigare från färska matningsvärden och giltig lokal tid. Täckningsgraden visar hur stor del av perioden som har underlag.

## NV-index per firmware

Indexen nedan kommer från Windhagers XIF-tabeller i LonScan 0.4.2. Projektet har `BOILER_PROFILE=BioWin322` eftersom pannans styrkort kör 3.22. Den separata InfoWIN-displayen kör 2.50, samma kombination som i de publicerade DAP-inspelningarna. Med `BioWin322` går det att tolka pannans NV-index direkt vid start. För en annan panna kan profilen väljas i `Config.h`. Läget `Auto` väljer tabell när ett `Query ID`-svar från pannans LON-adress bär ett känt program-ID. Vid okänd firmware fungerar de kända selector- och DAP-mappningarna. En observerad konfigurationsläsning kan då även knyta pannans egna index till de två kända selectorvärdena.

| Firmware | Program-ID | Panna | Rökgas | Effekt | Matning | Larm | Status | Klocka |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| BioWIN 3.22 | `90010014030A0551` | `24` | `2A` | `17` | `14` | `05` | `1A` | `04` |
| BioWIN 3.60 | `90010014030A0561` | `24` | `27` | `17` | `13` | `05` | `1A` | `04` |
| BioWIN 4.53/4.54 | `90010014030A0527` / `90010014030A0528` | `24` | `2A` | `18` | `14` | `05` | `1B` | `04` |
| BioWIN 6.24 | `90010014030A0535` | `26` | `2B` | `18` | `14` | `05` | `1B` | `04` |
| BioWIN 6.60 | `90010014030A0538` | `26` | `2A` | `18` | `14` | `05` | `1B` | `04` |
| PMX 2.70 | `90010014010A0507` | `34`, `0F` | `38` | `25` | `1B` | `07` | `10` | `04` |

Alla index i tabellen är hexadecimala. PMX 2.70 använder `38` för `RG_nvoTemp` i XIF-tabellen. MESWiFi behandlar `31` som rökgas på sin installation, medan XIF-tabellen för PMX 2.70 namnger `31` som `NIC_nvoAvgVal`. Därför används bara `38` i den identifierade PMX 2.70-profilen. Forumets uppgift om `0x17` för effekt räcker för att styrka indexet ihop med XIF-tabellen. En selector måste beläggas med ett NV-telegram eller en bindning. LonScan visar om posten är bunden och kan visa det omräknade indexet i selectorfältet för obundna variabler.

Brännarvariabeln `PMX_state` visas med text för publicerade PMX-koder, till exempel `0100` för Standby. Fasen `05xx` omfattar full effekt och modulering. För ännu oidentifierade varianter i den fasen visas **Effektdrift** med råkoden, exempelvis `0503` som observerats på BioWIN 3.22 vid 67,5 % rapporterad effekt. Referensen bygger på en senare BioWIN-version. Övriga oidentifierade koder visas med råkoden. LonScans `B-PLM + V 2.40` har program-ID `9001001C020A0536` och är en separat enhetstyp. Värden som aldrig förekommer på den avlyssnade bussen, eller vars mappning är okänd, visas som okända efter den ordinarie giltighetstiden. Bindningar lärs om från bussens konfigurationssvar efter omstart. [Publicerade PMX-statuskoder](https://github.com/wiesi12/windhager-tools/blob/c2e08768608366ab30a86c273fefa37f81b6b07e/custom_components/windhager_infowin/pmx_state_translation.py)

## Källor och test

- [LonScan 0.4.2, modelltabeller i LonScan.cfg](https://github.com/g3gg0/LonScan/releases/tag/v0.4.2) och [LonScans kod för konfigurationsläsning och NV Fetch](https://github.com/g3gg0/LonScan/blob/master/LonScan/LonDevice.cs).
- [LonDissector](https://github.com/g3gg0/LonDissector/blob/master/LonDissector.lua) och [MESWiFi](https://github.com/g3gg0/MESWiFi/blob/master/src/LON.ino) för bekräftade selectorer och Windhagers dataformat.
- [BioWIN-ägarens effekttelegram](https://www.mikrocontroller.net/topic/353671#6947062), [DAP-effekt, begäran och svar](https://www.mikrocontroller.net/topic/353671#6952545), [rökgassvar och temperaturskala](https://www.mikrocontroller.net/topic/353671#6952549), [pannans firmware i inspelningen](https://www.mikrocontroller.net/topic/353671#6952926) och [PMX150:s observerade NV-konfiguration](https://www.mikrocontroller.net/topic/353671#6948025).
- [LonTalk Protocol Specification 3.0, avsnitt 10.4, 10.7 och 11.7](https://studylib.net/doc/8691304/lontalk-protocol-specification) för NV-telegram, konfigurationsläsning och NV Fetch.

Testerna i `tests/protocol_test.cpp` kan kompileras med en vanlig C++11-kompilator. De omfattar ett verkligt BioWIN-effekttelegram och konstruerade telegram för övriga avkodningsvägar och avvisningsfall.

```sh
c++ -std=c++11 -Wall -Wextra -Werror tests/protocol_test.cpp -o protocol_test
./protocol_test
```
