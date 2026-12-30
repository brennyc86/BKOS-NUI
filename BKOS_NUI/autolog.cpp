// autolog.cpp — zie autolog.h
#include <Arduino.h>
#include <time.h>
#include <math.h>
#include "autolog.h"
#include "platform.h"
#include "logboek.h"
#include "tocht.h"
#include "bkos_net.h"     // net_modus

#if BKOS_LOGBOEK   // alleen de 7-inch (platform.h); elders de lege stubs onderaan
#include "platform_fs.h"
#include <esp_heap_caps.h>

#define AL_BESTAND   "/bkos_autolog.dat"
#define AL_MAGIC     0x414C4731u   // "ALG1"
#define AL_N         32
#define AL_POS_N     32
#define AL_BEWAAR_MS (10UL * 60000UL)   // lopende sessie: hooguit elke 10 min naar flash
#define AL_BEWEEG_M  500.0f             // grote verplaatsing: meer dan dit + beide nauwkeurigheden

struct AlSessie {
    uint32_t begin;          // epoch (0 = klok onbekend bij het begin)
    uint32_t duur_s;         // via millis, klopt ook zonder klok
    int32_t  lat, lon;       // graden x 1e5 (beide 0 = onbekend)
    uint32_t nauwk;          // meter (0 = onbekend)
    uint8_t  bssid[6];
    uint8_t  bron;           // AL_BRON_*
    uint8_t  vlag;           // bit0 open netwerk, bit1 privé-hotspot
    char     ssid[24];
    char     plaats[20];
};
struct AlPos { uint32_t t; int32_t lat, lon; uint32_t nauwk; uint8_t bron; uint8_t rsv[3]; };
struct AlData {
    uint32_t magic;
    uint8_t  n, kop, pn, pkop;
    AlSessie s[AL_N];
    AlPos    p[AL_POS_N];
};

static AlData*           _d = nullptr;
static SemaphoreHandle_t _mx = nullptr;
static portMUX_TYPE      _mx_mux = portMUX_INITIALIZER_UNLOCKED;
static int               _actief = -1;          // index van de lopende sessie (-1 = geen)
static uint32_t          _actief_ms = 0, _bewaar_ms = 0, _duur_basis = 0;
static int               _laatst = -1;          // laatst gesloten sessie (voortzetten bij snel terugkomen)
static uint32_t          _laatst_ms = 0;
// Zonder hotspot gaat de WiFi na elke netwerkronde bewust dicht (energie) en ook een korte storing mag
// geen nieuwe sessie geven: hetzelfde toegangspunt binnen een uur terug = dezelfde sessie, voortgezet.
#define AL_VOORTZET_MS (60UL * 60000UL)

static bool _mag() { return net_modus == NET_STANDALONE || net_modus == NET_MASTER; }
static uint32_t _nu() { time_t t = time(nullptr); return t < 1000000L ? 0 : (uint32_t)t; }
static void _kopie(char* d, const char* s, size_t n) { strncpy(d, s ? s : "", n - 1); d[n - 1] = 0; }

static bool _lock() {
    if (!_mx) {
        SemaphoreHandle_t m = xSemaphoreCreateMutex();
        portENTER_CRITICAL(&_mx_mux);
        if (!_mx) { _mx = m; m = nullptr; }
        portEXIT_CRITICAL(&_mx_mux);
        if (m) vSemaphoreDelete(m);
    }
    return _mx && xSemaphoreTake(_mx, pdMS_TO_TICKS(2000)) == pdTRUE;
}
static void _unlock() { xSemaphoreGive(_mx); }

static void _laad() {   // onder lock
    if (_d) return;
    _d = (AlData*)heap_caps_calloc(1, sizeof(AlData), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!_d) _d = (AlData*)calloc(1, sizeof(AlData));
    if (!_d) return;
    File f = SPIFFS.open(AL_BESTAND, "r");
    if (f) {
        if (f.size() == sizeof(AlData)) f.read((uint8_t*)_d, sizeof(AlData));
        f.close();
    }
    if (_d->magic != AL_MAGIC || _d->n > AL_N || _d->kop >= AL_N || _d->pn > AL_POS_N || _d->pkop >= AL_POS_N) {
        memset(_d, 0, sizeof(AlData)); _d->magic = AL_MAGIC;
    }
}

static void _bewaar() {   // onder lock
    if (!_d) return;
    File f = SPIFFS.open(AL_BESTAND, "w");
    if (f) { f.write((const uint8_t*)_d, sizeof(AlData)); f.close(); }
    _bewaar_ms = millis();
}

