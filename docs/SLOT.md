# Elektrische sloten (vanaf 0.2.261229.2; deuren, zones en modi vanaf 0.2.261230.2)

## Model in het kort
- **Elke slot-uitgang is een eigen deur of luik.** Eigen naam (in te stellen), eigen stand (open/dicht), los te bedienen.
- **Het nummer in de naam is de zone** (ruimte), niet meer het slotnummer:
  - `**SLOT` = zone 0 = **algemene toegang** tot de boot (bv. de kajuitdeur).
  - `**SLOT_<n>` (n = 1..16) = zone n, bv. `**SLOT_1` = slaapkamer vooronder, `**SLOT_2` = bakskisten.
  - Meer uitgangen met dezelfde naam = meer deuren in dezelfde zone (bv. drie bakskisten `**SLOT_2`).
- Zones krijgen een naam (bv. "Slaapkamer"). Deurnamen en zonenamen staan op de master.
- Uitgang **AAN = dicht**, **UIT = open**: zonder stroom (lege accu, storing, herstart) gaat het slot open (fail-safe).
- Optionele **voeler**: een **ingang** met dezelfde naam, of met `_v` erachter (`**SLOT_v`, `**SLOT_2_v`).
  Ingang actief = de deur zit echt dicht. Zijn er op één computer meer deuren in dezelfde zone, dan hoort de
  1e voeler (laagste kanaal) bij de 1e deur, de 2e bij de 2e, enz. Bevestigt de voeler 5 s na "dicht" niet,
  dan wordt het hangslot rood en komt er een regel in het logboek.

## Wie mag wat
| Wie | Openen | Afsluiten |
|---|---|---|
| Eigenaar: pincode (4 cijfers), webapp als eigenaar, BKOS Online als eigenaar | alles | alles |
| Boordcomputer (scherm van master of slave) | zone 0 + de zones van die computer + wat de **modus** toestaat; de rest met een code | altijd, overal |
| Gebruiker met een code (6 cijfers) | de zones van die code, volgens de soort (altijd / periode / aantal keer / alleen afsluiten) | de zones van die code |
| Spraak | nooit | ja (deur, zone of alles) |

- Op een boordcomputer zonder toegang tot een deur kun je die toch openen met een **code** van een gebruiker die
  die zone mag, of met de **pincode van de eigenaar** (= alle zones). Die code geldt alleen voor die ene actie.
- Te veel foute codes: blokkade per apparaat (dezelfde teller als de pincode) én 10 foute codes binnen 10 min over
  alles samen → 10 min niemand.

## Modi (omschakelen op het toestel, in de webapp of via BKOS Online)
- **ALLE TOEGANG**: elke boordcomputer opent en sluit alles (alleen aan boord, makkelijk).
- **PROFIEL**: kies een gebruiker door zijn code in te voeren (of kies hem in de lijst). Alle boordcomputers openen
  dan zonder code wat die gebruiker mag (plus hun eigen zones). Buiten dat profiel blijft een code nodig.
  De pincode van de eigenaar als profiel = alle toegang.
- **STANDAARD**: veel gasten aan boord. Een boordcomputer opent alleen zone 0 en zijn eigen zones; voor de rest elke
  keer een code. Afsluiten kan altijd.
- Modus wisselen vraagt de eigenaar (pincode op het toestel, of ingelogd als eigenaar in de webapp/BKOS Online).

## Bediening
- **Hangslot in de statusbalk**: kort tikken = alles dicht (als er iets open is) of alles open wat deze computer
  mag (als alles dicht is). Deuren waar de computer geen toegang toe heeft, worden **overgeslagen**: het overzicht
  opent dan met de melding hoeveel er zijn overgeslagen. Lang indrukken = overzicht.
- **Overzicht (SLOTEN)**: per deur OPEN/DICHT. Mag deze computer een deur niet openen, dan staat er **CODE**: tik
  erop en typ een code of de pincode van de eigenaar. ALLES OPEN opent wat mag; daarna vraagt hij een code voor de rest.
- **ZONES** (7-inch): modus kiezen, zones een naam geven, per boordcomputer aanvinken welke zones hij zonder code
  opent. **CODES** (7-inch): codes aanmaken met zones; met PROFIEL kies je die code direct als profiel.
