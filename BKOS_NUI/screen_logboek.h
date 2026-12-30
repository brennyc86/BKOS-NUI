#pragma once
#include "ui_draw.h"

// LOGBOEK-scherm (0.2.261230.1, Tijdkompas-taak "BKOS - Logboek", fase 1): vaste knop in de navigatiebalk
// tussen APPS en CONFIG. Twee tabbladen:
//   TOCHTEN — automatisch herkende tochten (tocht.cpp); korte ritjes (terug in dezelfde haven binnen 1,5 uur)
//             staan er gedimd bij met "telt niet als tocht".
//   WIFI    — automatisch logboek van WiFi-sessies (autolog.cpp): netwerk, begin, duur, plek + nauwkeurigheid.
// Verhalen en foto's horen bij fase 2/3 (BKOS Online connect + Google Drive).

void screen_logboek_teken();
void screen_logboek_run(int x, int y, bool aanraking);
