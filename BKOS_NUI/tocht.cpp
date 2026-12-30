// tocht.cpp — zie tocht.h
#include <Arduino.h>
#include <time.h>
#include <strings.h>   // strcasecmp
#include "tocht.h"
#include "platform.h"
#include "logboek.h"
#include "melding.h"
#include "bkos_net.h"     // net_modus

const char* info_boot_naam();
bool        io_motor_draait_ergens();

#if PLATFORM_ESP32
#include "platform_fs.h"
#include <esp_heap_caps.h>

#define TT_BESTAND     "/bkos_tocht.dat"
#define TT_MAGIC       0x54434832u   // "TCH2"
#define TT_N           10
#define TT_EV_N        24
#define TT_PRIVE_N     3
#define TT_MIN         60000UL
#define TT_BEVESTIG_MS (10UL * TT_MIN)      // nieuw netwerk: aankomst pas na 10 min bevestigen
#define TT_MOTOR_MIN_S 120u                 // < 2 motorminuten telt niet als gevaren

struct TtRec {
    uint32_t id, vertrek, aankomst;
    uint16_t motor_min; uint8_t vlag; uint8_t rsv;   // vlag bit0 = van open netwerk, bit1 = naar open netwerk, bit2 = kort ritje
    char van_ssid[24], van_plaats[20], naar_ssid[24], naar_plaats[20];
};
struct TtEv { uint32_t t; uint8_t soort; char ssid[24]; char plaats[20]; };
struct TtData {
    uint32_t magic;
    char     haven_ssid[33]; char haven_plaats[24]; uint8_t haven_open; uint8_t in_haven;
    uint32_t haven_sinds, gezien, weg_sinds, motor_s, volgend_id;
    char     prive[TT_PRIVE_N][33];
    uint8_t  rec_n, rec_kop, ev_n, ev_kop;
    TtRec    rec[TT_N];
    TtEv     ev[TT_EV_N];
};

static TtData*           _d = nullptr;
static SemaphoreHandle_t _mx = nullptr;
static bool              _vuil = false, _belangrijk = false;   // belangrijk = meteen bewaren
static uint32_t          _gezien_ms = 0, _tik_ms = 0, _motor_rest_ms = 0, _bewaar_ms = 0;
static uint32_t          _laatste_id = 0;
static char              _status[96] = "", _prive_txt[80] = "";
// Kandidaat-aankomst (alleen RAM)
static bool     _k_actief = false, _k_open = false;
static char     _k_ssid[33] = "", _k_plaats[24] = "";
static uint32_t _k_ms = 0, _k_epoch = 0, _k_gezien_ms = 0;

static bool _mag() { return net_modus == NET_STANDALONE || net_modus == NET_MASTER; }
static uint32_t _nu() { time_t t = time(nullptr); return t < 1000000L ? 0 : (uint32_t)t; }
static void _kopie(char* d, const char* s, size_t n) { strncpy(d, s ? s : "", n - 1); d[n - 1] = 0; }

static portMUX_TYPE _mx_mux = portMUX_INITIALIZER_UNLOCKED;
static bool _lock() {
    if (!_mx) {   // eenmalig aanmaken, ook als twee taken tegelijk de eerste zijn
        SemaphoreHandle_t m = xSemaphoreCreateMutex();
        portENTER_CRITICAL(&_mx_mux);
        if (!_mx) { _mx = m; m = nullptr; }
        portEXIT_CRITICAL(&_mx_mux);
        if (m) vSemaphoreDelete(m);
    }
    return _mx && xSemaphoreTake(_mx, pdMS_TO_TICKS(2000)) == pdTRUE;
}
static void _unlock() { xSemaphoreGive(_mx); }

static void _status_maak();

static void _laad() {   // onder lock
    if (_d) return;
    _d = (TtData*)heap_caps_calloc(1, sizeof(TtData), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!_d) _d = (TtData*)calloc(1, sizeof(TtData));
    if (!_d) return;
    File f = SPIFFS.open(TT_BESTAND, "r");
    if (f) {
        if (f.size() == sizeof(TtData)) f.read((uint8_t*)_d, sizeof(TtData));
        f.close();
    }
    if (_d->magic != TT_MAGIC) { memset(_d, 0, sizeof(TtData)); _d->magic = TT_MAGIC; _d->volgend_id = 1; }
    _gezien_ms = millis();   // na een herstart: eerst een volle drempel afwachten
    _tik_ms = millis();
    if (_d->rec_n) _laatste_id = _d->rec[(_d->rec_kop + TT_N - 1) % TT_N].id;
    _status_maak();
}

