// slot.cpp — elektrische sloten (0.2.261229.2). Zie slot.h (veiligheid) en slot_regels.h (namen, regels).
// Bewust een .cpp: geen Arduino-prototypegenerator, dus vrije functies met eigen types zijn hier veilig.
#include <Arduino.h>
#include "slot.h"
#include "platform.h"
#include "platform_fs.h"
#include "hw_io.h"
#include "io.h"
#include "io_deel.h"
#include "app_state.h"
#include "logboek.h"
#include "bkos_net.h"
#include "pin_bewaking.h"
#include "wifi.h"        // ntp_synced()
#include "bkos_online.h" // link voor gasten via internet
#include <time.h>
#if PLATFORM_ESP32
#include "esp_system.h"  // esp_random()
#endif

bool         slot_dicht[SLOT_MAX + 1];
char         slot_naam[SLOT_MAX + 1][SLOT_NAAM_LEN];
SlotToegang* slot_toegang     = nullptr;
int          slot_toegang_cnt = 0;

#define SLOT_BESTAND         "/bkos_sloten.csv"
#define SLOT_TOEGANG_BESTAND "/bkos_slot_toegang.csv"
#define SLOT_VOELER_MS       5000UL   // zo lang mag de voeler na "dicht" nog niet bevestigen
#define SLOT_REM_N           10       // max foute slotcodes over alle apparaten samen ...
#define SLOT_REM_MS          600000UL // ... binnen 10 minuten, daarna 10 minuten niemand

static uint32_t _rnd() {
#if PLATFORM_ESP32
    return esp_random();
#else
    return ((uint32_t)random(0x7FFFFFFF) << 1) ^ (uint32_t)micros();
#endif
}
static bool     _tijd_ok() { return ntp_synced() && time(nullptr) > 1000000000L; }
static uint32_t _nu()      { return (uint32_t)time(nullptr); }

// ─── Kanalen ─────────────────────────────────────────────────────────────────
static int _uit_nr(int k) {     // slotnummer van een UITGANG, anders 0
    if (k < 0 || k >= MAX_IO_KANALEN || io_richting[k] == IO_RICHTING_IN) return 0;
    bool v; int nr = slot_naam_ontleed(io_namen[k], &v);
    return v ? 0 : nr;
}
static int _voeler_nr(int k) {  // slotnummer van een INGANG (voeler), anders 0
    if (k < 0 || k >= MAX_IO_KANALEN || io_richting[k] != IO_RICHTING_IN) return 0;
    bool v; return slot_naam_ontleed(io_namen[k], &v);
}
static inline bool _inv(uint8_t o) { return o == IO_INV_UIT || o == IO_INV_AAN || o == IO_INV_GEBLOKKEERD; }

int slot_uitgang_nr(int k) { return _uit_nr(k); }
int slot_voeler_kanaal_nr(int k) { return _voeler_nr(k); }

int slot_drijf(int k) {
    int nr = _uit_nr(k);
    if (nr < 1) return -1;
    return (slot_dicht[nr] != _inv(io_output[k])) ? 1 : 0;
}

bool slot_bestaat(int nr) {
    if (nr < 1 || nr > SLOT_MAX) return false;
    int n = io_totaal();
    for (int k = 0; k < n; k++) if (_uit_nr(k) == nr) return true;
    return false;
}
static uint32_t _bestaand_masker() {
    uint32_t m = 0;
    int n = io_totaal();
    for (int k = 0; k < n; k++) { int nr = _uit_nr(k); if (nr) m |= 1UL << (nr - 1); }
    return m;
}
int slot_aantal() { uint32_t m = _bestaand_masker(); int c = 0; while (m) { c += m & 1; m >>= 1; } return c; }
int slot_nr_op(int i) {
    uint32_t m = _bestaand_masker();
    for (int nr = 1; nr <= SLOT_MAX; nr++) if ((m >> (nr - 1)) & 1) { if (i-- == 0) return nr; }
    return 0;
}
void slot_label(int nr, char* buf, int len) {
    if (nr >= 1 && nr <= SLOT_MAX && slot_naam[nr][0]) { strncpy(buf, slot_naam[nr], len - 1); buf[len - 1] = 0; }
    else if (slot_aantal() <= 1) snprintf(buf, len, "Slot");
    else snprintf(buf, len, "Slot %d", nr);
}
int slot_voeler(int nr) {
    int n = io_totaal(), gevonden = 0, dicht = 0;
    for (int k = 0; k < n; k++) {
        if (_voeler_nr(k) != nr) continue;
        gevonden++;
        bool in = io_is_lokaal(k) ? io_kanaal_input_effectief(k) : io_input[k];
        if (in) dicht++;
    }
    if (!gevonden) return -1;
    return dicht == gevonden ? 1 : 0;
}

