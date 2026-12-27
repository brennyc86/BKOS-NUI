#pragma once
#include "platform.h"
#include <Preferences.h>
#include <WiFi.h>
#if PLATFORM_ESP32
  #include <WiFiManager.h>
  #include <ArduinoOTA.h>
  #include <Update.h>
  #include <HTTPClient.h>
#endif
#include <time.h>

#define WIFI_CONFIG_FILE "/bkos_nui.json"
#define NTP_SERVER1      "pool.ntp.org"
#define NTP_SERVER2      "time.nist.gov"
#define NTP_GMT_OFFSET   3600   // CET = UTC+1
#define NTP_DST_OFFSET   3600   // CEST = +1 extra

#define WIFI_MAX_CREDS   10    // maximaal aantal opgeslagen netwerken
struct WifiCred { char ssid[33]; char pass[65]; };  // hier i.v.m. Arduino-prototype-hoisting

// ─── Tijdzones ────────────────────────────────────────────────────────────
// POSIX TZ-strings inclusief automatische zomertijdregel. TIJDZONE_CUSTOM_IDX
// is geen vaste preset: de tz-string wordt dynamisch opgebouwd uit
// tijdzone_vast_uur (vaste UTC-offset, geen zomertijd — voor gebieden buiten
// de 3 Europese presets).
#define TIJDZONE_PRESET_CNT 4
#define TIJDZONE_CUSTOM_IDX 3
struct TijdzoneOptie { const char* naam; const char* tz; };
extern const TijdzoneOptie tijdzone_presets[TIJDZONE_PRESET_CNT];
extern byte tijdzone_idx;       // welke preset, of TIJDZONE_CUSTOM_IDX
extern int  tijdzone_vast_uur;  // alleen relevant bij TIJDZONE_CUSTOM_IDX: UTC±N

const char* tijdzone_tz_actief();   // actieve POSIX TZ-string (preset of custom)
void        tijdzone_toepassen();   // setenv+tzset op basis van bovenstaande, ververst klok_tijd

extern volatile bool wifi_verbonden;
// TEST-opties (herstelmenu > TEST, Preferences "test"). In 0.2.261109.16 (halveringsbuild) alleen opgeslagen, nog niet toegepast.
extern bool test_sta_uit, test_hotspot_uit, test_espnow_uit;
void test_opties_laden();
void test_opties_opslaan();
extern bool wifi_aangesloten;
extern volatile bool wifi_ota_modus;   // true = OTA scherm actief, WiFi aanhouden
extern TaskHandle_t  netwerk_task_handle;
extern bool wifi_open_auto;            // auto-verbinden met open netwerken (tracking)

void wifi_setup();
void wifi_loop();
bool wifi_check();
void wifi_reset();
bool wifi_verbind(const char* ssid, const char* wachtwoord, int kanaal = 0, const uint8_t* bssid = nullptr);
void wifi_handmatig_bezig();
bool wifi_verbinden_bezig();   // er loopt een verbindingspoging (ESP-NOW zendt dan even niet, max 30 s)   // WIFI-scherm scant/verbindt: achtergrondtaak 60 s niet ertussen
// Netwerkkeuze (0.2.261130.11): zelf gekozen netwerk gaat voor, daarna (slave) het netwerk van de master,
// daarna het sterkste signaal. Zo blijven master en slave op hetzelfde netwerk = zelfde kanaal (ESP-NOW).
void wifi_master_ssid_zet(const char* ssid, const char* ap);   // slave: netwerk + hotspot van de master (via ESP-NOW)
int wifi_master_kanaal_vast();
bool wifi_opstart_downloads_klaar();       // netwerktaak: opstart-downloads (internet) klaar
void wifi_master_kanaal_hint(int k);       // slave: master meldde zelf zijn kanaal; netwerktaak stapt over (bekend netwerk op dat kanaal of offline)
void wifi_master_kanaal_zet(int k);          // slave: kanaal van de master gevonden via ESP-NOW (0 = los)              // slave: >0 = zonder internet vast op het kanaal van de master
const char* wifi_master_ap();                 // hotspot van de master ("" = onbekend)
const char* wifi_hotspot_naam();             // eigen hotspot-SSID ("" als hij uit staat)
const char* wifi_master_ssid();
void wifi_naar_master_netwerk();              // slave hoort de master niet: overstappen als dat netwerk in de buurt is
bool wifi_creds_opslaan_ok();   // laatste opslag van een netwerk gelukt en teruggelezen?
void ntp_setup();
void ntp_loop();
void ntp_start_sync();              // start (opnieuw) de NTP-sync met de actieve tijdzone
bool ntp_synced();                  // true zodra de tijd ooit succesvol gesynchroniseerd is
void ntp_forceer_hersync();         // forceert een nieuwe sync-poging (negeert ntp_synced())
bool ntp_wacht_op_sync(uint32_t timeout_ms);  // blokkerend pollen tot sync lukt of timeout
bool tijd_handmatig_zetten(int jaar, int maand, int dag, int uur, int minuut);
void wifi_ontkoppelen();            // ontkoppelt direct (respecteert wifi_ota_modus)

// Meervoudige credential opslag
int  wifi_creds_cnt();
void wifi_creds_lees(int idx, char* ssid, int ssid_len, char* pass, int pass_len);
bool wifi_creds_toevoegen(const char* ssid, const char* pass);
void wifi_creds_verwijder(int idx);
void wifi_creds_wis_alles();
bool wifi_internet_ok();

bool wifi_verbind_opgeslagen();                 // blokkerend: probeert cache + alle opgeslagen netwerken
void wifi_taak_start();                         // start FreeRTOS background task
void wifi_ota_zet(bool actief);                 // OTA scherm aan/uit → WiFi beheer
void wifi_verbind_aanvragen();                  // directe verbinding aanvragen
void ntp_vanaf_net(time_t epoch);               // tijdstip ontvangen van netwerk peer
void getijdata_ophalen_aanvragen(int station);      // vraag directe getijdata fetch aan (2 mnd)
void getijdata_meer_laden_aanvragen(int station);   // vraag uitgebreide fetch aan (4 mnd)

// ─── Hotspot (afstandsbediening via telefoon) ───────────────────────────────
// Boordcomputer zendt zijn eigen wifi-netwerk uit zodat een telefoon er direct
// op kan inloggen zonder tethering/marina-wifi — nuttig op het water waar geen
// "normaal" netwerk beschikbaar is, en zo is de webapp altijd bereikbaar als
// afstandsbediening. Standaard AAN zodra het apparaat opstart (wifi_hotspot_
// tick()'s eenmalige vertraagde auto-start); handmatig uit/aan blijft mogelijk
// via het BESTANDEN-scherm, zonder tijdslimiet. Alleen op ESP32 (Pico: no-op/
// altijd uit — geen concurrent AP+STA ondersteund).
bool     wifi_hotspot_actief();
void     wifi_hotspot_starten();
void     wifi_hotspot_stoppen();
void     wifi_hotspot_info(char* ssid_out, size_t ssid_len, char* wachtwoord_out, size_t wachtwoord_len);
void     wifi_hotspot_tick();  // aanroepen vanuit de hoofdlus — auto-start bij opstarten + captive-portal DNS

// MAC-adres van een client die via de eigen hotspot (softAP) verbonden is,
// opgezocht via diens IP-adres — alleen zinvol/betrouwbaar zolang de webapp
// uitsluitend over de hotspot loopt (zie mac_record.h). false als het
// IP-adres niet (meer) bij een verbonden AP-station hoort.
bool     wifi_mac_voor_ip(IPAddress ip, uint8_t mac_uit[6]);
