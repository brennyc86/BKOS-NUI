// wifi_locatie.cpp — zie wifi_locatie.h
#include <Arduino.h>      // eerst: melding.h gebruikt String, platform.h haalt Arduino.h niet binnen
#include <time.h>
#include "wifi_locatie.h"
#include "platform.h"
#include "logboek.h"
#include "melding.h"
#include "bkos_net.h"     // net_modus
#include "tocht.h"        // logboek van netwerk-/locatiegebeurtenissen
#include "autolog.h"      // WiFi-sessies (0.2.261230.1)

bool    wifi_locatie_aan      = true;    // standaard aan: zoeken naar (open) WiFi + logboek (uit te zetten in CONFIG)
uint8_t wifi_zoek_min         = 5;       // 1 / 5 / 10
bool    wifi_diefstal_melding = false;   // bericht bij open WiFi / andere plaats: standaard uit (Brendan 9 dec)

const char* info_boot_naam();   // screen_info.h (hier niet: die trekt schermkoppen mee)
void        melding_verstuur_nu();
void        ntp_start_sync();

#if PLATFORM_ESP32
#include <WiFi.h>
#include <WiFiClient.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <esp_heap_caps.h>

#define WL_RAM_MIN        30000u                     // minder vrij intern RAM: niet doen
#define WL_OPNIEUW_OK_MS  (6UL * 3600UL * 1000UL)    // zelfde open netwerk pas na 6 uur opnieuw
#define WL_OPNIEUW_NIET_MS (2UL * 3600UL * 1000UL)   // na een mislukte poging (inlogpagina e.d.) na 2 uur
#define WL_BEKEND_MS      (3UL * 3600UL * 1000UL)    // op een bekend netwerk hooguit elke 3 uur
#define WL_MELD_S         (24UL * 3600UL)            // zelfde netwerk+plaats hooguit 1 bericht per 24 uur
#define WL_POG_N          8
#define WL_DD_N           6

static unsigned _wl_ram() { return (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL); }

// ─── Laatst bekende plaats (Preferences "wloc") ───────────────────────────────
static bool     _wl_geladen = false;
static char     _wl_plaats[32] = "", _wl_land[8] = "", _wl_ssid[33] = "";
static uint32_t _wl_tijd = 0;                 // epoch van de laatste plaatsbepaling (0 = onbekend)
static float    _wl_lat = 0, _wl_lon = 0;
static char     _wl_tekst[64] = "";
struct WlDd { uint32_t hash; uint32_t epoch; };
static WlDd     _wl_dd[WL_DD_N];              // ontdubbeling berichten (netwerk+plaats)