static uint32_t _w_sinds[SLOT_MAX + 1];   // 0 = geen afwijking
static bool     _w_actief[SLOT_MAX + 1];
bool slot_waarschuwing(int nr) { return nr >= 1 && nr <= SLOT_MAX && _w_actief[nr]; }
bool slot_ergens_waarschuwing() { for (int i = 1; i <= SLOT_MAX; i++) if (_w_actief[i]) return true; return false; }

int slot_staat_alle() {
    uint32_t m = _bestaand_masker();
    if (!m) return 0;
    int d = 0, t = 0;
    for (int nr = 1; nr <= SLOT_MAX; nr++) if ((m >> (nr - 1)) & 1) { t++; if (slot_dicht[nr]) d++; }
    return d == 0 ? 1 : (d == t ? 3 : 2);
}
uint32_t slot_status_som() {
    return (uint32_t)slot_staat_alle() | (slot_ergens_waarschuwing() ? 4 : 0);
}

// ─── Opslag ──────────────────────────────────────────────────────────────────
bool slot_opslaan() {
    File f = SPIFFS.open(SLOT_BESTAND, "w");
    if (!f) return false;
    for (int i = 1; i <= SLOT_MAX; i++) {
        if (!slot_dicht[i] && !slot_naam[i][0]) continue;
        f.printf("%d:%d:%s\n", i, slot_dicht[i] ? 1 : 0, slot_naam[i]);
    }
    f.close();
    return true;
}

#if SLOT_CODES
static void _hex(const uint8_t* b, int n, char* uit) { for (int i = 0; i < n; i++) sprintf(uit + 2 * i, "%02x", b[i]); }
static bool _unhex(const char* s, uint8_t* b, int n) {
    for (int i = 0; i < n; i++) {
        char t[3] = { s[2 * i], s[2 * i + 1], 0 }; char* e;
        if (!t[0] || !t[1]) return false;
        b[i] = (uint8_t)strtoul(t, &e, 16); if (*e) return false;
    }
    return true;
}

static bool _toegang_opslaan() {
    File f = SPIFFS.open(SLOT_TOEGANG_BESTAND, "w");
    if (!f) return false;
    bool ok = true;
    for (int i = 0; i < slot_toegang_cnt; i++) {
        const SlotToegang& t = slot_toegang[i];
        char z[17], h[65]; _hex(t.zout, 8, z); _hex(t.hash, 32, h);
        if (f.printf("%u:%u:%u:%lu:%lu:%u:%lu:%s:%s:%s\n", t.r.soort, t.r.aan, t.r.sloten,
                     (unsigned long)t.r.van, (unsigned long)t.r.tot, t.r.aantal, (unsigned long)t.laatst,
                     z, h, t.naam) <= 0) ok = false;
    }
    f.close();
    return ok;
}

static bool _buf() {
    if (slot_toegang) return true;
    slot_toegang = (SlotToegang*)calloc(SLOT_TOEGANG_MAX, sizeof(SlotToegang));   // heap: DRAM-BSS op classic ESP32 is krap
    return slot_toegang != nullptr;
}

#else
#endif

static uint16_t _deel_boot = 0, _deel_ver = 0;

