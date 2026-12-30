#pragma once
#include "ui_draw.h"

// SLOTEN-scherm (0.2.261229.2): overzicht per slot (open/dicht, voeler, waarschuwing) en, na de
// CONFIG-pincode, de namen van de sloten en de toegang voor anderen (pincodes).
// Openen: lang drukken op een slotknop (overzicht met alleen knoppen), of CONFIG → BOOT → SLOTEN (beheer).
// Bediening van een slot op dit scherm vraagt bewust GEEN pincode (veiligheid: aan boord moet het altijd kunnen).

void screen_slot_teken();
void screen_slot_run(int x, int y, bool aanraking);
void screen_slot_gebruiker(int g);  // beheer, tab GEBRUIKERS met gebruiker g geopend (vanuit CONFIG > GASTEN)
void screen_slot_open(bool beheer);   // beheer = via CONFIG (pincode al gegeven): namen + toegang meteen bewerkbaar

// Slotknop (0.2.261230.9): tik = wissel (iets open → alles dicht; alles dicht → openen), zonder toegang meteen
// het pincodescherm (pincode eigenaar = alles van de knop, code van 6 = de sloten van die code). Lang = overzicht.
// zones: SLOT_ZONES_ALLE = hele boot, anders de sloten van een kamer; id > 0 = één deur.
void slot_knop_wissel(uint32_t zones, int id);
void slot_tik_uitstellen(uint32_t zones, int id);   // bij aanraken: pas bij loslaten wisselen (lang = overzicht)
void slot_tik_los(int dx, int dy);                   // hardware.ino: vinger los
bool slot_lang_indruk();                             // hardware.ino: lang ingedrukt → overzicht (true = afgehandeld)
extern bool slot_pin_wacht;                          // pincodescherm voor een slot staat open
void slot_pin_run(int x, int y);                     // hardware.ino: tik terwijl dat pincodescherm openstaat
void slot_ui_loop();                                 // hardware.ino: elke GUI-ronde (antwoord van de master)
// Inhoud van een slotknop: hangslot (staat 1 open, 2 deels, 3 dicht), naam en lampje (groen = zonder code)
void slot_knop_inhoud(int x, int y, int w, int h, int staat, bool let_op, bool direct, const char* naam, uint16_t tekstkleur);
