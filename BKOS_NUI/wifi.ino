#include "logboek.h"
#include "wifi.h"
#include "ota.h"
// ota_check_aangevraagd / ota_nieuwer_beschikbaar gedeclareerd in ota.h
#include "hw_scherm.h"
#include "ui_colors.h"
#include "app_state.h"
#include "meteo.h"
#include "getijdata.h"
#include "bkos_net.h"
#include "screen_info.h"   // info_boot_naam() — hotspotnaam = scheepsnaam
#include <Preferences.h>
#include "melding.h"
#include "bkos_client.h"    // bkos_client_setup/stop() — alleen actief tijdens de tijdelijke hotspot
#include "webapp.h"         // webapp_setup/stop()
#include "mac_record.h"     // mac_record_opschonen() — dagelijkse opruiming
#include "wifi_locatie.h"   // plaatsmelding via open WiFi + IP-locatie (0.2.261209.1)
#include "autolog.h"      // WiFi-sessies voor het logboek (0.2.261230.1)
#include "tocht.h"          // havens/tochten + logboek netwerkgebeurtenissen (0.2.261209.3)
#if PLATFORM_ESP32
#include <esp_wifi.h>       // esp_wifi_set_storage/get_config: open-WiFi-poging alleen in RAM
#endif
#if PLATFORM_ESP32
#include <esp_heap_caps.h>
#define _NET_RAM() ((unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL))
#else
#define _NET_RAM() 0u
#endif
static volatile bool _wifi_boot_klaar = false;   // netwerk_taak: opstart-downloads klaar -> hotspot mag starten

bool wifi_aangesloten     = false;
volatile bool wifi_ota_modus = false;
TaskHandle_t  netwerk_task_handle = NULL;
bool wifi_open_auto = false;     // auto-verbinden met open netwerken (tracking)

static bool   ntp_gesync      = false;
static unsigned long ntp_last_sync = 0;
static bool   ntp_herhaal_gevraagd = false;  // forceert een nieuwe sync-poging, ongeacht ntp_gesync

// ─── Tijdzones ────────────────────────────────────────────────────────────
const TijdzoneOptie tijdzone_presets[TIJDZONE_PRESET_CNT] = {
    {"Midden-Europa (CET/CEST)", "CET-1CEST,M3.5.0,M10.5.0/3"},   // NL/BE/DUI/FRA/...
    {"West-Europa (GMT/BST)",    "GMT0BST,M3.5.0/1,M10.5.0"},     // VK/Ierland/Portugal
    {"Oost-Europa (EET/EEST)",   "EET-2EEST,M3.5.0/3,M10.5.0/4"}, // Finland/Griekenland/Baltics
    {"Vaste tijd (geen DST)",    "UTC0"},                          // TIJDZONE_CUSTOM_IDX: zie tijdzone_tz_actief()
};
byte tijdzone_idx      = 0;
int  tijdzone_vast_uur = 0;

const char* tijdzone_tz_actief() {
    if (tijdzone_idx == TIJDZONE_CUSTOM_IDX) {
        // POSIX TZ-teken is omgekeerd t.o.v. UTC±N: UTC+2 → "UTC-2"
        static char buf[16];
        snprintf(buf, sizeof(buf), "UTC%d", -tijdzone_vast_uur);
        return buf;
    }
    if (tijdzone_idx >= TIJDZONE_PRESET_CNT) return tijdzone_presets[0].tz;
    return tijdzone_presets[tijdzone_idx].tz;
}

void tijdzone_toepassen() {
    setenv("TZ", tijdzone_tz_actief(), 1);
    tzset();
    ntp_last_sync = 0;  // eerstvolgende ntp_loop() leest de klok meteen opnieuw af
}

// ─── Meervoudige credential opslag ───────────────────────────────────────────
// SPIFFS-bestand WIFI_CREDS_BESTAND, één netwerk per regel: "ssid<TAB>wachtwoord".
// Stond eerder in NVS (Preferences "wifi_creds"). NVS is krap (zie de IO-namen,
// die er om dezelfde reden uit zijn gehaald) en een mislukte putString() bleef
// onopgemerkt: het netwerk werd dan stil niet opgeslagen. Hier wordt na het
// schrijven teruggelezen, en het resultaat is op te vragen (wifi_creds_opslaan_ok).
#define WIFI_CREDS_BESTAND "/bkos_wifi.csv"

static bool _wc_laatste_ok = true;
bool wifi_creds_opslaan_ok() { return _wc_laatste_ok; }

// Eenmalig: neem netwerken uit de oude NVS-opslag over zolang er nog geen bestand is.
static int _wc_oud_nvs_lezen(WifiCred* wc) {
    int n = 0;
    Preferences p;
    if (!p.begin("wifi_creds", true)) return 0;
    int cnt = p.getInt("cnt", 0);
    char ks[4], kp[4];
    for (int i = 0; i < cnt && n < WIFI_MAX_CREDS; i++) {
        snprintf(ks, sizeof(ks), "s%d", i);
        snprintf(kp, sizeof(kp), "p%d", i);
        String s = p.getString(ks, "");
        if (s.length() == 0) continue;
        strncpy(wc[n].ssid, s.c_str(), 32); wc[n].ssid[32] = '\0';
        strncpy(wc[n].pass, p.getString(kp, "").c_str(), 64); wc[n].pass[64] = '\0';
        n++;
    }
    if (n == 0) {  // nog ouder: enkelvoudige ssid/pass
        String s = p.getString("ssid", "");
        if (s.length() > 0) {
            strncpy(wc[0].ssid, s.c_str(), 32); wc[0].ssid[32] = '\0';
            strncpy(wc[0].pass, p.getString("pass", "").c_str(), 64); wc[0].pass[64] = '\0';
            n = 1;
        }
    }
    p.end();
    return n;
}

static bool _wc_schrijf(const WifiCred* wc, int n) {
    File f = SPIFFS.open(WIFI_CREDS_BESTAND, "w");
    if (!f) return false;
    bool ok = true;
    for (int i = 0; i < n; i++) {
        int verwacht = strlen(wc[i].ssid) + strlen(wc[i].pass) + 2;  // tab + newline
        if (f.printf("%s\t%s\n", wc[i].ssid, wc[i].pass) != verwacht) ok = false;
    }
    f.close();
    if (!ok) return false;
    // Terugleren en vergelijken, zoals paneel_opslaan()
    File r = SPIFFS.open(WIFI_CREDS_BESTAND, "r");
    if (!r) return false;
    for (int i = 0; i < n && ok; i++) {
        String l = r.readStringUntil('\n');
        l.replace("\r", "");
        String verwacht = String(wc[i].ssid) + "\t" + wc[i].pass;
        if (!l.equals(verwacht)) ok = false;
    }
    r.close();
    return ok;
}

static int _wc_laad(WifiCred* wc) {
    int n = 0;
    if (SPIFFS.exists(WIFI_CREDS_BESTAND)) {
        File f = SPIFFS.open(WIFI_CREDS_BESTAND, "r");
        if (f) {
            while (f.available() && n < WIFI_MAX_CREDS) {
                String l = f.readStringUntil('\n');
                l.replace("\r", "");
                int t = l.indexOf('\t');
                if (t <= 0) continue;
                strncpy(wc[n].ssid, l.substring(0, t).c_str(), 32); wc[n].ssid[32] = '\0';
                strncpy(wc[n].pass, l.substring(t + 1).c_str(), 64); wc[n].pass[64] = '\0';
                n++;
            }
            f.close();
        }
        return n;
    }
    n = _wc_oud_nvs_lezen(wc);
    if (n > 0) _wc_schrijf(wc, n);  // migreren; mislukt dit, dan blijft de NVS-bron gewoon bestaan
    return n;
}

static void _wifi_migreer_oud() {
    WifiCred wc[WIFI_MAX_CREDS];
    _wc_laad(wc);
}

int wifi_creds_cnt() {
    WifiCred wc[WIFI_MAX_CREDS];
    return _wc_laad(wc);
}

void wifi_creds_lees(int idx, char* ssid, int ssid_len, char* pass, int pass_len) {
    WifiCred wc[WIFI_MAX_CREDS];
    int n = _wc_laad(wc);
    const char* s = (idx >= 0 && idx < n) ? wc[idx].ssid : "";
    const char* p = (idx >= 0 && idx < n) ? wc[idx].pass : "";
    strncpy(ssid, s, ssid_len - 1); ssid[ssid_len - 1] = '\0';
    strncpy(pass, p, pass_len - 1); pass[pass_len - 1] = '\0';
}