void slot_laden() {
    for (int i = 0; i <= SLOT_MAX; i++) { slot_dicht[i] = false; slot_naam[i][0] = 0; _w_sinds[i] = 0; _w_actief[i] = false; }
    _deel_boot = (uint16_t)(_rnd() | 1);
    if (SPIFFS.exists(SLOT_BESTAND)) {
        File f = SPIFFS.open(SLOT_BESTAND, "r");
        while (f && f.available()) {
            String l = f.readStringUntil('\n'); l.trim();
            int a = l.indexOf(':'), b = (a > 0) ? l.indexOf(':', a + 1) : -1;
            if (a < 1 || b < 0) continue;
            int nr = l.substring(0, a).toInt();
            if (nr < 1 || nr > SLOT_MAX) continue;
            slot_dicht[nr] = l.substring(a + 1, b).toInt() != 0;   // stand van vóór de herstart (ook na stroomuitval)
            strncpy(slot_naam[nr], l.substring(b + 1).c_str(), SLOT_NAAM_LEN - 1);
            slot_naam[nr][SLOT_NAAM_LEN - 1] = 0;
        }
        if (f) f.close();
    }
    slot_toegang_cnt = 0;
#if SLOT_CODES
    if (!_buf() || !SPIFFS.exists(SLOT_TOEGANG_BESTAND)) return;
    File f = SPIFFS.open(SLOT_TOEGANG_BESTAND, "r");
    while (f && f.available() && slot_toegang_cnt < SLOT_TOEGANG_MAX) {
        String l = f.readStringUntil('\n'); l.trim();
        const char* p = l.c_str();
        unsigned long v[7]; char* e = nullptr; bool ok = true;
        for (int i = 0; i < 7 && ok; i++) { v[i] = strtoul(p, &e, 10); ok = (e != p && *e == ':'); p = e + 1; }
        if (!ok || strlen(p) < 16 + 1 + 64 + 1) continue;
        SlotToegang t; memset(&t, 0, sizeof(t));
        if (!_unhex(p, t.zout, 8) || p[16] != ':' || !_unhex(p + 17, t.hash, 32) || p[81] != ':') continue;
        t.r.soort = (uint8_t)v[0]; t.r.aan = (uint8_t)v[1]; t.r.sloten = (uint16_t)v[2];
        t.r.van = (uint32_t)v[3]; t.r.tot = (uint32_t)v[4]; t.r.aantal = (uint16_t)v[5]; t.laatst = (uint32_t)v[6];
        strncpy(t.naam, p + 82, SLOT_PERSOON_LEN - 1);
        slot_toegang[slot_toegang_cnt++] = t;
    }
    if (f) f.close();
#endif
}

// ─── Schakelen ───────────────────────────────────────────────────────────────
static bool _deel_nu = false;

static void _toepassen() {   // eigen slot-uitgangen: io_output laten zien wat er gedreven wordt
    int n = io_zichtbaar();
    bool iets = false;
    for (int k = 0; k < n; k++) {
        int nr = _uit_nr(k);
        if (!nr) continue;
        bool inv = _inv(io_output[k]);
        uint8_t w = slot_dicht[nr] ? (inv ? IO_INV_AAN : IO_AAN) : (inv ? IO_INV_UIT : IO_UIT);
        if (io_output[k] != w) { io_output[k] = w; io_gewijzigd[k] = true; iets = true; }
    }
    if (iets) io_direct_aanvraag = true;
}

static void _naam_kort(int nr, char* buf, int len) { slot_label(nr, buf, len); }

// Zet de sloten in `masker` (bit nr-1) op dicht/open; alleen echte wijzigingen tellen. Geeft het aantal terug.
static int _zet_masker(uint32_t masker, bool dicht, const char* bron) {
    int c = 0;
    for (int nr = 1; nr <= SLOT_MAX; nr++) {
        if (!((masker >> (nr - 1)) & 1) || slot_dicht[nr] == dicht) continue;
        slot_dicht[nr] = dicht;
        _w_sinds[nr] = 0; _w_actief[nr] = false;
        char lbl[SLOT_NAAM_LEN + 8]; _naam_kort(nr, lbl, sizeof(lbl));
        logboek_log("slot: %s %s door %s", lbl, dicht ? "DICHT" : "OPEN", bron ? bron : "?");
        c++;
    }
    if (c) { slot_opslaan(); _toepassen(); _deel_ver++; _deel_nu = true; }
    return c;
}

bool slot_volgt_master() {
#if PLATFORM_ESP32
    // Een slave die zijn master al 30 s niet hoort, beslist weer zelf: het slot moet op elke boordcomputer
    // altijd bediend kunnen worden (veiligheid), ook als de master weg of kapot is.
    return net_modus != NET_MASTER && net_modus != NET_STANDALONE && net_gepaard && net_master_stil_ms() < 30000UL;
#else
    return false;
#endif
}

static void _wens_sturen(int nr, bool dicht, const char* bron) {
#if PLATFORM_ESP32
    uint8_t w[5 + 16]; memset(w, 0, sizeof(w));
    w[0] = 2; w[1] = io_eigen_comp; w[3] = (uint8_t)nr; w[4] = dicht ? 1 : 0;
    snprintf((char*)&w[5], 16, "%s", bron ? bron : "");
    net_deel_naar_master(NET_MSG_DEEL_SLOT, w, sizeof(w), true);   // met ack + herhaling
#endif
}

