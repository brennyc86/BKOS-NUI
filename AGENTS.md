# AGENTS.md — werken aan BKOS-NUI (voor elke AI)

De volledige projectuitleg staat in **`CLAUDE.md`**; die geldt voor iedere AI (Claude, Grok, Gemini, ChatGPT, …),
niet alleen voor Claude. Lees die eerst. Hieronder de regels die je niet mag missen.

## Bouwen
- Nooit lokaal compileren (geheugen raakt op). De firmware wordt gebouwd door **GitHub Actions** bij elke push
  naar `main`; volg het resultaat in de Actions-tab.
- Pas `firmware/versie_*.txt` **nooit** handmatig aan; dat doet de CI na een geslaagde build.
- Versie ophogen in `ota.h` (`BKOS_NUI_VERSIE`, formaat `MAJOR.MINOR.YYMMDD.I`) en een regel toevoegen aan
  `firmware/beta_historie.json`.
- Een build **nooit zelf promoveren naar stabiel**; dat beslist de eigenaar na testen op het apparaat.
- Vrije functies met library-types in de signatuur breken de Arduino-build (prototype-hoisting); vermijd dat.

## Veiligheid aan boord
- Een **ingang mag nooit als uitgang worden aangestuurd**. `io_drijf_hoog()` in `io_cyclus()` is het enige
  punt dat uitgangen aanstuurt (één bewuste uitzondering: de dynamo-puls).
- Op de ESP32-S3 is de IO-bus naar de ATtiny dezelfde UART als `Serial`: **geen `Serial.print`** gebruiken,
  dat breekt de IO. Gebruik `BKOS_LOGF` (staat uit met `BKOS_DEBUG=0`).
- `io_detect()` moet altijd draaien (niet achter een voorwaarde zetten).
- Gebruik geen `heap_caps_get_largest_free_block` (veroorzaakte herstarts) en lees RTC-tekst altijd begrensd.

## Werkwijze
- Taal in code en commits: Nederlands. Commit + push naar `main` na elk afgerond stuk.
- Taken komen via Tijdkompas (`https://brennyc86.github.io/tijdkompas/ai.md`); zet af werk op "beoordelen".
- Twijfel je of een andere AI iets beter kan: stel voor er een aparte taak voor die AI van te maken en wacht
  op toestemming van de eigenaar.
