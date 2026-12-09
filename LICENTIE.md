# Licentie

Copyright Brendan Koster. Dit project is **open en vrij te gebruiken voor hobby en niet-commercieel gebruik**.
Het is geen "open source" in de strikte (OSI-)betekenis, omdat commercieel gebruik niet zonder overleg mag.

## Wat valt waaronder

| Onderdeel | Licentie | Bestand |
|---|---|---|
| Software: de firmware (`BKOS_NUI/`), de webapps (`app/`, `installer/`), de server- en hulpcode (`server/`, `tools/`) en de code van de appstore-apps (`appstore/`) | **PolyForm Noncommercial 1.0.0** | [`LICENSE`](LICENSE) |
| Hardware en documentatie: de documentatie (`docs/`, handleidingen en andere teksten), afbeeldingen en tekeningen, en hardware-ontwerpen (schema's, printplaten/gerbers, behuizingen) zodra die hier worden toegevoegd | **Creative Commons BY-NC-SA 4.0** | [`LICENSE-CC-BY-NC-SA-4.0.txt`](LICENSE-CC-BY-NC-SA-4.0.txt) |

In gewone taal (de Engelse licentieteksten zijn bindend):
- Je mag alles gratis gebruiken, bestuderen, aanpassen en delen voor **niet-commerciële** doelen, bijvoorbeeld op je eigen boot, als hobby, voor onderwijs of in een vereniging.
- Bij delen vermeld je de bron (Brendan Koster, met een link naar deze repo) en geef je de licentie mee. Aangepaste hardware-ontwerpen en documentatie deel je onder dezelfde licentie (CC BY-NC-SA).
- **Commercieel gebruik** (zoals verkopen, inbouwen in een product of dienst, of betaald installeren) mag **alleen in overleg**, met een aparte licentie. Neem daarvoor contact op via GitHub.
- Er is geen enkele garantie. Het project is in testfase en het gebruik is op eigen risico. Het is geen vervanging van goedgekeurde navigatie- of veiligheidsapparatuur.

## Onderdelen van anderen

Deze onderdelen houden hun eigen licentie:
- Lua 5.4 in `BKOS_NUI/libraries/LuaBKOS/` (PUC-Rio, MIT-licentie)
- de lettertypen in `tools/lettertypen/` en de daarvan afgeleide letterdata (SIL Open Font License)
- de zeilfoto's (`app/fotos/`, `BKOS_NUI/haven_fotos.h`): Unsplash-licentie
- Arduino-bibliotheken en de ESP32-Arduino-core die CI bij het bouwen installeert (o.a. MIT, BSD, LGPL); die zitten niet in deze repo maar wel in de gebouwde firmware

## Bijdragen

Zie [`CONTRIBUTING.md`](CONTRIBUTING.md).
