# BKOS-app (GitHub Pages) — ontwerp

Doel: één webapp, gehost op GitHub Pages, die een BKOS-boordcomputer bedient via Bluetooth én WiFi,
zonder dat de gebruiker op het netwerk van de boordcomputer hoeft te zitten of een IP-adres moet kennen.
Werkt op Windows (Chrome/Edge), Mac (Chrome), Android (Chrome) en iPhone (Bluefy).

## Eisen
- Alles wat de eigen webapp van de boordcomputer (`webapp.ino`, `webapp_html.h`) kan.
- De boordcomputer meldt wat er aangesloten is, de vaarmodus en de lichtstand (aan/uit/auto).
- Automatisch vinden. Bij meerdere computers: alleen **masters** tonen, gebruiker kiest.
- Slaves bedienen via de gekozen master (ESP-NOW, bestaande `net_io_*`).

## Waarom twee routes
Een https-pagina mag geen http-apparaat in het LAN benaderen (mixed content) en een browser kan geen
mDNS of netwerkscan doen. Automatisch vinden kan dus alleen via:
1. **Bluetooth (Web Bluetooth)** — lokaal, geen internet nodig. Vindt, en bedient.
2. **Cloudflare-relay** — de boordcomputer verbindt uitgaand met de bestaande Worker; de app praat met
   de Worker (wss). Werkt vanaf elk netwerk, vraagt internet op de boot en sterke authenticatie.

WiFi lokaal: de app leest het IP-adres over Bluetooth uit en stuurt door naar `http://<ip>/`
(de pagina die de boordcomputer zelf serveert).

## Fasering
1. **Firmware: BLE-GATT-server** (S3) die het bestaande JSON-protocol van `bkos_client.ino` tunnelt.
2. **Webapp** `app/` in de repo (GitHub Pages): vinden, kiezen, bedienen via BLE; doorsturen voor WiFi.
3. **Cloudflare-relay** als aanvulling.

## BLE-protocol (contract firmware ↔ webapp)
- Service-UUID `b4b05a01-5d3e-4c6b-9a77-0c4b05000001`.
- Characteristics: `…0002` RX (write / write-no-response, app → boordcomputer), `…0003` TX (notify),
  `…0004` INFO (read, JSON: naam, boot, modus, ip, versie).
- Adverteert de service **alleen** als `net_modus` MASTER of STANDALONE is. De Web Bluetooth-keuzelijst
  filtert op die service, dus slaves verschijnen niet.
- Berichten zijn dezelfde JSON-regels als op de WebSocket (poort 8080), inclusief `auth` met pincode
  en de niveaus eigenaar/gast. Lezen is publiek zoals nu; schrijven vereist `auth`.
- Framing: elk BLE-pakket = 1 byte vlag (`1` = er komt meer, `0` = laatste stuk) + payload. De
  payloadgrootte volgt de onderhandelde MTU (min. 20 bytes). De ontvanger plakt de stukken aan elkaar.
- Eén BLE-client tegelijk. Verzenden gaat via een wachtrij in de loop (niet-blokkerend).
- Firmware: `_ws.sendTXT(num, …)` / `broadcastTXT` in `bkos_client.ino` worden `_tx(num, …)` / `_bc(…)`;
  `num == WEBSOCKETS_SERVER_CLIENT_MAX` is de BLE-client.

## Bekend risico (eerst oplossen)
Op ESP32 core 2.0.17 is `BLEDevice::init()` bij het opstarten uitgeschakeld (commit `cf8c22d`, "Route A"):
het toestel hing toen bij het booten, met als verdachten `victron_setup()`, de WebSocket-server en de
Brug-BLE tegelijk. De echte oorzaak is nooit geïsoleerd; later bleek de WebSocket-revival zelf een
bootlus te veroorzaken (taak 187). Victron-scan en Brug doen op core 2.x daarom nu niets.

Gevolg voor de BLE-server: starten **na** het opstarten, in een eigen taak, achter een instelling die
standaard **uit** staat. Eén hang mag het opstarten nooit kunnen blokkeren. Pas na een test op de S3
gaat dit standaard aan.


## Aanvulling 8 nov 2026: bkos.local, bootkeuze en pincodebewaking
- `bkos.local` is de vaste naam van de eerste master/standalone in het netwerk (mDNS). Een tweede master wijkt uit
  en blijft bereikbaar via de bootkeuze. Elke master houdt via mDNS de lijst van andere masters bij (`GET /boten`).
- De webpagina toont bovenin de boot waarmee je verbonden bent en laat wisselen; via `bkos.local` verschijnt de
  keuze meteen als er meer dan een master is. Pincode en login zijn per boot (ander adres = andere opslag).
- Foute pincodes: zie `BKOS_NUI/pin_bewaking.h` (3 fout = 5 min, dan verdubbeld; 30 fout = zwarte lijst).

## Fase 3 (30 nov 2026): bediening via internet — Cloudflare-relay + Google-inlog

Keuze Brendan: Cloudflare-relay (gratis, geen eigen server); MQTT later als losse extra (Home Assistant).