static AlSessie* _sessie(int i) {   // i = 0 nieuwste
    if (!_d || i < 0 || i >= _d->n) return nullptr;
    return &_d->s[(_d->kop + AL_N - 1 - i) % AL_N];
}

static bool _bssid_gelijk(const uint8_t* a, const uint8_t* b) { return !memcmp(a, b, 6); }

// Afstand in meters (equirectangulair, ruim nauwkeurig genoeg voor havenafstanden)
static float _afstand(int32_t la1, int32_t lo1, int32_t la2, int32_t lo2) {
    float f1 = la1 * 1e-5f * 0.0174533f, f2 = la2 * 1e-5f * 0.0174533f;
    float dx = (lo2 - lo1) * 1e-5f * 0.0174533f * cosf((f1 + f2) * 0.5f);
    float dy = f2 - f1;
    return 6371000.0f * sqrtf(dx * dx + dy * dy);
}

static void _sluit() {   // onder lock: lopende sessie afronden
    if (_actief < 0 || !_d) { _actief = -1; return; }
    AlSessie& s = _d->s[_actief];
    s.duur_s = _duur_basis + (millis() - _actief_ms) / 1000;
    logboek_log("autolog: sessie '%s' klaar na %lu s", s.ssid, (unsigned long)s.duur_s);
    _laatst = _actief; _laatst_ms = millis();
    _actief = -1;
    _bewaar();
}

static void _begin(const char* ssid, const uint8_t* bssid, bool open) {   // onder lock
    {   // voortzetten? (laatst gesloten sessie, of na een herstart de nieuwste volgens de klok)
        int k = _laatst;
        if (k < 0 && _d->n) k = (_d->kop + AL_N - 1) % AL_N;
        if (k >= 0) {
            AlSessie& o = _d->s[k];
            bool zelfde = !strncmp(o.ssid, ssid, sizeof(o.ssid) - 1) && (!bssid || _bssid_gelijk(o.bssid, bssid));
            uint32_t nu = _nu();
            bool kort_weg = (_laatst >= 0 && millis() - _laatst_ms < AL_VOORTZET_MS) ||
                            (nu && o.begin && nu >= o.begin + o.duur_s && nu - (o.begin + o.duur_s) < AL_VOORTZET_MS / 1000);
            if (zelfde && kort_weg) {
                _actief = k; _actief_ms = millis();
                _duur_basis = (nu && o.begin && nu > o.begin) ? nu - o.begin : o.duur_s + (millis() - _laatst_ms) / 1000;
                _laatst = -1;
                return;
            }
        }
    }
    _laatst = -1;
    AlSessie& s = _d->s[_d->kop];
    memset(&s, 0, sizeof(s));
    s.begin = _nu();
    _kopie(s.ssid, ssid, sizeof(s.ssid));
    if (bssid) memcpy(s.bssid, bssid, 6);
    s.vlag = (open ? 1 : 0) | (tocht_prive(ssid) ? 2 : 0);
    // Zelfde toegangspunt eerder nauwkeurig gemeten (telefoon/GPS)? Dan die plek overnemen.
    if (bssid) {
        for (int i = 0; i < _d->n; i++) {
            AlSessie* o = _sessie(i);
            if (!o || !_bssid_gelijk(o->bssid, bssid) || (o->lat == 0 && o->lon == 0)) continue;
            if (o->bron == AL_BRON_TELEFOON || o->bron == AL_BRON_GPS || o->bron == AL_BRON_GELEERD) {
                s.lat = o->lat; s.lon = o->lon; s.nauwk = o->nauwk; s.bron = AL_BRON_GELEERD;
                _kopie(s.plaats, o->plaats, sizeof(s.plaats));
                break;
            }
        }
    }
    _actief = _d->kop;
    _d->kop = (_d->kop + 1) % AL_N;
    if (_d->n < AL_N) _d->n++;
    _actief_ms = millis(); _duur_basis = 0;
    logboek_log("autolog: sessie '%s' begint%s", s.ssid, s.bron ? " (plek geleerd)" : "");
    _bewaar();
}

void autolog_wifi(bool verbonden, const char* ssid, const uint8_t* bssid, bool open) {
    if (!_mag() || !_lock()) return;
    _laad();
    if (!_d) { _unlock(); return; }
    if (!verbonden || !ssid || !ssid[0]) {
        if (_actief >= 0) _sluit();
    } else {
        AlSessie* a = (_actief >= 0) ? &_d->s[_actief] : nullptr;
        bool zelfde = a && !strncmp(a->ssid, ssid, sizeof(a->ssid) - 1) && (!bssid || _bssid_gelijk(a->bssid, bssid));
        if (!zelfde) {
            if (a) _sluit();
            _begin(ssid, bssid, open);
        } else {
            a->duur_s = _duur_basis + (millis() - _actief_ms) / 1000;
            if (millis() - _bewaar_ms > AL_BEWAAR_MS) _bewaar();
        }
    }
    _unlock();
}

