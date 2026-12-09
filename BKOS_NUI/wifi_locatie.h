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

// 0.2.261209.3 (Brendan 9 dec): geen standaard WhatsApp-plaatsbericht meer — alles gaat naar het logboek
// (tocht.cpp, op te vragen door de app). Het bericht kan nog via DIEFSTAL-MELDING (standaard UIT).
// Zonder verbinding (hotspot aan) wordt elke wifi_zoek_min minuten gezocht (bekend, daarna open).
extern bool    wifi_locatie_aan;       // OPEN WIFI ZOEKEN (CONFIG > WEERGAVE, altijd pincode), standaard AAN; state "wifi_loc"
extern uint8_t wifi_zoek_min;          // zoekinterval zonder verbinding: 1 / 5 / 10 min, standaard 5; state "wifi_zmin"
extern bool    wifi_diefstal_melding;  // WhatsApp/Signal-bericht bij open WiFi / andere plaats, standaard UIT; state "wifi_dief"

bool        wifi_locatie_mag();                                   // instelling aan + master/losse boordcomputer
bool        wifi_locatie_open_proberen(const char* ssid);         // false = dit open netwerk is kort geleden al geprobeerd
void        wifi_locatie_open_poging(const char* ssid, bool ok);  // poging vastleggen (ok = 204 + gemeld)
bool        wifi_locatie_internet_ok();                           // echte 204, zonder redirects (inlogpagina = nee)
bool        wifi_locatie_open_meld(const char* ssid);             // op open netwerk mét internet: IP-locatie + bericht (meteen verstuurd)
void        wifi_locatie_bekend_check(const char* ssid);          // op bekend netwerk: af en toe IP-locatie, bericht bij andere plaats
const char* wifi_locatie_laatst();                                // korte tekst voor het scherm ("" = nog onbekend)
const char* wifi_locatie_plaats_voor(const char* ssid);            // laatst bepaalde IP-plaats als die bij dit netwerk hoort, anders ""
