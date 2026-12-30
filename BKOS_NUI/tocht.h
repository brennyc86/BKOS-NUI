#pragma once
// tocht — havens, tochten en netwerk-/locatiegebeurtenissen (0.2.261209.3, taak "Locatie en open wifi").
// Bewust een .cpp (geen Arduino-prototypes).
//
// Haven = het netwerk (SSID, + grove IP-plaats als die bekend is) waar de boordcomputer zich aanmeldt;
// een privé-hotspot (telefoon) is nooit een haven. Vertrek = de verbinding met de haven is langer dan
// 10 min weg (45 min als de hotspot uit staat; open havennetwerk: niet meer in de scan). Motorminuten
// (**motor / motor_draait) tellen zolang de boot niet in de haven gezien wordt.
// Aankomst op een ANDER netwerk wordt pas na 10 min bevestigd (nog verbonden / opnieuw in de scan,
// motor uit) — langsvaren telt niet. Tocht = ander netwerk (behalve: zelfde plaats, < 2 motorminuten
// en < 1 uur weg) of terug in dezelfde haven met ≥ 2 motorminuten en ≥ 15 min weg.
// Een tocht → record (ringbuffer 10, /bkos_tocht.dat) + kort tochtverslag aan de eigenaar
// (melding-categorie EIGENAAR) + 'tocht_nieuw' naar verbonden eigenaar-apps. Gebeurtenissen
// (ringbuffer 24) zijn op te vragen met het app-commando {"t":"tocht_get"} (zie tocht_json).
#include <Arduino.h>

// Soorten gebeurtenissen (veld "s" in de JSON)
#define TT_EV_HAVEN        1   // eerste haven vastgelegd / ander netwerk in dezelfde haven
#define TT_EV_VERTREK      2   // verbinding met de haven weg (vertrek)
#define TT_EV_AANKOMST     3   // aankomst na een tocht (tochtrecord gemaakt)
#define TT_EV_TERUG        4   // weer aangemeld op de haven zonder tocht
#define TT_EV_PRIVE        5   // aangemeld op de privé-hotspot
#define TT_EV_OPEN         6   // open WiFi gebruikt voor plaatsbepaling
#define TT_EV_LOCATIE      7   // IP-plaats gewijzigd (bekend netwerk)
#define TT_EV_NIEUW        8   // nieuw netwerk gezien, aankomst nog niet bevestigd
#define TT_EV_VERVALLEN    9   // nieuw netwerk weer weg vóór bevestiging (langsgevaren)
#define TT_EV_BEWEGING    10   // grote verplaatsing gemeten (telefoon via Bluetooth of GPS, autolog.cpp)

// 0.2.261230.1: terug in dezelfde haven binnen TT_RIT_MAX_S = kort ritje (bv. naar het tankstation):
// wel in het automatische logboek (record met "k":1), niet als echte tocht (geen tochtverslag).
#define TT_RIT_MAX_S  (90UL * 60UL)

void        tocht_tik(bool sta_verbonden, const char* sta_ssid, bool hotspot, int zoek_min);   // netwerktaak, elke ronde
void        tocht_verbonden(const char* ssid, const char* plaats, bool open);   // aangemeld op een netwerk
void        tocht_scan_gezien(const char* ssid);                                // elk SSID uit een WiFi-scan
void        tocht_gebeurtenis(uint8_t soort, const char* ssid, const char* plaats);
bool        tocht_prive(const char* ssid);          // privé-hotspot? (lijst + herkenbare telefoonnamen)
void        tocht_prive_wissel(const char* ssid);   // in/uit de lijst privé-hotspots (max 3)
const char* tocht_prive_lijst();                   // "a, b" voor het scherm
uint32_t    tocht_laatste_id();                    // id van de laatste tocht (0 = nog geen)
void        tocht_json(String& uit);               // {"t":"tochten",...} voor app/relay
void        tocht_laatste_json(String& uit);       // {"t":"tocht_nieuw",...}
const char* tocht_status_tekst();                  // één regel voor CONFIG
int         tocht_aantal();                        // records in de ring (tochten + korte ritjes)
// LOGBOEK-scherm: record i (0 = nieuwste) als twee regels tekst; kort = kort ritje
bool        tocht_regel(int i, char* kop, size_t kn, char* sub, size_t sn, bool* kort);
