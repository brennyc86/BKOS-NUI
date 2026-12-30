# Wat zit er op welke boordcomputer?

De grote 7-inch boordcomputer (ESP32-S3, 16 MB flash, PSRAM) heeft alles. De kleine borden hebben 4 MB flash
(WROOM, CYD 2,8" en 4") of geen WiFi-OTA (Pico) en zitten bijna vol. Gaat de ruimte op, dan valt eerst het
minst belangrijke weg. De volgorde (Brendan, 30-12-2026): **sloten > de rest > logboek/meteo**.

Je kunt dus overal de grote hangen, of op een plek waar weinig ruimte is een kleine, wetend wat de verschillen zijn.

| Functie | 7-inch (S3) | WROOM / CYD 2,8" / CYD 4" | Pico |
|---|---|---|---|
| IO, vaarmodi, verlichting, paneel, HAVEN-dashboard | ja | ja | ja |
| Sloten: deuren, namen, hangslot, overzicht | ja | ja | ja (zonder netwerk) |
| Sloten: zones, modi (STANDAARD/PROFIEL/ALLE TOEGANG), codes | ja | nee (master = ALLE TOEGANG; als slave volgt hij de 7-inch-master) | nee |
| Logboek-scherm + automatisch WiFi-logboek | ja | nee | nee |
| Tochten herkennen (vertrek/aankomst via WiFi) | ja | ja | nee |
| Meteo, getij, stroming | ja | ja | ja |
| Webapp (lokaal) en BKOS Online | ja | lokaal ja, BKOS Online nee | nee |
| Bluetooth (app via BLE, Victron, BKOS Brug) | ja | nee | nee |
| SD-kaart, eigen lettertypen | ja | nee | nee |
| HAVEN-foto's | groot (eigen upload) | kleinere ingebakken foto | ingebakken |
| Updaten via OTA | ja | ja | nee (USB/installer) |
| Netwerk met meer boordcomputers (ESP-NOW) | ja | ja | nee |

Technisch: de vlaggen staan in `BKOS_NUI/platform.h` (`BKOS_LOGBOEK`), `slot.h` (`SLOT_CODES`) en
`lettertype.h` (`BKOS_LETTERTYPEN`). Moet er later nog iets van de kleine borden af, dan eerst meteo of
andere minder belangrijke delen, nooit het slot.
