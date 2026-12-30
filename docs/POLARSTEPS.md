# Polarsteps-import in het BKOS-logboek

Polarsteps heeft geen openbare API. Wat wel kan: je eigen gegevens downloaden (AVG/GDPR-export).
Het logboek in BKOS Online connect leest die export helemaal in de browser. Er gaat niets naar een
server, er wordt niet ingelogd en er wordt niets van de Polarsteps-site geschraapt.

## Export aanvragen (voor de gebruiker)

1. Open de Polarsteps-app, ga naar je profiel en tik op het tandwiel (Instellingen).
2. Kies Account (of Privacy) en dan "Download my data" / "Je gegevens downloaden".
   Op de website staat het onder Account settings. Zie ook het helpartikel
   "How can I export a copy of my data?" op support.polarsteps.com.
3. Polarsteps maakt de export klaar en stuurt een e-mail met een downloadlink.
   Dat kan even duren (minuten tot een dag).
4. Download `user_data.zip`. Uitpakken hoeft niet.
5. In BKOS Online connect: Logboek, tab Tochten, "Reis uit Polarsteps importeren",
   en kies `user_data.zip`.

### Zit de reis van het jaar ervoor erin?

De export bevat alle reizen van het account. In het importscherm staat elke reis met naam en datums
(nieuwste bovenaan). Zelf nakijken in de zip: map `user_data/trip/` heeft per reis een submap
`<reisnaam>_<nummer>`; in `trip.json` staan `name`, `start_date` en `end_date` (Unix-tijd).
Staat een reis er niet tussen, dan is hij niet in dit account vastgelegd (of verwijderd).

## Formaat (zoals gezien in openbare voorbeeldexports)

```
user_data/
  user/user.json
  trip/<slug>_<tripid>/
    trip.json        reis + all_steps[]
    locations.json   {"locations":[{"lat":..,"lon":..,"time":<epoch s>}, ...]}  (GPS-spoor)
    media.json       {"media":[{"id","step_id","file", ...}]}   (niet gebruikt)
    <stapslug>_<stapid>/photos/*.jpg, videos/*   (niet gelezen)
```

`trip.json`: `id`, `name`, `slug`, `start_date`, `end_date`, `total_km`, `timezone_id`, `summary`,
`all_steps[]` met `id`, `display_name`, `description`, `start_time`, `end_time` (meestal null),
`is_deleted`, `location {name, detail, country_code, lat, lon}`, weervelden.

Wat er **niet** in zit: nauwkeurigheid van de GPS-punten en het vervoersmiddel per etappe.
Daarom slaat het logboek nauwkeurigheid op als "onbekend" en raadt het vaaretappes.

## Vaaretappes voorkiezen

Etappe = van de ene stap naar de volgende; het spoor = de punten uit `locations.json` tussen die
twee tijden. Score (> 0 = voorgekozen, de redenen staan in beeld):

- mediaan snelheid 3 km/u of meer en 90e percentiel tot 30 km/u: +2 (bootsnelheid)
- 90e percentiel boven 35 km/u: -2; boven 60 km/u: -4 (auto, trein, vliegtuig)
- havens uit de STROMING-lijst (`stroming.cpp`) binnen 3 km van begin/eind: +1 per kant (max +2)
- vaarwoorden in de staptekst (zeil, haven, sluis, anker, ...): +1; landwoorden (auto, trein, fiets, ...): -1
- minder dan 2 km verplaatst: -2; meer dan 250 km in één etappe: -2

Daarna vinkt de gebruiker zelf aan of uit. Import maakt per etappe een tocht met uid
`ps<reis>_<stap>_<stap>`, bron `polarsteps`, track (max 600 punten), afstand volgens de track en de
staptekst. Opnieuw importeren werkt alleen de track bij; eigen titel, verhaal en foto's blijven.

Code: `tools/app_polarsteps.js` (gebundeld in de app door `tools/maak_app.py`).
Tests: `node tools/test_polarsteps/test.js`, en headless `tools/test_polarsteps/browser.js`
met een nagebootste export uit `tools/test_polarsteps/maak_zip.py`.