void slot_zet(int nr, bool dicht, const char* bron) {
    if (nr < 0 || nr > SLOT_MAX) return;
    if (slot_volgt_master()) { _wens_sturen(nr, dicht, bron); return; }
    _zet_masker(nr == 0 ? _bestaand_masker() : (1UL << (nr - 1)), dicht, bron);
}

void slot_alle_wissel(const char* bron) {
    int s = slot_staat_alle();
    if (s == 0) return;
    slot_zet(0, s != 3, bron);   // iets open (of alles open) → alles dicht; alles dicht → alles open
}

void slot_loop() {
    static unsigned long vorige = 0;
    unsigned long nu = millis();
    if (nu - vorige < 250) return;
    vorige = nu;
    _toepassen();
    for (int nr = 1; nr <= SLOT_MAX; nr++) {
        bool afwijking = slot_dicht[nr] && slot_bestaat(nr) && slot_voeler(nr) == 0;
        if (!afwijking) { _w_sinds[nr] = 0; _w_actief[nr] = false; continue; }
        if (!_w_sinds[nr]) _w_sinds[nr] = nu | 1;
        if (!_w_actief[nr] && nu - _w_sinds[nr] >= SLOT_VOELER_MS) {
            _w_actief[nr] = true;
            char lbl[SLOT_NAAM_LEN + 8]; _naam_kort(nr, lbl, sizeof(lbl));
            logboek_log("slot: WAARSCHUWING %s moet dicht zijn, maar de voeler bevestigt het niet", lbl);
        }
    }
}

// ─── Toegang voor anderen ────────────────────────────────────────────────────
const char* slot_toegang_fout_tekst(int f) {
    switch (f) {
    case 0: return "Opgeslagen";
    case 1: return "Maximum aantal codes bereikt";
    case 2: return "Code moet 6 cijfers zijn";
    case 3: return "Code te makkelijk (bv. 111111/123456)";
    case 4: return "Deze code is al in gebruik";
    case 5: return "Opslaan mislukt (opslag vol?)";
    case 6: return "Code niet gevonden";
    case 7: return "Periode: 'tot' moet na 'van' liggen";
    case 8: return "Slotcodes alleen op de 7-inch boordcomputer";
    default: return "Mislukt";
    }
}

#if SLOT_CODES
static int _zoek_pin(const char* pin, int negeer) {
    for (int i = 0; i < slot_toegang_cnt; i++) {
        if (i == negeer) continue;
        uint8_t h[32]; slot_pin_hash(slot_toegang[i].zout, pin, h);
        if (slot_hash_gelijk(h, slot_toegang[i].hash)) return i;
    }
    return -1;
}

int slot_toegang_zet(int idx, const char* naam, const char* pin, const SlotRegel* r, char* pin_uit, size_t pin_uit_n) {
    if (!_buf()) return 5;
    if (idx >= slot_toegang_cnt) return 6;
    if (idx < 0 && slot_toegang_cnt >= SLOT_TOEGANG_MAX) return 1;
    if (r->soort == SLOT_T_PERIODE && r->tot <= r->van) return 7;
    char code[SLOT_PIN_LEN + 1] = "";
    if (pin && pin[0]) {
        int v = slot_pin_vorm(pin);
        if (v) return v + 1;
        if (_zoek_pin(pin, idx) >= 0) return 4;
        strncpy(code, pin, sizeof(code) - 1);
    } else if (idx < 0) {
        for (int poging = 0; poging < 50; poging++) {
            snprintf(code, sizeof(code), "%06lu", (unsigned long)(_rnd() % 1000000UL));
            if (!slot_pin_vorm(code) && _zoek_pin(code, -1) < 0) break;
            code[0] = 0;
        }
        if (!code[0]) return 5;
    }
    SlotToegang t;
    if (idx >= 0) t = slot_toegang[idx]; else memset(&t, 0, sizeof(t));
    strncpy(t.naam, naam ? naam : "", SLOT_PERSOON_LEN - 1); t.naam[SLOT_PERSOON_LEN - 1] = 0;
    for (char* c = t.naam; *c; c++) if (*c == '\n' || *c == '\r' || *c == '"' || *c == '\\') *c = ' ';
    t.r = *r;
    if (t.r.soort >= SLOT_T_SOORTEN) t.r.soort = SLOT_T_ALTIJD;
    if (!t.r.sloten) t.r.sloten = SLOT_ALLE_SLOTEN;
    if (code[0]) {
        for (int i = 0; i < 8; i += 4) { uint32_t x = _rnd(); memcpy(&t.zout[i], &x, 4); }
        slot_pin_hash(t.zout, code, t.hash);
    }
    if (idx >= 0) slot_toegang[idx] = t; else slot_toegang[idx = slot_toegang_cnt++] = t;
    if (pin_uit && pin_uit_n) snprintf(pin_uit, pin_uit_n, "%s", code);
    if (!_toegang_opslaan()) return 5;
    logboek_log("slot: toegang %s %s (%s)", t.naam[0] ? t.naam : "(zonder naam)", code[0] ? "met nieuwe code" : "gewijzigd",
                slot_soort_naam(t.r.soort));
    return 0;
}

