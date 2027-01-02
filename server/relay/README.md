# bkos-relay

Bediening van een BKOS-boordcomputer via internet (ontwerp: `docs/BKOS_APP_ONTWERP.md`, fase 3).

- URL: https://bkos-relay.brennycc86.workers.dev
- D1: `bkos-relay` (id in `metadata.json`), schema in `schema.sql`
- Durable Object `Boot` (SQLite-backed, gratis abonnement), één per boot

## Plaatsen (zonder wrangler; Node 18 op de ontwikkelmachine is te oud)
```bash
T=<Cloudflare API-token: Workers Scripts Edit + D1 Edit>; A=5070c29007595022005a63857a998208
curl -X PUT "https://api.cloudflare.com/client/v4/accounts/$A/workers/scripts/bkos-relay" \
  -H "Authorization: Bearer $T" \
  -F "metadata=@metadata.json;type=application/json" \
  -F "worker.js=@worker.js;type=application/javascript+module"
```
Laat bij een volgende plaatsing `migrations` weg uit `metadata.json` (of geef een nieuwe `new_tag`):
de migratie `v1` (klasse `Boot`) is al uitgevoerd.

Let op: Cloudflare blokkeert de standaard User-Agent van Python-urllib (fout 1010); de firmware
(`ESP32HTTPClient`, `arduino-WebSocket-Client`) en browsers komen gewoon door.

## Spraakbediening (smarthome fase 1) — uitrollen en terugdraaien
Nieuw in deze versie: `/spraakinstelling` (app, alleen eigenaar) en `/spraak` (Siri), D1-tabel `spraak`,
en in het Durable Object de `s`-frames naar de boordcomputer. Bestaande paden zijn niet veranderd.
`/spraak` neemt een gesproken zin aan (`?zin=`, POST JSON `{"zin":..}` of platte tekst; `?c=` uit fase 1 ook),
haalt `|` en stuurtekens weg, kort in tot 120 tekens en geeft hem door. De relay begrijpt de zin niet zelf:
de boordcomputer ontleedt hem (`BKOS_NUI/smarthome_zin.h`) en beslist wat mag.

Uitrollen:
1. Tabel aanmaken (eenmalig, `CREATE ... IF NOT EXISTS` kan geen kwaad):
   ```bash
   D=<D1-id uit metadata.json>
   SQL=$(sed -n '/CREATE TABLE IF NOT EXISTS spraak/,$p' schema.sql)
   curl -X POST "https://api.cloudflare.com/client/v4/accounts/$A/d1/database/$D/query" \
     -H "Authorization: Bearer $T" -H "Content-Type: application/json" \
     --data "$(python3 -c 'import json,sys;print(json.dumps({"sql":sys.argv[1]}))' "$SQL")"
   ```
2. Worker plaatsen zoals hierboven (zonder `migrations`: de klasse `Boot` bestaat al).
3. Controle: `curl -s https://bkos-relay.brennycc86.workers.dev/spraak?c=licht-wit` → `401 Sleutel klopt niet.`;
   de app en de boordcomputers werken gewoon door (oude firmware negeert `s`-frames, Siri krijgt dan 504).
4. Pas daarna de app (`tools/maak_app.py`, zonder `BKOS_ALLEEN_APP`) en een firmware-beta uitbrengen.

Terugdraaien:
- Snel: Cloudflare-dashboard → Workers → bkos-relay → Deployments → vorige versie → Rollback.
- Of de vorige `worker.js` opnieuw plaatsen: `git show main:server/relay/worker.js > worker.js` en de PUT hierboven.
- De tabel `spraak` mag blijven staan (wordt door de oude worker niet gebruikt); weg met `DROP TABLE spraak`.
- Alleen even uit voor één boot: de eigenaar zet spraakbediening uit in de app; op de boot CONFIG → TOEGANG → SMARTHOME uit.

Lokaal getest (zonder Cloudflare) met een nagebootste D1 (node:sqlite), Durable Object en Google-token:
eigenaar/gast, sleutel maken/vervangen/intrekken, uitzetknop, zin via GET/POST JSON/tekst, lege zin, opschonen, boot offline (503),
boordcomputer weigert (403), oude firmware zonder antwoord (504 na 8 s), max 20 per minuut (429).
De zinsontleding zelf: `g++ -std=c++11 -I BKOS_NUI tools/test_smarthome_zin.cpp -o /tmp/shz_test && /tmp/shz_test`.

## Herverbinden na een herstart aan boord (jan 2027, taak 7mvg1ydc1n5y)
Probleem in de live relay: na een herstart of netwerkhapering aan boord bleef de oude, nooit netjes gesloten
verbinding van de boordcomputer in het Durable Object staan, en `apparaatWs()` nam de eerste uit de lijst = die
dode. De app kreeg "online", maar aanmelding en opdrachten gingen de leegte in, tot Cloudflare de oude verbinding
na minuten zelf opruimde ("ineens lukt het"). Nu: alleen open verbindingen met een recent levensteken
(`getWebSocketAutoResponseTimestamp` van de ping, anders het verbindmoment) tellen, de nieuwste wint, dode worden
gesloten; een alarm (elke 60 s zolang er een boot verbonden is) zet een stille boot in D1 op offline; versturen
naar een net gesloten verbinding geeft geen fout meer maar "offline". Geen schemawijziging.

Uitrollen: alleen de worker plaatsen zoals hierboven (geen D1-wijziging; Durable Object-alarmen hebben geen
migratie nodig). Let op: deze worker bevat ook `/spraak`, `/spraakinstelling` en `/slot`, die nog niet live
staan; daarvoor eerst de tabellen uit `schema.sql` aanmaken (zie *Spraakbediening* stap 1; `CREATE ... IF NOT EXISTS`).
Controle na uitrollen: `/boten` in de app blijft langer dan 2 minuten "online" voor een boot die aan staat
(anders werkt het levensteken niet en moet hij terug), en een herstart aan boord is binnen ±30 s weer bereikbaar.
Test lokaal: `node --experimental-sqlite server/relay/test/herverbind_test.mjs` (de oude worker faalt:
`WORKER=<oude worker.js> node --experimental-sqlite ...`).