static void _bewaar() {   // onder lock
    if (!_d) return;
    File f = SPIFFS.open(TT_BESTAND, "w");
    if (f) { f.write((const uint8_t*)_d, sizeof(TtData)); f.close(); }
    _vuil = false; _belangrijk = false; _bewaar_ms = millis();
}

static const char* _naam(const char* plaats, const char* ssid) { return (plaats && plaats[0]) ? plaats : ssid; }

static void _status_maak() {
    if (!_d) { _status[0] = 0; return; }
    if (!_d->haven_ssid[0]) { snprintf(_status, sizeof(_status), "haven: nog onbekend"); return; }
    char lt[40] = "";
    if (_d->rec_n) {
        const TtRec& r = _d->rec[(_d->rec_kop + TT_N - 1) % TT_N];
        snprintf(lt, sizeof(lt), " | laatste tocht %.12s>%.12s", _naam(r.van_plaats, r.van_ssid), _naam(r.naar_plaats, r.naar_ssid));
    }
    snprintf(_status, sizeof(_status), "%s %.18s%s", _d->in_haven ? "haven:" : "weg van", _naam(_d->haven_plaats, _d->haven_ssid), lt);
}

static void _ev(uint8_t soort, const char* ssid, const char* plaats) {   // onder lock
    if (!_d) return;
    // dezelfde gebeurtenis meteen nog eens (bv. privé-hotspot bij elke herverbinding): één keer
    if (_d->ev_n) {
        TtEv& v = _d->ev[(_d->ev_kop + TT_EV_N - 1) % TT_EV_N];
        if (v.soort == soort && !strncmp(v.ssid, ssid ? ssid : "", sizeof(v.ssid) - 1) && (soort == TT_EV_PRIVE || soort == TT_EV_OPEN)) {
            v.t = _nu(); _vuil = true; return;
        }
    }
    TtEv& e = _d->ev[_d->ev_kop];
    e.t = _nu(); e.soort = soort;
    _kopie(e.ssid, ssid, sizeof(e.ssid)); _kopie(e.plaats, plaats, sizeof(e.plaats));
    _d->ev_kop = (_d->ev_kop + 1) % TT_EV_N;
    if (_d->ev_n < TT_EV_N) _d->ev_n++;
    _vuil = true; _belangrijk = true;
    logboek_log("tocht: gebeurtenis %u '%s' %s", soort, ssid ? ssid : "", plaats ? plaats : "");
}

static void _haven_zet(const char* ssid, const char* plaats, bool open) {   // onder lock
    _kopie(_d->haven_ssid, ssid, sizeof(_d->haven_ssid));
    _kopie(_d->haven_plaats, plaats, sizeof(_d->haven_plaats));
    _d->haven_open = open; _d->in_haven = 1;
    _d->haven_sinds = _d->gezien = _nu(); _gezien_ms = millis();
    _d->weg_sinds = 0; _d->motor_s = 0; _motor_rest_ms = 0;
    _vuil = true;
}

static void _tijd(uint32_t t, char* uit, size_t n, bool met_dag) {
    if (!t) { snprintf(uit, n, "?"); return; }
    static const char* mnd[] = {"jan","feb","mrt","apr","mei","jun","jul","aug","sep","okt","nov","dec"};
    time_t tt = (time_t)t; struct tm lt; localtime_r(&tt, &lt);
    if (met_dag) snprintf(uit, n, "%d %s %02d:%02d", lt.tm_mday, mnd[lt.tm_mon % 12], lt.tm_hour, lt.tm_min);
    else         snprintf(uit, n, "%02d:%02d", lt.tm_hour, lt.tm_min);
}