bool slot_toegang_wis(int idx) {
    if (idx < 0 || idx >= slot_toegang_cnt) return false;
    logboek_log("slot: toegang %s ingetrokken", slot_toegang[idx].naam);
    for (int i = idx; i < slot_toegang_cnt - 1; i++) slot_toegang[i] = slot_toegang[i + 1];
    slot_toegang_cnt--;
    return _toegang_opslaan();
}

#else
int slot_toegang_zet(int, const char*, const char*, const SlotRegel*, char* pin_uit, size_t n) { if (pin_uit && n) pin_uit[0] = 0; return 8; }
bool slot_toegang_wis(int) { return false; }
#endif

#if SLOT_CODES
void slot_tijd_tekst(uint32_t t, char* buf, size_t n) {
    if (!t) { snprintf(buf, n, "-"); return; }
    time_t tt = (time_t)t; struct tm lt; localtime_r(&tt, &lt);
    snprintf(buf, n, "%02d-%02d %02d:%02d", lt.tm_mday, lt.tm_mon + 1, lt.tm_hour, lt.tm_min);
}

uint32_t slot_tijd_invoer(const char* s) {
    if (!_tijd_ok()) return 0;
    time_t nu = time(nullptr); struct tm lt; localtime_r(&nu, &lt);
    int32_t lokaal = slot_dagen_sinds_1970(lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday) * 86400L +
                     lt.tm_hour * 3600L + lt.tm_min * 60L + lt.tm_sec;
    int32_t tz = (int32_t)(lokaal - (int32_t)nu);
    return slot_tijd_uit_invoer(s, (uint32_t)nu, tz, lt.tm_year + 1900);
}

#else
void slot_tijd_tekst(uint32_t, char* buf, size_t n) { if (n) buf[0] = 0; }
uint32_t slot_tijd_invoer(const char*) { return 0; }
#endif

#if SLOT_CODES
void slot_toegang_omschrijving(int idx, char* buf, size_t n) {
    if (idx < 0 || idx >= slot_toegang_cnt) { if (n) buf[0] = 0; return; }
    const SlotRegel& r = slot_toegang[idx].r;
    char sl[40];
    if (r.sloten == SLOT_ALLE_SLOTEN) snprintf(sl, sizeof(sl), "alle sloten");
    else {
        int p = snprintf(sl, sizeof(sl), "slot");
        for (int nr = 1; nr <= SLOT_MAX && p < (int)sizeof(sl) - 4; nr++)
            if ((r.sloten >> (nr - 1)) & 1) p += snprintf(sl + p, sizeof(sl) - p, " %d", nr);
    }
    char a[16], b[16];
    const char* pauze = r.aan ? "" : " (UIT)";
    switch (r.soort) {
    case SLOT_T_PERIODE: slot_tijd_tekst(r.van, a, sizeof(a)); slot_tijd_tekst(r.tot, b, sizeof(b));
                         snprintf(buf, n, "%s t/m %s, %s%s", a, b, sl, pauze); break;
    case SLOT_T_AANTAL:  snprintf(buf, n, "nog %u keer, %s%s", r.aantal, sl, pauze); break;
    case SLOT_T_DICHT:   snprintf(buf, n, "alleen afsluiten, %s%s", sl, pauze); break;
    default:             snprintf(buf, n, "altijd, %s%s", sl, pauze); break;
    }
}

// Rem over alle apparaten samen (naast de blokkade per apparaat in pin_bewaking): tegen raden via
// steeds wisselende adressen of via internet (daar is het apparaat-ID voor iedereen hetzelfde).
static unsigned long _rem_t[SLOT_REM_N];
static int _rem_i = 0;
static uint32_t _rem_wacht() {
    unsigned long nu = millis(), oudste = 0; int binnen = 0;
    for (int i = 0; i < SLOT_REM_N; i++) {
        if (!_rem_t[i] || nu - _rem_t[i] >= SLOT_REM_MS) continue;
        binnen++;
        if (!oudste || (long)(_rem_t[i] - oudste) < 0) oudste = _rem_t[i];
    }
    if (binnen < SLOT_REM_N) return 0;
    return (uint32_t)((SLOT_REM_MS - (nu - oudste)) / 1000UL) + 1;
}

