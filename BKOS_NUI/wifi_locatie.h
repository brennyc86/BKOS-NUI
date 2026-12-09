#pragma once
// wifi_locatie — plaatsmelding via open WiFi + IP-locatie (0.2.261209.1, taak "Locatie en open wifi").
// Doel: logboek + terugvinden bij diefstal ("in welke haven ligt de boot?"), zonder extra hardware.
//
// - Geen bekend netwerk in de buurt: de netwerktaak probeert (sterkste eerst) een ECHT open netwerk
//   (auth OPEN, geen inlogpagina: alleen bij een echte HTTP 204 gaat het verder), vraagt de grove
//   plaats op via IP-geolocatie (ip-api.com, gewone HTTP: geen TLS-geheugen nodig) en stuurt via de
//   bestaande CallMeBot-route: 'Boot: verbonden met open WiFi "<SSID>" in <plaats> (<land>) om <tijd>'.
//   Daarna weer los (tenzij OPEN WIFI aan staat: dan blijft hij, zoals voorheen, verbonden).
// - Op een bekend netwerk: hooguit elke 3 uur (of bij een ander netwerk) dezelfde IP-locatie;
//   bericht 'locatie gewijzigd' als de plaats anders is dan de laatst bekende.
// - Ontdubbelen: zelfde open netwerk pas na 6 uur opnieuw (2 uur na een mislukte poging); hetzelfde
//   netwerk+plaats hooguit 1 bericht per 24 uur (overleeft een herstart).
// - Alleen op de master / een losse boordcomputer (slaves volgen de master).
// Bewust een .cpp (geen Arduino-prototypes).
#include <stdint.h>

extern bool wifi_locatie_aan;          // instelling LOCATIE (CONFIG > WEERGAVE), standaard AAN; state_save "wifi_loc"

bool        wifi_locatie_mag();                                   // instelling aan + master/losse boordcomputer
bool        wifi_locatie_open_proberen(const char* ssid);         // false = dit open netwerk is kort geleden al geprobeerd
void        wifi_locatie_open_poging(const char* ssid, bool ok);  // poging vastleggen (ok = 204 + gemeld)
bool        wifi_locatie_internet_ok();                           // echte 204, zonder redirects (inlogpagina = nee)
bool        wifi_locatie_open_meld(const char* ssid);             // op open netwerk mét internet: IP-locatie + bericht (meteen verstuurd)
void        wifi_locatie_bekend_check(const char* ssid);          // op bekend netwerk: af en toe IP-locatie, bericht bij andere plaats
const char* wifi_locatie_laatst();                                // korte tekst voor het scherm ("" = nog onbekend)