// Tocht vastleggen + bericht (onder lock)
static void _tocht(const char* naar_ssid, const char* naar_plaats, bool naar_open, uint32_t aankomst, bool kort = false) {
    TtRec& r = _d->rec[_d->rec_kop];
    memset(&r, 0, sizeof(r));
    r.id = _d->volgend_id++;
    r.vertrek = _d->weg_sinds; r.aankomst = aankomst;
    r.motor_min = (uint16_t)(_d->motor_s / 60 > 65535 ? 65535 : _d->motor_s / 60);
    r.vlag = (_d->haven_open ? 1 : 0) | (naar_open ? 2 : 0) | (kort ? 4 : 0);
    _kopie(r.van_ssid, _d->haven_ssid, sizeof(r.van_ssid)); _kopie(r.van_plaats, _d->haven_plaats, sizeof(r.van_plaats));
    _kopie(r.naar_ssid, naar_ssid, sizeof(r.naar_ssid));    _kopie(r.naar_plaats, naar_plaats, sizeof(r.naar_plaats));
    _d->rec_kop = (_d->rec_kop + 1) % TT_N;
    if (_d->rec_n < TT_N) _d->rec_n++;
    _laatste_id = r.id;
    if (kort) {   // kort ritje: wel in het automatische logboek, geen tochtverslag
        _ev(TT_EV_TERUG, naar_ssid, naar_plaats);
        logboek_log("tocht: kort ritje (%u motormin) terug in %s", (unsigned)r.motor_min, _naam(naar_plaats, naar_ssid));
        return;
    }
    _ev(TT_EV_AANKOMST, naar_ssid, naar_plaats);

    char v[24], a[24];
    _tijd(r.vertrek, v, sizeof(v), true);
    bool zelfde_dag = r.vertrek && r.aankomst && r.aankomst - r.vertrek < 20UL * 3600UL;
    _tijd(r.aankomst, a, sizeof(a), !zelfde_dag);
    const char* b = info_boot_naam();
    char t[MELDING_TEKST_LEN];
    snprintf(t, sizeof(t), "%s - tocht: vertrek %s %.20s, aankomst %s %.20s, motor %u min. Opgeslagen in het logboek van BKOS Online; voeg daar tekst, foto's of filmpjes toe.",
             (b && b[0]) ? b : "BKOS", v, _naam(r.van_plaats, r.van_ssid), a, _naam(r.naar_plaats, r.naar_ssid), (unsigned)r.motor_min);
    logboek_log("tocht: %s", t);
    melding_stuur(String(t), MELDING_CAT_EIGENAAR);
}

// Aankomst op het kandidaat-netwerk bevestigd (onder lock)
static void _aankomst() {
    _k_actief = false;
    if (!_d->haven_ssid[0]) { _haven_zet(_k_ssid, _k_plaats, _k_open); _ev(TT_EV_HAVEN, _k_ssid, _k_plaats); return; }
    if (_d->in_haven) {   // oude haven nog gezien: ander netwerk in dezelfde haven
        _haven_zet(_k_ssid, _k_plaats[0] ? _k_plaats : _d->haven_plaats, _k_open);
        _ev(TT_EV_HAVEN, _k_ssid, _d->haven_plaats);
        return;
    }
    uint32_t nu = _nu();
    uint32_t weg_s = (nu && _d->weg_sinds) ? nu - _d->weg_sinds : (millis() - _gezien_ms) / 1000;
    bool zelfde_plaats = _k_plaats[0] && _d->haven_plaats[0] && !strcasecmp(_k_plaats, _d->haven_plaats);
    if (zelfde_plaats && _d->motor_s < TT_MOTOR_MIN_S && weg_s < 3600) _ev(TT_EV_TERUG, _k_ssid, _k_plaats);
    else _tocht(_k_ssid, _k_plaats, _k_open, _k_epoch ? _k_epoch : nu);
    _haven_zet(_k_ssid, _k_plaats, _k_open);
}