int slot_pin_controle(const uint8_t id[6], const char* pin, uint32_t* wacht_s) {
    if (wacht_s) *wacht_s = 0;
    uint32_t w = _rem_wacht();
    if (w) { if (wacht_s) *wacht_s = w; return -1; }
    uint32_t s = 0;
    PinBewStatus st = pin_bewaking_status(id, &s);
    if (st != PINSTAT_OK) { if (wacht_s) *wacht_s = (st == PINSTAT_ZWART) ? 86400 : (s ? s : 60); return -1; }
    int idx = (pin && slot_pin_vorm(pin) != 1) ? _zoek_pin(pin, -1) : -1;
    pin_bewaking_registreer(id, idx >= 0);
    if (idx >= 0) return idx;
    _rem_t[_rem_i] = millis() | 1; _rem_i = (_rem_i + 1) % SLOT_REM_N;
    logboek_log("slot: foute slotcode geprobeerd");
    st = pin_bewaking_status(id, &s);
    if (st != PINSTAT_OK && wacht_s) *wacht_s = (st == PINSTAT_ZWART) ? 86400 : (s ? s : 60);
    if (wacht_s && !*wacht_s) *wacht_s = _rem_wacht();
    return -1;
}

int slot_toegang_actie(int idx, int nr, bool dicht, const char* via) {
    if (idx < 0 || idx >= slot_toegang_cnt) return SLOT_R_UIT;
    SlotToegang& t = slot_toegang[idx];
    bool tok = _tijd_ok(); uint32_t nu = tok ? _nu() : 0;
    uint32_t masker = 0; int reden = SLOT_R_GEEN_SLOT;
    uint32_t bestaand = _bestaand_masker();
    for (int i = 1; i <= SLOT_MAX; i++) {
        if (nr ? (i != nr) : !((bestaand >> (i - 1)) & 1)) continue;
        int r = slot_regel_mag(&t.r, i, !dicht, nu, tok);
        if (r == SLOT_R_OK) masker |= 1UL << (i - 1);
        else if (reden == SLOT_R_GEEN_SLOT) reden = r;
    }
    if (!masker) return reden;
    char bron[SLOT_PERSOON_LEN + 24];
    snprintf(bron, sizeof(bron), "%s (code, %s)", t.naam[0] ? t.naam : "zonder naam", via ? via : "webapp");
    int c = _zet_masker(masker, dicht, bron);
    bool opslaan = false;
    if (c && !dicht && t.r.soort == SLOT_T_AANTAL && t.r.aantal > 0) { t.r.aantal--; opslaan = true; }
    if (tok) { t.laatst = nu; opslaan = true; }
    if (opslaan) _toegang_opslaan();
    return SLOT_R_OK;
}

#else
void slot_toegang_omschrijving(int, char* buf, size_t n) { if (n) buf[0] = 0; }
int slot_pin_controle(const uint8_t*, const char*, uint32_t* wacht_s) { if (wacht_s) *wacht_s = 0; return -1; }
int slot_toegang_actie(int, int, bool, const char*) { return SLOT_R_UIT; }
#endif

// ─── JSON ────────────────────────────────────────────────────────────────────
static void _js_tekst(String& s, const char* t) {
    s += '"';
    for (; t && *t; t++) { char c = *t; if (c == '"' || c == '\\') s += '\\'; if ((uint8_t)c >= 0x20) s += c; }
    s += '"';
}

