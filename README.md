# Slam tank – ESP32-S3 Modbus RTU → WiFi

Arduino/PlatformIO-projekt med fyra analoga ingångar, lokal webböversikt,
diagnostik och JSON API. Inga simulerade mätvärden eller externa webbresurser.

## Före uppladdning

Vid ny kloning: kopiera `include/wifi_secrets.example.h` till
`include/wifi_secrets.h`. Den lokala filen ignoreras av Git.

Redigera anslutning och inställningar:

1. Fyll i `wifiSsid` och `wifiPassword` i **`include/wifi_secrets.h`**.
   Övriga inställningar finns i `include/config.h`; hostname är `slam-tank`
   och DHCP används.
2. RS485-pinnar enligt din definition: **TX 17, RX 18, DE/RE 21**. Riktningen är
   aktiv hög (DE hög = sändning, låg = mottagning). Kontrollera polariteten om
   kommunikationen inte fungerar. UART1 används, 9600 baud, 8N1, slave-ID 1.
3. **GPIO 47 / CH1 sätts HIGH** före UART-start, enligt ditt andra projekt med
   samma hårdvara. DE/RE sätts LOW (mottagning) före UART-start. Därefter sköter
   Modbus-biblioteket sändningsriktningen. `ch1EnableHigh` kan ändra kanalvalets
   nivå. CAN TX 15 / RX 16 är reserverade; CAN initieras inte.
4. Verifiera analogmodulens floatformat med `/diagnostics`. `wordOrder` väljer
   `HighFirst` eller `LowFirst`; bytes inom varje 16-bitarsregister följer Modbus.
5. MA01-XHXX0400-V2: kanalens jumper ska stå i strömläge. Använd rätt mätområde
   (0–20 eller 4–20 mA) i modulens konfiguration. FC04 `0x0000` ger råa ADC-tal,
   `0x0064` heltal och `0x00C8` 32-bitars floatvärden. Beräkningen använder endast
   floatblocket för ström, inte ADC-värdet eller heltalsblocket. I strömläge är
   utgångspunkten `mA = float * 1 + 0`; ingen extra ADC-skalning görs.
   Modulens egen kalibrering kan påverka värdet: verifiera med kända 4, 12 och
   20 mA och kontrollera ordordning på `/diagnostics` före skarp drift.
   Koden ändrar inte modulens register eller kommunikationsschema.

