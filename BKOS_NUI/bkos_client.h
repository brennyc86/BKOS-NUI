// bkos_client.h — WebSocket server + mDNS: live status/besturing over WiFi
// Gebruikt door de lokale webapp (webapp.h/.ino) en later evt. een telefoon-app
// of BKOS-Brug. Vereist: arduino-cli lib install "WebSockets" (Markus Sattler)
// Geïntegreerd via hardware.h (#include) en hardware.ino (setup/loop calls)
#pragma once
#ifdef ESP32
#include <Arduino.h>

// TIJDELIJK UIT bij OPSTARTEN (Sessie 34, ná v0.1.260819.2): apparaat bleef
// hangen/loopen op het opstartscherm toen bkos_client_setup()/webapp_setup()
// nog synchroon in hw_setup() draaiden, vóór "if (splash) delay(1000)" — een
// crash/hang daar verklaart precies dat symptoom. wifi_taak_start() (net
// ervoor) start WiFi ASYNCHROON; dit was de EERSTE keer dat deze code (ooit
// gebouwd voor core 3.x) draaide op core 2.0.17, dus een core-2.x/timing-
// incompatibiliteit is aannemelijk. Deze schakelaar houdt dat AUTOMATISCHE
// opstartpad uit — niet aanzetten zonder eerst op echte hardware met een
// seriële monitor te bevestigen wat er precies crashte.
//
// Sessie 40: wél weer gestart, maar UITSLUITEND vanuit wifi_hotspot_starten()/
// _stoppen() (wifi.ino) — dus pas ruim ná het opstarten, op expliciete tik van
// de gebruiker op START HOTSPOT, met GUI/wifi-taken allang in rust. Dat valt
// buiten het tijdvenster waarin de boot-lus destijds optrad. Deze macro blijft
// dus 0 en bewaakt alleen het automatische opstartpad. Zie [[project_bkos_webapp]].
#define BKOS_REMOTE_ENABLED 0

void bkos_client_setup();
void bkos_client_stop();   // sluit de websocket-server + mDNS weer (hotspot gestopt)
void bkos_client_loop();
void bkos_client_io_full_sturen();
void bkos_client_io_delta(int kanaal);
void bkos_client_state_sturen();
void bkos_client_net_sturen();
void bkos_client_paneel_sturen();

// Andere masters in dezelfde haven (mDNS), voor de bootkeuze in de webapp
void bkos_diag_tekst(String& uit);   // /status: mDNS- en websocket-toestand
int  bkos_boten_aantal();
int  bkos_client_klanten();   // aantal verbonden webapp-clients (WebSocket) — slaap_loop() blijft dan wakker
// Computer i uit de mDNS-scan: scheepsnaam, computernaam, genormaliseerde scheepsnaam, master?, IP
void bkos_comp_info(int i, char* boot, size_t boot_len, char* comp, size_t comp_len, char* bid, size_t bid_len,
                    bool* master, char* ip, size_t ip_len);
void bkos_eigen_bid(char* uit, size_t n);   // eigen scheepsnaam zoals in <naam>.local

// BLE-client (ble_app.cpp)
void bkos_ble_verbonden();
void bkos_ble_los();
void bkos_ble_rx(const String& json);
// Internet (bkos_online): app-klanten via de relay, plek 0..ONLINE_KLANTEN-1
void bkos_online_open(int slot, uint8_t niveau);
void bkos_online_dicht(int slot);
void bkos_online_rx(int slot, const String& json);

#define BKOS_WS_POORT 8080
#endif // ESP32