void autolog_ip_plaats(const char* ssid, const char* plaats, float lat, float lon) {
    if (!_mag() || !ssid || !_lock()) return;
    _laad();
    if (_d && _actief >= 0) {
        AlSessie& s = _d->s[_actief];
        if (!strncmp(s.ssid, ssid, sizeof(s.ssid) - 1) && (s.bron == AL_BRON_GEEN || s.bron == AL_BRON_IP)) {
            if (lat != 0 || lon != 0) {
                s.lat = (int32_t)lroundf(lat * 1e5f); s.lon = (int32_t)lroundf(lon * 1e5f);
                s.nauwk = AL_IP_NAUWK_M; s.bron = AL_BRON_IP;
            }
            if (plaats && plaats[0]) _kopie(s.plaats, plaats, sizeof(s.plaats));
            _bewaar();
        } else if (!s.plaats[0] && plaats && plaats[0] && !strncmp(s.ssid, ssid, sizeof(s.ssid) - 1)) {
            _kopie(s.plaats, plaats, sizeof(s.plaats));
        }
    }
    _unlock();
}

void autolog_positie(float lat, float lon, uint32_t nauwk_m, uint8_t bron) {
    if (!_mag() || (lat == 0 && lon == 0) || lat < -90 || lat > 90 || lon < -180 || lon > 180) return;
    if (!nauwk_m) nauwk_m = 1;
    if (!_lock()) return;
    _laad();
    if (!_d) { _unlock(); return; }
    int32_t la = (int32_t)lroundf(lat * 1e5f), lo = (int32_t)lroundf(lon * 1e5f);
    uint32_t nu = _nu();
    bool bewaren = false, beweging = false;
    // Positiering: alleen als het echt iets toevoegt (verplaatst, of 15 min sinds het laatste punt)
    AlPos* v = _d->pn ? &_d->p[(_d->pkop + AL_POS_N - 1) % AL_POS_N] : nullptr;
    float afst = v ? _afstand(v->lat, v->lon, la, lo) : 1e9f;
    if (!v || afst > max(50.0f, (float)nauwk_m) || (nu && v->t && nu - v->t >= 900) || nauwk_m * 2 < v->nauwk) {
        if (v && v->nauwk < 1000 && nauwk_m < 1000 && afst > AL_BEWEEG_M + v->nauwk + nauwk_m) beweging = true;
        AlPos& p = _d->p[_d->pkop];
        p.t = nu; p.lat = la; p.lon = lo; p.nauwk = nauwk_m; p.bron = bron;
        _d->pkop = (_d->pkop + 1) % AL_POS_N;
        if (_d->pn < AL_POS_N) _d->pn++;
        bewaren = true;
    }
    // Lopende WiFi-sessie: betere plek overnemen (telefoon via Bluetooth = aan boord)
    if (_actief >= 0) {
        AlSessie& s = _d->s[_actief];
        if (!s.nauwk || nauwk_m < s.nauwk || s.bron == AL_BRON_IP) {
            s.lat = la; s.lon = lo; s.nauwk = nauwk_m; s.bron = bron;
            bewaren = true;
        }
    }
    if (bewaren) _bewaar();
    _unlock();
    if (beweging) {
        logboek_log("autolog: grote verplaatsing %.0f m (±%lu m)", afst, (unsigned long)nauwk_m);
        tocht_gebeurtenis(TT_EV_BEWEGING, "", "");
    }
}

static void _esc(String& s, const char* t) {
    for (const char* p = t; p && *p; p++) {
        char c = *p;
        if (c == '"' || c == '\\') { s += '\\'; s += c; }
        else if ((uint8_t)c < 0x20) s += ' ';
        else s += c;
    }
}

