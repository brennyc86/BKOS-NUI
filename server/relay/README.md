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