void slot_json(String& s, int idx) {
    const SlotToegang* t = (idx >= 0 && idx < slot_toegang_cnt) ? &slot_toegang[idx] : nullptr;
    bool tok = _tijd_ok(); uint32_t nu = tok ? _nu() : 0;
    s = F("{\"t\":\"sloten\",\"eig\":"); s += t ? 0 : 1;
    s += F(",\"alle\":"); s += slot_staat_alle();
    s += F(",\"s\":[");
    bool eerste = true;
    for (int i = 0; i < SLOT_MAX; i++) {
        int nr = slot_nr_op(i);
        if (!nr) break;
        bool open_mag = true, dicht_mag = true;
        if (t) {
            if (!((t->r.sloten >> (nr - 1)) & 1)) continue;
            open_mag  = slot_regel_mag(&t->r, nr, true, nu, tok) == SLOT_R_OK;
            dicht_mag = slot_regel_mag(&t->r, nr, false, nu, tok) == SLOT_R_OK;
        }
        if (!eerste) s += ','; eerste = false;
        char lbl[SLOT_NAAM_LEN + 8]; slot_label(nr, lbl, sizeof(lbl));
        s += F("{\"nr\":"); s += nr;
        s += F(",\"naam\":"); _js_tekst(s, lbl);
        s += F(",\"eigen\":"); _js_tekst(s, slot_naam[nr]);
        s += F(",\"d\":"); s += slot_dicht[nr] ? 1 : 0;
        s += F(",\"v\":"); s += slot_voeler(nr);
        s += F(",\"w\":"); s += slot_waarschuwing(nr) ? 1 : 0;
        s += F(",\"om\":"); s += open_mag ? 1 : 0;
        s += F(",\"dm\":"); s += dicht_mag ? 1 : 0;
        s += '}';
    }
    s += ']';
    if (t) {
        char oms[64]; slot_toegang_omschrijving(idx, oms, sizeof(oms));
        s += F(",\"wie\":"); _js_tekst(s, t->naam);
        s += F(",\"oms\":"); _js_tekst(s, oms);
    }
    s += '}';
}

#if SLOT_CODES
void slot_toegang_json(String& s) {
    s = F("{\"t\":\"slot_toegang\",\"max\":"); s += SLOT_TOEGANG_MAX;
    s += F(",\"tijd\":"); s += _tijd_ok() ? (unsigned long)_nu() : 0UL;
    s += F(",\"items\":[");
    for (int i = 0; i < slot_toegang_cnt; i++) {
        const SlotToegang& t = slot_toegang[i];
        char oms[64]; slot_toegang_omschrijving(i, oms, sizeof(oms));
        if (i) s += ',';
        s += F("{\"i\":"); s += i;
        s += F(",\"naam\":"); _js_tekst(s, t.naam);
        s += F(",\"soort\":"); s += t.r.soort;
        s += F(",\"aan\":"); s += t.r.aan;
        s += F(",\"sloten\":"); s += t.r.sloten;
        s += F(",\"van\":"); s += (unsigned long)t.r.van;
        s += F(",\"tot\":"); s += (unsigned long)t.r.tot;
        s += F(",\"aantal\":"); s += t.r.aantal;
        s += F(",\"laatst\":"); s += (unsigned long)t.laatst;
        s += F(",\"oms\":"); _js_tekst(s, oms);
        s += '}';
    }
    s += ']';
    if (online_aan && online_boot_id()[0]) {   // gastenpagina op de relay (route /slot)
        s += F(",\"link\":\"https://"); s += online_relay_host(); s += F("/slot?boot="); s += online_boot_id(); s += '"';
    }
    String sl; slot_json(sl, -1);   // namen + stand voor het formulier
    int a = sl.indexOf(F("\"s\":["));
    if (a >= 0) { s += ','; s += sl.substring(a, sl.length() - 1); }
    s += '}';
}

#else
void slot_toegang_json(String& s) {   // alleen namen; geen slotcodes op dit toestel
    String sl; slot_json(sl, -1);
    s = F("{\"t\":\"slot_toegang\",\"geen\":1,\"items\":[]");
    int a = sl.indexOf(F("\"s\":["));
    if (a >= 0) { s += ','; s += sl.substring(a, sl.length() - 1); }
    s += '}';
}
#endif

#if SLOT_CODES
// ─── Relay (BKOS Online) ─────────────────────────────────────────────────────
int slot_online_opdracht(const char* pin, int nr, char actie, String& uit) {
    if (slot_volgt_master()) { uit = F("{\"t\":\"slot_fout\",\"m\":\"Deze boordcomputer is niet de hoofdcomputer.\"}"); return 503; }
    uint8_t id[6]; pin_bewaking_id_ble(id);   // internet: geen IP, één gedeelde teller (zoals BLE)
    uint32_t wacht = 0;
    int idx = slot_pin_controle(id, pin, &wacht);
    if (idx < 0) {
        uit = F("{\"t\":\"slot_code_fout\",\"sec\":"); uit += wacht; uit += '}';
        return wacht ? 429 : 403;
    }
    if (nr < 0 || nr > SLOT_MAX) nr = 0;
    if (actie == 'o' || actie == 'd') {
        int rd = slot_toegang_actie(idx, nr, actie == 'd', "online");
        if (rd) {
            uit = F("{\"t\":\"slot_fout\",\"m\":\""); uit += slot_reden_tekst(rd); uit += F("\"}");
            return 409;
        }
    }
    slot_json(uit, idx);
    return 200;
}

