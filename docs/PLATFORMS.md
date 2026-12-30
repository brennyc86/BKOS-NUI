# Wat zit er op welke boordcomputer?

De grote 7-inch boordcomputer (ESP32-S3, 16 MB flash, PSRAM) heeft alles. De kleine borden hebben 4 MB flash
(WROOM, CYD 2,8" en 4") of geen WiFi-OTA (Pico) en zitten bijna vol. Gaat de ruimte op, dan valt eerst het
minst belangrijke weg. De volgorde (Brendan, 30-12-2026): **sloten > de rest > logboek/meteo/Victron**.
"De zones zijn zo belangrijk dat het geen probleem is als Victron of meteo van de kleine borden af gaan."

Je kunt dus overal de grote hangen, of op een plek waar weinig ruimte is een kleine, wetend wat de verschillen zijn.

| Functie | 7-inch (S3) | WROOM / CYD 2,8" / CYD 4" | Pico |
|---|---|---|---|
| IO, vaarmodi, verlichting, paneel, HAVEN-dashboard | ja | ja | ja |
| Sloten: deuren, namen, hangslot, overzicht | ja | ja | ja (zonder netwerk) |
| Sloten: de aan deze computer toegewezen zones volgen en zonder code openen | ja | ja (als slave van een 7-inch-master; vanaf 0.2.261230.4) | nee (ALLE TOEGANG) |
| Sloten: CODE intikken op een deur, modus wisselen | ja | ja (code gaat naar de master; pincode eigenaar controleert het scherm zelf) | nee |
| Sloten: codes aanmaken, zones per computer instellen, zonenamen (beheer) | ja | nee (doe je op de 7-inch of in zijn webapp); als master of zelfstandig: ALLE TOEGANG | nee |
| Logboek-scherm + automatisch WiFi-logboek | ja | nee | nee |
| Tochten herkennen (vertrek/aankomst via WiFi) | ja | ja | nee |
| Meteo (weer) en getij | ja | ja | ja |
| Stroming (METEO > STROMING, vaartijd vs getij) | ja | nee (vanaf 0.2.261230.4, ruimte voor het slot) | ja |
| VICTRON-scherm | ja | nee (vanaf 0.2.261230.4; Victron-Bluetooth zat er al niet op) | nee |
| Webapp (lokaal) en BKOS Online | ja | lokaal ja, BKOS Online nee | nee |
| Bluetooth (app via BLE, Victron, BKOS Brug) | ja | nee | nee |
| SD-kaart, eigen lettertypen | ja | nee | nee |
| HAVEN-foto's | groot (eigen upload) | kleinere ingebakken foto | ingebakken |
| Updaten via OTA | ja | ja | nee (USB/installer) |
| Netwerk met meer boordcomputers (ESP-NOW) | ja | ja | nee |

| Sloten: uitklappaneel OPEN/DICHT, slottegel, kleuren | ja | ja (CYD40H/S3 met hangslot in de statusbalk; staande kleine schermen via de slottegel en het overzicht) | ja (zonder netwerk) |
| Kamerpaneel (KAMER \| HUIS) | ja | ja | ja (zonder rondsturen) |

Technisch: de vlaggen staan in `BKOS_NUI/platform.h` (`BKOS_LOGBOEK`, `BKOS_VICTRON`, `BKOS_STROMING`),
`slot.h` (`SLOT_ZONES` = alle ESP32, `SLOT_CODES` = alleen de S3) en `lettertype.h` (`BKOS_LETTERTYPEN`).
Moet er later nog iets van de kleine borden af, dan eerst de rest van meteo (WEER/GETIJ) of andere minder
belangrijke delen, nooit het slot.

## Flash per bord (CI-run #627, 0.2.261230.6)
| Bord | Firmware | Maximum | Vrij | Was (0.2.261230.4) |
|---|---|---|---|---|
| 7-inch S3 | 3.241.729 | 3.342.336 (96%) | 100.607 | 3.228.821 |
| WROOM | 1.894.245 | 1.966.080 (96%) | 71.835 | 1.881.421 |
| CYD 2,8" | 1.910.833 | 1.966.080 (97%) | 55.247 | 1.898.173 |
| CYD 4" liggend (40H) | 1.943.433 | 1.966.080 (98%) | 22.647 | 1.930.601 (35.479 vrij) |
| CYD 4" staand (40V) | 1.911.609 | 1.966.080 (97%) | 54.471 | 1.898.929 |
| Pico | 1.131.724 | 2.027.520 (55%) | 895.796 | 1.124.364 |

Slot in het uitklappaneel, slottegel en kamerpaneel kostten ±13 KB per bord (vooral de webapp-pagina, die op
alle ESP32-borden meegaat). CYD40H heeft nog ±22 KB: bij de volgende grote toevoeging eerst daar meten.

De zones op de kleine borden kostten ±4 KB; het VICTRON-scherm eraf gaf ±8 KB terug, de STROMING-tab ±30 KB.
