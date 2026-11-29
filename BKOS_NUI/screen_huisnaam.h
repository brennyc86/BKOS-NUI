#pragma once
#include "ui_draw.h"

// NAAM IN HUISPANEEL (0.2.261129.16): de scheepsnaam midden in de statusbalk van het huispaneel
// (HAVEN-dashboard), als sfeerbeeld zoals de naam op de boot staat: vrije letterkleur, optionele
// achtergrondkleur en een eigen lettertype. Instellen via CONFIG → BOOT → NAAM IN HUISPANEEL.

extern bool     huisnaam_aan;         // naam tonen
extern uint16_t huisnaam_kleur;       // letterkleur (RGB565)
extern bool     huisnaam_achter_aan;  // achtergrondvlak tonen
extern uint16_t huisnaam_achter;      // achtergrondkleur (RGB565)
extern int8_t   huisnaam_fnt;         // -1 = zoals de rest, anders lettertype-index (0 = klassiek)

void huisnaam_teken(int y0);          // in een statusbalk die op y0 begint (SB_H hoog)
void screen_huisnaam_teken();
void screen_huisnaam_run(int x, int y, bool aanraking);