#else
int slot_online_opdracht(const char*, int, char, String& uit) { uit = F("{\"t\":\"slot_fout\",\"m\":\"Niet beschikbaar.\"}"); return 503; }
#endif

// ─── Synchronisatie (ESP-NOW, via io_deel.ino) ───────────────────────────────
// Stand  (master → slaves): [0]=1, [1]=comp, [2]=req, [3..4]=start-ID master, [5..6]=versie, [7..8]=dicht-bitmap
// Wens   (slave → master):  [0]=2, [1]=comp, [2]=req, [3]=nr (0=alle), [4]=dicht, [5..20]=bron
#if PLATFORM_ESP32
static uint16_t _ontv_boot = 0, _ontv_ver = 0;
static bool     _ontv_ooit = false;
static uint32_t _herhaal[2] = {0, 0};

static void _stand_bouw(uint8_t* b) {
    memset(b, 0, 9);
    b[0] = 1; b[1] = io_eigen_comp;
    b[3] = _deel_boot & 0xFF; b[4] = _deel_boot >> 8;
    b[5] = _deel_ver & 0xFF;  b[6] = _deel_ver >> 8;
    uint16_t m = 0;
    for (int nr = 1; nr <= SLOT_MAX; nr++) if (slot_dicht[nr]) m |= (uint16_t)(1u << (nr - 1));
    b[7] = m & 0xFF; b[8] = m >> 8;
}

void slot_deel_ontvang(int peer_idx, const uint8_t* d, int len) {
    if (len < 5) return;
    if (d[0] == 2 && net_modus == NET_MASTER) {   // wens van een slave (die zit fysiek aan boord: geen pincode)
        int nr = d[3];
        if (nr > SLOT_MAX) return;
        char bron[40], wie[17] = "";
        if (len >= 21) { memcpy(wie, &d[5], 16); wie[16] = 0; }
        char comp[32]; io_deel_comp_label(d[1], comp, sizeof(comp));
        snprintf(bron, sizeof(bron), "%s", wie[0] ? wie : comp);
        _zet_masker(nr == 0 ? _bestaand_masker() : (1UL << (nr - 1)), d[4] != 0, bron);
        _deel_nu = true;   // ook zonder wijziging de stand meteen terugsturen
        return;
    }
    if (d[0] == 1 && net_modus != NET_MASTER && len >= 9) {   // stand van de master
        uint16_t boot = d[3] | (d[4] << 8), ver = d[5] | (d[6] << 8);
        if (_ontv_ooit && boot == _ontv_boot && (int16_t)(ver - _ontv_ver) < 0) return;   // late herhaling
        _ontv_ooit = true; _ontv_boot = boot; _ontv_ver = ver;
        uint16_t m = d[7] | (d[8] << 8);
        bool iets = false;
        for (int nr = 1; nr <= SLOT_MAX; nr++) {
            bool dicht = (m >> (nr - 1)) & 1;
            if (slot_dicht[nr] != dicht) { slot_dicht[nr] = dicht; _w_sinds[nr] = 0; _w_actief[nr] = false; iets = true; }
        }
        if (iets) { slot_opslaan(); _toepassen(); scherm_bouwen = true; }
    }
}

void slot_deel_loop(bool master, bool slave_ok) {
    (void)slave_ok;
    if (!master) { _deel_nu = false; return; }
    static unsigned long laatst = 0;
    unsigned long nu = millis();
    bool stuur = _deel_nu || nu - laatst >= 3000UL;
    for (int i = 0; i < 2; i++) if (_herhaal[i] && (int32_t)(nu - _herhaal[i]) >= 0) { _herhaal[i] = 0; stuur = true; }
    if (!stuur) return;
    if (_deel_nu) { _herhaal[0] = nu + 150; _herhaal[1] = nu + 600; }
    _deel_nu = false; laatst = nu;
    uint8_t b[9]; _stand_bouw(b);
    net_deel_naar_alle(NET_MSG_DEEL_SLOT, b, sizeof(b), -1);
}
#else
void slot_deel_ontvang(int, const uint8_t*, int) {}
void slot_deel_loop(bool, bool) {}
#endif