static uint32_t _wl_hash(const char* a, const char* b) {
    uint32_t h = 2166136261u;
    for (const char* p = a; p && *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
    h ^= '|'; h *= 16777619u;
    for (const char* p = b; p && *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
    return h ? h : 1;
}

static void _wl_tekst_maak() {
    if (!_wl_plaats[0] && !_wl_ssid[0]) { _wl_tekst[0] = 0; return; }
    char tb[16] = "";
    if (_wl_tijd > 1000000UL) {
        time_t t = (time_t)_wl_tijd; struct tm lt; localtime_r(&t, &lt);
        snprintf(tb, sizeof(tb), " %02d-%02d %02d:%02d", lt.tm_mday, lt.tm_mon + 1, lt.tm_hour, lt.tm_min);
    }
    snprintf(_wl_tekst, sizeof(_wl_tekst), "%s%s%s%s%s", _wl_plaats[0] ? _wl_plaats : "?",
             _wl_land[0] ? " (" : "", _wl_land, _wl_land[0] ? ")" : "", tb);
}

static void _wl_laad() {
    if (_wl_geladen) return;
    _wl_geladen = true;
    memset(_wl_dd, 0, sizeof(_wl_dd));
    Preferences p;
    if (!p.begin("wloc", true)) return;   // bestaat nog niet
    strncpy(_wl_plaats, p.getString("pl", "").c_str(), sizeof(_wl_plaats) - 1);
    strncpy(_wl_land,   p.getString("ld", "").c_str(), sizeof(_wl_land) - 1);
    strncpy(_wl_ssid,   p.getString("ss", "").c_str(), sizeof(_wl_ssid) - 1);
    _wl_tijd = p.getUInt("t", 0);
    _wl_lat = p.getFloat("la", 0); _wl_lon = p.getFloat("lo", 0);
    if (p.getBytesLength("dd") == sizeof(_wl_dd)) p.getBytes("dd", _wl_dd, sizeof(_wl_dd));
    p.end();
    _wl_tekst_maak();
}

static void _wl_bewaar() {
    Preferences p;
    if (!p.begin("wloc", false)) return;
    p.putString("pl", _wl_plaats); p.putString("ld", _wl_land); p.putString("ss", _wl_ssid);
    p.putUInt("t", _wl_tijd); p.putFloat("la", _wl_lat); p.putFloat("lo", _wl_lon);
    p.putBytes("dd", _wl_dd, sizeof(_wl_dd));
    p.end();
}

// true = dit netwerk+plaats is de afgelopen 24 uur al gemeld. Zonder geldige klok telt alles wat al in de
// lijst staat als gemeld (liever een bericht te weinig dan een herstartlus die blijft appen).
static bool _wl_al_gemeld(uint32_t h, uint32_t nu) {
    for (int i = 0; i < WL_DD_N; i++) {
        if (_wl_dd[i].hash != h) continue;
        if (nu < 1000000UL) return true;                  // geen klok: wat in de lijst staat telt als gemeld
        if (_wl_dd[i].epoch < 1000000UL) continue;        // toen geen klok, nu wel: tijd onbekend → niet blokkeren
        if (nu - _wl_dd[i].epoch < WL_MELD_S) return true;
    }
    return false;
}
static void _wl_gemeld(uint32_t h, uint32_t nu) {
    int oudste = 0;
    for (int i = 0; i < WL_DD_N; i++) {
        if (_wl_dd[i].hash == h) { oudste = i; break; }
        if (_wl_dd[i].epoch < _wl_dd[oudste].epoch) oudste = i;
    }
    _wl_dd[oudste].hash = h; _wl_dd[oudste].epoch = nu;
}

// ─── Pogingen op open netwerken (alleen in RAM) ───────────────────────────────
struct WlPog { uint32_t hash; uint32_t ms; bool ok; };
static WlPog _wl_pog[WL_POG_N];
static int   _wl_pog_volgende = 0;

bool wifi_locatie_mag() {
    return wifi_locatie_aan && (net_modus == NET_STANDALONE || net_modus == NET_MASTER);
}

bool wifi_locatie_open_proberen(const char* ssid) {
    uint32_t h = _wl_hash(ssid, "");
    for (int i = 0; i < WL_POG_N; i++) {
        if (!_wl_pog[i].hash || _wl_pog[i].hash != h) continue;
        uint32_t wacht = _wl_pog[i].ok ? WL_OPNIEUW_OK_MS : WL_OPNIEUW_NIET_MS;
        if (millis() - _wl_pog[i].ms < wacht) return false;
    }
    return true;
}

void wifi_locatie_open_poging(const char* ssid, bool ok) {
    uint32_t h = _wl_hash(ssid, "");
    int k = -1;
    for (int i = 0; i < WL_POG_N; i++) if (_wl_pog[i].hash == h) k = i;
    if (k < 0) { k = _wl_pog_volgende; _wl_pog_volgende = (_wl_pog_volgende + 1) % WL_POG_N; }
    _wl_pog[k].hash = h; _wl_pog[k].ms = millis(); _wl_pog[k].ok = ok;
}

// ─── HTTP (gewone HTTP, geen TLS; volgt geen redirects) ───────────────────────
static int _wl_get(const char* url, char* uit, size_t n) {
    if (uit && n) uit[0] = 0;
    if (WiFi.status() != WL_CONNECTED) return -100;
    WiFiClient c;
    HTTPClient h;
    h.setConnectTimeout(6000);
    h.setTimeout(6000);
    h.useHTTP10(true);
    h.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    if (!h.begin(c, url)) return -101;
    int code = h.GET();
    if (code == 200 && uit && n > 1) {
        String b = h.getString();
        strncpy(uit, b.c_str(), n - 1); uit[n - 1] = 0;
    }
    h.end();
    return code;
}

bool wifi_locatie_internet_ok() {
    int code = _wl_get("http://connectivitycheck.gstatic.com/generate_204", nullptr, 0);
    logboek_log("WiFi-locatie: internetcheck HTTP %d%s", code, code == 204 ? "" : " (geen 204: inlogpagina of geen internet)");
    return code == 204;
}

// "sleutel":"waarde" (zonder escapes; ip-api geeft gewone tekst) → uit
static void _wl_json_str(const char* j, const char* sleutel, char* uit, size_t n) {
    uit[0] = 0;
    char k[24]; snprintf(k, sizeof(k), "\"%s\":\"", sleutel);
    const char* p = strstr(j, k);
    if (!p) return;
    p += strlen(k);
    size_t i = 0;
    while (*p && *p != '"' && i < n - 1) uit[i++] = *p++;
    uit[i] = 0;
}
static float _wl_json_float(const char* j, const char* sleutel) {
    char k[24]; snprintf(k, sizeof(k), "\"%s\":", sleutel);
    const char* p = strstr(j, k);
    return p ? (float)atof(p + strlen(k)) : 0.0f;
}

// IP-geolocatie via ip-api.com (gratis, geen sleutel, max 45/min, alleen HTTP). true = gelukt.
static bool _wl_geo(char* plaats, size_t pn, char* land, size_t ln, float* lat, float* lon) {
    plaats[0] = 0; land[0] = 0; *lat = 0; *lon = 0;
    char* buf = (char*)malloc(384);
    if (!buf) return false;
    int code = _wl_get("http://ip-api.com/json/?fields=status,countryCode,city,lat,lon", buf, 384);
    bool ok = false;
    if (code == 200 && strstr(buf, "\"success\"")) {
        _wl_json_str(buf, "city", plaats, pn);
        _wl_json_str(buf, "countryCode", land, ln);
        *lat = _wl_json_float(buf, "lat"); *lon = _wl_json_float(buf, "lon");
        ok = plaats[0] || land[0];
    }
    logboek_log("WiFi-locatie: IP-locatie HTTP %d -> %s (%s) %.2f,%.2f", code, plaats[0] ? plaats : "?", land[0] ? land : "?", *lat, *lon);
    free(buf);
    return ok;
}

static uint32_t _wl_klok() {
    time_t nu = time(nullptr);
    if (nu < 1000000UL) {   // klok nog niet gelijk (bv. herstart zonder bekend netwerk): even NTP via dit netwerk
        ntp_start_sync();
        for (int i = 0; i < 16 && time(nullptr) < 1000000UL; i++) vTaskDelay(500 / portTICK_PERIOD_MS);
        nu = time(nullptr);
    }
    return nu < 1000000UL ? 0 : (uint32_t)nu;
}

static void _wl_onthoud(const char* ssid, const char* plaats, const char* land, float lat, float lon, uint32_t nu) {
    strncpy(_wl_plaats, plaats, sizeof(_wl_plaats) - 1); _wl_plaats[sizeof(_wl_plaats) - 1] = 0;
    strncpy(_wl_land, land, sizeof(_wl_land) - 1);       _wl_land[sizeof(_wl_land) - 1] = 0;
    strncpy(_wl_ssid, ssid, sizeof(_wl_ssid) - 1);       _wl_ssid[sizeof(_wl_ssid) - 1] = 0;
    _wl_lat = lat; _wl_lon = lon; _wl_tijd = nu;
    _wl_tekst_maak();
    autolog_ip_plaats(ssid, plaats, lat, lon);
}

static void _wl_tijd_tekst(uint32_t nu, char* uit, size_t n) {
    if (nu < 1000000UL) { snprintf(uit, n, "(tijd onbekend)"); return; }
    time_t t = (time_t)nu; struct tm lt; localtime_r(&t, &lt);
    snprintf(uit, n, "om %02d:%02d", lt.tm_hour, lt.tm_min);
}

static const char* _wl_boot() {
    const char* b = info_boot_naam();
    return (b && b[0]) ? b : "BKOS";
}

bool wifi_locatie_open_meld(const char* ssid) {
    _wl_laad();
    unsigned ram = _wl_ram();
    if (ram < WL_RAM_MIN) { logboek_log("WiFi-locatie: te weinig intern RAM (%u), overgeslagen", ram); return false; }
    logboek_log("WiFi-locatie: open netwerk '%s' heeft internet | RAM %u", ssid, ram);
    autolog_wifi(true, ssid, WiFi.BSSID(), true);   // korte sessie op het open netwerk (sluit in de volgende netwerkronde)
    char plaats[32], land[8]; float lat, lon;
    bool geo = _wl_geo(plaats, sizeof(plaats), land, sizeof(land), &lat, &lon);
    uint32_t nu = _wl_klok();
    if (geo) _wl_onthoud(ssid, plaats, land, lat, lon, nu);
    tocht_gebeurtenis(TT_EV_OPEN, ssid, plaats);
    tocht_verbonden(ssid, plaats, true);
    if (!wifi_diefstal_melding) {   // standaard: alleen logboek
        if (geo) _wl_bewaar();
        logboek_log("WiFi-locatie: open WiFi '%s' in %s vastgelegd (diefstal-melding uit)", ssid, plaats[0] ? plaats : "?");
        return true;
    }
    uint32_t h = _wl_hash(ssid, plaats);
    if (_wl_al_gemeld(h, nu)) {
        logboek_log("WiFi-locatie: '%s' / %s al gemeld (24 uur), geen bericht", ssid, plaats[0] ? plaats : "?");
        if (geo) _wl_bewaar();
        return true;
    }
    char tb[24]; _wl_tijd_tekst(nu, tb, sizeof(tb));
    char t[MELDING_TEKST_LEN];
    if (geo)
        snprintf(t, sizeof(t), "%s: verbonden met open WiFi \"%s\" in %s (%s) %s, ca. %.2f,%.2f",
                 _wl_boot(), ssid, plaats[0] ? plaats : "?", land[0] ? land : "?", tb, lat, lon);
    else
        snprintf(t, sizeof(t), "%s: verbonden met open WiFi \"%s\" %s (plaats onbekend)", _wl_boot(), ssid, tb);
    _wl_gemeld(h, nu);
    _wl_bewaar();
    if (!melding_aan) logboek_log("WiFi-locatie: berichten staan uit (CONFIG > MELDINGEN), alleen vastgelegd");
    melding_stuur(String(t), MELDING_CAT_STATUS);
    melding_verstuur_nu();   // nu, want zo meteen gaat de verbinding weer dicht
    logboek_log("WiFi-locatie: %s", t);
    return true;
}

void wifi_locatie_bekend_check(const char* ssid) {
    static char     vorig_ssid[33] = "";
    static uint32_t vorig_ms = 0;
    if (!(net_modus == NET_STANDALONE || net_modus == NET_MASTER) || !ssid || !ssid[0]) return;   // ook met ZOEKEN uit
    if (vorig_ms && !strcmp(vorig_ssid, ssid) && millis() - vorig_ms < WL_BEKEND_MS) return;
    _wl_laad();
    unsigned ram = _wl_ram();
    if (ram < WL_RAM_MIN) { logboek_log("WiFi-locatie: te weinig intern RAM (%u), later", ram); return; }
    strncpy(vorig_ssid, ssid, sizeof(vorig_ssid) - 1); vorig_ssid[sizeof(vorig_ssid) - 1] = 0;
    vorig_ms = millis() | 1;
    char plaats[32], land[8]; float lat, lon;
    if (!_wl_geo(plaats, sizeof(plaats), land, sizeof(land), &lat, &lon) || !plaats[0]) return;
    uint32_t nu = (uint32_t)time(nullptr); if (nu < 1000000UL) nu = 0;
    bool eerste = !_wl_plaats[0];
    bool anders = !eerste && (strcmp(_wl_plaats, plaats) || strcmp(_wl_land, land));
    _wl_onthoud(ssid, plaats, land, lat, lon, nu);
    if (anders) tocht_gebeurtenis(TT_EV_LOCATIE, ssid, plaats);
    if (anders && wifi_diefstal_melding) {
        uint32_t h = _wl_hash(ssid, plaats);
        if (!_wl_al_gemeld(h, nu)) {
            char tb[24]; _wl_tijd_tekst(nu, tb, sizeof(tb));
            char t[MELDING_TEKST_LEN];
            snprintf(t, sizeof(t), "%s: locatie gewijzigd naar %s (%s), WiFi \"%s\" %s, ca. %.2f,%.2f",
                     _wl_boot(), plaats, land[0] ? land : "?", ssid, tb, lat, lon);
            _wl_gemeld(h, nu);
            melding_stuur(String(t), MELDING_CAT_STATUS);   // netwerktaak verstuurt hem in deze cyclus
            logboek_log("WiFi-locatie: %s", t);
        }
    }
    _wl_bewaar();
}

const char* wifi_locatie_laatst() { _wl_laad(); return _wl_tekst; }
const char* wifi_locatie_plaats_voor(const char* ssid) { _wl_laad(); return (ssid && !strcmp(ssid, _wl_ssid)) ? _wl_plaats : ""; }

#else   // Pico e.a.: niet ondersteund
bool        wifi_locatie_mag() { return false; }
bool        wifi_locatie_open_proberen(const char*) { return false; }
void        wifi_locatie_open_poging(const char*, bool) {}
bool        wifi_locatie_internet_ok() { return false; }
bool        wifi_locatie_open_meld(const char*) { return false; }
void        wifi_locatie_bekend_check(const char*) {}
const char* wifi_locatie_laatst() { return ""; }
const char* wifi_locatie_plaats_voor(const char*) { return ""; }
#endif
