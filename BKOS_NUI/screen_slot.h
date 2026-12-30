#pragma once
#include "ui_draw.h"

// SLOTEN-scherm (0.2.261229.2): overzicht per slot (open/dicht, voeler, waarschuwing) en, na de
// CONFIG-pincode, de namen van de sloten en de toegang voor anderen (pincodes).
// Openen: hangslot in de statusbalk lang indrukken, of CONFIG → BOOT → SLOTEN.
// Bediening van een slot op dit scherm vraagt bewust GEEN pincode (veiligheid: aan boord moet het altijd kunnen).

void screen_slot_teken();
void screen_slot_run(int x, int y, bool aanraking);
void screen_slot_open(bool beheer);   // beheer = via CONFIG (pincode al gegeven): namen + toegang meteen bewerkbaar

// Hangslot in de statusbalk (hardware.ino): druk → los (kort = alles open/dicht) of lang (overzicht)
void slot_knop_actie(uint32_t zones, int dicht);   // slotknop: 1 dicht, 0 open, -1 wissel; zonder code niet alles open → overzicht
