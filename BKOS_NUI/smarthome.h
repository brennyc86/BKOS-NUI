#pragma once
// smarthome — spraakbediening (Siri, later Google Home), testbranch smarthome-fase1.
//
// De boordcomputer beslist altijd: CONFIG → TOEGANG → SMARTHOME staat standaard UIT en dan wordt elke
// opdracht geweigerd, ook als de relay hem doorstuurt. Een opdracht is een gewone Nederlandse zin
// (ontleed in smarthome_zin.h), bijvoorbeeld:
//   "lampen uit", "alle verlichting rood"      alle binnenlampen (genummerde groepen + hoofdverlichting)
//   "lampen salon rood", "vooronder aan"       één lampgroep bij naam (CONFIG → BOOT → LAMPEN), of "lamp 3"
//   "vaarmodus zeilen", "haven", "automatisch" vaarmodus (alleen modi die bij het boottype horen)
//   "tv aan", "usb uit", "omvormer aan"         elke uitgang bij zijn naam, zonder firmware-aanpassing
// Ingangen nooit (ook motor/dynamo: dat zijn ingangen). Uitgangen die BKOS zelf stuurt (**L_, **IL_,
// **haven/zeilen/motor/anker) nooit los: die gaan via de eigen opdrachten (lampen, vaarmodus). Elke andere
// uitgang mag standaard wel (ook marifoon, stuurautomaat, lier of anker: spraak zet het apparaat aan of uit,
// het bedient het niet); per uitgang uit te zetten in IO CONFIG (VIA SPRAAK JA/NEE). Schakelen gaat via
// dezelfde functies als de schermknoppen.
// De oude vaste opdrachten van fase 1 (licht-wit, tv-aan, …) zijn ook gewoon zinnen en werken nog.
//
// Twee wegen naar binnen:
//   lokaal:  http://bkos.local/smarthome?zin=<zin>&k=<smarthome-sleutel>  of POST {"zin":..,"k":..}  (webapp.ino)
//            (c= in plaats van zin= mag ook, zo werken de opdrachten van fase 1 nog)
//   online:  relay-frame s<n>|<zin>  → antwoord s<n>|<code>|<tekst>                (bkos_online.ino)
//            de relay controleert daar zijn eigen (intrekbare) spraaksleutel; deze sleutel blijft lokaal.
#include <Arduino.h>

bool        smarthome_is_aan();
void        smarthome_zet(bool aan);           // + opslaan; eerste keer aan maakt een sleutel
void        smarthome_nieuwe_sleutel();        // oude lokale sleutel werkt meteen niet meer
const char* smarthome_sleutel();               // 16 tekens, "" zolang er geen is
bool        smarthome_sleutel_ok(const char* k);   // streepjes/hoofdletters maken niet uit; met remrem bij foute pogingen
// Voert één gesproken zin uit; geeft een HTTP-achtige code (200 ok, 403 uit/geweigerd, 400 niet begrepen,
// 404 onbekende naam) en een korte zin die Siri kan uitspreken. bron = "lokaal" of "online" (logboek).
int         smarthome_opdracht(const char* c, const char* bron, char* antwoord, size_t n);
// Mag deze uitgang (op naam) via spraak? systeem = door BKOS zelf gestuurd (nooit); verder standaard JA.
bool        smarthome_uitgang_systeem(const char* naam);
bool        smarthome_uitgang_mag(const char* naam);
void        smarthome_uitgang_zet(const char* naam, bool mag);   // bewaart alleen de uitgangen die NEE staan
