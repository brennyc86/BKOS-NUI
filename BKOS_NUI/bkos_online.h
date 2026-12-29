#pragma once
// bkos_online — bediening via internet (0.2.261130.1), zie docs/BKOS_APP_ONTWERP.md fase 3.
// Eén uitgaande wss-verbinding naar bkos-relay (Cloudflare), in een EIGEN taak (een hangende TLS-handshake
// mag de hoofdlus nooit blokkeren). Berichten gaan via wachtrijen in PSRAM; afhandeling in de hoofdlus
// (bkos_client_loop → online_verwerk) via dezelfde _verwerk_cmd als de lokale webapp.
// Alleen op de master; standaard UIT (kost ±40 KB intern geheugen zolang hij verbonden is).
#include <Arduino.h>

#define ONLINE_KLANTEN 3          // gelijktijdige app-verbindingen via internet

extern bool online_aan;

void        online_tls_psram();                // mbedTLS-geheugen naar PSRAM (zo vroeg mogelijk in hw_setup)
uint32_t    online_tls_intern_nu();            // bytes intern RAM die mbedTLS nu vasthoudt (alle TLS: online, OTA, meldingen)
uint32_t    online_tls_intern_piek();          // hoogste stand daarvan sinds de start
void        online_setup();                    // instellingen laden + taak starten (na net_setup)
void        online_zet(bool aan);              // + opslaan
bool        online_verbonden();
const char* online_status();                   // korte tekst voor CONFIG → TOEGANG
void        online_koppelcode_vragen();
const char* online_koppelcode();               // "" als er geen geldige code is
int         online_code_rest_s();
int         online_leden();                    // gekoppelde accounts (bij de laatste code)
void        online_verwerk();                  // hoofdlus: ontvangen frames afhandelen
void        online_stuur(int slot, const String& s);   // slot -1 = alle app-klanten via internet
bool        online_klant(int slot);
const char* online_boot_id();                  // "" = (nog) niet aangemeld bij de relay
const char* online_relay_host();