Tillverkarens [MA01-V2-manual](https://www.ebyte.com/downpdf/2745.html), kapitel
6–7, beskriver jumper, strömområden och register. I modulens 4–20 mA-läge visas
under 3,5 mA som 0 och 3,5–4 mA som 4 mA; programmet kan inte återställa den
upplösning som modulen därmed döljer. Noll mA ger mätfel, inte tom tank.

### Aktivera analoga kanaler

I `include/config.h` styrs kanalerna var för sig:

```cpp
constexpr bool channel1Enabled = true;   // Slam tank
constexpr bool channel2Enabled = false;  // Reserv 1
constexpr bool channel3Enabled = false;  // Reserv 2
constexpr bool channel4Enabled = false;  // Reserv 3
```

Ändra till `true` när en givare ansluts, bygg och ladda upp firmware via USB eller
OTA. Inställningarna börjar gälla efter omstart. Modbus fortsätter läsa alla fyra
kanalers float-, rå- och heltalsregister med samma intervall. Kommunikationsfel
rapporteras även om alla kanaler är avstängda.

Inaktiva kanaler skalas eller mätvärdesvalideras inte. Webböversikten visar
**Ej ansluten**, utan givarfel eller varningar. Diagnostiken visar fortfarande
råregister och avkodat floatvärde om registerblocket har lästs, men markerar
kanalen som **inaktiverad**. Härledda värden som mA, meter och procent visas inte.
I `/api/status` har varje kanal `enabled`; för inaktiva kanaler är mätvärden `null`,
`valid`/`latestValid` är `false` och `stale`/`rangeError` är `false`. Klienter ska
kontrollera `enabled` innan de tolkar mätstatus som ett givarfel.

Med kanal 1 avstängd pausas filtrering, nya historikpunkter, tömningsdetektering,
prognos och automatisk historikgallring. Filer, sparade punkter och tömningar
bevaras i befintligt v2-format; graf och export kan fortfarande läsas.
`history.channelEnabled` visar om bearbetningen är aktiverad. Grafens tidsfönster
utgår då från sista sparade punkten; `/api/history?all=1` exporterar alla kvarvarande
punkter även efter ett långt avbrott. Inga nya mätningar
eller händelser skapas av sparade värden. Vid återaktivering efter omstart börjar
mätningen och medianfiltret med nya svar; gammal filter-/detektorevidens återanvänds
inte. Den befintliga hanteringen av en möjlig tömning under ett avbrott gäller
fortfarande och registrerar inte automatiskt en bekräftad tömning.

### Slamnivå: ström → meter → procent

Konfiguration i `include/config.h`:

```cpp
constexpr float slamSensorRangeM = 5.0f; // 4 mA = 0 m, 20 mA = 5 m.
constexpr float slamTankFullM = 2.0f;    // Preliminär 100 %-gräns.
constexpr float slamTankEmptyM = 0.0f;   // 0 %-gräns.
constexpr float slamLowCurrentToleranceMa = 0.10f; // Tolerans under 4 mA.
```

`levelM = (mA - 4) / 16 * slamSensorRangeM`

`tankPercent = (levelM - slamTankEmptyM) / (slamTankFullM - slamTankEmptyM) * 100`

Med fullnivå 2,0 m: 1,0 m = 50 %, 1,6 m = 80 %, 2,0 m = 100 %, 2,2 m = 110 %,
2,4 m = 120 %. Numerisk visning, historik och tömningsdetektering använder den
obegränsade procentsatsen. Endast den grafiska tankfyllningen begränsas till
0–100 %. Över 100 % ger en tydlig varning och historikgrafen utökar sin y-skala.
0 % motsvarar konfigurerad tomnivå; värden under denna kan bli negativa.
För slamgivaren räknas 3,90–4,00 mA som 4 mA (0 m och med standardtomnivån 0 %),
utan mätfel. Toleransen justeras med `slamLowCurrentToleranceMa`; sätt 0 för strikt
4 mA-gräns. Diagnostiken behåller uppmätt mA. Värden under 3,90 eller över 20 mA
flaggas som signalfel och används inte i historik. Reservkanalerna har strikt 4–20 mA-gräns.

Diagnostiken visar rått Modbus-ADC-värde, floatord, avkodat floatvärde, mA,
vätskenivå i meter och tankprocent. API behåller befintliga fält och lägger till
`levelM`, `latestLevelM`, `overFull` och kalibreringsuppgifter för kanal 1.
De övriga kanalernas beräkningar är oförändrade.

### Kalibrering och historikformat v2

Fullnivån är ännu inte verifierad. Prognosen märks därför som **preliminär** och
beräknar tiden till den konfigurerade 100 %-gränsen. Vid aktuell giltig nivå på
100 % eller högre visas **Gränsen uppnådd**, även om underlaget för trend ännu
inte räcker. Detta anger inte den historiska tidpunkten då gränsen passerades.

V1 sparade bara procent utan känd kalibrering. V2 sparar procent tillsammans med
sensorområde, tom-/fullnivå och float→mA-faktor/offset i varje snapshot och
NVS-spegel. Meter kan därför återskapas utan att ändra storleken på varje punkt.
Vid ny full-/tomnivå räknas punkter, tömningshändelser och kontrollpunkt om till
aktuell skala före prognos/detektering. Exempel: sparade 120 % vid fullnivå 2,0 m
representerar 2,4 m och blir 100 % när fullnivån ändras till 2,4 m. Gamla och nya
procenttal blandas alltså inte som om de hade samma kalibrering. En omkalibrering
skapar inte en tömning. Detektorns tidsgränser, medianfilter och trösklar i
procentenheter är oförändrade. Ändring av sensorområde/faktor/offset tolkas som
korrigering av tidigare konfiguration för samma sensor; ett faktiskt sensorbyte
behöver bedömas separat.

V2 använder `/history-v2-a.bin`, `/history-v2-b.bin` och NVS-nycklarna
`meta2-a`/`meta2-b` i `tank-history`. **V1-filerna `/history-a.bin` och
`/history-b.bin` samt `meta-a`/`meta-b` skrivs aldrig över av denna version.**
De finns som separat arkiv via `/api/history?legacy=1`, med `storageVersion: 1`
och `calibrationKnown: false`. En exportlänk visas när äldre data finns. Arkivet
innehåller alla kvarvarande v1-punkter och tömningar, utan ny gallring eller
antagen omräkning. Det blandas inte med den kalibrerade grafen eller prognosen;
ny kalibrerad historik och tömningsstatistik börjar samlas efter uppdateringen.
NVS kan ge äldre tömningar även om gamla tidsseriefiler saknas.

Partitioner och kapaciteter ändras inte. Vid avbrott under v2-skrivning behålls
föregående giltiga v2-kopia. En äldre v1-firmware efter rollback kan fortfarande
läsa sina egna ursprungliga filer, men ser inte data som tillkommit enbart i v2.
En v2-firmware med annan fullnivå kan läsa samma v2-data och räkna om dem till sin
kalibrering. Exportera v1/v2 innan framtida avsiktlig radering; ingen import finns.

Kortvalet `esp32-s3-devkitc1-n16r8` och USB-flaggorna kommer från
ursprunglig `platformio.ini`. Lokala USB-portar anges i den ignorerade
`platformio.local.ini`. Kortdefinitionen finns även under `boards/` så
projektet inte kräver din globala kopia. Plattform och bibliotek är versionslåsta.
Partitionstabellen är nu `partitions.csv` för LittleFS: 3 MiB app per slot och
10176 KiB filsystem på 16 MiB flash. Verifiera N16R8 mot det fysiska kortet.
OTA använder dessa två programplatser. NVS- och LittleFS-partitionerna är
oförändrade; kalibrerad historik har nu det separata formatet v2 ovan. Webbfilerna i `data/` gzip-komprimeras och bäddas in i firmware vid
varje byggning, utan ändringar i innehåll, design eller befintliga API:er.
Gamla webbfiler i LittleFS lämnas orörda men serveras inte längre.

## Bygg och ladda upp via USB eller WiFi

**Ingen firmware har installerats som del av OTA-implementationen.**
Första installationen behöver göras via USB efter granskning. Exportera gärna
`/api/history?all=1` före första testet. Det finns ännu ingen historikimport.

### WiFi-inställningar och överlämning till ny ägare

Enheten startar det egna nätverket **SlamTank AP** under de första **fem minuterna
efter start**, samtidigt som den försöker ansluta till lokalt WiFi. Därefter stängs
AP:n av helt, medan anslutningen till routern och den vanliga webbsidan fortsätter.
AP:n stängs av även om ingen routeranslutning har lyckats. Starta om enheten för
att öppna en ny femminutersperiod. Ett pågående firmwarebyte får slutföras innan
AP:n stängs av; detta undviker att avbryta uppladdningen.
För att byta vilket nätverk enheten ansluter till:

1. Starta om enheten och anslut telefonen/datorn till **SlamTank AP** inom fem minuter.
   Det är ett öppet WiFi-nätverk
   utan WiFi-lösenord. Välj att stanna ansluten även om det saknar internet.
2. Öppna `http://192.168.4.1/wifi` och logga in med **admin / admin**.
   Länken **WiFi** finns också i det vanliga webbgränssnittet på routerns IP-adress.
3. Ange den nya ägarens nätverksnamn (SSID) och WiFi-lösenord och välj
   **Spara och anslut**. Routern måste erbjuda 2,4 GHz.
4. När anslutningen fått en IP-adress visar panelen **IP-adress från din router**
   adressen och en klickbar länk till översikten. Anslut telefonen/datorn till det
   nya lokala WiFi-nätverket och öppna länken. Spara gärna adressen som bokmärke.
   Under anslutningen visas väntestatus; ingen gammal IP-adress presenteras som ny.
   Om anslutningen bryts vid kanalbytet, anslut till SlamTank AP igen.
   Vid felaktiga uppgifter kan du försöka igen under återstoden av de fem minuterna,
   eller starta om enheten för att få en ny period. Sidan visar återstående AP-tid.

SSID får vara 1–32 byte. Lösenordet får vara 8–63 utskrivbara ASCII-tecken eller
64 hextecken; tomt lösenord betyder öppet nätverk. Ange lösenordet varje gång du
sparar. Det sparade lösenordet skickas aldrig tillbaka till webbläsaren eller Serial.
Inställningssidan och dess API kräver HTTP Digest-inloggning och sparandet kräver
en sidtoken. Inloggningen admin/admin gäller inställningssidan, inte WiFi-kryptering.
AP:n och HTTP-trafiken är okrypterade. Befintlig OTA-policy gäller även på AP:n:
med `otaPasswordRequired = false` är `/update` tillgänglig utan lösenord även där.

Uppgifterna sparas tillsammans i en egen NVS-post och används framför eventuella
standarduppgifter i `include/wifi_secrets.h`. När egen sparad konfiguration saknas
sparar firmware sina giltiga standarduppgifter i NVS. En offentlig firmware kan
även migrera äldre uppgifter som redan ligger i ESP32:s WiFi-drivrutin. Befintliga
ägarinställningar skrivs inte över av denna migrering. Omstart, vanlig
USB-uppladdning och OTA bevarar inställningarna. Ingen automatisk återgång till den gamla routern görs när
sparade uppgifter är fel; starta vid behov om enheten och rätta dem via AP:n.
Sparandet förlänger inte AP-perioden. Mätning och historik fortsätter när
WiFi ändras, utan omstart. AP:n ger ingen internetdelning och har ingen automatisk
inloggningsportal; öppna adressen ovan manuellt. AP och router använder samma
radiokanal. Routerns nät bör inte också använda `192.168.4.0/24`.

**Återanslutning efter uppdatering till v1.0.0:** Den versionen saknar migreringen
ovan och innehåller inga privata standarduppgifter. Om tidigare firmware bara
använde inbyggda uppgifter kan routeranslutningen därför utebli. Starta om enheten,
anslut till **SlamTank AP** inom fem minuter och öppna `http://192.168.4.1/wifi`.
Logga in med **admin/admin**, spara routerns uppgifter och invänta IP-adressen på
sidan. Anslut sedan datorn eller telefonen till routerns nät och öppna den adressen.
Detta kräver ingen flashradering och bevarar historiken.

För hårdvara som ska lämnas vidare, bygg utan inbäddade privata WiFi-uppgifter:

```sh
pio run -e esp32-s3-handover
```

Denna miljö ignorerar `include/wifi_secrets.h`. Filen behöver inte ändras eller
raderas på utvecklingsdatorn. Den byggda `.pio/build/esp32-s3-handover/firmware.bin`
kan installeras via befintlig `/update`, eller med USB-uppladdning av samma miljö.
En ny enhet börjar då med endast AP tills ägaren sparar sina uppgifter.
**Redan sparade WiFi-uppgifter i NVS raderas inte av denna firmware.** På en tidigare
använd enhet: spara den nya ägarens uppgifter via AP:n vid överlämningen. Vid behov
av full radering krävs separat flashradering, som även raderar historiken.

### Lokala lösenord

`include/wifi_secrets.h` är valfria standarduppgifter tills WiFi sparas via webben.
Utan filen kan enheten konfigureras via AP:n. Kopiera `ota_secrets.example.json`
till `ota_secrets.json` och fyll i lokalt om filen saknas. En lokal fil med två
slumpade lösenord har skapats i denna arbetskopia; den ignoreras av Git.

- `arduino_password`: 1–128 tecken ur `A-Z a-z 0-9 _ -` för PlatformIO/ArduinoOTA.
- `web_user` och `web_password`: webbautentisering; inget krav på minsta längd utöver att lösenordet är ifyllt.
  Användarnamn och lösenord tillsammans får vara högst 110 tecken. Användarnamnet
  får inte innehålla kolon. Endast utskrivbara ASCII-tecken stöds i uppgifterna.
- `upload_host`: enhetens DHCP-adress eller `slam-tank.local`. DHCP-reservation i
  routern rekommenderas. mDNS annonseras när ArduinoOTA har startat.

Byggskriptet skapar en header under ignorerade `.pio/`; inga lösenord läggs i
`platformio.ini` eller Git. Utan lokal OTA-fil går projektet att bygga men båda
OTA-vägarna är avstängda när lösenordsskydd är aktiverat. Med aktiverat lösenordsskydd ger en ofullständig lokal fil byggfel. Binärfilerna
innehåller WiFi-/OTA-uppgifter och ska behandlas som privata. Dela inte verbose
uppladdningsloggar eller processkommandon, som kan innehålla OTA-lösenordet.
ArduinoOTA:s vanliga debugutskrift av lösenordet är avstängd i uppladdningsskriptet.

Lösenordsskyddet styrs för **både `/update` och ArduinoOTA** i `include/config.h`:

```cpp
constexpr bool otaPasswordRequired = true;
```

Sätt värdet till `false`, bygg om och installera firmware för att tillåta OTA
utan inloggning/lösenord. Befintliga lösenord i `ota_secrets.json` lämnas kvar men
används inte och bäddas inte in i denna firmware. Filen kan även saknas i det läget;
PlatformIO använder då `upload_port` från `platformio.ini`. Om filen finns används
fortfarande dess `upload_host`. Sidtoken, kontroll av firmware, historiksparning,
filsystemsspärr och rollback gäller även utan lösenord. Alla som kan nå enheten
på nätverket kan då öppna `/update` och uppdatera firmware.

När du ändrar inställningen används den gamla firmwarens lösenordspolicy tills
den nya har installerats. Vid byte från skyddad till oskyddad OTA-version är USB
det enklaste alternativet, eftersom PlatformIO då bygger en version utan
`--auth`. Alternativt kan den nya binären laddas upp via den gamla skyddade
`/update`-sidan. Den nya inställningen börjar gälla efter omstart.

### USB: första installation och återställning

Stäng Serial Monitor. Kontrollera kortets modulmärkning (16 MiB flash, 8 MiB OPI
PSRAM). PlatformIO kan identifiera USB-porten automatiskt. För en fast lokal
port, kopiera `platformio.local.example.ini` till `platformio.local.ini` och ange
`upload_port` och `monitor_port` där. Filen läses automatiskt av PlatformIO och
ignoreras av Git. Lägg aldrig en enhetsspecifik USB-adress i den publika
`platformio.ini`. OTA-miljön använder sitt eget nätverksnamn eller lokal `upload_host`.

```sh
pio run -e esp32-s3-main
pio run -e esp32-s3-main -t upload
pio device monitor -e esp32-s3-main
```

Före **varje USB-uppladdning** läser byggskriptet flash-ID med esptool `flash_id`
och stoppar uppladdningen om exakt 16 MiB inte kan verifieras. Kontrollsteget
skriver inte flash, men kan återställa enheten till bootloaderläge. Ingen fysisk
flash-/PSRAM-verifiering kunde göras i utvecklingsmiljön eftersom ingen seriell
enhet var synlig. PSRAM måste fortfarande verifieras via hårdvara/startlogg.

USB-uppladdning använder samma partitionstabell och raderar inte NVS eller
LittleFS. **Kör inte erase eller uploadfs vid uppdatering.** `uploadfs` och
`uploadfsota` spärras uttryckligen eftersom de skulle skriva över historiken.
Webbgränssnittet behöver ingen separat filsystemsupload. Ett redan fungerande
LittleFS återanvänds; saknat/skadat LittleFS formateras aldrig automatiskt.
Ett helt nytt/tomt kort behöver därför en separat, avsiktlig provisionering av
historikfilsystemet. Det görs inte av OTA-koden eller USB-uppladdningen.

Vid USB-återställning kan BOOT/RESET behövas enligt kortets anvisningar. En vanlig
USB-upload återställer programmet; den är inte ett test av OTA-rollback.

### PlatformIO/VS Code via WiFi

Efter första USB-installationen och fungerande WiFi, ange rätt `upload_host` i
`ota_secrets.json`. I VS Code väljer du Upload under miljön `esp32-s3-ota`, eller:

```sh
pio run -e esp32-s3-ota -t upload
```

Kommandot bygger och laddar upp firmware via WiFi. En ändring av `upload_host`
till enhetens IP-adress används direkt av datorn och kräver ingen ny USB-flashning.

Skriptet skickar automatiskt det lokala ArduinoOTA-lösenordet när
`otaPasswordRequired` är `true`; med `false` skickas inget lösenord. USB-miljön finns
kvar som `esp32-s3-main` och är standardmiljö. Dator och ESP32 behöver kunna nå
varandra: ArduinoOTA använder UDP 3232 och ESP32 ansluter sedan tillbaka till
datorns TCP-port. Datorns brandvägg måste tillåta detta. Använd IP-adress om mDNS
inte fungerar. ArduinoOTA startas om vid WiFi-återanslutning.

### GitHub Release från Diagnostik

På **Diagnostik → Uppdatera från GitHub** väljer du **Sök efter uppdatering** och
sedan **Installera ny version**. Ingen inloggning behövs för GitHub-uppdateringen.
Enheten hämtar senaste publicerade, stabila releasen från `Gnindit/SlamTank`.
Repot och releasefilen måste vara offentliga. Utvecklingsversioner kan installera
en stabil release; versionsmärkta byggen accepterar bara en nyare version.
Taggarna ska vara `v1.0.0`, `v1.0.1` osv. Utkast och prereleaser används inte.

Enheten behöver routeranslutning, internetåtkomst och synkroniserad tid för HTTPS.
Sökningen kör i en bakgrundsuppgift medan mätning/historik fortsätter. Under själva
installationen sparas väntande historik, mätningen pausas och webbsidan visar status
och nedladdningsförlopp. WiFi-inställningar och historik bevaras. Automatisk omstart
och befintlig OTA-hälsokontroll/rollback används efter lyckad installation.

GitHub bygger och bifogar firmware automatiskt när du publicerar en release:

1. Öppna **Releases → Draft a new release** på GitHub.
2. Skapa en ny tagg, t.ex. **v1.0.0**, med senaste **main** som mål. Taggen måste
   innehålla `.github/workflows/firmware.yml`; gamla taggar på äldre kod får inte
   automatiskt den nya byggfunktionen.
3. Ange titel/anteckningar, välj senaste release och lämna prerelease avmarkerat.
4. Välj **Publish release**. Under **Actions → Firmware** visas byggning/tester.
5. När körningen är klar finns **slamtank-esp32s3.bin** och **SHA256SUMS** under
   release Assets. Då kan SlamTank hitta och installera den nya versionen.

Ingen lokal kompilering eller manuell uppladdning av firmware behövs i detta flöde.
Det kräver inga egna GitHub-hemligheter: uppladdningen använder GitHubs tillfälliga
`GITHUB_TOKEN` med skrivrättighet endast i publiceringsjobbet. Byggjobbet kör med
läsrättighet och hämtar ingen lokal WiFi-/OTA-/USB-konfiguration. Beroenden,
firmware, värdtester, version, chip, storlek och checksumma kontrolleras innan filer
bifogas. En push till main eller pull request bygger/testar utan att skapa releaser.
Utkast och prereleaser bifogar inte firmware.

En redan publicerad release kan fyllas på eller byggas om via **Actions → Firmware →
Run workflow**, där du anger dess befintliga tagg i `release_tag`. Körningen hämtar
exakt den taggens kod och ersätter eventuella assets med samma namn. Lämna fältet
tomt för en testbyggning utan uppladdning. Workflowen skapar inte releaser eller
taggar och installerar aldrig något på hårdvaran.

För att i stället bygga och paketera manuellt på datorn:

```sh
SLAMTANK_VERSION=v1.0.0 pio run -e esp32-s3-handover
python3 scripts/package_release.py v1.0.0
```

Skapa sedan själv en release med taggen **v1.0.0** på GitHub och bifoga
**`dist/v1.0.0/slamtank-esp32s3.bin`**. Markera releasen som senaste fullständiga
release. `SHA256SUMS` kan också bifogas för manuell kontroll. GitHubs automatiska
`sha256:`-digest för binärfilen används av enheten; en fil utan digest avvisas.
Källkodsarkiven som GitHub skapar automatiskt räcker inte. De lokala bygg- och
paketeringskommandona publicerar inget och installerar inget på hårdvaran.

Handover-miljön bäddar inte in privata WiFi-standarduppgifter. Paketeringen kräver
matchande version, byggmetadata och SHA-256, rätt ESP32-S3-image samt storlek som
ryms i OTA-partitionen. Den kräver också `otaPasswordRequired = false` för att
utesluta privata OTA-uppgifter. Använd denna miljö för offentliga releasefiler. Uppgifterna
som ägaren sparat i NVS används även efter uppdateringen. Vanliga lokala byggen
utan `SLAMTANK_VERSION` visas som `development`. Versionen som faktiskt körs visas
överst på Översikt, i GitHub-uppdateringssektionen på Diagnostik och på `/update`.
Den läses från firmwarens inbäddade bygginformation, oberoende av senaste GitHub-release.

HTTPS-servercertifikat verifieras mot inbäddade offentliga CA-rötter; osäker TLS
används inte. Endast detta repos releaseadress och GitHubs tillåtna filservrar
accepteras vid omdirigeringar. Filstorlek, ESP32-S3-header och hela SHA-256-digesten
måste stämma innan appen aktiveras. Manuell OTA och GitHub använder samma spärr
så att två uppdateringar inte kan skriva samtidigt. Uppdateringsknapparna skyddas
av en sidtoken men saknar lösenord: alla på det betrodda lokala nätverket kan
starta en uppdatering. CA-rötterna måste hållas aktuella vid framtida certifikatbyten.

Denna funktion måste först installeras en gång med befintlig PlatformIO-OTA eller
`/update`. Därefter kan framtida releaser installeras från Diagnostik.

API-format: [GitHubs release-API](https://docs.github.com/en/rest/releases/releases#get-the-latest-release).

### Webbläsare

Bygg först den firmware som ska laddas upp:

```sh
pio run -e esp32-s3-ota
```

Öppna sedan `http://<IP>/update`. Logga in med `web_user` och `web_password` om
lösenordsskyddet är aktiverat i den firmware som körs. Välj denna fil i filväljaren:

```text
.pio/build/esp32-s3-ota/firmware.bin
```

Sökvägen är relativ till projektmappen. Om du i stället bygger med
`pio run -e esp32-s3-main` väljer du `.pio/build/esp32-s3-main/firmware.bin`.
Använd filen från den byggning du precis gjort och klicka på **Uppdatera**.
HTML, CSS och JavaScript följer med i samma `firmware.bin`.

**Välj inte bootloader.bin, partitions.bin, littlefs.bin eller någon sammanslagen
flashavbildning.** Ingen separat filsystemsupload behövs.

När `otaPasswordRequired` är `true` skyddas både GET-sidan och POST-uppladdningen på servern. Behörighet och en
slumpad sidtoken kontrolleras innan historiken sparas och flashskrivning tillåts.
Endast en firmwarefil per begäran accepteras. Firmware valideras innan nästa
bootplats väljs. Uppdateringssidan ligger också i firmware och kräver inte LittleFS.
HTTP Digest används; transporten är HTTP och ArduinoOTA är inte TLS-krypterad.
Detta är för ett betrott lokalt nät eller VPN, inte direkt internetexponering.
Ingen kryptografisk signering av firmware är implementerad.

### Historik, avbrott och rollback

Innan någon OTA-skrivning påbörjas sparas väntande historik med det aktuella
snapshot-/NVS-formatet. Om sparningen misslyckas avbryts uppdateringen. Mätning och
historikbearbetning pausas under överföring och omstart, vilket kan ge ett kort
mätavbrott. Sparad nivåhistorik, tömningar och metadata lämnas kvar.
Kalibrering ligger som tidigare i `include/config.h`, som inte har ändrats;
den följer med den firmware du bygger. V2 räknar om sparade nivåer till den aktuella
kalibreringen vid uppstart enligt beskrivningen ovan. Framtida ändring av historikformat kräver migrering
som även är kompatibel med den firmware man vill kunna återgå till.

Installerat Arduino-ESP32 2.0.17 / ESP-IDF 4.4.7 har rollback aktiverat i SDK:t.
Kärnans svaga `verifyRollbackLater()` ersätts med en stark C-symbol i projektet,
så `initArduino()` inte godkänner imagen före `setup()`. **Inga framework- eller
bootloaderkällor ändras.** Byggskriptet stoppar bygget om hooken eller nödvändiga
SDK-flaggor saknas; vid en sådan framtida ändring måste lösningen omprövas innan
framework eller bootloader ändras.

En OTA-startad image med `PENDING_VERIFY` får högst 120 sekunder. Loop-watchdog
aktiveras först i `setup()` och en separat timer säkerställer återstart vid
uteblivet godkännande. Godkännandet kräver att huvudloopen kör efter webbserverns
start, minst tio sekunders sammanhängande routeranslutning eller fungerande
SlamTank AP, konfigurerade OTA-uppgifter när lösenordsskydd är aktiverat,
frisk LittleFS/NVS-historiklagring samt rätt flashstorlek och partitioner.
Ingen ny OTA tillåts under prövotiden. NTP eller ett fungerande Modbus-svar krävs
inte, så givarfel inte orsakar firmwareväxling. Kontrollera `ota`-objektet i
`/api/status`, särskilt `pendingVerification`, `enabled` och `flashLayoutOk`.

| Fel | Återställning |
|---|---|
| Avbruten/nätverksfelaktig uppladdning | Aktiv app behålls; ofullständig app aktiveras inte. |
| För stor eller ogiltig image | Uppdateringen avvisas; aktiv app behålls. |
| Reset/krasch före godkännande efter OTA | Bootloader återgår till föregående giltiga app. |
| Varken fungerande AP eller routeranslutning, eller ingen frisk lagring inom 120 s | Timer återstartar; bootloader återgår. |
| Blockerad loop under prövotiden | Loop-watchdog återstartar, om watchdog/system fortfarande fungerar. |
| Fel efter godkännandet | Ingen automatisk rollback; fungerande OTA eller USB krävs. |
| Fel kalibrering, givarfel, felaktiga men giltiga mätvärden | Upptäcks inte av denna hälsokontroll. |
| Hängning före vår `setup()`, trasig bootloader/flash eller permanent strömfel | Ingen generell garanti; USB/hårdvaruåtgärd kan krävas. |

Rollback behöver en tidigare startbar image och en rollback-kompatibel bootloader
på kortet. USB-installationens medföljande bootloader kommer från det kontrollerade
SDK:t. Verkligt strömavbrottsskydd, timeout och byte mellan appplatser måste provas
på kortet innan permanent montering. Rollback återställer app och inbäddad UI;
NVS/LittleFS är gemensamma och rullas inte tillbaka.

### Första hårdvarutest efter granskning

1. Exportera historiken och notera lagringsstatus/antal punkter och tömningar.
2. Installera via USB; kontrollera fysisk flashkontroll, WiFi, mätvärden, historik
   och alla tidigare webbsidor/API:er. Bekräfta att `ota.flashLayoutOk` är `true`.
3. Gör en vanlig WiFi-uppdatering och en via `/update`. Kontrollera bevarad historik,
   uppdaterad UI och att `pendingVerification` blir `false` efter prövningen.
4. Prova fel lösenord, saknad token, fel fil och avbruten överföring. Kontrollera
   att gammal firmware fortsätter och att historiken är kvar.
5. Prova frånvaro av router under en ny images första 120 sekunder. Verifiera att
   AP:n fungerar och att firmware godkänns även utan router. Verifiera separat
   rollback vid utebliven nätverks-/lagringshälsa med USB tillgängligt.

Referenser: [ESP-IDF 4.4.7 OTA/rollback](https://docs.espressif.com/projects/esp-idf/en/v4.4.7/esp32s3/api-reference/system/ota.html),
[PlatformIO OTA](https://docs.platformio.org/en/latest/platforms/espressif32.html#over-the-air-ota-update).

## Läsning och felhantering

Varje normal cykel börjar med FC04, åtta register från `0x00C8` (alla fyra float).
Sedan läses fyra raw-register från `0x0000` och fyra signerade int16 från `0x0064`.
Adresser är nollbaserade. Floatord sätts samman till 32 bitar och kopieras till
IEEE754-float utan aliasing. Raw-värden används endast för diagnostik.

Modbus-bibliotekets `task()` körs löpande utan att vänta på svar. Dess fasta
RTU-timeout är 1000 ms i version 4.1.0; ett compile-time-test kontrollerar att den
matchar `Config::timeoutMs`. Två extra försök görs per felande block med 150 ms
mellanrum. Pollperioden är normalt 30000 ms från cykelstart. Alla tre registerblock läses
varje cykel; perioden är inte en väntetid mellan blocken. Vid fel tar cyklerna
längre tid eftersom varje block har egna återförsök; webbservern fortsätter
betjänas under väntan. WiFi-återanslutning är oberoende av Modbus.

Senaste lyckade registerblock, senaste giltiga kanalvärden och deras monotona
tidsstämplar sparas separat. Tid är sedan uppstart, inte klockslag. 64-bitars
tid från ESP32 undviker `millis()`-omslag efter cirka 49 dygn. Efter 65000 ms är
data gamla; kommunikationsfel flaggas även direkt. Varje diagnostikblock har
egen status och ålder. Vid webbfel behåller webbläsaren värden men markerar dem
inaktuella, även om ESP32 inte längre kan leverera felstatus.

`successes/errors` räknar **enskilda Modbus-anrop**, inklusive återförsök, inte
hela cykler. `lastError` behåller senaste historiska felkod efter återhämtning,
medan `lastResult` avser senaste avslutade anrop. `modbus.connected` avser
floatblocket; raw/integer-status visas separat. API ger `null` före första giltiga
värdet eller för NaN/Inf, aldrig fabricerade nollmätningar.

Webbservern är Arduinos synkrona `WebServer`; den betjänar en HTTP-klient åt gången.
Modbus väntar asynkront, men stora/långsamma HTTP-överföringar kan fördröja loopens
arbete. Denna första version är avsedd för lokal övervakning med få klienter.

## Struktur

- `src/main.cpp`: start och huvudloop.
- `src/wifi_manager.cpp`: AP + station, persistent WiFi-konfiguration och inloggad inställningssida.
- `include/config.h`: GPIO, register, kanal- och historikinställningar.
- `include/wifi_secrets.h`: lokalt SSID/lösenord, ignoreras av Git.
- `include/wifi_secrets.example.h`: mall utan riktiga WiFi-uppgifter.
- `src/modbus_manager.cpp`: tillståndsmaskin, registerblock och återförsök.
- `src/sensor_manager.cpp`: float-avkodning och skalning.
- `src/web_server.cpp`: inbäddade webbfiler, LittleFS-historik, HTTP och JSON API.
- `src/ota_manager.cpp`: OTA, behörighetskontroll och uppskjutet firmwaregodkännande.
- `scripts/ota_build.py`, `scripts/ota_upload.py`: inbäddning och uppladdningsskydd.
- `data/`: responsiv översikt, diagnostik, CSS och JavaScript.
- `test/sensor_test.cpp`: värdområden, floatordning och ogiltiga värden.

## Verifiering

Nivåversionen har kompilerats med PlatformIO för USB och OTA i
arbetskopian med lokala lösenord. Värdtester täcker både aktiverat och avstängt
lösenordsskydd; aktuell version är ännu inte provad på hårdvara.
Float- och skalningstesterna nedan passerar. Webbgränssnittet är inte provat i
webbläsare i denna miljö. Skalningen kan testas på dator:

```sh
g++ -std=c++11 -Wall -Wextra -Werror -Iinclude src/sensor_manager.cpp test/sensor_test.cpp -o /tmp/slamtank-sensor-test
/tmp/slamtank-sensor-test
```

Hårdvarukommunikation är inte verifierad genom en byggkontroll. Vid driftsättning:

- Aktivera respektive kanal i `config.h` innan dess givare/skalning testas.
- Mata 4, 12 och 20 mA: kanal 1 ska visa 0, 2,5 och 5,0 m, dvs. 0, 125 och
  250 % vid fullnivå 2,0 m. Reservkanalerna ska fortfarande visa 0, 5 och 10 bar.
- Kontrollera floatord, raw och int16 på diagnostiksidan mot modulens manual.
- Koppla bort RS485: kontrollera felräknare, bibehållna värden och stale-markering.
- Återanslut: kontrollera automatiskt återupptagen läsning.
- Bryt WiFi: verifiera via Serial att Modbus fortsätter och WiFi återansluter.
- Låt systemet gå längre tid och följ minne/stabilitet vid behov; ingen
  långtids- eller fysisk hårdvarutest har utförts här.

Bibliotekets API: https://github.com/emelianov/modbus-esp8266/blob/master/documentation/API.md

## Permanent nivåhistorik, tömningar och prognos

Den nya modulen använder endast **Slam tank / kanal 1**. Givarens aktuella nivå
hämtas alltid från Modbus; sparad nivå används aldrig som en aktuell mätning.
Befintliga kanaler och Modbus-inställningar är oförändrade.

### Tid och timvärden

NTP startas över befintlig WiFi-anslutning. Datumfunktionerna väntar på en faktisk
NTP-synkronisering **efter varje uppstart**, även om RTC råkar innehålla en tid.
Därefter fortsätter klockan gå vid WiFi-avbrott. Tidsstämplar är Unixsekunder UTC.
Firmware använder `CET-1CEST,M3.5.0/2,M10.5.0/3`; webbläsaren visar uttryckligen
`Europe/Stockholm`, oberoende av datorns tidszon. Svensk sommar-/vintertid ingår.
NTP kräver att någon av de konfigurerade servrarna kan nås (UDP 123); en lokal
NTP-server kan anges i `config.h` om nätet saknar internet.

Varje hel timme sparas första giltiga filtrerade observationen inom 60 sekunder
från timgränsen, med **verklig observationstid**. Ingen retroaktiv nollutfyllnad
sker om givare/klocka saknas eller modulen är avstängd. Normal timmätning är
medianen av fem nya Modbus-observationer med normalt 30 sekunders mellanrum.
Verkliga procentvärden över 100 % och under den konfigurerade nollnivån sparas.
NaN/Inf, inaktuell kommunikation och elektriska mätfel sparas inte.
Historik äldre än 179 dagar gallras. En bakåtställd klocka får inte skriva över
nyare historik. Stora klockhopp bryter detektorns evidens och prognoscykeln.

### Avläsnings- och uppdateringsintervall

- Modbus läser samtliga fyra kanalernas float-, raw- och integerregister var
  **30 sekund**, med befintliga timeout- och återförsöksregler.
- Webbsidan hämtar status var **5 sekund** och visar senaste värdet och dess ålder.
  Värdena förväntas därför vara oförändrade mellan Modbus-cyklerna.
- Filter och tömningsdetektor får varje nytt giltigt floatblock **exakt en gång**,
  via ett sekvensnummer. Samma värde i ett nytt svar räknas som en ny observation;
  återanvändning av ett gammalt svar i huvudloopen gör det inte.
- Medianfiltret innehåller fem observationer. Vid 30 sekunders mätintervall är
  den typiska fördröjningen vid jämn nivåändring cirka **60 sekunder**. Därefter
  krävs två minuters stabil lägre nivå för tömningsbekräftelse. Ingen extra
  detektortimer eller väntan på tolv observationer tillkommer.
- Timhistoriken, minutprognosen och grafens minutuppdatering är oförändrade.

`pollMs`, `webPollMs`, `staleMs` och webbens timeout finns i `config.h`.
`History::medianSamples`, `emptyMinSamples`, håll-/stabilitetstider samt
`observationGapSeconds` styr filtrering och detektering. `observeSeconds` är
härlett från Modbus-perioden för buffertdimensionering, inte en separat timer.
Med standardvärden blir mätdata gamla efter 65 sekunder; kommunikationsfel
visas fortfarande direkt. Webbens kontaktkontroll är separat från mätvärdets ålder.

### Bekräftade och möjliga tömningar

Standardinställningen kräver minst **20 procentenheters minskning** mot en
observerad nivå inom de senaste 30 minuterna. Efter denna minskning krävs minst
fem filtrerade observationer, minst två minuters ihållande lägre nivå samt en
nivå som är stabil inom en procentenhet i två minuter. En normal tiominuterstömning
bekräftas därför först när nivån stabiliserats efteråt. Kortare spikar filtreras.
Efter bekräftelse följer 30 minuters spärrtid mot dubbelregistrering; den
återställs också från den senaste bekräftade händelsen efter omstart.

Händelsen innehåller **bekräftelsetid**, observerad nivå före och filtrerad nivå
efter. Den senaste 20 händelserna behålls. En bekräftelse startar en ny
fyllnadscykel, men äldre nivåpunkter och händelser raderas inte.

En stor skillnad mot senaste sparade kontrollpunkt efter omstart eller längre
mätavbrott markeras som **möjlig tömning** och startar en ny prognoscykel. Detsamma
gäller om en kandidat var sparad när strömmen försvann. Detta registreras aldrig
som en bekräftad tömning. Varningen kvarstår till nästa bekräftade tömning.
En timvis kontrollpunkt kan inte bevisa vad som skett under ett strömavbrott;
en tömning och återfyllning helt mellan två observationer kan inte detekteras.
Även en ihållande felaktig givarsignal kan likna en tömning: trösklarna behöver
verifieras mot verklig drift.

### Prognos

Linjära minsta kvadratmetoden uppskattar nivåökningen i **procentenheter/dygn**
från de senaste 14 dagarna, endast inom aktuell fyllnadscykel. Riktiga UTC-tider
används, så luckor och oregelbundna intervall inte behandlas som jämna timsteg.
Punkter under detekterad tömning används inte. Isolerade extrema punkter mellan
två rimliga grannar utesluts. Oklara trendbrott, stora kvarvarande residualer,
negativ/obetydlig takt eller orimligt snabb ökning ger ingen prognos.

Minst 24 giltiga punkter över minst 24 timmar krävs (med kompletta timvärden
normalt 25 punkter). Därefter beräknas dagar som `(100 - aktuell nivå) / takt`.
Prognosen beräknas om varje minut och visas bara när aktuell mätning och tid är
giltiga. Annars visas **Samlar statistik** eller en konkret statusorsak.
Detta är en extrapolation av uppmätt trend, inte ett garanterat tömningsdatum.

Alla intervall, lagringslängder och detektions-/prognoströsklar finns under
`Config::History` i `include/config.h`. `pointCapacity` och `eventCapacity` är
formatkapaciteter (4320 punkter / 32 händelser), medan retentionen normalt är
179 dagar / 20 händelser. Lagringstiden har utökats från 90 dagar utan att ändra
filformatet eller minnesbehovet; befintlig historik kan läsas vidare. Kapaciteten
rymmer 179 dygn med timvärden och marginal för gränspunkter. Grafen visar fortsatt
30 dagar och prognosen använder 14 dagar; export med `/api/history?all=1` omfattar
hela lagringstiden. Ändra vanliga trösklar fritt; ändring av formatkapaciteter
kräver export och lagringsmigrering. Okända format skrivs inte över automatiskt.

### Lagring och strömavbrott

- LittleFS v2: `/history-v2-a.bin` och `/history-v2-b.bin`, två hela snapshots med
  formatversion, sekvensnummer och CRC32 över headerfält och innehåll.
- En ny snapshot skrivs i den **inaktiva** kopian, stängs och kontrolleras före
  användning. Vid boot väljs senaste giltiga kopian. En avbruten/korrupt skrivning
  kan förlora den pågående uppdateringen, men lämnar föregående kopia tillgänglig.
- NVS/Preferences: namespace `tank-history`, två alternerande CRC-skyddade
  metadata-poster (`meta2-a`/`meta2-b`) med kalibrering, fyllnadscykel, kontrollpunkt och senaste tömningar. Metadata
  finns även i filkopian så att en reset mellan FS- och NVS-skrivning kan hanteras.
- Skrivning sker vid timvärde, ändrad tömningsstatus eller gallring, inte vid varje
  Modbus-avläsning. Bekräftade händelser sparas direkt; övriga uppdateringar och
  felaktiga skrivningar begränsas med `storageRetrySeconds` (60 s).
- Vid läs-/skrivfel visas lagringsstatus i diagnostiken. Om båda historikkopiorna
  är skadade bevaras filerna för återställning; NVS kan återställa händelser och
  metadata, men kan inte återskapa den förlorade tidsserien. Ingen autoformatering.

**Firmwareuppdatering behåller sparad historik när partitioner och format är
oförändrade.** Webbgränssnittet följer nu med firmware. `uploadfs` skulle ersätta
hela LittleFS och radera nivåhistoriken och är därför spärrat i byggskriptet.
NVS-händelserna finns kvar så länge NVS/hela flashen inte raderas. Ingen
historikimport finns i denna version; JSON-export är för arkivering.

Efter omstart: kontrollera **Historik och tid** på `/diagnostics`. NTP ska visa
synkroniserad tid och lagringen OK. Första timvärdet kommer vid nästa hel timme
med giltig nivå. En givare som rapporterar 0 mA ger mätfel och ingen historik.

### Nollställning

OTA och vanlig USB-uppladdning nollställer inte historiken. Radering av hela
flashen tar bort historik, tömningsstatistik och NVS och ingår inte i
uppdateringsförfarandet. Därefter behövs avsiktlig provisionering av LittleFS;
programmet autoformaterar aldrig ett saknat eller skadat filsystem.

### API och export

- `/api/status`: nytt objekt `history` med tidssynk, antal punkter, senaste
  timvärde/skrivning, lagringsstatus, prognos och senaste bekräftade tömning.
- `/api/history`: grafdata för senaste 30 dagarna och de sparade tömningarna.
- `/api/history?all=1`: hela bevarade tidsserien för export. Punkter är
  `[utcSekunder, nivåProcent, fyllnadscykel]`; cykel 0 är utesluten ur prognosen.

```sh
curl --noproxy '*' --fail 'http://192.168.0.186/api/history?all=1' -o tankhistorik.json
```

IP-adressen kan ändras av DHCP. Exporten visar eventuell osparad RAM-data också;
kontrollera `history.unsaved` och `storageOk` i status om beständighet är viktig.

### Kontroller för denna utökning

```sh
bash test/run_host_tests.sh
pio run
```

Värdtester omfattar float/skalning, normal tömning, spikar, långsam minskning,
avbrott, oregelbundna prognosintervall, isolerade felvärden, för lite historik,
NTP-väntan, bakåtställd klocka, retention, senaste 20 händelser, CRC-fel och
avklippt filskrivning med återläsning. Sommar- och vintertidsövergångar jämförs
mot Europe/Stockholm. JSON-export avkodas och JavaScript syntaxkontrolleras.
OTA-tester kör produktionshandlers med simulerad HTTP/flash och täcker autentisering,
sidtoken, sparfel, avbrott, flera filer, filsystemsspärr, godkännande och timeout.
Inbäddade webbfiler avkomprimeras och jämförs byte för byte med originalen.
Kanaltester täcker aktiva/inaktiva kanaler, rådiagnostik, JSON-flaggor,
kommunikationsfel även med alla kanaler avstängda, bevarade historikfiler/NVS,
pausad historik/detektering och neutral webbvisning även vid nätverksfel.
Nivåtester omfattar 4–20 mA → 0–5 m, över 100 %, oförändrade reservkanaler,
tömning/prognos över 100 %, omkalibrering av punkter/händelser/kontrollpunkt och
bevarande/export av v1-filer och NVS.
WiFi-tester täcker inloggning, sidtoken, ogiltiga uppgifter, sparfel utan byte av
aktiv konfiguration, omstart med sparade uppgifter, femminutersgränsen utan avbrott
av routeranslutningen, ny period efter omstart och timerövergång vid millis()-omslag.
GitHub-tester kör produktionshandlers och nedladdningskod med simulerad HTTPS och
flash. De täcker sidtoken, felaktig/saknad release, SHA-256, filstorlek, fel chip,
avbruten fil, omdirigeringar och spärr mot samtidiga uppdateringar. Paketeringen
testas med matchande och felaktig byggmetadata. Värdtesterna kräver OpenSSL:s
utvecklingsbibliotek för SHA-256-referensen. Ingen nätverks- eller hårdvaruinstallation
sker i dessa tester.
Flashfel modelleras i RAM på värddatorn; verkliga strömavbrott, NTP och
långtidsdrift måste fortfarande provas på ESP32.

Tids-API: [Espressifs SNTP-exempel](https://github.com/espressif/esp-idf/tree/master/examples/protocols/sntp).

## Lokal Git

Repot innehåller källkod, PlatformIO-konfiguration, kortdefinition, webbfiler,
tester och dokumentation. WiFi-uppgifter, `.pio/`, `.vscode/`, lokala agentmappar,
loggar, exporter, byggprodukter, `platformio.local.ini`, privata säkerhetskopior
under `.private-backups/` och historikfiler ignoreras av `.gitignore`.
Remote `origin` pekar på `https://github.com/Gnindit/SlamTank.git`.

Efter kloning kan du bygga direkt och ställa in WiFi via AP:n. För valfria lokala
standarduppgifter, skapa den ignorerade WiFi-filen:

```sh
cp -n include/wifi_secrets.example.h include/wifi_secrets.h
```

Fyll därefter i dina uppgifter i `include/wifi_secrets.h`. Lägg inte till filen
med `git add -f`. Färdig firmware innehåller WiFi-uppgifterna och ska därför
inte heller checkas in.