bool wifi_creds_toevoegen(const char* ssid, const char* pass) {
    if (!ssid || strlen(ssid) == 0 || strlen(ssid) > 32) return false;
    if (!pass) pass = "";
    if (strlen(pass) > 64 || strpbrk(ssid, "\t\n\r") || strpbrk(pass, "\t\n\r")) {
        _wc_laatste_ok = false;
        return false;
    }
    WifiCred wc[WIFI_MAX_CREDS];
    int n = _wc_laad(wc);

    int gevonden = -1;
    for (int i = 0; i < n; i++) if (strcmp(wc[i].ssid, ssid) == 0) { gevonden = i; break; }
    if (gevonden >= 0) {
        strcpy(wc[gevonden].pass, pass);   // bestaand SSID: wachtwoord bijwerken
    } else {
        if (n >= WIFI_MAX_CREDS) {          // vol: oudste (index 0) eruit
            for (int i = 0; i < WIFI_MAX_CREDS - 1; i++) wc[i] = wc[i + 1];
            n = WIFI_MAX_CREDS - 1;
        }
        strcpy(wc[n].ssid, ssid);
        strcpy(wc[n].pass, pass);
        n++;
    }
    _wc_laatste_ok = _wc_schrijf(wc, n);
    return _wc_laatste_ok;
}

void wifi_creds_verwijder(int idx) {
    WifiCred wc[WIFI_MAX_CREDS];
    int n = _wc_laad(wc);
    if (idx < 0 || idx >= n) return;
    for (int i = idx; i < n - 1; i++) wc[i] = wc[i + 1];
    _wc_laatste_ok = _wc_schrijf(wc, n - 1);
}

void wifi_creds_wis_alles() {
    SPIFFS.remove(WIFI_CREDS_BESTAND);
    Preferences p;       // ook de oude NVS-opslag, anders migreert die weer terug
    if (p.begin("wifi_creds", false)) { p.clear(); p.end(); }
}

