# Elektrische sloten (vanaf 0.2.261229.2)

## Aansluiten en benoemen
- Een **uitgang** met de naam `**SLOT` (slot 1) of `**SLOT_2` … `**SLOT_16` is een slot.
  Uitgang **AAN = dicht**, **UIT = open**: zonder stroom (lege accu, storing, herstart) gaat het slot open (fail-safe).
- Optionele **voeler**: een **ingang** met dezelfde naam, of met `_v` erachter (`**SLOT_v`, `**SLOT_2_v`).
  Ingang actief = het slot zit echt dicht. Staat een slot op dicht en bevestigt de voeler dat na 5 s niet,
  dan wordt het hangslot rood en komt er een regel in het logboek.
- Namen (max. 15 tekens): CONFIG → BOOT → SLOTEN (pincode), in de webapp INSTELLINGEN → TOEGANG of via Online connect.
- De stand wordt bewaard (`/bkos_sloten.csv`) en na een herstart of stroomuitval hersteld.

## Bediening
- **Hangslot in de statusbalk** (alleen als er een slot is): kort tikken = alles dicht (als er iets open is) of
  alles open (als alles dicht is). Lang indrukken = overzicht per slot met voeler en waarschuwing.
- Op de boordcomputer zelf werkt een slot **altijd, zonder pincode** (ook op een slave; die vraagt het aan de master,
  en beslist zelf als de master 30 s niets van zich laat horen).
- Generieke wegen (IO-tab, paneelknop, Lua, IO-actie) kunnen een slot fysiek niet schakelen: alleen de slotlogica
  bepaalt de uitgang (`io_drijf_hoog()` → `slot_drijf()`).

## Toegang voor anderen
Eén slotcode van 6 cijfers per persoon (los van de 4-cijferige eigenaar-/gastpincode), gehasht bewaard (SHA-256 met zout).
Soorten: **altijd**, **periode** (van–tot; zonder bekende klok wordt openen geweigerd), **aantal keer openen**
(afsluiten telt niet), **alleen afsluiten**. Per code kies je welke sloten. Te veel foute codes: blokkade per apparaat
(dezelfde teller als de pincode) én 10 foute codes binnen 10 min over alles samen → 10 min niemand.
Elke actie komt in het logboek ("slot: Voordeur OPEN door Jan (code, webapp)").

- Lokaal: webapp, hangslotknop in de kop → code invoeren → alleen de eigen sloten.
- Via internet zonder Google-account: relay-route `/slot?boot=<id>` (gastenpagina). **Vraagt een relay-update**
  (`server/relay/worker.js`, test `server/relay/test/slot_test.mjs`).
- Eigenaar via Online connect (Google, niveau eigenaar) kan alles al zonder relay-update.
- Slotcodes (en dus toegang voor anderen) alleen op de 7-inch S3; op WROOM/CYD (flash vol) werken de sloten zelf wel.

## Spraak
Alleen **afsluiten** ("doe de deur op slot", "voordeur afsluiten"). Openen via spraak wordt geweigerd: een spraakopdracht
is niet aan een persoon gebonden en wordt niet bevestigd.
