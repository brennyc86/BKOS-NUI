#pragma once
// smarthome — spraakbediening (Siri, later Google Home), fase 1 (testbranch smarthome-fase1).
//
// De boordcomputer beslist altijd: CONFIG → TOEGANG → SMARTHOME staat standaard UIT en dan wordt elke
// opdracht geweigerd, ook als de relay hem doorstuurt. Alleen een vaste lijst opdrachten:
//   licht-wit  licht-rood  licht-uit   (binnenverlichting, ongenummerde **IL_wit/**IL_rood via interieur_modus)
//   tv-aan     tv-uit                  (uitgangen met naam **tv)
// Nooit motor, dynamo of ingangen; schakelen gaat via dezelfde functies als de schermknoppen.
//
// Twee wegen naar binnen:
//   lokaal:  GET http://bkos.local/smarthome?c=<opdracht>&k=<smarthome-sleutel>   (webapp.ino)
//   online:  relay-frame s<n>|<opdracht>  → antwoord s<n>|<code>|<tekst>          (bkos_online.ino)
//            de relay controleert daar zijn eigen (intrekbare) spraaksleutel; deze sleutel blijft lokaal.
#include <Arduino.h>

bool        smarthome_is_aan();
void        smarthome_zet(bool aan);           // + opslaan; eerste keer aan maakt een sleutel
void        smarthome_nieuwe_sleutel();        // oude lokale sleutel werkt meteen niet meer
const char* smarthome_sleutel();               // 16 tekens, "" zolang er geen is
bool        smarthome_sleutel_ok(const char* k);   // streepjes/hoofdletters maken niet uit; met remrem bij foute pogingen
// Voert één opdracht uit; geeft een HTTP-achtige code (200 ok, 403 uit/geweigerd, 400 onbekend, 404 geen tv,
// 409 deels aan) en een korte zin die Siri kan uitspreken. bron = "lokaal" of "online" (logboek).
int         smarthome_opdracht(const char* c, const char* bron, char* antwoord, size_t n);