bool wifi_internet_ok() {
#if PLATFORM_ESP32
    HTTPClient http;
    http.begin("http://clients3.google.com/generate_204");
    http.setTimeout(5000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    int code = http.GET();
    http.end();
    return (code == 204);
#else
    return true;
#endif
}

// ─── WiFi verbinden (intern, vanuit background task) ─────────────────────────
// Bij een SSID dat op meerdere access points zit (repeater: één sterk, één
// zwak) pakt de standaard fast-scan simpelweg het eerste gevonden AP, niet het
// sterkste — verbinden met de zwakke repeater duurt lang of mislukt. Dus eerst
// alle kanalen scannen en op signaalsterkte sorteren.
static void _wifi_kies_sterkste_ap() {
#if PLATFORM_ESP32
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
#endif
}

// ─── Netwerkvoorkeur (0.2.261130.11) ─────────────────────────────────────────
static char _wv_voorkeur[33] = "", _wv_master[33] = "", _wv_master_ap[33] = "";
static bool _wv_geladen = false;
static volatile bool _wv_naar_master = false;
static void _wv_laad() {
    if (_wv_geladen) return;
    _wv_geladen = true;
    Preferences p; p.begin("bkos_wifi", true);
    strncpy(_wv_voorkeur, p.getString("voorkeur", "").c_str(), sizeof(_wv_voorkeur) - 1);
    strncpy(_wv_master, p.getString("master", "").c_str(), sizeof(_wv_master) - 1);
    strncpy(_wv_master_ap, p.getString("master_ap", "").c_str(), sizeof(_wv_master_ap) - 1);
    p.end();
}
static void _wv_bewaar(const char* sleutel, const char* waarde) {
    Preferences p; p.begin("bkos_wifi", false); p.putString(sleutel, waarde); p.end();
}
void wifi_master_ssid_zet(const char* ssid, const char* ap) {
    _wv_laad();
    if (ssid && ssid[0] && strcmp(ssid, _wv_master)) {
        strncpy(_wv_master, ssid, sizeof(_wv_master) - 1); _wv_master[sizeof(_wv_master) - 1] = 0;
        _wv_bewaar("master", _wv_master);
        logboek_log("WiFi: master zit op %s", _wv_master);
    }
    if (ap && ap[0] && strcmp(ap, _wv_master_ap)) {
        strncpy(_wv_master_ap, ap, sizeof(_wv_master_ap) - 1); _wv_master_ap[sizeof(_wv_master_ap) - 1] = 0;
        _wv_bewaar("master_ap", _wv_master_ap);
        logboek_log("WiFi: hotspot van de master heet %s", _wv_master_ap);
    }
}
// Nog nooit van de master gehoord (bv. meteen al op verschillende netwerken): zijn hotspot heet net als de
// onze naar de scheepsnaam (wifi_hotspot_starten), dus die naam proberen.
static const char* _wv_ap() {
    _wv_laad();
    if (_wv_master_ap[0]) return _wv_master_ap;
    static char gok[33];
    const char* bn = info_boot_naam();
    snprintf(gok, sizeof(gok), "%s", (net_modus == NET_SLAVE && bn && bn[0]) ? bn : "");
    return gok;
}
const char* wifi_master_ap() { return _wv_ap(); }
const char* wifi_master_ssid() { _wv_laad(); return _wv_master; }
void wifi_naar_master_netwerk() { _wv_naar_master = true; wifi_verbind_aanvragen(); }   // maakt de netwerktaak wakker

// ─── Kandidaten + diagnose (0.2.261202.1) ───────────────────────────────────
// Struct en functies met alleen ints in de signatuur (Arduino-prototype-hoisting).
struct WKand { char ssid[33]; char pass[65]; uint8_t bssid[6]; int ch; int rssi; int aantal; int prio; bool heeft_bssid; };
static WKand* _wk = nullptr;
static int    _wk_n = 0;
// GUI (WIFI-scherm) scant/verbindt zelf: de achtergrondtaak blijft er 60 s tussenuit — twee taken die
// door elkaar WiFi.begin() en scans doen, breken elkaars poging af (reden 201/8).
static volatile unsigned long _wifi_handm_ms = 0;
static volatile unsigned long _wv_bezig_ms = 0;   // verbindingspoging loopt (zie wifi_verbinden_bezig)
static bool _wifi_handm() { return _wifi_handm_ms && millis() - _wifi_handm_ms < 60000UL; }
void wifi_handmatig_bezig() { _wifi_handm_ms = millis(); if (!_wifi_handm_ms) _wifi_handm_ms = 1; }

static const char* _wifi_auth_naam(int a) {
#if PLATFORM_ESP32
    switch (a) {
        case WIFI_AUTH_OPEN: return "open"; case WIFI_AUTH_WEP: return "WEP"; case WIFI_AUTH_WPA_PSK: return "WPA";
        case WIFI_AUTH_WPA2_PSK: return "WPA2"; case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2";
        case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-ENT"; case WIFI_AUTH_WPA3_PSK: return "WPA3";
        case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3"; default: return "?";
    }
#else
    return a == 0 ? "open" : "beveiligd";
#endif
}

// Kandidaat toevoegen met het sterkste AP uit de huidige scan. Geeft false als het SSID niet in de scan staat
// (de kandidaat staat dan wel in _wk; de aanroeper beslist of hij blijft).
static bool _wk_vul(const char* ssid, const char* pass, int prio, int n_zicht) {
    WKand& k = _wk[_wk_n++];
    memset(&k, 0, sizeof(k));
    strncpy(k.ssid, ssid, 32); strncpy(k.pass, pass ? pass : "", 64);
    k.prio = prio; k.rssi = -999;
    int best = -1;
    for (int s = 0; s < n_zicht; s++) {
        if (WiFi.SSID(s) != ssid) continue;
        k.aantal++;
        if (best < 0 || WiFi.RSSI(s) > WiFi.RSSI(best)) best = s;
    }
    if (best < 0) return false;
    k.rssi = WiFi.RSSI(best);
#if PLATFORM_ESP32
    k.ch = WiFi.channel(best);
    uint8_t* b = WiFi.BSSID(best);
    if (b) { memcpy(k.bssid, b, 6); k.heeft_bssid = true; }
    logboek_log("WiFi-diag: kandidaat '%s' prio %d | %d AP | sterkste %d dBm kan %d %s %02X:%02X:%02X:%02X:%02X:%02X",
                k.ssid, prio, k.aantal, k.rssi, k.ch, _wifi_auth_naam(WiFi.encryptionType(best)),
                k.bssid[0], k.bssid[1], k.bssid[2], k.bssid[3], k.bssid[4], k.bssid[5]);
#endif
    return true;
}

// Eén scan samengevat in het logboek: aantal AP's/namen, eigen MAC's, (slave) MAC van de master.
static void _wifi_diag_scan(int n_zicht) {
#if PLATFORM_ESP32
    int namen = 0;
    for (int s = 0; s < n_zicht; s++) {
        bool dubbel = false; String a = WiFi.SSID(s);
        for (int t = 0; t < s && !dubbel; t++) if (WiFi.SSID(t) == a) dubbel = true;
        if (!dubbel) namen++;
    }
    logboek_log("WiFi-diag: scan %d AP's, %d namen | modus %d | sta %s ap %s | master %02X:%02X:%02X:%02X:%02X:%02X | net '%s' hotspot '%s' voorkeur '%s'",
                n_zicht, namen, (int)WiFi.getMode(), WiFi.macAddress().c_str(), WiFi.softAPmacAddress().c_str(),
                net_master_mac[0], net_master_mac[1], net_master_mac[2], net_master_mac[3], net_master_mac[4], net_master_mac[5],
                _wv_master, _wv_ap(), _wv_voorkeur);
    // De sterkste 12 (los van naam), zodat we zien wat er echt in de lucht is
    for (int r = 0; r < n_zicht && r < 12; r++) {
        uint8_t* b = WiFi.BSSID(r);
        logboek_log("WiFi-diag:  %2d %-20.20s %4d dBm kan %2d %-9s %02X:%02X:%02X:%02X:%02X:%02X", r, WiFi.SSID(r).c_str(), (int)WiFi.RSSI(r),
                    (int)WiFi.channel(r), _wifi_auth_naam(WiFi.encryptionType(r)), b ? b[0] : 0, b ? b[1] : 0, b ? b[2] : 0, b ? b[3] : 0, b ? b[4] : 0, b ? b[5] : 0);
    }
#endif
}

static bool _wifi_wacht(int ms) {
    for (int t = 0; t < ms && WiFi.status() != WL_CONNECTED; t += 200) {
        if (_wifi_handm()) return false;
        vTaskDelay(200 / portTICK_PERIOD_MS);
    }
    return WiFi.status() == WL_CONNECTED;
}

// Kandidaat k proberen: gericht (BSSID+kanaal uit de scan), bij mislukken (en 'tweede') nog eens zonder.
static bool _wk_probeer(int k, bool tweede) {
    WKand& c = _wk[k];
    const char* pw = c.pass;
    if (_wv_bezig_ms) _wv_bezig_ms = millis() | 1;   // per kandidaat opnieuw 30 s ESP-NOW-stilte
    unsigned long t0 = millis();
#if PLATFORM_ESP32
    if (c.heeft_bssid && c.ch > 0) {
        logboek_log("WiFi: verbinden met '%s' (prio %d) via %02X:%02X:%02X:%02X:%02X:%02X kan %d, %d dBm",
                    c.ssid, c.prio, c.bssid[0], c.bssid[1], c.bssid[2], c.bssid[3], c.bssid[4], c.bssid[5], c.ch, c.rssi);
        WiFi.begin(c.ssid, pw, c.ch, c.bssid);
        if (_wifi_wacht(10000)) { logboek_log("WiFi: verbonden met '%s' na %lu ms", c.ssid, millis() - t0); return true; }
        logboek_log("WiFi: '%s' gericht mislukt (status %d)", c.ssid, (int)WiFi.status());
        if (!tweede || _wifi_handm()) return false;
        WiFi.disconnect(false);
        vTaskDelay(300 / portTICK_PERIOD_MS);
    } else
#endif
    logboek_log("WiFi: verbinden met '%s' (prio %d, niet in scan)", c.ssid, c.prio);
    WiFi.begin(c.ssid, pw);
    if (_wifi_wacht(9000)) { logboek_log("WiFi: verbonden met '%s' na %lu ms", c.ssid, millis() - t0); return true; }
    logboek_log("WiFi: '%s' mislukt (status %d)", c.ssid, (int)WiFi.status());
    return false;
}

// 0.2.261205.1: zolang een verbindingspoging loopt zendt ESP-NOW niets (zie _stuur in bkos_net.ino).
bool wifi_verbinden_bezig() { unsigned long b = _wv_bezig_ms; return b && millis() - b < 30000UL; }
static uint32_t _wv_tx_stil() {
#if PLATFORM_ESP32
    return net_tx_stil;
#else
    return 0;
#endif
}
static uint32_t _wv_bezig_start() { _wv_bezig_ms = millis() | 1; return _wv_tx_stil(); }
static void _wv_bezig_eind(uint32_t stil0) {
    _wv_bezig_ms = 0;
    logboek_log("WiFi: verbindingspoging klaar (%s), ESP-NOW %lu pakket(ten) opgehouden",
                WiFi.status() == WL_CONNECTED ? "verbonden" : "niet verbonden", (unsigned long)(_wv_tx_stil() - stil0));
}

static void _wifi_verbinden_kern();
static void _wifi_verbinden_intern();
// ─── Offline eerst (0.2.261227.2) ────────────────────────────────────────────
// ESP-NOW werkt alleen op hetzelfde kanaal. Master op de havenwifi (bv. kanaal 11), slave op de telefoon-
// hotspot (kanaal 6) = geen verbinding. De slave leest het echte kanaal van de master uit een scan (BSSID van
// zijn hotspot hoort bij de master-MAC) en (1) verbindt met een bekend netwerk met een access point op dat
// kanaal (internet + ESP-NOW), of (2) laat zijn eigen internet los en zet de radio op dat kanaal: verbinding
// met de master gaat voor internet op de slave. Elke 10 min opnieuw kijken (master verhuisd, of toch een
// bekend netwerk op zijn kanaal in de buurt).
static volatile int _wv_vast_k = 0;
static unsigned long _wv_vast_ms = 0;
int wifi_master_kanaal_vast() { return _wv_vast_k; }
bool wifi_opstart_downloads_klaar() { return _wifi_boot_klaar; }
// 0.2.261227.4: kanaal dat de master zelf via ESP-NOW doorgaf (HEARTBEAT/PAIR_ACK/KANAAL). Gaat 2 min lang voor
// op de scan: de master weet het zeker, de hotspot-BSSID in de scan is maar een afleiding.
static volatile int _wv_hint_k = 0;
static unsigned long _wv_hint_ms = 0;
void wifi_master_kanaal_hint(int k) {
    if (k < 1 || k > 13) return;
    _wv_hint_k = k; _wv_hint_ms = millis(); if (!_wv_hint_ms) _wv_hint_ms = 1;
    wifi_naar_master_netwerk();
}
void wifi_master_kanaal_zet(int k) {
    if (WiFi.status() == WL_CONNECTED) return;   // met STA bepaalt het access point het kanaal
    _wv_vast_k = k > 0 ? k : 0; _wv_vast_ms = millis();
}
bool net_kanaal_zoeken_bezig();
// Uitkomst: 2 = verbonden op kanaal master, 1 = kanaal klopt al / vast op kanaal master, -1 = master niet gezien
static int _wv_volg_master(bool mag_los) {
#if PLATFORM_ESP32
    if (net_modus != NET_SLAVE) return -1;
    WifiCred wc[WIFI_MAX_CREDS]; int cnt = _wc_laad(wc);
    int ns = WiFi.scanNetworks(false, false);
    int mk = 0, mk_rssi = -200;
    const uint8_t* mm = net_master_mac;
    for (int s = 0; s < ns; s++) {
        const uint8_t* b = WiFi.BSSID(s);
        bool van_master = false;
        if (b && net_master_bekend())       // softAP-MAC = STA-MAC met lokaal bit, of STA-MAC + 1
            van_master = (!memcmp(b + 1, mm + 1, 5) && (b[0] | 2) == (mm[0] | 2)) ||
                         (!memcmp(b, mm, 5) && b[5] == (uint8_t)(mm[5] + 1));
        if (!van_master && !net_master_bekend() && _wv_ap()[0] && WiFi.SSID(s) == _wv_ap()) van_master = true;
        if (van_master && WiFi.RSSI(s) > mk_rssi) { mk = WiFi.channel(s); mk_rssi = WiFi.RSSI(s); }
    }
    if (_wv_hint_k > 0 && _wv_hint_ms && millis() - _wv_hint_ms < 120000UL) {
        if (mk != _wv_hint_k) logboek_log("WiFi: master meldt zelf kanaal %d (scan: %d)", (int)_wv_hint_k, mk);
        mk = _wv_hint_k;
    }
    bool sta = (WiFi.status() == WL_CONNECTED);
    int eigen_k = WiFi.channel();
    if (mk <= 0) { WiFi.scanDelete(); _wv_vast_k = 0; logboek_log("WiFi: hotspot van de master niet in de scan"); return -1; }
    if (sta && mk == eigen_k) { WiFi.scanDelete(); _wv_vast_k = 0; return 1; }
    int bi = -1, bc = -1, bprio = -1, brssi = -200;
    for (int s = 0; s < ns; s++) {
        if (WiFi.channel(s) != mk) continue;
        String z = WiFi.SSID(s);
        if (!z.length() || z == _wv_ap() || z == wifi_hotspot_naam()) continue;
        for (int c = 0; c < cnt; c++) {
            if (strcmp(wc[c].ssid, z.c_str())) continue;
            int pr = (_wv_master[0] && z == _wv_master) ? 1 : 0;
            if (pr > bprio || (pr == bprio && WiFi.RSSI(s) > brssi)) { bi = s; bc = c; bprio = pr; brssi = WiFi.RSSI(s); }
        }
    }
    if (bi >= 0) {
        uint8_t bssid[6]; memcpy(bssid, WiFi.BSSID(bi), 6);
        WiFi.scanDelete();
        logboek_log("WiFi: master op kanaal %d (hier %d), naar '%s' op kanaal %d voor ESP-NOW", mk, eigen_k, wc[bc].ssid, mk);
        if (sta) { WiFi.disconnect(false); wifi_verbonden = false; vTaskDelay(300 / portTICK_PERIOD_MS); }
        uint32_t st0 = _wv_bezig_start();
        WiFi.begin(wc[bc].ssid, wc[bc].pass, mk, bssid);
        bool ok = _wifi_wacht(10000);
        _wv_bezig_eind(st0);
        if (ok) { wifi_verbonden = true; _wv_vast_k = 0; return 2; }
        logboek_log("WiFi: '%s' op kanaal %d mislukt (status %d)", wc[bc].ssid, mk, (int)WiFi.status());
        WiFi.disconnect(false);
    } else WiFi.scanDelete();
    if (!mag_los) return -1;
    if (sta) { WiFi.disconnect(false); wifi_verbonden = false; vTaskDelay(300 / portTICK_PERIOD_MS); }
    _wv_vast_k = mk; _wv_vast_ms = millis();
    esp_wifi_set_channel((uint8_t)mk, WIFI_SECOND_CHAN_NONE);
    logboek_log("WiFi: geen bekend netwerk op kanaal %d van de master: zonder internet op kanaal %d voor ESP-NOW", mk, mk);
    return 1;
#else
    return -1;
#endif
}
static void _wifi_verbinden_intern() {
    if (WiFi.status() == WL_CONNECTED) { wifi_verbonden = true; return; }
#if PLATFORM_ESP32
    if (_wv_vast_k > 0 && net_modus == NET_SLAVE && !wifi_ota_modus) {
        // Vast op het kanaal van de master: niet terug naar een netwerk op een ander kanaal. Elke 10 min
        // opnieuw scannen (bekend netwerk op zijn kanaal? master verhuisd?).
        if (millis() - _wv_vast_ms < 600000UL || _wifi_handm() || net_kanaal_zoeken_bezig()) {
            if (!net_kanaal_zoeken_bezig()) esp_wifi_set_channel((uint8_t)_wv_vast_k, WIFI_SECOND_CHAN_NONE);
            return;
        }
        if (_wv_volg_master(true) >= 1) return;
    }
#endif
    if (_wifi_handm()) return;   // het WIFI-scherm is zelf bezig
    uint32_t s0 = _wv_bezig_start();
    _wifi_verbinden_kern();
    _wv_bezig_eind(s0);
}

static void _wifi_verbinden_kern() {
    WiFi.mode(wifi_hotspot_actief() ? WIFI_AP_STA : WIFI_STA);
#if PLATFORM_ESP32
    // WiFi-modemslaap (standaard aan) laat de radio tussen beacons in slapen
    // en pas bij de volgende DTIM-beacon weer wakker worden — een nieuwe
    // inkomende verbinding (webapp/websocket) kan daardoor tot een seconde of
    // meer "stil" blijven hangen vóór 'm opgepikt wordt, precies het "opent
    // soms lastig, een nieuwe poging of lang wachten helpt"-gedrag dat
    // Brendan meldde. Een boordcomputer aan vaste voeding hoeft niet op
    // stroomverbruik te letten, dus uit voor consistent snel/responsief WiFi.
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(false);
    _wifi_kies_sterkste_ap();

    // Eenmalige migratie van oude opslag
    _wifi_migreer_oud();

    // 1. Probeer intern gecachte credentials (ESP32 NVS — snel pad). Niet als er een voorkeur bestaat
    //    (zelf gekozen netwerk of dat van de master): het laatst gebruikte netwerk (bv. de telefoonhotspot)
    //    zou anders steeds weer winnen van de havenwifi waar de master op zit (ESP-NOW = zelfde kanaal).
    _wv_laad();
    // .14: ook een slave die de master nog nooit hoorde (hotspot van de master = scheepsnaam) slaat het snelle
    // pad over — anders won het laatst gebruikte netwerk (telefoonhotspot) altijd.
    bool voorkeur = _wv_voorkeur[0] || (net_modus == NET_SLAVE && (_wv_master[0] || _wv_ap()[0]));
    if (!voorkeur) {
        WiFi.begin();
        for (int i = 0; i < 10 && WiFi.status() != WL_CONNECTED; i++)
            vTaskDelay(300 / portTICK_PERIOD_MS);
        if (WiFi.status() == WL_CONNECTED) { wifi_verbonden = true; return; }
    }

    // 2. Eerst één keer scannen, dan alleen de opgeslagen netwerken proberen die er nu echt zijn.
    //    0.2.261202.1: elke kandidaat krijgt prioriteit (zelf gekozen 3, netwerk van de master 2, hotspot van de
    //    master 1, rest 0) en het sterkste access point uit DEZE scan (BSSID + kanaal): eerst gericht verbinden,
    //    lukt dat niet dan nog één keer zonder BSSID. Voorheen kwam de hotspot vóór het masternetwerk (de drempel
    //    "< 1000" ving 1000 + negatieve RSSI) en zocht de ESP zelf opnieuw → reden 201 bij zwakke/drukke netwerken.
    int n_zicht = WiFi.scanNetworks(false, true);   // true = ook verborgen netwerken
    for (int s = 0; s < n_zicht; s++) {   // tochten: open havennetwerk / nieuw netwerk nog in de buurt?
        String z = WiFi.SSID(s);
        if (z.length()) tocht_scan_gezien(z.c_str());
    }
    if (_wifi_handm()) return;
    {
        WifiCred wc[WIFI_MAX_CREDS];
        int cnt = _wc_laad(wc);
        bool verborgen = false;
        for (int s = 0; s < n_zicht; s++) if (WiFi.SSID(s).length() == 0) verborgen = true;
        _wk_n = 0;
        if (!_wk) _wk = (WKand*)malloc(sizeof(WKand) * (WIFI_MAX_CREDS + 1));
        if (!_wk) { WiFi.scanDelete(); return; }
        _wifi_diag_scan(n_zicht);
        for (int n = 0; n < cnt && _wk_n < WIFI_MAX_CREDS; n++) {
            int prio = 0;
            if (_wv_voorkeur[0] && !strcmp(wc[n].ssid, _wv_voorkeur)) prio = 3;
            else if (net_modus == NET_SLAVE && _wv_master[0] && !strcmp(wc[n].ssid, _wv_master)) prio = 2;
            if (net_modus == NET_SLAVE && _wv_ap()[0] && !strcmp(wc[n].ssid, _wv_ap())) continue;   // hieronder (open)
            // niet in de scan: alleen proberen als de scan mislukte of er verborgen netwerken zijn
            if (!_wk_vul(wc[n].ssid, wc[n].pass, prio, n_zicht) && !(n_zicht <= 0 || verborgen)) _wk_n--;
        }
        // Slave: de hotspot van de master (open, zelfde kanaal → ESP-NOW) — alleen als hij in de scan staat
        if (net_modus == NET_SLAVE && _wv_ap()[0] && _wk_n <= WIFI_MAX_CREDS)
            if (!_wk_vul(_wv_ap(), "", 1, n_zicht)) _wk_n--;
        for (int a = 1; a < _wk_n; a++) {          // sorteren: prioriteit, dan sterkste signaal
            WKand v = _wk[a]; int b = a - 1;
            while (b >= 0 && (_wk[b].prio < v.prio || (_wk[b].prio == v.prio && _wk[b].rssi < v.rssi))) { _wk[b + 1] = _wk[b]; b--; }
            _wk[b + 1] = v;
        }
        for (int k = 0; k < _wk_n && WiFi.status() != WL_CONNECTED; k++) {
            if (_wifi_handm()) return;
            _wk_probeer(k, _wk[k].prio > 0);
        }
    }
    if (WiFi.status() == WL_CONNECTED) { WiFi.scanDelete(); wifi_verbonden = true; return; }

    // 3. Geen bekend netwerk: open netwerken (auth OPEN), sterkste eerst, nooit de eigen hotspot of die
    //    van de master.
    //    - OPEN WIFI aan (instelling, PIN): verbonden blijven, zoals voorheen. Een open netwerk met internet
    //      gaat voor; zonder internet (bv. havenportaal) blijft het een reserve, want de boordcomputer is
    //      dan nog bereikbaar voor apparaten op datzelfde netwerk (bkos.local, bootkeuze).
    //    - LOCATIE aan (0.2.261209.1, wifi_locatie.cpp): alleen een ECHT open netwerk (HTTP 204, geen
    //      inlogpagina) → IP-locatie + bericht, daarna weer los. Zelfde netwerk pas na 6 uur opnieuw (na
    //      een mislukte poging 2 uur). Niet bij de opstart of in het herstelmenu (_wifi_boot_klaar).
    //      wifi_verbonden blijft daarbij uit, zodat andere taken (relay-TLS, downloads) niet aanslaan, en
    //      de STA-instellingen gaan alleen in RAM: het snelle pad (WiFi.begin() zonder argumenten) moet
    //      daarna weer het bekende netwerk pakken, niet het open netwerk.
    bool loc = _wifi_boot_klaar && !wifi_ota_modus && wifi_locatie_mag();
    if ((wifi_open_auto || loc) && n_zicht > 0 && !_wifi_handm()) {
        int kand[6]; int nk = 0;
        const char* eigen_hs = wifi_hotspot_naam();
        const char* bn = info_boot_naam();
        for (int i = 0; i < n_zicht; i++) {
            if (WiFi.encryptionType(i) != WIFI_AUTH_OPEN) continue;
            if (WiFi.RSSI(i) < -85) continue;  // signaal te zwak, overslaan
            String s = WiFi.SSID(i);
            if (s.length() == 0) continue;
            if ((eigen_hs && eigen_hs[0] && s == eigen_hs) || (_wv_ap()[0] && s == _wv_ap()) || (bn && bn[0] && s == bn)) continue;
            int d = -1;
            for (int k = 0; k < nk; k++) if (WiFi.SSID(kand[k]) == s) d = k;
            if (d >= 0) { if (WiFi.RSSI(i) > WiFi.RSSI(kand[d])) kand[d] = i; continue; }
            if (nk < 6) { kand[nk++] = i; continue; }
            int z = 0;
            for (int k = 1; k < nk; k++) if (WiFi.RSSI(kand[k]) < WiFi.RSSI(kand[z])) z = k;
            if (WiFi.RSSI(i) > WiFi.RSSI(kand[z])) kand[z] = i;
        }
        for (int a = 1; a < nk; a++) {             // sterkste eerst
            int v = kand[a], b = a - 1;
            while (b >= 0 && WiFi.RSSI(kand[b]) < WiFi.RSSI(v)) { kand[b + 1] = kand[b]; b--; }
            kand[b + 1] = v;
        }
        wifi_config_t oud_cfg;
        bool alleen_ram = !wifi_open_auto;
        bool oud_ok = alleen_ram && esp_wifi_get_config(WIFI_IF_STA, &oud_cfg) == ESP_OK;
        if (alleen_ram) esp_wifi_set_storage(WIFI_STORAGE_RAM);
        String reserve = "";
        for (int k = 0; k < nk && !wifi_verbonden; k++) {
            if (_wifi_handm()) break;
            int i = kand[k];
            String s = WiFi.SSID(i);
            bool loc_hier = loc && wifi_locatie_open_proberen(s.c_str());
            if (!wifi_open_auto && !loc_hier) continue;
            if (_wv_bezig_ms) _wv_bezig_ms = millis() | 1;
            logboek_log("WiFi: open netwerk '%s' (%d dBm kan %d) proberen%s | RAM %u", s.c_str(), (int)WiFi.RSSI(i),
                        (int)WiFi.channel(i), loc_hier ? " voor locatie" : "", _NET_RAM());
            WiFi.begin(s.c_str(), nullptr, WiFi.channel(i), WiFi.BSSID(i));
            bool verb = _wifi_wacht(8000);
            bool internet = verb && wifi_locatie_internet_ok();
            if (loc_hier) {
                bool ok = internet && wifi_locatie_open_meld(s.c_str());
                wifi_locatie_open_poging(s.c_str(), ok);
            }
            if (verb && wifi_open_auto) {
                if (internet) { wifi_verbonden = true; break; }
                if (reserve.length() == 0) reserve = s;
            }
            WiFi.disconnect(false);
            for (int j = 0; j < 10 && WiFi.status() == WL_CONNECTED; j++) vTaskDelay(100 / portTICK_PERIOD_MS);
            vTaskDelay(300 / portTICK_PERIOD_MS);
        }
        if (alleen_ram) {
            if (oud_ok) esp_wifi_set_config(WIFI_IF_STA, &oud_cfg);   // bekend netwerk terug als 'laatste'
            esp_wifi_set_storage(WIFI_STORAGE_FLASH);
        }
        if (!wifi_verbonden && reserve.length() > 0) {
            WiFi.begin(reserve.c_str());
            for (int j = 0; j < 30 && WiFi.status() != WL_CONNECTED; j++)
                vTaskDelay(200 / portTICK_PERIOD_MS);
        }
    }
    WiFi.scanDelete();
#else
    // Pico: geen gecachte creds — probeer alle opgeslagen netwerken
    _wifi_migreer_oud();
    WifiCred wc[WIFI_MAX_CREDS];
    int cnt = _wc_laad(wc);
    for (int n = 0; n < cnt && WiFi.status() != WL_CONNECTED; n++) {
        WiFi.begin(wc[n].ssid, wc[n].pass);
        for (int i = 0; i < 40 && WiFi.status() != WL_CONNECTED; i++)
            vTaskDelay(300 / portTICK_PERIOD_MS);
    }
#endif
    wifi_verbonden = (WiFi.status() == WL_CONNECTED);
}

// ─── Hotspot (afstandsbediening via telefoon, zonder marina-wifi) ───────────
// Was een tijdelijke 30-minuten-knop (BESTANDEN-scherm); op Brendans verzoek nu
// standaard AAN zolang de boordcomputer aan staat, zodat een telefoon altijd
// met de webapp kan verbinden — de handmatige START/STOP-knop blijft bestaan
// om 'm desgewenst uit te zetten (bv. stroombesparing), maar heeft geen tijds-
// limiet meer.
#if PLATFORM_ESP32
#include <DNSServer.h>
#include "esp_wifi.h"    // esp_wifi_ap_get_sta_list() — MAC-lijst van verbonden hotspot-clients
#include "esp_netif.h"   // esp_netif_get_sta_list() — koppelt die MACs aan hun DHCP-IP
static bool      _hs_actief    = false;
static char      _hs_ssid[24]  = "";
static char      _hs_wachtwoord[13] = "";
static DNSServer _hs_dns;
#define HS_DNS_POORT 53

// Weer terug naar een open netwerk (geen wachtwoord) — het vaste wachtwoord
// (v0.2.260923.15) loste de MAC-rotatie mogelijk op, maar botst frontaal met
// Brendans eigenlijke doel: iedereen zonder voorkennis moet het netwerk
// kunnen zien, inloggen en een bericht kunnen sturen. Een wachtwoord (hoe
// makkelijk ook) is per definitie iets dat je vooraf moet weten — dat weegt
// hier zwaarder dan stabielere MAC-herkenning. mac_record.h's MAC-koppeling
// blijft wel gewoon bestaan (werkt nog steeds binnen één sessie, en op
// apparaten/OSen die niet roteren) — puur de wachtwoord-mitigatie is
// teruggedraaid; het bestaande localStorage-mechanisme (webapp_html.h) is nu
// weer de primaire weg voor "ingelogd blijven".
static void _hs_creds_genereren() {
    // 0.2.261129.5: het netwerk heet naar de boot (bv. "GLORY"), op elke computer aan boord gelijk.
    // De computernaam (net_eigen_naam) is de plek aan boord (salon, vooronder) en hoort hier niet.
    const char* bn = info_boot_naam();
    if (bn && bn[0]) snprintf(_hs_ssid, sizeof(_hs_ssid), "%s", bn);
    else             snprintf(_hs_ssid, sizeof(_hs_ssid), "BKOS");
    _hs_wachtwoord[0] = '\0';
}

bool wifi_hotspot_actief() { return _hs_actief; }

// Zoekt het MAC-adres op van een client-IP in de lijst van momenteel
// geassocieerde hotspot-stations (softAP DHCP-lease-lijst) — dus alleen
// zinvol zolang die client ook echt via de eigen hotspot verbonden is (zie
// mac_record.h). Geeft false als de lijst leeg is of het IP er niet in
// voorkomt (bv. het apparaat is intussen losgekoppeld).
bool wifi_mac_voor_ip(IPAddress ip, uint8_t mac_uit[6]) {
    wifi_sta_list_t      wifi_sta_list;
    esp_netif_sta_list_t netif_sta_list;
    if (esp_wifi_ap_get_sta_list(&wifi_sta_list) != ESP_OK) return false;
    if (esp_netif_get_sta_list(&wifi_sta_list, &netif_sta_list) != ESP_OK) return false;
    for (int i = 0; i < netif_sta_list.num; i++) {
        esp_netif_sta_info_t& info = netif_sta_list.sta[i];
        if (IPAddress(info.ip.addr) == ip) {
            memcpy(mac_uit, info.mac, 6);
            return true;
        }
    }
    return false;
}

void wifi_hotspot_info(char* ssid_out, size_t ssid_len, char* wachtwoord_out, size_t wachtwoord_len) {
    if (ssid_out && ssid_len)             { strncpy(ssid_out, _hs_ssid, ssid_len - 1); ssid_out[ssid_len - 1] = '\0'; }
    if (wachtwoord_out && wachtwoord_len) { strncpy(wachtwoord_out, _hs_wachtwoord, wachtwoord_len - 1); wachtwoord_out[wachtwoord_len - 1] = '\0'; }
}

const char* wifi_hotspot_naam() { return wifi_hotspot_actief() ? _hs_ssid : ""; }
void wifi_hotspot_starten() {
    if (_hs_actief) return;
    _hs_creds_genereren();
    WiFi.mode(WIFI_AP_STA);
    WiFi.setSleep(false);  // zie _wifi_verbinden_intern() — voorkomt trage/gemiste verbindingen
    WiFi.softAP(_hs_ssid);  // geen wachtwoord = open netwerk
    _hs_actief = true;

    // Captive portal: alle DNS-namen wijzen naar dit apparaat zelf, zodat
    // telefoon/computer bij het verbinden met de hotspot uit zichzelf een
    // "Log in op netwerk"-melding tonen die naar de webapp doorstuurt (samen
    // met webapp.ino's onNotFound()-redirect naar "/" voor élk verzoek).
    // DNS (captive portal), webapp en websocket-server worden NIET hier gestart maar in
    // wifi_hotspot_tick() (hoofdlus): deze functie wordt ook vanuit andere taken aangeroepen
    // (OTA-download, BESTANDEN-knop) en die servers zijn niet thread-safe.

    // Webapp + websocket-server: bkos_client_setup()/webapp_setup() draaiden
    // ooit synchroon in hw_setup() vóór de splash-vertraging, gelijktijdig met
    // de asynchrone wifi-opstarttaak — dat gaf op echte hardware een boot-lus
    // (zie bkos_client.h). Hier starten ze pas via wifi_hotspot_tick()'s
    // vertraagde auto-start (of een latere handmatige tik), ruim ná het
    // opstarten, met de GUI/wifi-taken allang in rust — dus buiten het venster
    // waarin die crash destijds optrad.
}

void wifi_hotspot_stoppen() {
    if (!_hs_actief) return;
    // DNS/webapp/websocket stoppen gebeurt in wifi_hotspot_tick() (hoofdlus), zie wifi_hotspot_starten()
    WiFi.softAPdisconnect(true);
    _hs_actief = false;
    WiFi.mode((wifi_verbonden || net_modus != NET_STANDALONE) ? WIFI_STA : WIFI_OFF);   // ESP-NOW heeft de radio nodig
}

void wifi_hotspot_tick() {
    // Eenmalige auto-start kort ná opstarten — niet synchroon in hw_setup()
    // zelf (zie toelichting hierboven), maar hier vanuit de achtergrondlus,
    // die pas na de eerste paar seconden voor het eerst draait.
    static bool auto_gedaan = false;
    if (!auto_gedaan && (_wifi_boot_klaar || millis() > 120000UL)) {   // pas na de opstart-downloads (zie netwerk_taak)
        auto_gedaan = true;
        wifi_hotspot_starten();
    }
    // Servers volgen de hotspot-stand, uitsluitend hier in de hoofdlus (zelfde taak als
    // bkos_client_loop/webapp_loop) — nooit vanuit een andere taak, zie wifi_hotspot_starten().
    static bool servers = false;
    if (_hs_actief && !servers) {
        servers = true;
        _hs_dns.start(HS_DNS_POORT, "*", WiFi.softAPIP());
        bkos_client_setup();
        webapp_setup();
    } else if (!_hs_actief && servers) {
        servers = false;
        _hs_dns.stop();
        webapp_stop();
        bkos_client_stop();
    }
    if (_hs_actief && servers) _hs_dns.processNextRequest();
}
#else  // PLATFORM_PICO — geen concurrent AP+STA ondersteund, functie is een no-op
bool     wifi_hotspot_actief() { return false; }
void     wifi_hotspot_info(char* ssid_out, size_t ssid_len, char* wachtwoord_out, size_t wachtwoord_len) {
    if (ssid_out && ssid_len) ssid_out[0] = '\0';
    if (wachtwoord_out && wachtwoord_len) wachtwoord_out[0] = '\0';
}
void wifi_hotspot_starten() {}
const char* wifi_hotspot_naam() { return ""; }
void wifi_hotspot_stoppen() {}
void wifi_hotspot_tick() {}
bool wifi_mac_voor_ip(IPAddress ip, uint8_t mac_uit[6]) { return false; }
#endif

// ─── WiFi verbreken (energiebesparing) ───────────────────────────────────────
static void _wifi_verbreken_intern() {
    if (wifi_ota_modus || wifi_hotspot_actief()) return;
#if PLATFORM_ESP32
    if (net_modus != NET_STANDALONE) {
        WiFi.disconnect(false);
        wifi_verbonden = false;
        return;
    }
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
#else
    WiFi.disconnect(true);
#endif
    wifi_verbonden = false;
}

// ─── Achtergrond netwerk taak (Core 0) ───────────────────────────────────────
bool test_sta_uit = false, test_hotspot_uit = false, test_espnow_uit = false;
void test_opties_laden() {
    Preferences p;
    if (p.begin("test", true)) {
        test_sta_uit = p.getBool("sta", false); test_hotspot_uit = p.getBool("hs", false); test_espnow_uit = p.getBool("en", false);
        p.end();
    }
}
void test_opties_opslaan() {
    Preferences p; p.begin("test", false);
    p.putBool("sta", test_sta_uit); p.putBool("hs", test_hotspot_uit); p.putBool("en", test_espnow_uit);
    p.end();
}
// Nieuwe STA-verbinding (ander netwerk of na een onderbreking): IP-plaats (hooguit elke 3 uur per netwerk,
// niet voor een privé-hotspot) en doorgeven aan de tochtenadministratie. Alleen vanuit de netwerktaak.
static void _tocht_aanmelding(bool sta_ok) {
    static bool vorig = false;
    static char vorig_ssid[33] = "";
    if (!sta_ok) { vorig = false; return; }
    String s = WiFi.SSID();
    if (vorig && s == vorig_ssid) return;
    vorig = true;
    strncpy(vorig_ssid, s.c_str(), sizeof(vorig_ssid) - 1); vorig_ssid[sizeof(vorig_ssid) - 1] = 0;
    if (s.length() == 0) return;
    if (!tocht_prive(s.c_str())) wifi_locatie_bekend_check(s.c_str());
    tocht_verbonden(s.c_str(), wifi_locatie_plaats_voor(s.c_str()), false);
}

static void netwerk_taak(void* param) {
    vTaskDelay(1800 / portTICK_PERIOD_MS);

    _wifi_verbinden_intern();
    if (wifi_verbonden) {
        ntp_start_sync();
        for (int _ntp_i = 0; _ntp_i < 40 && time(nullptr) < 1000000UL; _ntp_i++)
            vTaskDelay(500 / portTICK_PERIOD_MS);
        if (!meteo_geladen) meteo_locatie_ophalen();
        meteo_weer_ophalen();
        meteo_getij_berekenen();
        getijdata_update_alle(getijdata_station_idx);
        ota_git_check();
        if (ota_versie_github.length() > 0 && ota_versie_github != BKOS_NUI_VERSIE)
            ota_nieuwer_beschikbaar = true;
    }
    // 0.2.261109.17: hotspot (met DNS/websocket/webapp) start pas NA de opstart-downloads (logboek .16: beide
    // tegelijk -> intern RAM zakte tot 1,8 KB). Even wachten tot de hoofdlus hem gestart heeft, anders zou
    // _wifi_verbreken_intern() hieronder de WiFi uitzetten vóór de hotspot er is.
    logboek_log("net: opstart-downloads klaar | RAM %u", _NET_RAM());
    _wifi_boot_klaar = true;
    for (int i = 0; i < 50 && !wifi_hotspot_actief(); i++) vTaskDelay(100 / portTICK_PERIOD_MS);
    _wifi_verbreken_intern();

    for (;;) {
#if PLATFORM_ESP32
        ulTaskNotifyTake(pdTRUE, 60000 / portTICK_PERIOD_MS);
#else
        vTaskDelay(60000 / portTICK_PERIOD_MS);
#endif

        unsigned long nu = millis();
        bool update_nodig = (!meteo_geladen) ||
                            (nu - meteo_laatste_update > 1800000UL);
        bool ota_gevraagd   = ota_check_aangevraagd;
        if (ota_gevraagd) ota_check_aangevraagd = false;

        bool getij_gevraagd = getijdata_ophalen_aangevraagd;
        bool meer_gevraagd  = getijdata_meer_laden_aangevraagd;
        int  getij_station  = getijdata_ophalen_station;
        if (getij_gevraagd) getijdata_ophalen_aangevraagd    = false;
        if (meer_gevraagd)  getijdata_meer_laden_aangevraagd = false;

        if (_wv_naar_master) {   // slave hoort de master niet: zit die op een ander (bekend, zichtbaar) netwerk?
            _wv_naar_master = false;
            _wv_laad();
            String nu_ssid = WiFi.SSID();
            // 0.2.261227.1/.2: kanaal van de master uit de scan; bekend netwerk op dat kanaal, anders (offline
            // eerst) zonder internet op zijn kanaal blijven. Zie _wv_volg_master().
            int volg = (!wifi_ota_modus && !_wifi_handm()) ? _wv_volg_master(true) : 1;
            if (volg == -1 && (_wv_master[0] || _wv_ap()[0]) && WiFi.status() == WL_CONNECTED && nu_ssid != _wv_master &&
                !wifi_ota_modus && !_wifi_handm()) {   // master niet in de scan (hotspot uit): oude route
                bool bekend = false; WifiCred wc[WIFI_MAX_CREDS]; int cnt = _wc_laad(wc);
                for (int i = 0; i < cnt; i++) if (_wv_master[0] && !strcmp(wc[i].ssid, _wv_master)) bekend = true;
                bool sta_zicht = false, ap_zicht = false;
#if PLATFORM_PICO
                int ns = WiFi.scanNetworks();
#else
                int ns = WiFi.scanNetworks(false, false);
#endif
                for (int s = 0; s < ns; s++) {
                    if (bekend && WiFi.SSID(s) == _wv_master) sta_zicht = true;
                    if (_wv_ap()[0] && WiFi.SSID(s) == _wv_ap()) ap_zicht = true;
                }
                WiFi.scanDelete();
                bool op_ap = _wv_ap()[0] && nu_ssid == _wv_ap();
                // Netwerk van de master (met internet) gaat voor; anders zijn hotspot (zonder internet)
                if (sta_zicht || (ap_zicht && !op_ap)) {
                    logboek_log("WiFi: naar %s van de master voor ESP-NOW", sta_zicht ? "het netwerk" : "de hotspot");
                    WiFi.disconnect(false); wifi_verbonden = false;
                    vTaskDelay(300 / portTICK_PERIOD_MS);
                    _wifi_verbinden_intern();
                }
            }
        }

        // 0.2.261209.3: tochten bijhouden + zonder verbinding elke wifi_zoek_min minuten zoeken (bekend netwerk,
        // daarna open netwerken voor het logboek). Alleen als de WiFi "aan" is = hotspot actief (zonder hotspot
        // gaat de verbinding na elke ronde bewust dicht, zie _wifi_verbreken_intern).
        bool sta_ok = (WiFi.status() == WL_CONNECTED);
        _tocht_aanmelding(sta_ok);
        tocht_tik(sta_ok, sta_ok ? WiFi.SSID().c_str() : "", wifi_hotspot_actief(), wifi_zoek_min);
#if PLATFORM_ESP32
        autolog_wifi(sta_ok, sta_ok ? WiFi.SSID().c_str() : "", sta_ok ? WiFi.BSSID() : nullptr, false);   // 0.2.261230.1: WiFi-sessies
#endif
        static unsigned long zoek_ms = 0;
        bool zoek_nodig = !sta_ok && wifi_locatie_mag() && wifi_hotspot_actief() && !test_sta_uit && !_wifi_handm() &&
                          (!zoek_ms || nu - zoek_ms >= (unsigned long)(wifi_zoek_min ? wifi_zoek_min : 5) * 60000UL);
        if (zoek_nodig) zoek_ms = nu;

        melding_hartslag_check();                  // plant hartslagbericht indien het tijd is
        bool melding_gevraagd = melding_wacht();   // berichten in de wachtrij?

        if (!update_nodig && !wifi_ota_modus && !ota_gevraagd && !getij_gevraagd && !meer_gevraagd && !melding_gevraagd && !zoek_nodig) continue;

        if (WiFi.status() != WL_CONNECTED) {
            if (zoek_nodig) logboek_log("WiFi: geen verbinding, zoeken (elke %u min) | RAM %u", (unsigned)wifi_zoek_min, _NET_RAM());
            _wifi_verbinden_intern();
            _tocht_aanmelding(WiFi.status() == WL_CONNECTED);
        }

        logboek_log("net: cyclus (weer %d ota %d getij %d melding %d) | RAM %u", update_nodig, ota_gevraagd, getij_gevraagd || meer_gevraagd, melding_gevraagd, _NET_RAM());
        if (wifi_verbonden) {
            if (meer_gevraagd) {
                getijdata_meer_ophalen_nu(getij_station);
            } else if (getij_gevraagd) {
                getijdata_ophalen_nu(getij_station);
            }
            if (update_nodig) {
                meteo_weer_ophalen();
                meteo_getij_berekenen();
                getijdata_check_update(getijdata_station_idx);
                ota_git_check();
                if (ota_versie_github.length() > 0 && ota_versie_github != BKOS_NUI_VERSIE)
                    ota_nieuwer_beschikbaar = true;
                mac_record_opschonen();   // meegelift op deze ~30-minutencyclus, hoeft niet exact dagelijks
                wifi_locatie_bekend_check(WiFi.SSID().c_str());   // hooguit elke 3 uur / bij ander netwerk: IP-plaats
            } else if (ota_gevraagd) {
                ota_git_check();
                if (ota_versie_github.length() > 0 && ota_versie_github != BKOS_NUI_VERSIE)
                    ota_nieuwer_beschikbaar = true;
            }
            melding_netwerk_verwerk();             // verstuur wachtende berichten
            logboek_log("net: cyclus klaar | RAM %u", _NET_RAM());
        } else if (getij_gevraagd || meer_gevraagd) {
            getijdata_ophalen_klaar = true;
        }

        if (!wifi_ota_modus) _wifi_verbreken_intern();
    }
}

// Blokkerende, synchrone verbindingspoging — geen achtergrondtaak nodig.
// Gebruikt door het herstelmenu, dat vóór wifi_taak_start() draait.
bool wifi_verbind_opgeslagen() {
    _wifi_verbinden_intern();
    return wifi_verbonden;
}

// ─── Publieke API ─────────────────────────────────────────────────────────────
void wifi_taak_start() {
#if PLATFORM_PICO
    _wifi_verbinden_intern();
    if (wifi_verbonden) ntp_start_sync();
#else
    PLATFORM_TASK_CREATE(
        netwerk_taak,
        "netwerk",
        20480,
        NULL,
        1,
        &netwerk_task_handle
    );
#endif
}

void wifi_ota_zet(bool actief) {
    wifi_ota_modus = actief;
#if PLATFORM_ESP32
    if (actief && netwerk_task_handle) xTaskNotifyGive(netwerk_task_handle);
#endif
}

void wifi_verbind_aanvragen() {
#if PLATFORM_ESP32
    if (netwerk_task_handle) xTaskNotifyGive(netwerk_task_handle);
#endif
}

void getijdata_ophalen_aanvragen(int station) {
    getijdata_ophalen_station     = station;
    getijdata_ophalen_klaar       = false;
    getijdata_ophalen_aangevraagd = true;
#if PLATFORM_ESP32
    if (netwerk_task_handle) xTaskNotifyGive(netwerk_task_handle);
#endif
}

void getijdata_meer_laden_aanvragen(int station) {
    getijdata_ophalen_station        = station;
    getijdata_ophalen_klaar          = false;
    getijdata_meer_laden_aangevraagd = true;
#if PLATFORM_ESP32
    if (netwerk_task_handle) xTaskNotifyGive(netwerk_task_handle);
#endif
}

bool wifi_verbind(const char* ssid, const char* wachtwoord, int kanaal, const uint8_t* bssid) {
    // Eerst onthouden, pas dan verbinden: een zwakke of trage verbinding (bv.
    // repeater) mag het ingetypte wachtwoord niet kwijt laten raken. Een fout
    // wachtwoord wordt bij een nieuwe poging voor dezelfde SSID overschreven;
    // de achtergrondtaak probeert opgeslagen netwerken zelf opnieuw.
    wifi_handmatig_bezig();   // achtergrondtaak niet ertussen (0.2.261202.1)
    uint32_t stil0 = _wv_bezig_start();   // ESP-NOW even stil (0.2.261205.1)
    wifi_creds_toevoegen(ssid, wachtwoord);
    _wv_laad();
    if (ssid && strcmp(ssid, _wv_voorkeur)) {   // zelf gekozen: dit netwerk gaat voortaan voor
        strncpy(_wv_voorkeur, ssid, sizeof(_wv_voorkeur) - 1); _wv_voorkeur[sizeof(_wv_voorkeur) - 1] = 0;
        _wv_bewaar("voorkeur", _wv_voorkeur);
    }
    WiFi.disconnect(false);
    vTaskDelay(300 / portTICK_PERIOD_MS);
    _wifi_kies_sterkste_ap();
    const char* pw = wachtwoord ? wachtwoord : "";
    unsigned long t = millis();
#if PLATFORM_ESP32
    if (bssid && kanaal > 0) {   // gericht naar het sterkste access point uit de scan van het WIFI-scherm
        logboek_log("WiFi: handmatig '%s' via %02X:%02X:%02X:%02X:%02X:%02X kan %d", ssid,
                    bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5], kanaal);
        WiFi.begin(ssid, pw, kanaal, bssid);
        while (WiFi.status() != WL_CONNECTED && millis() - t < 12000) { wifi_handmatig_bezig(); delay(300); }
        if (WiFi.status() != WL_CONNECTED) {
            logboek_log("WiFi: handmatig '%s' gericht mislukt (status %d), nu zonder BSSID", ssid, (int)WiFi.status());
            WiFi.disconnect(false);
            vTaskDelay(300 / portTICK_PERIOD_MS);
        }
    }
#endif
    if (WiFi.status() != WL_CONNECTED) {
        if (!bssid) logboek_log("WiFi: handmatig '%s'", ssid);
        WiFi.begin(ssid, pw);
        while (WiFi.status() != WL_CONNECTED && millis() - t < 25000) { wifi_handmatig_bezig(); delay(300); }
    }
    wifi_verbonden = (WiFi.status() == WL_CONNECTED);
    _wv_bezig_eind(stil0);
    logboek_log("WiFi: handmatig '%s' %s na %lu ms (status %d)", ssid, wifi_verbonden ? "VERBONDEN" : "MISLUKT", millis() - t, (int)WiFi.status());
    if (wifi_verbonden) {
        _wifi_handm_ms = 0;
        ntp_forceer_hersync();  // nieuw netwerk kan een andere/betere NTP-route hebben
    }
    return wifi_verbonden;
}

