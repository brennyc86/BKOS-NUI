#pragma once
// Chiptemperatuur (0.2.261201.4): ingebouwde sensor van de ESP32-S3. Meet de chip zelf, niet de omgeving:
// een draaiende chip (WiFi, scherm) zit meestal 10-20 °C boven de lucht eromheen.
// Meten gebeurt in één taak (de logboektaak, elke paar seconden); de rest leest alleen de laatste waarden.
#include <math.h>

void  chip_temp_meten();        // vanuit de logboektaak: hooguit elke 5 s een meting, min/max bijhouden
float chip_temp_nu();           // °C, NAN als (nog) niet beschikbaar
float chip_temp_min();          // laagste sinds het opstarten
float chip_temp_max();          // hoogste sinds het opstarten
// "52.3" + graden + "C  (min 41 / max 58)"; graad = het teken voor het graden-symbool (scherm: "\xF7", webapp: UTF-8 "°")
void  chip_temp_tekst(char* buf, unsigned n, const char* graad);