- Webapp (INSTELLINGEN → TOEGANG, eigenaar): deurnamen, zonenamen, zones per computer, codes. In het slot-venster
  (hangslot in de kop) kiest de eigenaar de modus.
- Generieke wegen (IO-tab, paneelknop, Lua, IO-actie) kunnen een slot fysiek niet schakelen: alleen de slotlogica
  bepaalt de uitgang (`io_drijf_hoog()` → `slot_drijf()`). De IO-tab volgt de regels van een boordcomputer.

## Keuzes die ik zelf maakte (ter controle)
1. **"Computer" = een boordcomputer met scherm** (master of slave). Een telefoon/webapp is geen computer: daar
   werkt de eigenaar-inlog (alles) of een gebruikerscode. Ook in ALLE TOEGANG heeft een telefoon zonder inlog
   dus geen toegang (de hotspot is open).
2. **Zone 0 (algemeen) opent elke boordcomputer altijd**, in elke modus. Een gebruikerscode krijgt zone 0 alleen
   als je hem aanvinkt (standaard: alle zones).
3. **Profiel volgt de regels van die code**: verloopt de periode of is "aantal keer" op, dan valt het profiel weg
   (terug naar de eigen zones). Openen via het profiel telt mee bij "aantal keer". Een code met "alleen afsluiten"
   als profiel geeft geen extra openingen. Wis je de code, dan gaat de modus terug naar STANDAARD.
4. **Code op een boordcomputer geldt voor één actie**, niet als login.
5. **Afsluiten via een code (webapp/internet)** blijft beperkt tot de zones van die code; op een boordcomputer mag
   afsluiten altijd en overal.
6. **De pincode van de eigenaar** die je op een slave intikt, wordt eerst op die slave zelf gecontroleerd (zijn
   eigen pincode); klopt die niet, dan controleert de master hem (de pincode van de master).
7. Deuren krijgen een vast nummer (1..24) in een tabel op de master; dat nummer gebruiken webapp en relay.
   Een nieuwe deur neemt de stand over die er fysiek staat (een dichte deur gaat niet open omdat hij nieuw is).
8. **Oude instellingen** (0.2.261229.2/.3) worden omgezet: oude slotnamen worden zonenamen, oud slot 1
   (`**SLOT` en `**SLOT_1`) wordt zone 0 én 1 in bestaande codes, dichte sloten blijven dicht.
9. **WROOM/CYD**: deuren, namen, hangslot en overzicht werken. Zones, modi, profielen en codes alleen op de 7-inch
   (flash vol). Een CYD als master gedraagt zich als ALLE TOEGANG; een CYD als slave van een 7-inch-master volgt de
   regels van die master, maar vraagt zelf geen code (melding "geen toegang vanaf deze computer").

## Netwerk (master/slave)
- De master beslist en bewaart codes, modus, zones per computer en de deurtabel. Hij stuurt elke 3 s (en meteen na
  een wijziging) de stand, modus en zones naar de slaves, en de namen in delen.
- Een slave vraagt de master (ook met een ingetikte code). Hoort hij de master 30 s niet, dan beslist hij zelf, maar
  alleen over zijn eigen deuren (met de laatst bekende zones/modus, of de pincode van de eigenaar).
- **Let op**: ESP-NOW tussen de boordcomputers is niet versleuteld (dat was al zo voor alle IO). Een code die je op
  een slave intikt, gaat daardoor leesbaar door de lucht naar de master; en wie ESP-NOW-pakketten kan nabootsen,
  kan zich voordoen als slave. Voor de zones is dit een bekende zwakte; versleutelen van ESP-NOW is een aparte taak.

## Toegang voor anderen via internet
- Relay-route `/slot?boot=<id>` (gastenpagina): code invoeren, de deuren in de zones van die code bedienen.
  Vraagt een relay-update (`server/relay/worker.js`, test `server/relay/test/slot_test.mjs`).
- Eigenaar via Online connect (Google, niveau eigenaar) kan alles (ook de modus) zonder relay-update.

## Spraak
Alleen **afsluiten** ("doe de deur op slot", "slaapkamer afsluiten" = alle deuren in die zone). Openen via spraak
wordt geweigerd: een spraakopdracht is niet aan een persoon gebonden en wordt niet bevestigd.