void tocht_tik(bool sta_verbonden, const char* sta_ssid, bool hotspot, int zoek_min) {
    if (!_mag() || !_lock()) return;
    _laad();
    if (!_d) { _unlock(); return; }
    uint32_t ms = millis();
    uint32_t delta = ms - _tik_ms; _tik_ms = ms;
    if (delta > 120000UL) delta = 120000UL;
    uint32_t open_drempel = 3UL * (uint32_t)(zoek_min < 1 ? 1 : zoek_min) * TT_MIN;
    if (open_drempel < 15UL * TT_MIN) open_drempel = 15UL * TT_MIN;

    bool op_haven = _d->in_haven && !_d->haven_open && sta_verbonden && sta_ssid && !strcmp(sta_ssid, _d->haven_ssid);
    if (op_haven) {
        _gezien_ms = ms; _d->gezien = _nu();
        if (_d->motor_s) { _d->motor_s = 0; _motor_rest_ms = 0; _vuil = true; }
    } else if (io_motor_draait_ergens()) {
        _motor_rest_ms += delta;
        if (_motor_rest_ms >= 1000) { _d->motor_s += _motor_rest_ms / 1000; _motor_rest_ms %= 1000; _vuil = true; }
    }

    // Vertrek: haven te lang niet gezien
    if (_d->in_haven && _d->haven_ssid[0] && !op_haven) {
        uint32_t drempel = _d->haven_open ? open_drempel : (hotspot ? 10UL * TT_MIN : 45UL * TT_MIN);
        if (ms - _gezien_ms > drempel) {
            _d->in_haven = 0;
            _d->weg_sinds = _d->gezien ? _d->gezien : (_nu() ? _nu() - drempel / 1000 : 0);
            _ev(TT_EV_VERTREK, _d->haven_ssid, _d->haven_plaats);
        }
    }

    // Kandidaat-aankomst bevestigen of laten vervallen
    if (_k_actief) {
        if (!_k_open && sta_verbonden && sta_ssid && !strcmp(sta_ssid, _k_ssid)) _k_gezien_ms = ms;
        uint32_t houd = _k_open ? open_drempel : 2UL * TT_MIN;
        if (ms - _k_gezien_ms > houd) {
            _ev(TT_EV_VERVALLEN, _k_ssid, _k_plaats);
            _k_actief = false;
        } else if (_k_gezien_ms - _k_ms >= TT_BEVESTIG_MS && !io_motor_draait_ergens()) {
            _aankomst();
        }
    }

    if (_belangrijk || (_vuil && millis() - _bewaar_ms > 5UL * TT_MIN)) _bewaar();   // motorseconden: hooguit elke 5 min
    _status_maak();
    _unlock();
}

void tocht_verbonden(const char* ssid, const char* plaats, bool open) {
    if (!_mag() || !ssid || !ssid[0]) return;
    if (tocht_prive(ssid)) {
        if (_lock()) { _laad(); _ev(TT_EV_PRIVE, ssid, plaats); if (_d) _bewaar(); _unlock(); }
        return;
    }
    if (!_lock()) return;
    _laad();
    if (!_d) { _unlock(); return; }
    if (!_d->haven_ssid[0]) {
        _haven_zet(ssid, plaats, open);
        _ev(TT_EV_HAVEN, ssid, plaats);
    } else if (!strcmp(ssid, _d->haven_ssid)) {
        if (plaats && plaats[0] && !_d->haven_plaats[0]) { _kopie(_d->haven_plaats, plaats, sizeof(_d->haven_plaats)); _vuil = true; }
        if (!_d->in_haven) {   // terug in dezelfde haven
            uint32_t nu = _nu();
            uint32_t weg_s = (nu && _d->weg_sinds) ? nu - _d->weg_sinds : (millis() - _gezien_ms) / 1000;
            if (_d->motor_s >= TT_MOTOR_MIN_S && weg_s >= 15UL * 60UL) _tocht(ssid, _d->haven_plaats, open, nu, weg_s < TT_RIT_MAX_S);
            else _ev(TT_EV_TERUG, ssid, _d->haven_plaats);
            _haven_zet(ssid, _d->haven_plaats, open);
        } else {
            _gezien_ms = millis(); _d->gezien = _nu();
        }
        _k_actief = false;
    } else if (_k_actief && !strcmp(_k_ssid, ssid)) {
        if (plaats && plaats[0]) _kopie(_k_plaats, plaats, sizeof(_k_plaats));
        _k_gezien_ms = millis();
    } else {
        _k_actief = true; _k_open = open;
        _kopie(_k_ssid, ssid, sizeof(_k_ssid)); _kopie(_k_plaats, plaats, sizeof(_k_plaats));
        _k_ms = _k_gezien_ms = millis(); _k_epoch = _nu();
        _ev(TT_EV_NIEUW, ssid, plaats);
    }
    if (_vuil) _bewaar();
    _status_maak();
    _unlock();
}

void tocht_scan_gezien(const char* ssid) {
    if (!_mag() || !ssid || !ssid[0] || !_d) return;   // pas na de eerste tik geladen
    if (!_lock()) return;
    uint32_t ms = millis();
    if (_d->in_haven && _d->haven_open && !strcmp(ssid, _d->haven_ssid)) {
        _gezien_ms = ms; _d->gezien = _nu();
        if (_d->motor_s) { _d->motor_s = 0; _motor_rest_ms = 0; }
    }
    if (_k_actief && _k_open && !strcmp(ssid, _k_ssid)) _k_gezien_ms = ms;
    _unlock();
}

