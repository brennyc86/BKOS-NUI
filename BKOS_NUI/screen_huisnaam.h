#pragma once
#include "ui_draw.h"

// NAAM IN HUISPANEEL (0.2.261129.16; sinds .18 ook op het vaarpaneel): de scheepsnaam midden in de statusbalk van het huispaneel
// (HAVEN-dashboard), als sfeerbeeld zoals de naam op de boot staat: vrije letterkleur, optionele
// achtergrondkleur en een eigen lettertype. Instellen via CONFIG → BOOT → NAAM IN HUISPANEEL.

extern bool     huisnaam_aan;         // naam tonen
extern uint16_t huisnaam_kleur;       // letterkleur (RGB565)
extern bool     huisnaam_achter_aan;  // achtergrondvlak tonen
extern uint16_t huisnaam_achter;      // achtergrondkleur (RGB565)
extern int8_t   huisnaam_fnt;         // -1 = zoals de rest, anders lettertype-index (0 = klassiek)
extern uint8_t  huisnaam_grootte;     // 0 = automatisch, 1..4 = tekstgrootte (kleiner als hij anders niet past)

// In een statusbalk die op y0 begint (SB_H hoog), na sb_teken_basis(). Achtergrond: volle hoogte, van
// net na de iconen tot het zwarte klokvenster. tekst_rechts = waar de vrije ruimte voor de naam ophoudt
// (de TERUG-knop); die knop tekent de aanroeper daarna óp de achtergrond.
void huisnaam_teken(int y0, int tekst_rechts);
int  haven_terug_x();                 // screen_haven.ino
void haven_terug_knop_teken(int y0);
void screen_huisnaam_teken();
void screen_huisnaam_run(int x, int y, bool aanraking);
