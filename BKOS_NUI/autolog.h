#pragma once
// autolog — automatisch logboek: WiFi-sessies (netwerk, duur, ruwe plaats + nauwkeurigheid) en posities
// (0.2.261230.1, Tijdkompas-taak "BKOS - Logboek", fase 1). Bewust een .cpp (geen Arduino-prototypes).
//
// - Elke aanmelding op een netwerk = een sessie: SSID, BSSID (toegangspunt), begin (klok) en duur (millis,
//   klopt ook zonder klok), plaats + nauwkeurigheid in meters en de bron daarvan:
//     IP      = IP-geolocatie (ip-api.com, plaatsniveau; we rekenen eerlijk met ±25 km),
//     TELEFOON = positie van de telefoon met de app die via Bluetooth vlak bij de boot is (Google/Apple-locatie,
//               vaak ±5-50 m), GELEERD = eerder via de telefoon of GPS gemeten bij hetzelfde toegangspunt (BSSID),
//     GPS     = later, zodra er een GPS-ontvanger is (autolog_positie met AL_BRON_GPS).
// - Posities (telefoon, later GPS) gaan in een kleine ring; een grote verplaatsing (meer dan 500 m plus de
//   nauwkeurigheid van beide metingen) wordt een tochtgebeurtenis TT_EV_BEWEGING.
// - Opslag: /bkos_autolog.dat (± 3 KB, PSRAM als die er is). Op te vragen met {"t":"autolog_get"} (eigenaar).
// Alleen master / losse boordcomputer, zoals tocht.cpp.
#include <Arduino.h>

#define AL_BRON_GEEN      0
#define AL_BRON_IP        1
#define AL_BRON_TELEFOON  2
#define AL_BRON_GELEERD   3
#define AL_BRON_GPS       4

#define AL_IP_NAUWK_M  25000u   // IP-geolocatie: plaatsniveau

// Netwerktaak, elke ronde: wel/niet verbonden, met welk netwerk (bssid = 6 bytes of nullptr)
void autolog_wifi(bool verbonden, const char* ssid, const uint8_t* bssid, bool open);
// IP-plaats bepaald (wifi_locatie.cpp): bij de lopende sessie zetten als die nog niets beters heeft
void autolog_ip_plaats(const char* ssid, const char* plaats, float lat, float lon);
// Positie van telefoon (Bluetooth, dus aan boord) of GPS; nauwk in meters
void autolog_positie(float lat, float lon, uint32_t nauwk_m, uint8_t bron);
void autolog_json(String& uit);   // {"t":"autolog","w":[...],"g":[...]}
// Voor het LOGBOEK-scherm: regel i (0 = nieuwste sessie); false = bestaat niet
int  autolog_aantal();
bool autolog_regel(int i, char* kop, size_t kn, char* sub, size_t sn, bool* actief);