void tocht_gebeurtenis(uint8_t soort, const char* ssid, const char* plaats) {
    if (!_mag() || !_lock()) return;
    _laad();
    _ev(soort, ssid, plaats);
    if (_d) _bewaar();
    _unlock();
}

static bool _bevat(const char* s, const char* deel) {
    size_t n = strlen(deel);
    for (const char* p = s; *p; p++) if (!strncasecmp(p, deel, n)) return true;
    return false;
}

bool tocht_prive(const char* ssid) {
    if (!ssid || !ssid[0]) return false;
    bool lijst_ok = false, in_lijst = false;
    if (_lock()) {
        _laad();
        if (_d) { lijst_ok = true; for (int i = 0; i < TT_PRIVE_N; i++) if (_d->prive[i][0] && !strcmp(_d->prive[i], ssid)) in_lijst = true; }
        _unlock();
    }
    if (in_lijst) return true;
    (void)lijst_ok;
    // Herkenbare telefoonhotspots tellen altijd als privé (nooit een haven)
    static const char* tel[] = {"iphone", "android", "galaxy", "pixel", "hotspot", "redmi", "oneplus", "huawei", "xiaomi", "nokia", "moto "};
    for (const char* d : tel) if (_bevat(ssid, d)) return true;
    return false;
}

void tocht_prive_wissel(const char* ssid) {
    if (!ssid || !ssid[0] || !_lock()) return;
    _laad();
    if (_d) {
        int k = -1;
        for (int i = 0; i < TT_PRIVE_N; i++) if (!strcmp(_d->prive[i], ssid)) k = i;
        if (k >= 0) _d->prive[k][0] = 0;
        else {
            int vrij = 0;
            for (int i = 0; i < TT_PRIVE_N; i++) if (!_d->prive[i][0]) { vrij = i; break; }
            if (_d->prive[vrij][0]) {   // vol: schuif op, oudste eruit
                for (int i = 0; i < TT_PRIVE_N - 1; i++) memcpy(_d->prive[i], _d->prive[i + 1], 33);
                vrij = TT_PRIVE_N - 1;
            }
            _kopie(_d->prive[vrij], ssid, 33);
            if (!strcmp(_d->haven_ssid, ssid)) _d->haven_ssid[0] = 0;   // was als haven vastgelegd: vergeten
        }
        logboek_log("tocht: privé-hotspot '%s' %s", ssid, k >= 0 ? "verwijderd" : "toegevoegd");
        _bewaar();
        _status_maak();
    }
    _unlock();
}

const char* tocht_prive_lijst() {
    if (_lock()) {
        _laad();
        _prive_txt[0] = 0;
        if (_d) for (int i = 0; i < TT_PRIVE_N; i++) if (_d->prive[i][0]) {
            size_t l = strlen(_prive_txt);
            snprintf(_prive_txt + l, sizeof(_prive_txt) - l, "%s%s", l ? ", " : "", _d->prive[i]);
        }
        _unlock();
    }
    return _prive_txt;
}

uint32_t tocht_laatste_id() { return _laatste_id; }

static void _esc(String& s, const char* t) {
    for (const char* p = t; p && *p; p++) {
        char c = *p;
        if (c == '"' || c == '\\') { s += '\\'; s += c; }
        else if ((uint8_t)c < 0x20) s += ' ';
        else s += c;
    }
}
static void _rec_json(String& s, const TtRec& r) {
    s += F("{\"id\":"); s += r.id; s += F(",\"v\":"); s += r.vertrek; s += F(",\"a\":"); s += r.aankomst;
    s += F(",\"mm\":"); s += r.motor_min;
    s += F(",\"vs\":\""); _esc(s, r.van_ssid);  s += F("\",\"vp\":\""); _esc(s, r.van_plaats);
    s += F("\",\"ns\":\""); _esc(s, r.naar_ssid); s += F("\",\"np\":\""); _esc(s, r.naar_plaats);
    s += F("\",\"vo\":"); s += (r.vlag & 1) ? 1 : 0; s += F(",\"no\":"); s += (r.vlag & 2) ? 1 : 0;
    if (r.vlag & 4) s += F(",\"k\":1");
    s += '}';
}

