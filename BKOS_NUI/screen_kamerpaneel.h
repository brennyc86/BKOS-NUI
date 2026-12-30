#pragma once
#include "ui_draw.h"

// Kamerpaneel van DIT scherm instellen (0.2.261230.6): welke lampgroepen en apparaten horen bij de
// kamer waar dit scherm staat. Elke tik slaat meteen op. De sloten van de kamer volgen uit de zones
// van deze computer (SLOTEN > ZONES), die staan hier alleen ter informatie.
// Bereikbaar via HAVEN → KAMER → tegel "+ KAMER INSTELLEN" (pincode zoals CONFIG).

void screen_kamerpaneel_teken();
void screen_kamerpaneel_run(int x, int y, bool aanraking);