void wifi_setup() {
    // Verbinding gaat via wifi_taak_start()
}

void wifi_loop() {
#if PLATFORM_PICO
    static unsigned long _laatste_check = 0;
    if (millis() - _laatste_check < 300000UL) return;
    _laatste_check = millis();
    if (WiFi.status() != WL_CONNECTED) _wifi_verbinden_intern();
    if (wifi_verbonden) {
        meteo_weer_ophalen();
        ota_git_check();
    }
#endif
}

void wifi_reset() {
    wifi_creds_wis_alles();
#if PLATFORM_ESP32
    WiFiManager wm;
    wm.resetSettings();
#endif
    PLATFORM_REBOOT();
}

bool wifi_check() {
    wifi_verbonden = (WiFi.status() == WL_CONNECTED);
    return wifi_verbonden;
}

void ntp_setup() {
    if (!wifi_verbonden) return;
    ntp_start_sync();
}

// Start (opnieuw) de NTP-sync met de actieve tijdzone. Platform-afhankelijk:
// op ESP32 combineert configTzTime() de POSIX TZ-regel (incl. automatische
// zomertijd) met de NTP-fetch in één call; arduino-pico kent configTzTime()
// niet (WiFiNTP.h's configTime-macro heeft bovendien een geheel andere
// betekenis dan de ESP32-versie), dus daar blijft de bestaande configTime()
// staan en wordt alleen de TZ-omgevingsvariabele apart gezet.
void ntp_start_sync() {
#if PLATFORM_ESP32
    configTzTime(tijdzone_tz_actief(), NTP_SERVER1, NTP_SERVER2);
#else
    configTime(NTP_GMT_OFFSET, NTP_DST_OFFSET, NTP_SERVER1, NTP_SERVER2);
    tijdzone_toepassen();
#endif
}