void tocht_json(String& s) {
    s = F("{\"t\":\"tochten\"");
    if (!_lock()) { s += '}'; return; }
    _laad();
    if (_d) {
        s.reserve(3600);
        s += F(",\"haven\":{\"ssid\":\""); _esc(s, _d->haven_ssid); s += F("\",\"plaats\":\""); _esc(s, _d->haven_plaats);
        s += F("\",\"open\":"); s += _d->haven_open; s += F(",\"in\":"); s += _d->in_haven;
        s += F(",\"sinds\":"); s += _d->haven_sinds; s += F(",\"weg\":"); s += _d->weg_sinds;
        s += F("},\"motor_s\":"); s += _d->motor_s;
        s += F(",\"prive\":[");
        bool eerste = true;
        for (int i = 0; i < TT_PRIVE_N; i++) if (_d->prive[i][0]) { if (!eerste) s += ','; eerste = false; s += '"'; _esc(s, _d->prive[i]); s += '"'; }
        s += F("],\"l\":[");
        for (int i = 0; i < _d->rec_n; i++) {   // nieuwste eerst
            if (i) s += ',';
            _rec_json(s, _d->rec[(_d->rec_kop + TT_N - 1 - i) % TT_N]);
        }
        s += F("],\"ev\":[");
        for (int i = 0; i < _d->ev_n; i++) {
            const TtEv& e = _d->ev[(_d->ev_kop + TT_EV_N - 1 - i) % TT_EV_N];
            if (i) s += ',';
            s += F("{\"t\":"); s += e.t; s += F(",\"s\":"); s += e.soort;
            s += F(",\"ssid\":\""); _esc(s, e.ssid); s += F("\",\"p\":\""); _esc(s, e.plaats); s += F("\"}");
        }
        s += ']';
    }
    _unlock();
    s += '}';
}

void tocht_laatste_json(String& s) {
    s = F("{\"t\":\"tocht_nieuw\"");
    if (_lock()) {
        _laad();
        if (_d && _d->rec_n) { s += F(",\"r\":"); _rec_json(s, _d->rec[(_d->rec_kop + TT_N - 1) % TT_N]); }
        _unlock();
    }
    s += '}';
}

const char* tocht_status_tekst() { return _status; }

int tocht_aantal() {
    int n = 0;
    if (_lock()) { _laad(); n = _d ? _d->rec_n : 0; _unlock(); }
    return n;
}

bool tocht_regel(int i, char* kop, size_t kn, char* sub, size_t sn, bool* kort) {
    if (!_lock()) return false;
    _laad();
    bool ok = _d && i >= 0 && i < _d->rec_n;
    if (ok) {
        const TtRec& r = _d->rec[(_d->rec_kop + TT_N - 1 - i) % TT_N];
        char v[24], a[24];
        _tijd(r.vertrek, v, sizeof(v), true);
        bool zelfde_dag = r.vertrek && r.aankomst && r.aankomst - r.vertrek < 20UL * 3600UL;
        _tijd(r.aankomst, a, sizeof(a), !zelfde_dag);
        snprintf(kop, kn, "%s  %.20s > %.20s", v, _naam(r.van_plaats, r.van_ssid), _naam(r.naar_plaats, r.naar_ssid));
        char d[20] = "";
        if (r.vertrek && r.aankomst > r.vertrek) {
            uint32_t m = (r.aankomst - r.vertrek) / 60;
            snprintf(d, sizeof(d), ", %lu u %lu min", (unsigned long)(m / 60), (unsigned long)(m % 60));
        }
        snprintf(sub, sn, "%stot %s%s, motor %u min", (r.vlag & 4) ? "kort ritje (telt niet als tocht), " : "", a, d, (unsigned)r.motor_min);
        if (kort) *kort = (r.vlag & 4) != 0;
    }
    _unlock();
    return ok;
}

#else   // Pico e.a.: niet ondersteund
void        tocht_tik(bool, const char*, bool, int) {}
void        tocht_verbonden(const char*, const char*, bool) {}
void        tocht_scan_gezien(const char*) {}
void        tocht_gebeurtenis(uint8_t, const char*, const char*) {}
bool        tocht_prive(const char*) { return false; }
void        tocht_prive_wissel(const char*) {}
const char* tocht_prive_lijst() { return ""; }
uint32_t    tocht_laatste_id() { return 0; }
void        tocht_json(String& s) { s = F("{\"t\":\"tochten\"}"); }
void        tocht_laatste_json(String& s) { s = F("{\"t\":\"tocht_nieuw\"}"); }
const char* tocht_status_tekst() { return ""; }
int         tocht_aantal() { return 0; }
bool        tocht_regel(int, char*, size_t, char*, size_t, bool*) { return false; }
#endif