### Onderdelen
- **Worker `bkos-relay`** (Cloudflare, naast `bkos-meldingen`), code in `server/relay/`.
  - **Durable Object per boot** (`Boot`, sleutel = boot-id): houdt de WebSocket van de boordcomputer en die
    van de app(s) vast en geeft berichten door. WebSocket-hibernation, dus gratis-abonnement.
  - **D1 `bkos-relay`**: boten (id, hash van het apparaatgeheim, naam), eigenaren (uid ↔ boot, niveau),
    koppelcodes (code, boot, geldig tot).
  - **Google-inlog controleren**: de app stuurt een Firebase-ID-token (project `brennycc86-apps`); de Worker
    controleert de handtekening (RS256, publieke sleutels van Google), `aud`, `iss` en de vervaltijd. Geen
    Firebase-server/Cloud Functions nodig.
- **Firmware `bkos_online.ino`**: één uitgaande `wss`-verbinding (WebSocketsClient, links2004) naar
  `/apparaat`, met boot-id + apparaatgeheim (eenmalig aangemaakt, NVS). Alleen als ONLINE TOEGANG aan staat.
  Berichten van de relay: `{"c":<klant>,"m":<bericht>}` → precies als een WebSocket-klant van de lokale
  webapp afgehandeld (virtueel klantnummer, zoals de BLE-klant); antwoorden/broadcasts gaan terug met `c`.
  De relay meldt per klant het niveau (`eigenaar`/`gast`) op basis van de koppeling — geen pincode nodig
  voor de eigenaar.
- **App `app/index.html`**: knop "Inloggen met Google" (Firebase JS SDK), lijst "Mijn boten" met
  online-status, kiezen → `RelaySocket` als `BKOS_TRANSPORT` (zelfde rol als `BleSocket`).

### Koppelen ("inloggen op de boordcomputer met Google")
Op het scherm zelf kan geen Google-inlogvenster (geen browser). Daarom koppelen met een code, zoals bij
een tv: CONFIG → VERBINDINGEN → ONLINE TOEGANG → KOPPELEN toont een code van 6 tekens (10 min geldig).
In de app (ingelogd met Google) die code invullen → dit Google-account is eigenaar van deze boot. De
eigenaar kan later anderen uitnodigen (niveaus zoals lokaal: gast/logé/deler/eigenaar).
De lokale webapp (op de boot) kan daarna ook "Inloggen met Google" aanbieden als er internet is.

### Risico's
- **Intern RAM**: TLS (mbedTLS) gebruikt op deze core alleen intern geheugen; een vaste `wss`-verbinding
  kost ±35–45 KB zolang hij openstaat. Intern vrij is normaal ±70 KB (min. gezien 3,7 KB tijdens een
  update). Daarom: alleen verbinden als ONLINE TOEGANG aan staat, verbinding los tijdens OTA/app-installatie,
  en geheugen meten (NETDIAG) vóór dit standaard aan gaat.
- **Veiligheid**: bediening van de boot via internet. Apparaatgeheim alleen als hash in D1; koppelcode
  alleen op het scherm aan boord zichtbaar; elke app-verbinding met een geldig Google-token; de
  boordcomputer vertrouwt alleen zijn eigen relay-verbinding.

## Logboek in BKOS Online connect (9 dec 2026)

Namen (besluit Brendan): **BKOS Online connect** (via internet, voorheen BKOS Brug) en **BKOS Offline connect**
(via het netwerk van de boot). URL's, repo en Worker-namen blijven ongewijzigd.

- Alleen in de app op github.io (`tools/app_logboek.js/.css`, ingevoegd door `tools/maak_app.py`): Google Drive
  kan niet vanaf de http-pagina op de boordcomputer. Te openen via de knop *Logboek* op het startscherm, de link
  *logboek* in de balk als er een boot verbonden is, of `…/bkos/#logboek`.
- **Opslag**: Google Drive van de ingelogde gebruiker, scope `drive.file` (de app ziet alleen wat hij zelf
  maakte). Map `BKOS Logboek` met `logboek.json`; media per tocht in een submap `tocht <datum> <uid>`.
  Drive-toegang via Firebase Google-login met extra scope (`reauthenticateWithPopup`); het toegangstoken geldt
  ±1 uur, daarna één tik op *Google Drive koppelen*.
- **logboek.json**: `{versie:1, gewijzigd, tochten:{uid:{uid, boot, bron:'boot'|'hand', fwId, vertrek, aankomst
  (epoch s), motor_min, van:{ssid,plaats,open}, naar:{…}, tussen:[{t,ssid,plaats}], titel, notitie, media:[{id,
  naam,type,grootte,link}], map, aangepast, verwijderd, gewijzigd (ms)}}, gebeurtenissen:{"t_s_ssid":{t,s,ssid,p,boot}}}`.
  uid van een boottocht = `t<vertrek>_<aankomst>` (dezelfde tocht via Bluetooth en internet = één record).
  Samenvoegen: per tocht wint de nieuwste `gewijzigd`, media en gebeurtenissen worden opgeteld (max 600).
- **Boot**: na `auth_ok` met niveau eigenaar stuurt de app `{"t":"tocht_get"}`; `tochten` en `tocht_nieuw`
  (firmware `tocht.cpp`) worden op uid toegevoegd. Tussenstops = gebeurtenissen 1/6/8 tussen vertrek en aankomst.
  Een door de gebruiker aangepaste boottocht (`aangepast`) wordt niet meer door de boot overschreven.
- **Offline**: IndexedDB `bkos_logboek` (kv: logboek + vuil-vlag; wachtrij: uploads ≤ 200 MB; cache: foto's
  ≤ 15 MB). Uploads: resumable in stukken van 8 MB met voortgang, waarschuwing boven 300 MB, maximaal 5 GB.
- Test: `tools/test_logboek/test.js` (headless, nagebootste boot + Drive).