void autolog_json(String& s) {
    s = F("{\"t\":\"autolog\"");
    if (!_lock()) { s += '}'; return; }
    _laad();
    if (_d) {
        s.reserve(4200);
        s += F(",\"w\":[");
        for (int i = 0; i < _d->n; i++) {
            AlSessie* a = _sessie(i);
            if (i) s += ',';
            uint32_t duur = a->duur_s;
            if (_actief >= 0 && a == &_d->s[_actief]) duur = _duur_basis + (millis() - _actief_ms) / 1000;
            char m[18];
            snprintf(m, sizeof(m), "%02x%02x%02x%02x%02x%02x", a->bssid[0], a->bssid[1], a->bssid[2], a->bssid[3], a->bssid[4], a->bssid[5]);
            s += F("{\"b\":"); s += a->begin; s += F(",\"d\":"); s += duur;
            s += F(",\"s\":\""); _esc(s, a->ssid); s += F("\",\"m\":\""); s += m;
            s += F("\",\"p\":\""); _esc(s, a->plaats);
            s += F("\",\"la\":"); s += a->lat; s += F(",\"lo\":"); s += a->lon;
            s += F(",\"n\":"); s += a->nauwk; s += F(",\"q\":"); s += a->bron; s += F(",\"v\":"); s += a->vlag;
            if (_actief >= 0 && a == &_d->s[_actief]) s += F(",\"nu\":1");
            s += '}';
        }
        s += F("],\"g\":[");
        for (int i = 0; i < _d->pn; i++) {
            const AlPos& p = _d->p[(_d->pkop + AL_POS_N - 1 - i) % AL_POS_N];
            if (i) s += ',';
            s += F("{\"t\":"); s += p.t; s += F(",\"la\":"); s += p.lat; s += F(",\"lo\":"); s += p.lon;
            s += F(",\"n\":"); s += p.nauwk; s += F(",\"q\":"); s += p.bron; s += '}';
        }
        s += ']';
    }
    _unlock();
    s += '}';
}

int autolog_aantal() {
    int n = 0;
    if (_lock()) { _laad(); n = _d ? _d->n : 0; _unlock(); }
    return n;
}

static const char* _bron_tekst(uint8_t b) {
    switch (b) {
        case AL_BRON_IP: return "IP";
        case AL_BRON_TELEFOON: return "telefoon";
        case AL_BRON_GELEERD: return "eerder gemeten";
        case AL_BRON_GPS: return "GPS";
        default: return "";
    }
}

bool autolog_regel(int i, char* kop, size_t kn, char* sub, size_t sn, bool* actief) {
    bool ok = false;
    if (!_lock()) return false;
    _laad();
    AlSessie* a = _sessie(i);
    if (a) {
        ok = true;
        bool nu_actief = (_actief >= 0 && a == &_d->s[_actief]);
        uint32_t duur = nu_actief ? _duur_basis + (millis() - _actief_ms) / 1000 : a->duur_s;
        char tb[20] = "?";
        if (a->begin) {
            static const char* mnd[] = {"jan","feb","mrt","apr","mei","jun","jul","aug","sep","okt","nov","dec"};
            time_t tt = (time_t)a->begin; struct tm lt; localtime_r(&tt, &lt);
            snprintf(tb, sizeof(tb), "%d %s %02d:%02d", lt.tm_mday, mnd[lt.tm_mon % 12], lt.tm_hour, lt.tm_min);
        }
        char db[16];
        if (duur >= 3600) snprintf(db, sizeof(db), "%lu u %lu min", (unsigned long)(duur / 3600), (unsigned long)(duur / 60 % 60));
        else              snprintf(db, sizeof(db), "%lu min", (unsigned long)(duur / 60));
        snprintf(kop, kn, "%s  %s%s%s", tb, a->ssid, (a->vlag & 1) ? " (open)" : "", (a->vlag & 2) ? " (prive)" : "");
        char pb[48] = "plek onbekend";
        if (a->lat || a->lon) {
            if (a->nauwk >= 1000) snprintf(pb, sizeof(pb), "%s%s%.2f,%.2f +-%lu km (%s)", a->plaats, a->plaats[0] ? " " : "",
                                           a->lat * 1e-5f, a->lon * 1e-5f, (unsigned long)(a->nauwk / 1000), _bron_tekst(a->bron));
            else snprintf(pb, sizeof(pb), "%.5f,%.5f +-%lu m (%s)", a->lat * 1e-5f, a->lon * 1e-5f, (unsigned long)a->nauwk, _bron_tekst(a->bron));
        } else if (a->plaats[0]) snprintf(pb, sizeof(pb), "%s", a->plaats);
        snprintf(sub, sn, "%s%s | %s", nu_actief ? "nu verbonden, " : "", db, pb);
        if (actief) *actief = nu_actief;
    }
    _unlock();
    return ok;
}

#else   // Pico e.a.: niet ondersteund
void autolog_wifi(bool, const char*, const uint8_t*, bool) {}
void autolog_ip_plaats(const char*, const char*, float, float) {}
void autolog_positie(float, float, uint32_t, uint8_t) {}
void autolog_json(String& s) { s = F("{\"t\":\"autolog\"}"); }
int  autolog_aantal() { return 0; }
bool autolog_regel(int, char*, size_t, char*, size_t, bool*) { return false; }
#endif
