# Licht en tv bedienen met Siri

Met de app **Opdrachten** (Shortcuts) op je iPhone kun je zeggen:
"Hé Siri, binnenlicht wit" en dan gaat het licht in de boot aan.

Er zijn vijf opdrachten:

| Wat je zegt (voorbeeld) | Opdracht in de link |
|---|---|
| Binnenlicht wit  | `licht-wit` |
| Binnenlicht rood | `licht-rood` |
| Binnenlicht uit  | `licht-uit` |
| Boot tv aan      | `tv-aan` |
| Boot tv uit      | `tv-uit` |

Meer kan niet. De motor, de dynamo en de ingangen kun je zo nooit bedienen.
Dimmen kan ook niet: het licht is wit, rood of uit.

## Eén keer klaarzetten

1. Op de Bootcomputer: **CONFIG → TOEGANG → SMARTHOME** aanzetten.
   Staat dit uit, dan doet de boot niets, wat Siri ook vraagt.
2. Ook daar: **ONLINE TOEGANG** aan (nodig voor bediening via internet).
3. Open **BKOS Online connect** op je telefoon en log in met Google.
4. Tik onder je boot op **spraakbediening**.
5. Tik op **Aanzetten** en daarna op **Nieuwe sleutel**.
6. Tik op **Kopiëren**. Bewaar de sleutel goed (bijvoorbeeld in je wachtwoorden).
   Hij wordt maar één keer getoond.

## Een opdracht maken (doe dit 5 keer)

1. Open de app **Opdrachten**.
2. Tik rechtsboven op **+**.
3. Tik op **Voeg taak toe** en zoek op **URL**.
   Kies **URL-inhoud ophalen** (in het Engels: *Get Contents of URL*).
4. Tik op **URL** en typ:
   `https://bkos-relay.brennycc86.workers.dev/spraak?c=licht-wit`
5. Tik op het pijltje naast de taak. Zet **Methode** op **GET**.
6. Tik bij **Headers** op **Voeg nieuwe header toe**:
   - sleutel: `Authorization`
   - waarde: `Bearer ` en dan je sleutel (er staat een spatie na Bearer).
7. Voeg nog een taak toe: **Spreek tekst uit**. Dan zegt Siri wat de boot antwoordde,
   bijvoorbeeld "Binnenlicht is wit." of "De boot is nu niet online."
8. Tik bovenaan op de naam en noem de opdracht **Binnenlicht wit**. Klaar.

De andere vier maak je het snelst zo: houd de opdracht ingedrukt, kies **Dupliceer**,
verander in de link alleen het stuk na `c=` en geef hem een nieuwe naam.

Tip: noem de tv-opdrachten **Boot tv aan** en **Boot tv uit**. "Tv aan" kent Siri al
voor een Apple TV.

## Wat de antwoorden betekenen

| Siri zegt | Wat er is |
|---|---|
| Binnenlicht is wit / rood / uit, De tv is aan / uit | Gelukt. |
| De boot is nu niet online. | De Bootcomputer heeft geen internet of ONLINE TOEGANG staat uit. |
| Smarthome staat uit op de boordcomputer. | Zet CONFIG → TOEGANG → SMARTHOME aan. |
| Spraakbediening staat uit in BKOS Online connect. | Zet hem aan bij spraakbediening in de app. |
| Sleutel klopt niet. | Sleutel verkeerd overgenomen of ingetrokken. Maak een nieuwe. |
| De boot antwoordt niet. | Oude software op de Bootcomputer, of hij is net bezig met opstarten. |
| Er is geen tv aangesloten. | Er is geen uitgang met de naam `**tv`. |

## Stoppen of sleutel kwijt

- Even niet: zet spraakbediening **uit** in de app. Alles wordt dan geweigerd.
- Sleutel kwijt of telefoon kwijt: tik op **Nieuwe sleutel** of **Sleutel intrekken**.
  De oude sleutel werkt meteen niet meer. Daarna de sleutel in je opdrachten vervangen.
- Op de boot zelf: CONFIG → TOEGANG → SMARTHOME **uit**. Dat wint altijd.

## Aan boord zonder internet

Zit je telefoon op de wifi van de boot, dan kan het ook zonder internet:

- URL: `http://bkos.local/smarthome?c=licht-wit&k=` en dan de **lokale sleutel**.
- De lokale sleutel staat op de Bootcomputer bij CONFIG → TOEGANG (regel SLEUTEL,
  alleen te zien na de pincode). Streepjes mag je weglaten.
- Geen header nodig. Tik je op die regel, dan komt er een nieuwe lokale sleutel
  en werkt de oude niet meer.
- Na 5 foute sleutels gaat de lokale ingang een minuut dicht.

De lokale sleutel en de sleutel uit de app zijn twee verschillende sleutels.