bool ntp_synced() { return ntp_gesync; }

void ntp_forceer_hersync() {
    ntp_gesync             = false;
    ntp_herhaal_gevraagd   = true;
    if (wifi_verbonden) { ntp_start_sync(); ntp_herhaal_gevraagd = false; }
}

// Blokkerend pollen tot getLocalTime() lukt of de timeout verstrijkt — voor
// UI-acties (TIJD OPHALEN) die synchroon op een resultaat wachten.
bool ntp_wacht_op_sync(uint32_t timeout_ms) {
    unsigned long t0 = millis();
    struct tm t;
    while (millis() - t0 < timeout_ms) {
#if PLATFORM_ESP32
        if (getLocalTime(&t, 0)) {
#else
        time_t nu = time(nullptr);
        if (nu > 1000000000UL && localtime_r(&nu, &t)) {
#endif
            char buf[8];
            snprintf(buf, sizeof(buf), "%02d:%02d", t.tm_hour, t.tm_min);
            klok_tijd  = String(buf);
            ntp_gesync = true;
            return true;
        }
        delay(200);
    }
    return false;
}

// Tijd rechtstreeks zetten (geen NTP) — voor handmatige invoer als ophalen
// niet lukt. jaar/maand/dag/uur/minuut zijn LOKALE tijd; mktime() rekent op
// basis van de al toegepaste tijdzone (tijdzone_toepassen()) om naar UTC.
bool tijd_handmatig_zetten(int jaar, int maand, int dag, int uur, int minuut) {
    tijdzone_toepassen();
    struct tm t = {0};
    t.tm_year  = jaar - 1900;
    t.tm_mon   = maand - 1;
    t.tm_mday  = dag;
    t.tm_hour  = uur;
    t.tm_min   = minuut;
    t.tm_sec   = 0;
    t.tm_isdst = -1;   // laat de C-bibliotheek de DST-status uit de TZ-regel afleiden
    time_t epoch = mktime(&t);
    if (epoch < 0) return false;
    struct timeval tv = { (long)epoch, 0 };
    settimeofday(&tv, nullptr);
    ntp_gesync = true;   // telt als "bekend" — een volgende WiFi-fetch mag dit weer overschrijven
    char buf[8];
    snprintf(buf, sizeof(buf), "%02d:%02d", uur, minuut);
    klok_tijd = String(buf);
    if (net_modus != NET_STANDALONE) net_tijd_sturen();
    return true;
}

void wifi_ontkoppelen() {
    if (!wifi_ota_modus) _wifi_verbreken_intern();
}

void ntp_loop() {
    // Zelfherstellend: als WiFi verbinding krijgt terwijl de tijd nog niet
    // gesynchroniseerd is, start de SNTP-client hier alsnog. Zonder dit blijft
    // de klok voorgoed op "--:--" staan wanneer de allereerste boot-poging
    // (netwerk_taak) mislukte (bv. router na stroomstoring trager dan de
    // ESP32) — configTime()/configTzTime() werd daarna nergens opnieuw
    // aangeroepen, ook niet bij een latere automatische of handmatige
    // herverbinding. ntp_herhaal_gevraagd bedient daarnaast een expliciete
    // "opnieuw ophalen"-actie vanuit de UI, ook als de tijd al bekend was.
    static bool _ntp_vorige_verbonden = false;
    bool moet_starten = wifi_verbonden &&
                        ((!_ntp_vorige_verbonden && !ntp_gesync) || ntp_herhaal_gevraagd);
    if (moet_starten) {
        ntp_start_sync();
        ntp_herhaal_gevraagd = false;
    }
    _ntp_vorige_verbonden = wifi_verbonden;

    if (millis() - ntp_last_sync < 30000) return;
    ntp_last_sync = millis();
    struct tm t;
#if PLATFORM_ESP32
    if (getLocalTime(&t, 0)) {
#else
    time_t nu = time(nullptr);
    if (nu > 1000000000UL && localtime_r(&nu, &t)) {
#endif
        char buf[8];
        snprintf(buf, sizeof(buf), "%02d:%02d", t.tm_hour, t.tm_min);
        klok_tijd  = String(buf);
        if (!ntp_gesync) {
            ntp_gesync = true;
            if (net_modus != NET_STANDALONE) net_tijd_sturen();
        }
    }
}

void ntp_vanaf_net(time_t epoch) {
#if PLATFORM_ESP32
    if (ntp_gesync) return;
    if (epoch < 1700000000UL) return;
    tijdzone_toepassen();
    struct timeval tv = { (long)epoch, 0 };
    settimeofday(&tv, nullptr);
    ntp_gesync = true;
    struct tm t;
    if (getLocalTime(&t, 0)) {
        char buf[8];
        snprintf(buf, sizeof(buf), "%02d:%02d", t.tm_hour, t.tm_min);
        klok_tijd = String(buf);
    }
#endif
}
