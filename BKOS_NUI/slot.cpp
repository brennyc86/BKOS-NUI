// slot.cpp — elektrische sloten (0.2.261229.2; deuren + zones + modi vanaf 0.2.261230.2).
// Zie slot.h (veiligheid, model), slot_regels.h (namen, regels) en docs/SLOT.md.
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
#include "gast.h"        // NIVEAU_EIGENAAR
#include "wifi.h"        // ntp_synced()
#include "bkos_online.h" // link voor gasten via internet
#include <time.h>
#if PLATFORM_ESP32
#include "esp_system.h"  // esp_random()
#endif

SlotDeur*    slot_deur        = nullptr;
uint8_t      slot_modus       = SLOT_CODES ? SLOT_M_STANDAARD : SLOT_M_ALLES;
int          slot_profiel     = SLOT_PROF_GEEN;
uint32_t     slot_comp_zones[SLOT_COMP_MAX];

#define SLOT_BESTAND         "/bkos_sloten.csv"
#define SLOT_CODES_BESTAND   "/bkos_slot_codes.csv"      // 0.2.261230.2-.9: 6-cijferige codes (alleen nog omzetten)
#define SLOT_TOEGANG_OUD     "/bkos_slot_toegang.csv"    // 0.2.261229.2/.3 (masker per slotnummer)
#define SLOT_VOELER_MS       5000UL   // zo lang mag de voeler na "dicht" nog niet bevestigen
#define SLOT_REM_N           10       // max foute slotcodes over alle apparaten samen ...
#define SLOT_REM_MS          600000UL // ... binnen 10 minuten, daarna 10 minuten niemand
#define SLOT_LEEG            0xFF

// Pakketten (NET_MSG_DEEL_SLOT). Nieuwe soortcodes: oude firmware (1/2) en nieuwe negeren elkaars pakketten.
#define SP_STAND   0x11   // master → slaves: modus, zones, deuren met stand
#define SP_WENS    0x12   // slave → master: deur open/dicht (met of zonder pincode)
#define SP_ANTW    0x13   // master → slaves: uitkomst van een wens (voor het scherm van die slave)
#define SP_NAMEN   0x14   // master → slaves: deur- of zonenamen
#define SP_MODUS   0x15   // slave → master: modus wijzigen
#define SP_ZONES   0x16   // slave → master: mijn zones (als de master ze niet kent, bv. na wissen)
#define SLOT_EIGEN_GRACE_MS 3000UL   // slave: eigen deur net zelf geschakeld → stand van de master even niet terugzetten
#define SP_STAND_DEUR0 49

static uint8_t  _lok[(MAX_IO_KANALEN + 7) / 8];   // eigen slot-uitgangen: dicht (fysieke stand, bewaard)
static uint8_t  _bewaard_comp = 0;                // laatst bekende eigen computernummer (slave na herstart)
static uint32_t _prof_ontv = 0;                   // slave: profielzones zoals de master ze stuurde
static uint32_t _w_sinds[SLOT_DEUR_MAX];
static bool     _w_actief[SLOT_DEUR_MAX];
static uint32_t _mig = 0;                         // oud bestand: zones die dicht stonden (bit z)
#if SLOT_ZONES
static char   (*_zone_naam)[SLOT_NAAM_LEN] = nullptr;   // [SLOT_ZONES_N], heap
#endif
static bool     _zones_melden = false;            // slave: de master kent mijn (ingestelde) zones niet → melden
static uint32_t _eig_tot = 0, _eig_m = 0;         // slave: eigen deuren die net zelf geschakeld zijn (tot _eig_tot)
static bool     _eig_d = false;

static uint32_t _rnd() {
#if PLATFORM_ESP32
    return esp_random();
#else
    return ((uint32_t)random(0x7FFFFFFF) << 1) ^ (uint32_t)micros();
#endif
}
static bool     _tijd_ok() { return ntp_synced() && time(nullptr) > 1000000000L; }
static uint32_t _nu()      { return (uint32_t)time(nullptr); }
static int      _telbits(uint32_t m) { int c = 0; while (m) { c += m & 1; m >>= 1; } return c; }

// ─── Kanalen ─────────────────────────────────────────────────────────────────
static uint8_t _eig() { return io_eigen_comp != IO_DEEL_ONBEKEND ? io_eigen_comp : _bewaard_comp; }
static int  _comp_van(int k) { return io_is_lokaal(k) ? _eig() : io_comp_van(k); }
static int  _uit_zone(int k) {     // zone van een slot-UITGANG, anders -1
    if (k < 0 || k >= MAX_IO_KANALEN || io_richting[k] == IO_RICHTING_IN) return -1;
    bool v; int z = slot_naam_zone(io_namen[k], &v);
    return v ? -1 : z;
}
static int  _voeler_zone(int k) {  // zone van een INGANG (voeler), anders -1
    if (k < 0 || k >= MAX_IO_KANALEN || io_richting[k] != IO_RICHTING_IN) return -1;
    bool v; return slot_naam_zone(io_namen[k], &v);
}
static inline bool _inv(uint8_t o) { return o == IO_INV_UIT || o == IO_INV_AAN || o == IO_INV_GEBLOKKEERD; }
static inline bool _lok_get(int k) { return k >= 0 && k < MAX_IO_KANALEN && ((_lok[k >> 3] >> (k & 7)) & 1); }
static inline void _lok_zet(int k, bool d) {
    if (k < 0 || k >= MAX_IO_KANALEN) return;
    if (d) _lok[k >> 3] |= (uint8_t)(1u << (k & 7)); else _lok[k >> 3] &= (uint8_t)~(1u << (k & 7));
}

bool slot_is_uitgang(int k) { return _uit_zone(k) >= 0; }

int slot_drijf(int k) {
    if (_uit_zone(k) < 0) return -1;
    return (_lok_get(k) != _inv(io_output[k])) ? 1 : 0;
}

static bool _buf_deur() {
    if (slot_deur) return true;
    slot_deur = (SlotDeur*)calloc(SLOT_DEUR_MAX, sizeof(SlotDeur));   // heap: DRAM-BSS op classic ESP32 is krap
    if (!slot_deur) return false;
    for (int i = 0; i < SLOT_DEUR_MAX; i++) slot_deur[i].comp = SLOT_LEEG;
    return true;
}
static SlotDeur* _d(int id) { return (slot_deur && id >= 1 && id <= SLOT_DEUR_MAX && slot_deur[id - 1].comp != SLOT_LEEG) ? &slot_deur[id - 1] : nullptr; }
static int _zoek(int comp, int idx) {
    if (!slot_deur) return 0;
    for (int i = 0; i < SLOT_DEUR_MAX; i++) if (slot_deur[i].comp == comp && slot_deur[i].idx == idx) return i + 1;
    return 0;
}
int slot_deur_van_kanaal(int k) {
    if (_uit_zone(k) < 0) return 0;
    return _zoek(_comp_van(k), io_deel_idx_van(k));
}

static uint32_t _aanw_masker() {
    uint32_t m = 0;
    if (slot_deur) for (int i = 0; i < SLOT_DEUR_MAX; i++) if (slot_deur[i].comp != SLOT_LEEG && slot_deur[i].aanw) m |= 1ul << i;
    return m;
}
bool slot_bestaat(int id) { SlotDeur* d = _d(id); return d && d->aanw; }
bool slot_is_dicht(int id) { SlotDeur* d = _d(id); return d && d->dicht; }
int  slot_zone(int id) { SlotDeur* d = _d(id); return d ? d->zone : -1; }
int  slot_aantal() { return _telbits(_aanw_masker()); }
int  slot_id_op(int i) {
    uint32_t m = _aanw_masker();
    for (int id = 1; id <= SLOT_DEUR_MAX; id++) if ((m >> (id - 1)) & 1) { if (i-- == 0) return id; }
    return 0;
}
uint32_t slot_zones_in_gebruik() {
    uint32_t m = 0, a = _aanw_masker();
    for (int id = 1; id <= SLOT_DEUR_MAX; id++) if ((a >> (id - 1)) & 1) m |= 1ul << slot_deur[id - 1].zone;
    return m;
}
void slot_zone_label(int z, char* buf, int len) {
#if SLOT_ZONES
    if (_zone_naam && z >= 0 && z <= SLOT_ZONE_MAX && _zone_naam[z][0]) { snprintf(buf, len, "%s", _zone_naam[z]); return; }
#endif
    if (z == 0) snprintf(buf, len, "algemeen"); else snprintf(buf, len, "zone %d", z);
}
void slot_label(int id, char* buf, int len) {
    SlotDeur* d = _d(id);
    if (d && d->naam[0]) { snprintf(buf, len, "%s", d->naam); return; }
    if (slot_aantal() <= 1) snprintf(buf, len, "Slot"); else snprintf(buf, len, "Slot %d", id);
}

// Voeler: een ingang met dezelfde zone op dezelfde computer; bij meer deuren in die zone de n-de voeler bij de n-de deur.
int slot_voeler(int id) {
    SlotDeur* d = _d(id);
    if (!d || !d->aanw) return -1;
    int n = io_totaal(), rang = 0;
    for (int k = 0; k < n; k++)
        if (_uit_zone(k) == d->zone && _comp_van(k) == d->comp && io_deel_idx_van(k) < d->idx) rang++;
    for (int k = 0; k < n; k++) {
        if (_voeler_zone(k) != d->zone || _comp_van(k) != d->comp) continue;
        if (rang--) continue;
        bool in = io_is_lokaal(k) ? io_kanaal_input_effectief(k) : io_input[k];
        return in ? 1 : 0;
    }
    return -1;
}

bool slot_waarschuwing(int id) { return id >= 1 && id <= SLOT_DEUR_MAX && _w_actief[id - 1]; }
bool slot_ergens_waarschuwing() {
    uint32_t a = _aanw_masker();
    for (int i = 0; i < SLOT_DEUR_MAX; i++) if (_w_actief[i] && ((a >> i) & 1)) return true;
    return false;
}

int slot_staat_alle() {
    uint32_t m = _aanw_masker();
    if (!m) return 0;
    int d = 0, t = 0;
    for (int i = 0; i < SLOT_DEUR_MAX; i++) if ((m >> i) & 1) { t++; if (slot_deur[i].dicht) d++; }
    return d == 0 ? 1 : (d == t ? 3 : 2);
}
uint32_t slot_status_som() {
    uint32_t s = (uint32_t)slot_staat_alle() | (slot_ergens_waarschuwing() ? 4 : 0) | ((uint32_t)slot_modus << 3);
    uint32_t a = _aanw_masker();
    for (int i = 0; i < SLOT_DEUR_MAX; i++) if ((a >> i) & 1) s = s * 31 + slot_deur[i].dicht * 7 + slot_deur[i].zone;
    return s;
}

bool slot_volgt_master() {
#if PLATFORM_ESP32
    // Een slave die zijn master al 30 s niet hoort, beslist weer zelf (alleen over zijn eigen deuren): het slot moet
    // op elke boordcomputer bediend kunnen worden (veiligheid), ook als de master weg of kapot is.
    return net_modus != NET_MASTER && net_modus != NET_STANDALONE && net_gepaard && net_master_stil_ms() < 30000UL;
#else
    return false;
#endif
}
static bool _alleen_eigen() {   // geen master van een netwerk: alleen de deuren van dit apparaat zelf
#if PLATFORM_ESP32
    return net_modus != NET_MASTER;
#else
    return true;
#endif
}

// ─── Opslag ──────────────────────────────────────────────────────────────────
bool slot_opslaan() {
    File f = SPIFFS.open(SLOT_BESTAND, "w");
    if (!f) return false;
    f.printf("v2\nE:%u\nM:%u:%d\nP:%lx\n", _bewaard_comp, slot_modus, slot_profiel, (unsigned long)_prof_ontv);
    for (int c = 0; c < SLOT_COMP_MAX; c++) if (!(slot_comp_zones[c] & SLOT_CZ_AUTO)) f.printf("C:%d:%lx\n", c, (unsigned long)slot_comp_zones[c]);
    if (slot_deur) for (int i = 0; i < SLOT_DEUR_MAX; i++) {
        const SlotDeur& d = slot_deur[i];
        if (d.comp != SLOT_LEEG) f.printf("D:%d:%u:%u:%u:%u:%s\n", i + 1, d.comp, d.idx, d.zone, d.dicht, d.naam);
    }
#if SLOT_ZONES
    if (_zone_naam) for (int z = 0; z <= SLOT_ZONE_MAX; z++) if (_zone_naam[z][0]) f.printf("Z:%d:%s\n", z, _zone_naam[z]);
#endif
    for (int k = 0; k < MAX_IO_KANALEN; k++) if (_lok_get(k)) f.printf("L:%d\n", k);
    f.close();
    return true;
}

static void _naam_kopie(char* doel, const char* bron) {
    strncpy(doel, bron ? bron : "", SLOT_NAAM_LEN - 1); doel[SLOT_NAAM_LEN - 1] = 0;
    for (char* c = doel; *c; c++) if (*c == '\n' || *c == '\r' || *c == '"' || *c == '\\' || *c == ':') *c = ' ';
}

#if SLOT_CODES

// ─── Gebruikers (gast.h) als slottoegang ────────────────────────────────────
static GastPin* _g(int g) { return (gast_pin && g >= 0 && g < gast_pin_cnt) ? &gast_pin[g] : nullptr; }
// Regel van gebruiker g voor deur-index i: de zones van g, plus de zone van deze deur als hij hem los heeft.
static void _g_regel(const GastPin& u, int i, SlotRegel* r) {
    r->soort = u.sl_soort; r->aan = u.sl_aan; r->van = u.sl_van; r->tot = u.sl_tot; r->aantal = u.sl_aantal;
    r->zones = u.sl_zones;
    if (i >= 0 && ((u.sl_deuren >> i) & 1) && slot_deur) r->zones |= 1ul << slot_deur[i].zone;
}
static bool _g_heeft(const GastPin& u, int i) {
    return slot_deur && i >= 0 && i < SLOT_DEUR_MAX && (((u.sl_deuren >> i) & 1) || ((u.sl_zones >> slot_deur[i].zone) & 1));
}
static int _g_mag(int g, int i, bool openen, uint32_t nu, bool tok) {
    GastPin* u = _g(g);
    if (!u || !slot_deur) return SLOT_R_GEEN_SLOT;
    if (!gast_geldig(g)) return SLOT_R_VERLOPEN;
    if (!_g_heeft(*u, i)) return SLOT_R_GEEN_SLOT;
    SlotRegel r; _g_regel(*u, i, &r);
    return slot_regel_mag(&r, slot_deur[i].zone, openen, nu, tok);
}

// Oude 6-cijferige slotcodes (0.2.261229.2 t/m .9): de code zelf is alleen als hash bewaard en kan dus geen
// 4-cijferige pincode worden. Een code met dezelfde naam als een gebruiker geeft die gebruiker de toegang
// (zones + soort); andere codes vervallen (logboek). Er gaat niets open of dicht.
static int _mig_prof = -99;   // profiel wees naar oude code nr → gebruiker (of -1)
static void _codes_migreren() {
    bool oud = !SPIFFS.exists(SLOT_CODES_BESTAND);
    const char* pad = oud ? SLOT_TOEGANG_OUD : SLOT_CODES_BESTAND;
    if (!SPIFFS.exists(pad)) return;
    File f = SPIFFS.open(pad, "r");
    int nr = 0, over = 0, weg = 0; bool iets = false;
    while (f && f.available()) {
        String l = f.readStringUntil('\n'); l.trim();
        const char* p = l.c_str();
        unsigned long v[7]; char* e = nullptr; bool ok = true;
        for (int i = 0; i < 7 && ok; i++) { v[i] = strtoul(p, &e, 10); ok = (e != p && *e == ':'); p = e + 1; }
        if (!ok || strlen(p) < 16 + 1 + 64 + 1) continue;
        const char* naam = p + 82;
        int g = -1;
        for (int i = 0; i < gast_pin_cnt && naam[0]; i++) if (!strcasecmp(gast_pin[i].naam, naam)) { g = i; break; }
        if (slot_profiel == nr) _mig_prof = g;
        nr++;
        if (g < 0) { weg++; logboek_log("slot: oude code '%s' vervalt (geen gebruiker met die naam)", naam[0] ? naam : "zonder naam"); continue; }
        GastPin& u = gast_pin[g];
        uint32_t z = oud ? slot_zones_uit_oud((uint32_t)v[2]) : (uint32_t)v[2];
        if (!u.sl_zones && !u.sl_deuren) {
            u.sl_soort = (uint8_t)(v[0] < SLOT_T_SOORTEN ? v[0] : 0); u.sl_aan = v[1] ? 1 : 0;
            u.sl_van = (uint32_t)v[3]; u.sl_tot = (uint32_t)v[4]; u.sl_aantal = (uint16_t)v[5]; u.sl_laatst = (uint32_t)v[6];
        }
        u.sl_zones |= z; over++; iets = true;
        logboek_log("slot: oude code '%s' → gebruiker %s", naam, u.naam);
    }
    if (f) f.close();
    if (iets && !gast_opslaan()) return;   // opslaan mislukt: oude codes laten staan, volgende start opnieuw
    SPIFFS.remove(SLOT_CODES_BESTAND); SPIFFS.remove(SLOT_TOEGANG_OUD);
    logboek_log("slot: %d oude code(s) omgezet naar gebruikers, %d vervallen", over, weg);
}
#endif

static uint16_t _deel_boot = 0, _deel_ver = 0;
static void _toepassen();

void slot_laden() {
    memset(_lok, 0, sizeof(_lok));
    for (int c = 0; c < SLOT_COMP_MAX; c++) slot_comp_zones[c] = SLOT_CZ_AUTO;   // niet ingesteld = geen eigen zones
    _zones_melden = false; _eig_tot = 0; _eig_m = 0;
    for (int i = 0; i < SLOT_DEUR_MAX; i++) { _w_sinds[i] = 0; _w_actief[i] = false; }
    _deel_boot = (uint16_t)(_rnd() | 1);
    _buf_deur();
    if (slot_deur) for (int i = 0; i < SLOT_DEUR_MAX; i++) { memset(&slot_deur[i], 0, sizeof(SlotDeur)); slot_deur[i].comp = SLOT_LEEG; }
    _mig = 0; _prof_ontv = 0; slot_profiel = SLOT_PROF_GEEN; slot_modus = SLOT_CODES ? SLOT_M_STANDAARD : SLOT_M_ALLES;
#if SLOT_ZONES
    if (!_zone_naam) _zone_naam = (char(*)[SLOT_NAAM_LEN])calloc(SLOT_ZONES_N, SLOT_NAAM_LEN);
    if (_zone_naam) memset(_zone_naam, 0, SLOT_ZONES_N * SLOT_NAAM_LEN);
#endif
    bool oud_formaat = false;
    if (SPIFFS.exists(SLOT_BESTAND)) {
        File f = SPIFFS.open(SLOT_BESTAND, "r");
        while (f && f.available()) {
            String l = f.readStringUntil('\n'); l.trim();
            const char* p = l.c_str();
            if (!p[0]) continue;
            if (p[0] >= '0' && p[0] <= '9') {   // 0.2.261229.2/.3: "nr:dicht:naam" (nr = oud slotnummer)
                oud_formaat = true;
                int nr = atoi(p); const char* a = strchr(p, ':');
                if (nr < 1 || nr > 16 || !a) continue;
                bool dicht = atoi(a + 1) != 0;
                if (dicht) { _mig |= 1ul << nr; if (nr == 1) _mig |= 1; }   // oud slot 1 = **SLOT én **SLOT_1
#if SLOT_ZONES
                const char* b = strchr(a + 1, ':');
                if (b && b[1] && _zone_naam) _naam_kopie(_zone_naam[nr == 1 ? 0 : nr], b + 1);   // oude naam → zonenaam
#endif
                continue;
            }
            if (p[1] != ':') continue;
            const char* q = p + 2;
            switch (p[0]) {
            case 'E': _bewaard_comp = (uint8_t)atoi(q); break;
            case 'M': { slot_modus = (uint8_t)atoi(q); const char* a = strchr(q, ':'); if (a) slot_profiel = atoi(a + 1); break; }
            case 'P': _prof_ontv = strtoul(q, nullptr, 16); break;
            case 'C': { int c = atoi(q); const char* a = strchr(q, ':');
                        if (a && c >= 0 && c < SLOT_COMP_MAX) slot_comp_zones[c] = strtoul(a + 1, nullptr, 16) & ~SLOT_CZ_AUTO; break; }
            case 'L': _lok_zet(atoi(q), true); break;
            case 'D': {
                int v[4]; const char* r = q; bool ok = true;
                int id = atoi(r);
                for (int i = 0; i < 4 && ok; i++) { r = strchr(r, ':'); ok = r != nullptr; if (ok) v[i] = atoi(++r); }
                const char* nm = ok ? strchr(r, ':') : nullptr;
                if (!ok || !slot_deur || id < 1 || id > SLOT_DEUR_MAX) break;
                SlotDeur& d = slot_deur[id - 1];
                d.comp = (uint8_t)v[0]; d.idx = (uint8_t)v[1]; d.zone = (uint8_t)constrain(v[2], 0, SLOT_ZONE_MAX);
                d.dicht = v[3] ? 1 : 0; d.aanw = 0; _naam_kopie(d.naam, nm ? nm + 1 : "");
                break;
            }
#if SLOT_ZONES
            case 'Z': { int z = atoi(q); const char* a = strchr(q, ':');
                        if (a && _zone_naam && z >= 0 && z <= SLOT_ZONE_MAX) _naam_kopie(_zone_naam[z], a + 1); break; }
#endif
            }
        }
        if (f) f.close();
    }
#if !SLOT_ZONES
    slot_modus = SLOT_M_ALLES; slot_profiel = SLOT_PROF_GEEN;   // geen zones op dit toestel (Pico)
#elif !SLOT_CODES
    slot_profiel = SLOT_PROF_GEEN;   // klein bord: modus komt van de master (als master zelf: ALLE TOEGANG)
#endif
    if (slot_modus >= SLOT_M_N) slot_modus = SLOT_M_STANDAARD;
    if (oud_formaat) {   // eigen slot-uitgangen meteen in de oude stand (vóór de eerste IO-cyclus: niets gaat open)
        int n = io_zichtbaar();
        for (int k = 0; k < n; k++) { int z = _uit_zone(k); if (z >= 0 && ((_mig >> z) & 1)) _lok_zet(k, true); }
    }
#if SLOT_CODES
    _mig_prof = -99;
    _codes_migreren();
    if (_mig_prof != -99) { slot_profiel = _mig_prof >= 0 ? _mig_prof : SLOT_PROF_GEEN; slot_opslaan(); }
    if (slot_profiel >= gast_pin_cnt) slot_profiel = SLOT_PROF_GEEN;
    if (slot_modus == SLOT_M_PROFIEL && slot_profiel == SLOT_PROF_GEEN) slot_modus = SLOT_M_STANDAARD;
#endif
    _toepassen();
    if (oud_formaat) { slot_opslaan(); logboek_log("slot: omgezet naar deuren + zones"); }
}

// ─── Tabel van deuren bijwerken ──────────────────────────────────────────────
static bool _tabel_dirty = false;
static void _tabel_bij() {
    if (!slot_deur) return;
    bool volg = slot_volgt_master();
    bool eigen = _alleen_eigen();
    uint8_t ec = _eig();
    if (io_eigen_comp != IO_DEEL_ONBEKEND && io_eigen_comp != _bewaard_comp) { _bewaard_comp = io_eigen_comp; _tabel_dirty = true; }
    if (volg) return;   // de master bepaalt de tabel (SP_STAND)
    for (int i = 0; i < SLOT_DEUR_MAX; i++) slot_deur[i].aanw = 0;
    int n = io_totaal();
    for (int k = 0; k < n; k++) {
        int z = _uit_zone(k);
        if (z < 0) continue;
        int c = _comp_van(k), idx = io_deel_idx_van(k);
        if (c < 0 || idx < 0 || (eigen && c != ec)) continue;
        int id = _zoek(c, idx);
        if (!id) {
            // Nieuwe deur: stand overnemen van wat er nu fysiek staat (eigen: _lok, andere computer: zijn io_output),
            // zodat een deur die dicht zit niet opengaat omdat hij hier nieuw is.
            bool dicht = io_is_lokaal(k) ? _lok_get(k) : (io_output[k] == IO_AAN || io_output[k] == IO_INV_AAN);
            if (!io_is_lokaal(k) && ((_mig >> z) & 1)) dicht = true;
            int vrij = -1;
            for (int i = 0; i < SLOT_DEUR_MAX && vrij < 0; i++) if (slot_deur[i].comp == SLOT_LEEG) vrij = i;
            for (int i = 0; i < SLOT_DEUR_MAX && vrij < 0; i++) if (!slot_deur[i].aanw && !slot_deur[i].naam[0]) {
                bool nog = false;   // verderop in deze ronde nog aanwezig?
                for (int k2 = k + 1; k2 < n && !nog; k2++) if (_uit_zone(k2) >= 0 && _comp_van(k2) == slot_deur[i].comp && io_deel_idx_van(k2) == slot_deur[i].idx) nog = true;
                if (!nog) vrij = i;
            }
            if (vrij < 0) {
                static unsigned long gemeld = 0;
                if (!gemeld || millis() - gemeld > 3600000UL) { gemeld = millis() | 1; logboek_log("slot: meer dan %d deuren, de rest wordt niet bediend", SLOT_DEUR_MAX); }
                continue;
            }
            SlotDeur& d = slot_deur[vrij];
            memset(&d, 0, sizeof(d));
            d.comp = (uint8_t)c; d.idx = (uint8_t)idx; d.dicht = dicht ? 1 : 0;
            id = vrij + 1; _tabel_dirty = true;
        }
        SlotDeur& d = slot_deur[id - 1];
        if (d.zone != z) { d.zone = (uint8_t)z; _tabel_dirty = true; }
        d.aanw = 1;
        if (c == ec && _lok_get(idx) != (bool)d.dicht) _lok_zet(idx, d.dicht);
    }
    if (_tabel_dirty) { _tabel_dirty = false; slot_opslaan(); }
}

// ─── Schakelen ───────────────────────────────────────────────────────────────
static bool _deel_nu = false, _naam_nu = false;

static void _toepassen() {   // eigen slot-uitgangen: io_output laten zien wat er gedreven wordt
    int n = io_zichtbaar();
    bool iets = false;
    for (int k = 0; k < n; k++) {
        if (_uit_zone(k) < 0) continue;
        bool inv = _inv(io_output[k]), d = _lok_get(k);
        uint8_t w = d ? (inv ? IO_INV_AAN : IO_AAN) : (inv ? IO_INV_UIT : IO_UIT);
        if (io_output[k] != w) { io_output[k] = w; io_gewijzigd[k] = true; iets = true; }
    }
    if (iets) io_direct_aanvraag = true;
}

// Zet de deuren in `masker` (bit id-1) op dicht/open; alleen echte wijzigingen tellen. Geeft het aantal terug.
static int _zet_masker(uint32_t masker, bool dicht, const char* bron) {
    if (!slot_deur) return 0;
    int c = 0; uint8_t ec = _eig();
    for (int i = 0; i < SLOT_DEUR_MAX; i++) {
        SlotDeur& d = slot_deur[i];
        if (!((masker >> i) & 1) || d.comp == SLOT_LEEG || (bool)d.dicht == dicht) continue;
        d.dicht = dicht ? 1 : 0;
        if (d.comp == ec) _lok_zet(d.idx, dicht);
        _w_sinds[i] = 0; _w_actief[i] = false;
        char lbl[SLOT_NAAM_LEN + 8]; slot_label(i + 1, lbl, sizeof(lbl));
        logboek_log("slot: %s %s door %s", lbl, dicht ? "DICHT" : "OPEN", bron ? bron : "?");
        c++;
    }
    if (c) { slot_opslaan(); _toepassen(); _deel_ver++; _deel_nu = true; }
    return c;
}
static uint32_t _masker_van(int id) { return id ? (slot_bestaat(id) ? 1ul << (id - 1) : 0) : _aanw_masker(); }

static uint8_t _wens_nr = 0;
static void _wens_sturen(int id, uint32_t zones, bool dicht, bool eigenaar, const char* pin, const char* bron) {
#if PLATFORM_ESP32
    uint8_t w[33]; memset(w, 0, sizeof(w));
    w[0] = SP_WENS; w[1] = io_eigen_comp; w[3] = (uint8_t)id; w[4] = (dicht ? 1 : 0) | (eigenaar ? 2 : 0);
    if (!id && zones != SLOT_ZONES_ALLE) {   // alleen de deuren in deze zones (slotknop van een kamer)
        w[4] |= 4; w[29] = zones; w[30] = zones >> 8; w[31] = zones >> 16; w[32] = zones >> 24;
    }
    w[5] = ++_wens_nr;
    snprintf((char*)&w[6], 16, "%s", bron ? bron : "");
    snprintf((char*)&w[22], 7, "%s", pin ? pin : "");
    net_deel_naar_master(NET_MSG_DEEL_SLOT, w, sizeof(w), true);   // met ack + herhaling
#endif
}

void slot_zet(int id, bool dicht, const char* bron) {
    if (id < 0 || id > SLOT_DEUR_MAX) return;
    if (slot_volgt_master()) { _wens_sturen(id, SLOT_ZONES_ALLE, dicht, true, "", bron); return; }
    _zet_masker(_masker_van(id), dicht, bron);
}

// ─── Modus, profiel, zones ───────────────────────────────────────────────────
uint32_t slot_profiel_zones() {
    if (slot_volgt_master()) return _prof_ontv;
    if (slot_modus_eff() != SLOT_M_PROFIEL) return 0;
    if (slot_profiel == SLOT_PROF_EIGENAAR) return SLOT_ALLE_ZONES;
#if SLOT_CODES
    if (_g(slot_profiel) && gast_geldig(slot_profiel)) {
        bool tok = _tijd_ok(); SlotRegel r; _g_regel(gast_pin[slot_profiel], -1, &r);
        return slot_regel_open_zones(&r, tok ? _nu() : 0, tok);
    }
#endif
    return 0;
}
void slot_profiel_naam(char* buf, size_t n) {
    if (slot_profiel == SLOT_PROF_EIGENAAR) snprintf(buf, n, "eigenaar");
#if SLOT_CODES
    else if (_g(slot_profiel)) snprintf(buf, n, "%s", gast_pin[slot_profiel].naam[0] ? gast_pin[slot_profiel].naam : "zonder naam");
#endif
    else snprintf(buf, n, "-");
}

// Modus zoals dit toestel hem toepast. Een klein bord (geen codes) dat zelf master of zelfstandig is, kan
// niemand een code laten intikken die hij kan controleren: daar geldt altijd ALLE TOEGANG.
int slot_modus_eff() {
#if !SLOT_CODES && PLATFORM_ESP32
    if (net_modus != NET_SLAVE) return SLOT_M_ALLES;
#endif
    return slot_modus;
}

bool slot_comp_zones_auto(int c) { return c < 0 || c >= SLOT_COMP_MAX || (slot_comp_zones[c] & SLOT_CZ_AUTO); }
// Toegang hangt ALLEEN af van de zones die de eigenaar aan een computer toewees, nooit van op welke computer een
// slot fysiek is aangesloten (die aansluiting kan los staan van de ruimte). Niet ingesteld = geen eigen zones
// (alleen zone 0). De markering "niet ingesteld" dient alleen om na een lege master de zones van de slave terug
// te krijgen (pakket SP_ZONES).
uint32_t slot_comp_zones_eff(int c) {
    if (c < 0 || c >= SLOT_COMP_MAX) return 0;
    uint32_t v = slot_comp_zones[c];
    if (v & SLOT_CZ_AUTO) return 0;
    return v & ((1ul << SLOT_ZONES_N) - 1) & ~1ul;
}
static uint32_t _comp_zones(int c) { return slot_comp_zones_eff(c); }

bool slot_scherm_mag_open(int id) {
    SlotDeur* d = _d(id);
    if (!d) return false;
    return slot_comp_mag_open(slot_modus_eff(), d->zone, _comp_zones(_eig()), slot_profiel_zones());
}

#if SLOT_ZONES
bool slot_comp_zones_zet(int comp, uint32_t zones) {
    if (comp < 0 || comp >= SLOT_COMP_MAX) return false;
    slot_comp_zones[comp] = zones & ((1ul << SLOT_ZONES_N) - 1) & ~1ul;   // zone 0 telt altijd; nu ingesteld
    _deel_nu = true;
    return slot_opslaan();
}
bool slot_zone_naam_zet(int z, const char* naam) {
    if (!_zone_naam || z < 0 || z > SLOT_ZONE_MAX) return false;
    _naam_kopie(_zone_naam[z], naam); _naam_nu = true;
    return slot_opslaan();
}
#else
bool slot_comp_zones_zet(int, uint32_t) { return false; }
bool slot_zone_naam_zet(int, const char*) { return false; }
#endif

#if SLOT_CODES
int slot_modus_zet(int modus, int profiel, const char* bron) {
    if (modus < 0 || modus >= SLOT_M_N) return 1;
    if (modus == SLOT_M_PROFIEL) {
        if (profiel != SLOT_PROF_EIGENAAR && !_g(profiel)) return 2;
    } else profiel = SLOT_PROF_GEEN;
    slot_modus = (uint8_t)modus; slot_profiel = profiel;
    slot_opslaan();
    char pn[SLOT_PERSOON_LEN + 4]; slot_profiel_naam(pn, sizeof(pn));
    if (modus == SLOT_M_PROFIEL) logboek_log("slot: modus PROFIEL (%s) door %s", pn, bron ? bron : "?");
    else logboek_log("slot: modus %s door %s", slot_modus_naam(modus), bron ? bron : "?");
    _deel_ver++; _deel_nu = true;
    return 0;
}
#else
int  slot_modus_zet(int, int, const char*) { return 1; }
#endif
bool slot_deur_naam_zet(int id, const char* naam) {
    SlotDeur* d = _d(id);
    if (!d) return false;
    _naam_kopie(d->naam, naam); _naam_nu = true;
    return slot_opslaan();
}

// ─── Boordcomputer: openen volgens modus + zones ─────────────────────────────
static void _id_comp(int comp, uint8_t id[6]) { id[0] = 0xB5; id[1] = 0x10; id[2] = 0x7C; id[3] = 0; id[4] = 0; id[5] = (uint8_t)comp; }

#if SLOT_ZONES
static int _pin_vorm4(const char* p) { if (!p || strlen(p) != 4) return 0; for (int i = 0; i < 4; i++) if (p[i] < '0' || p[i] > '9') return 0; return 1; }
// Pincode van de eigenaar (4 cijfers) op DIT apparaat, met de gewone blokkade bij foute pogingen.
static int _eigenaar_pin(int comp, const char* pin, uint32_t* wacht) {
    uint8_t id[6]; _id_comp(comp, id);
    PinBewStatus st = PINSTAT_OK; uint32_t s = 0;
    int niv = pin_niveau_bewaakt(id, pin, &st, &s);
    if (niv >= NIVEAU_EIGENAAR) return 1;
    if (wacht) *wacht = st != PINSTAT_OK ? (st == PINSTAT_ZWART ? 86400 : (s ? s : 60)) : 0;
    return 0;
}
#endif
#if SLOT_CODES
static void _code_gebruikt(int g, bool geopend) {
    GastPin* u = _g(g);
    if (!u) return;
    bool tok = _tijd_ok(), opslaan = false;
    if (geopend && u->sl_soort == SLOT_T_AANTAL && u->sl_aantal > 0) { u->sl_aantal--; opslaan = true; }
    if (tok && geopend) { u->sl_laatst = _nu(); opslaan = true; }
    if (opslaan) gast_opslaan();
}
#endif

// Kamerpaneel (kamerpaneel.h): sloten van één kamer = de deuren in de zones van die computer (zone 0 niet).
static uint32_t _zones_masker(uint32_t zones) {
    uint32_t a = _aanw_masker(), m = 0;
    for (int i = 0; i < SLOT_DEUR_MAX; i++) if (((a >> i) & 1) && ((zones >> slot_deur[i].zone) & 1)) m |= 1ul << i;
    return m;
}
// Doel van een slotknop: één deur (id > 0) of alle deuren in `zones` (SLOT_ZONES_ALLE = hele boot).
static uint32_t _doel_masker(int id, uint32_t zones) { return id ? _masker_van(id) : _zones_masker(zones); }

// Master (of zelfstandig): actie van boordcomputer `comp`. Afsluiten altijd; openen volgens modus/zones, rest met pincode.
static int _comp_actie(int comp, uint32_t masker, bool dicht, const char* pin, const char* bron, int* overg, int* reden, uint32_t* wacht) {
    if (!masker) return SLOT_U_NIET;
    if (dicht) { _zet_masker(masker, true, bron); return SLOT_U_OK; }
#if SLOT_ZONES
    uint32_t mag = 0, niet = 0, prof = 0;
    uint32_t cz = _comp_zones(comp), pz = slot_profiel_zones();
    int md = slot_modus_eff();
    for (int i = 0; i < SLOT_DEUR_MAX; i++) {
        if (!((masker >> i) & 1)) continue;
        int z = slot_deur[i].zone;
        if (slot_comp_mag_open(md, z, cz, 0)) mag |= 1ul << i;
        else if (slot_comp_mag_open(md, z, cz, pz)) { mag |= 1ul << i; prof |= 1ul << i; }
        else niet |= 1ul << i;
    }
    int code = -1; bool eig = false;
    if (niet && pin && pin[0]) {
        if (!_pin_vorm4(pin)) return SLOT_U_CODE_FOUT;   // alleen nog pincodes van 4 cijfers
#if SLOT_CODES
        uint8_t pid[6]; _id_comp(comp, pid);
        code = slot_pin_controle(pid, pin, wacht);
        if (code == -1) return (wacht && *wacht) ? SLOT_U_WACHT : SLOT_U_CODE_FOUT;
        if (code == SLOT_PIN_EIG) { code = -1; eig = true; mag |= niet; niet = 0; }
        else {
            bool tok = _tijd_ok(); uint32_t nu = tok ? _nu() : 0;
            for (int i = 0; i < SLOT_DEUR_MAX; i++) {
                if (!((niet >> i) & 1)) continue;
                int r = _g_mag(code, i, true, nu, tok);
                if (r == SLOT_R_OK) { mag |= 1ul << i; niet &= ~(1ul << i); }
                else if (reden && !*reden) *reden = r;
            }
        }
#else
        if (!_eigenaar_pin(comp, pin, wacht)) return (wacht && *wacht) ? SLOT_U_WACHT : SLOT_U_CODE_FOUT;   // klein bord: alleen de eigenaar
        eig = true; mag |= niet; niet = 0;
#endif
    }
    if (overg) *overg = _telbits(niet);
    if (!mag) return (pin && pin[0]) ? SLOT_U_REDEN : SLOT_U_PIN;
    char b[64];
    if (eig) snprintf(b, sizeof(b), "%s + pincode eigenaar", bron);
#if SLOT_CODES
    else if (code >= 0) snprintf(b, sizeof(b), "%s + pincode %s", bron, gast_pin[code].naam[0] ? gast_pin[code].naam : "gebruiker");
#endif
    else if (prof) { char pn[SLOT_PERSOON_LEN + 4]; slot_profiel_naam(pn, sizeof(pn)); snprintf(b, sizeof(b), "%s (profiel %s)", bron, pn); }
    else snprintf(b, sizeof(b), "%s", bron);
    int c = _zet_masker(mag, false, b);
#if SLOT_CODES
    if (code >= 0) _code_gebruikt(code, c > 0);
    else if (prof && slot_profiel >= 0) _code_gebruikt(slot_profiel, c > 0);
#else
    (void)c; (void)code;
#endif
    return SLOT_U_OK;
#else
    (void)comp; (void)pin; (void)overg; (void)reden; (void)wacht;
    _zet_masker(masker, false, bron);   // geen zones op dit toestel: alle toegang
    return SLOT_U_OK;
#endif
}

static struct { bool nieuw; uint8_t nr; int uitk, reden, overg; uint32_t wacht; } _antw;

// Slave: eigen deuren uit `m` meteen zelf schakelen (zonder op de master te wachten).
static void _eigen_direct(uint32_t m, bool dicht, const char* bron) {
    if (!slot_deur) return;
    uint8_t ec = _eig(); uint32_t eigen = 0;
    for (int i = 0; i < SLOT_DEUR_MAX; i++) if (((m >> i) & 1) && slot_deur[i].comp == ec && slot_deur[i].aanw) eigen |= 1ul << i;
    if (!eigen) return;
    _eig_m = eigen; _eig_d = dicht; _eig_tot = (uint32_t)millis() + SLOT_EIGEN_GRACE_MS;
    _zet_masker(eigen, dicht, bron);
}

int slot_knop_zet(uint32_t zones, int id, bool dicht, const char* pin, const char* bron, int* overg, int* reden, uint32_t* wacht) {
    if (overg) *overg = 0;
    if (reden) *reden = 0;
    if (wacht) *wacht = 0;
    if (!pin) pin = "";
    if (id < 0 || id > SLOT_DEUR_MAX) return SLOT_U_NIET;
    if (!slot_volgt_master()) return _comp_actie(_eig(), _doel_masker(id, zones), dicht, pin, bron, overg, reden, wacht);
    // Slave: eerst zelf kijken of het zonder code mag (zelfde regels als de master, met zijn laatste stand).
    // Eigen deuren (fysiek op dit apparaat) die mogen, schakelt de slave meteen zelf: zo werkt het slot van de eigen
    // kamer ook als ESP-NOW hapert of de master net weg is (nog geen 30 s stil). De master krijgt de wens erachteraan.
    uint32_t masker = _doel_masker(id, zones), niet = 0;
    if (!masker) return SLOT_U_NIET;
    if (dicht) { _eigen_direct(masker, true, bron); _wens_sturen(id, zones, true, false, "", bron); return SLOT_U_OK; }
    for (int i = 0; i < SLOT_DEUR_MAX; i++) if (((masker >> i) & 1) && !slot_scherm_mag_open(i + 1)) niet |= 1ul << i;
    _eigen_direct(masker & ~niet, false, bron);
    if (niet && !pin[0]) {
        if (overg) *overg = _telbits(niet);
        if (niet == masker) return SLOT_U_PIN;
        _wens_sturen(id, zones, false, false, "", bron);   // de master opent wat mag en slaat de rest over
        return SLOT_U_OK;
    }
#if SLOT_ZONES
    if (niet && pin[0]) {   // pincode: eerst kijken of dit apparaat geblokkeerd is (foute pogingen telt het antwoord van de master)
        uint8_t pid[6]; _id_comp(_eig(), pid); uint32_t s = 0;
        PinBewStatus st = pin_bewaking_status(pid, &s);
        if (st != PINSTAT_OK) { if (wacht) *wacht = st == PINSTAT_ZWART ? 86400 : (s ? s : 60); return SLOT_U_WACHT; }
        if (!_pin_vorm4(pin)) return SLOT_U_CODE_FOUT;
    }
    if (niet && pin_niveau(pin) >= NIVEAU_EIGENAAR) {   // pincode van de eigenaar van dit apparaat
        char b[48]; snprintf(b, sizeof(b), "%s + pincode eigenaar", bron);
        _wens_sturen(id, zones, false, true, "", b);
        return SLOT_U_OK;
    }
#endif
    _antw.nieuw = false;
    _wens_sturen(id, zones, false, false, niet ? pin : "", bron);
    return niet ? SLOT_U_BEZIG : SLOT_U_OK;
}

int slot_scherm_zet(int id, bool dicht, const char* pin, const char* bron, int* overg, int* reden, uint32_t* wacht) {
    return slot_knop_zet(SLOT_ZONES_ALLE, id, dicht, pin, bron, overg, reden, wacht);
}
bool slot_knop_direct(uint32_t zones, int id) {   // alle deuren van deze knop gaan zonder code open
    uint32_t m = _doel_masker(id, zones);
    for (int i = 0; i < SLOT_DEUR_MAX; i++) if (((m >> i) & 1) && !slot_scherm_mag_open(i + 1)) return false;
    return true;
}

int slot_alle_wissel(const char* bron, int* overg) {
    if (overg) *overg = 0;
    int s = slot_staat_alle();
    if (s == 0) return SLOT_U_NIET;
    return slot_scherm_zet(0, s != 3, "", bron, overg, nullptr, nullptr);   // iets open → alles dicht; alles dicht → open wat mag
}

int slot_staat_zones(uint32_t zones) {
    uint32_t m = _zones_masker(zones);
    if (!m) return 0;
    int d = 0, t = 0;
    for (int i = 0; i < SLOT_DEUR_MAX; i++) if ((m >> i) & 1) { t++; if (slot_deur[i].dicht) d++; }
    return d == 0 ? 1 : (d == t ? 3 : 2);
}
bool slot_waarschuwing_zones(uint32_t zones) {
    uint32_t m = _zones_masker(zones);
    for (int i = 0; i < SLOT_DEUR_MAX; i++) if (((m >> i) & 1) && _w_actief[i]) return true;
    return false;
}
int slot_zones_zet(uint32_t zones, int dicht, const char* bron, int* overg) {
    // dicht: 1 = alles dicht, 0 = open wat zonder code mag, -1 = wissel (iets open → alles dicht; alles dicht → open)
    if (overg) *overg = 0;
    int s = slot_staat_zones(zones);
    if (s == 0) return SLOT_U_NIET;
    if (dicht < 0) dicht = (s != 3) ? 1 : 0;
    return slot_knop_zet(zones, 0, dicht != 0, "", bron, overg, nullptr, nullptr);
}
void slot_zones_zet_eigenaar(uint32_t zones, int dicht, const char* bron) {   // eigenaar: zonder zone-/codecontrole
    int s = slot_staat_zones(zones);
    if (s == 0) return;
    if (dicht < 0) dicht = (s != 3) ? 1 : 0;
    uint32_t m = _zones_masker(zones);
    if (m == _aanw_masker()) { slot_zet(0, dicht != 0, bron); return; }
    for (int i = 0; i < SLOT_DEUR_MAX; i++) if ((m >> i) & 1) slot_zet(i + 1, dicht != 0, bron);
}
int slot_eigen_comp() { return _eig(); }

bool slot_antwoord(int* uitk, int* reden, uint32_t* wacht, int* overg) {
    if (!_antw.nieuw) return false;
    _antw.nieuw = false;
    if (uitk) *uitk = _antw.uitk;
    if (reden) *reden = _antw.reden;
    if (wacht) *wacht = _antw.wacht;
    if (overg) *overg = _antw.overg;
    return true;
}

int slot_modus_scherm(int modus, const char* eig_pin, const char* prof_pin) {
#if SLOT_ZONES
    // eig_pin: "" = de aanroeper heeft de eigenaar al gecontroleerd (CONFIG ontgrendeld)
    if (eig_pin && eig_pin[0] && !_eigenaar_pin(_eig(), eig_pin, nullptr)) return SLOT_U_CODE_FOUT;
    if (!prof_pin) prof_pin = "";
    if (slot_volgt_master()) {
#if PLATFORM_ESP32
        uint8_t w[13]; memset(w, 0, sizeof(w));
        w[0] = SP_MODUS; w[1] = io_eigen_comp; w[3] = (uint8_t)modus; w[4] = ++_wens_nr;
        snprintf((char*)&w[5], 7, "%s", prof_pin);
        if (modus == SLOT_M_PROFIEL && pin_niveau(prof_pin) >= NIVEAU_EIGENAAR) snprintf((char*)&w[5], 7, "*");
        _antw.nieuw = false;
        net_deel_naar_master(NET_MSG_DEEL_SLOT, w, sizeof(w), true);
#endif
        return SLOT_U_BEZIG;
    }
#if !SLOT_CODES
    return SLOT_U_NIET;   // klein bord zonder master: geen modi (ALLE TOEGANG)
#else
    int prof = SLOT_PROF_GEEN;
    if (modus == SLOT_M_PROFIEL) {
        uint32_t w = 0;
        uint8_t id[6]; _id_comp(_eig(), id); prof = slot_pin_controle(id, prof_pin, &w);
        if (prof == -1) return w ? SLOT_U_WACHT : SLOT_U_CODE_FOUT;
        if (prof == SLOT_PIN_EIG) prof = SLOT_PROF_EIGENAAR;
    }
    char b[40]; snprintf(b, sizeof(b), "scherm %s", net_eigen_naam);
    return slot_modus_zet(modus, prof, b) ? SLOT_U_NIET : SLOT_U_OK;
#endif
#else
    (void)modus; (void)eig_pin; (void)prof_pin;
    return SLOT_U_NIET;
#endif
}

void slot_loop() {
    static unsigned long vorige = 0, tabel = 0;
    unsigned long nu = millis();
    if (nu - vorige < 250) return;
    vorige = nu;
    bool sec = nu - tabel >= 1000UL;
    if (sec) { tabel = nu; _tabel_bij(); }
    _toepassen();
    if (!slot_deur || !sec) return;   // voeler: één keer per seconde, net na de tabel
    for (int i = 0; i < SLOT_DEUR_MAX; i++) {
        bool afwijking = slot_deur[i].comp != SLOT_LEEG && slot_deur[i].aanw && slot_deur[i].dicht && slot_voeler(i + 1) == 0;
        if (!afwijking) { _w_sinds[i] = 0; _w_actief[i] = false; continue; }
        if (!_w_sinds[i]) _w_sinds[i] = nu | 1;
        if (!_w_actief[i] && nu - _w_sinds[i] >= SLOT_VOELER_MS) {
            _w_actief[i] = true;
            char lbl[SLOT_NAAM_LEN + 8]; slot_label(i + 1, lbl, sizeof(lbl));
            logboek_log("slot: WAARSCHUWING %s moet dicht zijn, maar de voeler bevestigt het niet", lbl);
        }
    }
}

// ─── Toegang voor gebruikers ─────────────────────────────────────────────────
const char* slot_toegang_fout_tekst(int f) {
    switch (f) {
    case 0: return "Opgeslagen";
    case 5: return "Opslaan mislukt (opslag vol?)";
    case 6: return "Gebruiker niet gevonden";
    case 7: return "Periode: 'tot' moet na 'van' liggen";
    case 8: return "Slottoegang beheer je op de 7-inch boordcomputer of in de webapp";
    default: return "Mislukt";
    }
}

void slot_gebr_verwijderd(int g) {
    if (slot_profiel == g) {   // het profiel was deze gebruiker: terug naar STANDAARD
        slot_profiel = SLOT_PROF_GEEN;
        if (slot_modus == SLOT_M_PROFIEL) { slot_modus = SLOT_M_STANDAARD; logboek_log("slot: modus STANDAARD (profiel verwijderd)"); }
        _deel_ver++; _deel_nu = true; slot_opslaan();
    } else if (slot_profiel > g) { slot_profiel--; slot_opslaan(); }
}

#if SLOT_CODES
bool slot_gebr_zet(int g, uint8_t soort, uint8_t aan, uint32_t zones, uint32_t deuren, uint32_t van, uint32_t tot, uint16_t aantal) {
    GastPin* u = _g(g);
    if (!u) return false;
    if (soort >= SLOT_T_SOORTEN) soort = SLOT_T_ALTIJD;
    if (soort == SLOT_T_PERIODE && tot <= van) return false;
    u->sl_soort = soort; u->sl_aan = aan ? 1 : 0;
    u->sl_zones = zones & ((1ul << SLOT_ZONES_N) - 1); u->sl_deuren = deuren & ((1ul << SLOT_DEUR_MAX) - 1);
    u->sl_van = van; u->sl_tot = tot; u->sl_aantal = aantal;
    char oms[80]; slot_toegang_omschrijving(g, oms, sizeof(oms));
    logboek_log("slot: toegang %s: %s", u->naam[0] ? u->naam : "gebruiker", oms);
    if (g == slot_profiel) _deel_nu = true;   // profielzones kunnen veranderd zijn
    return gast_opslaan();
}
bool slot_gebr_bit(int g, bool zone, int nr, bool aan) {
    GastPin* u = _g(g);
    if (!u) return false;
    if (zone ? (nr < 0 || nr > SLOT_ZONE_MAX) : (nr < 1 || nr > SLOT_DEUR_MAX)) return false;
    uint32_t& m = zone ? u->sl_zones : u->sl_deuren;
    uint32_t bit = 1ul << (zone ? nr : nr - 1);
    m = aan ? (m | bit) : (m & ~bit);
    if (g == slot_profiel) _deel_nu = true;
    return gast_opslaan();
}
#else
bool slot_gebr_zet(int, uint8_t, uint8_t, uint32_t, uint32_t, uint32_t, uint32_t, uint16_t) { return false; }
bool slot_gebr_bit(int, bool, int, bool) { return false; }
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

void slot_toegang_omschrijving(int g, char* buf, size_t n) {
    GastPin* u = _g(g);
    if (!u) { if (n) buf[0] = 0; return; }
    char sl[56]; int p = 0; sl[0] = 0;
    for (int z = 0; z <= SLOT_ZONE_MAX && p < (int)sizeof(sl) - 6; z++) if ((u->sl_zones >> z) & 1) {
        char zl[SLOT_NAAM_LEN]; slot_zone_label(z, zl, sizeof(zl));
        p += snprintf(sl + p, sizeof(sl) - p, "%s%s", p ? ", " : "", zl);
    }
    for (int i = 0; i < SLOT_DEUR_MAX && p < (int)sizeof(sl) - 6; i++) if (((u->sl_deuren >> i) & 1) && slot_bestaat(i + 1)) {
        char dl[SLOT_NAAM_LEN + 8]; slot_label(i + 1, dl, sizeof(dl));
        p += snprintf(sl + p, sizeof(sl) - p, "%s%s", p ? ", " : "", dl);
    }
    if (!p) { snprintf(buf, n, "geen sloten"); return; }
    char a[16], b[16];
    const char* pauze = u->sl_aan ? "" : " (UIT)";
    switch (u->sl_soort) {
    case SLOT_T_PERIODE: slot_tijd_tekst(u->sl_van, a, sizeof(a)); slot_tijd_tekst(u->sl_tot, b, sizeof(b));
                         snprintf(buf, n, "%s t/m %s; %s%s", a, b, sl, pauze); break;
    case SLOT_T_AANTAL:  snprintf(buf, n, "nog %u keer; %s%s", u->sl_aantal, sl, pauze); break;
    case SLOT_T_DICHT:   snprintf(buf, n, "alleen afsluiten; %s%s", sl, pauze); break;
    default:             snprintf(buf, n, "altijd; %s%s", sl, pauze); break;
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
    int r = -1;
    if (_pin_vorm4(pin)) r = pin_niveau(pin) >= NIVEAU_EIGENAAR ? SLOT_PIN_EIG : gast_zoek(pin);
    pin_bewaking_registreer(id, r != -1);
    if (r != -1) return r;
    _rem_t[_rem_i] = millis() | 1; _rem_i = (_rem_i + 1) % SLOT_REM_N;
    logboek_log("slot: foute pincode geprobeerd");
    st = pin_bewaking_status(id, &s);
    if (st != PINSTAT_OK && wacht_s) *wacht_s = (st == PINSTAT_ZWART) ? 86400 : (s ? s : 60);
    if (wacht_s && !*wacht_s) *wacht_s = _rem_wacht();
    return -1;
}

int slot_gebr_mag(int g, int id, bool openen) {
    if (!slot_bestaat(id)) return SLOT_R_GEEN_SLOT;
    bool tok = _tijd_ok();
    return _g_mag(g, id - 1, openen, tok ? _nu() : 0, tok);
}
bool slot_gebr_heeft(int g, int id) { GastPin* u = _g(g); return u && slot_bestaat(id) && _g_heeft(*u, id - 1); }

int slot_toegang_actie(int g, int id, bool dicht, const char* via) {
    GastPin* u = _g(g);
    if (!u) return SLOT_R_UIT;
    bool tok = _tijd_ok(); uint32_t nu = tok ? _nu() : 0;
    uint32_t masker = 0, kand = _masker_van(id); int reden = SLOT_R_GEEN_SLOT;
    for (int i = 0; i < SLOT_DEUR_MAX; i++) {
        if (!((kand >> i) & 1)) continue;
        int r = _g_mag(g, i, !dicht, nu, tok);
        if (r == SLOT_R_OK) masker |= 1ul << i;
        else if (reden == SLOT_R_GEEN_SLOT) reden = r;
    }
    if (!masker) return reden;
    char bron[GAST_NAAM_LEN + 24];
    snprintf(bron, sizeof(bron), "%s (pincode, %s)", u->naam[0] ? u->naam : "gebruiker", via ? via : "webapp");
    int c = _zet_masker(masker, dicht, bron);
    _code_gebruikt(g, c && !dicht);
    return SLOT_R_OK;
}

#else
void slot_tijd_tekst(uint32_t, char* buf, size_t n) { if (n) buf[0] = 0; }
uint32_t slot_tijd_invoer(const char*) { return 0; }
void slot_toegang_omschrijving(int, char* buf, size_t n) { if (n) buf[0] = 0; }
int slot_pin_controle(const uint8_t*, const char*, uint32_t* wacht_s) { if (wacht_s) *wacht_s = 0; return -1; }
int slot_toegang_actie(int, int, bool, const char*) { return SLOT_R_UIT; }
int slot_gebr_mag(int, int, bool) { return SLOT_R_GEEN_SLOT; }
bool slot_gebr_heeft(int, int) { return false; }
#endif

// ─── JSON ────────────────────────────────────────────────────────────────────
static void _js_tekst(String& s, const char* t) {
    s += '"';
    for (; t && *t; t++) { char c = *t; if (c == '"' || c == '\\') s += '\\'; if ((uint8_t)c >= 0x20) s += c; }
    s += '"';
}

void slot_json(String& s, int g) {
#if SLOT_CODES
    GastPin* u = _g(g);
#else
    GastPin* u = nullptr; (void)g;
#endif
    s = F("{\"t\":\"sloten\",\"eig\":"); s += u ? 0 : 1;
    s += F(",\"alle\":"); s += slot_staat_alle();
    s += F(",\"s\":[");
    bool eerste = true;
    for (int i = 0; i < SLOT_DEUR_MAX; i++) {
        int id = slot_id_op(i);
        if (!id) break;
        const SlotDeur& d = slot_deur[id - 1];
        bool open_mag = true, dicht_mag = true;
        if (u) {
            if (!slot_gebr_heeft(g, id)) continue;
            open_mag  = slot_gebr_mag(g, id, true) == SLOT_R_OK;
            dicht_mag = slot_gebr_mag(g, id, false) == SLOT_R_OK;
        }
        if (!eerste) s += ','; eerste = false;
        char lbl[SLOT_NAAM_LEN + 8]; slot_label(id, lbl, sizeof(lbl));
        char zl[SLOT_NAAM_LEN]; slot_zone_label(d.zone, zl, sizeof(zl));
        s += F("{\"nr\":"); s += id;
        s += F(",\"naam\":"); _js_tekst(s, lbl);
        s += F(",\"eigen\":"); _js_tekst(s, d.naam);
        s += F(",\"z\":"); s += d.zone;
        s += F(",\"zn\":"); _js_tekst(s, zl);
        s += F(",\"d\":"); s += d.dicht ? 1 : 0;
        s += F(",\"v\":"); s += slot_voeler(id);
        s += F(",\"w\":"); s += slot_waarschuwing(id) ? 1 : 0;
        s += F(",\"om\":"); s += open_mag ? 1 : 0;
        s += F(",\"dm\":"); s += dicht_mag ? 1 : 0;
        s += '}';
    }
    s += ']';
    if (u) {
        char oms[80]; slot_toegang_omschrijving(g, oms, sizeof(oms));
        s += F(",\"wie\":"); _js_tekst(s, u->naam);
        s += F(",\"oms\":"); _js_tekst(s, oms);
    }
#if SLOT_CODES
    else {
        s += F(",\"modus\":"); s += slot_modus;
        char pn[SLOT_PERSOON_LEN + 4]; slot_profiel_naam(pn, sizeof(pn));
        s += F(",\"prof\":"); s += slot_profiel;
        s += F(",\"profn\":"); _js_tekst(s, pn);
        s += F(",\"zones\":1");
    }
#endif
    s += '}';
}

#if SLOT_CODES
void slot_toegang_json(String& s) {
    s = F("{\"t\":\"slot_toegang\",\"max\":"); s += GAST_MAX;
    s += F(",\"tijd\":"); s += _tijd_ok() ? (unsigned long)_nu() : 0UL;
    s += F(",\"items\":[");   // alle gebruikers (BKOS Offline-pincodes), met hun slottoegang
    for (int i = 0; i < gast_pin_cnt; i++) {
        const GastPin& u = gast_pin[i];
        char oms[80]; slot_toegang_omschrijving(i, oms, sizeof(oms));
        if (i) s += ',';
        s += F("{\"i\":"); s += i;
        s += F(",\"naam\":"); _js_tekst(s, u.naam);
        s += F(",\"soort\":"); s += u.sl_soort;
        s += F(",\"aan\":"); s += u.sl_aan;
        s += F(",\"zones\":"); s += (unsigned long)u.sl_zones;
        s += F(",\"deuren\":"); s += (unsigned long)u.sl_deuren;
        s += F(",\"van\":"); s += (unsigned long)u.sl_van;
        s += F(",\"tot\":"); s += (unsigned long)u.sl_tot;
        s += F(",\"aantal\":"); s += u.sl_aantal;
        s += F(",\"laatst\":"); s += (unsigned long)u.sl_laatst;
        s += F(",\"geldig\":"); s += gast_geldig(i) ? 1 : 0;
        s += F(",\"oms\":"); _js_tekst(s, oms);
        s += '}';
    }
    s += F("],\"zl\":[");   // zones: in gebruik of met een naam
    uint32_t gebruik = slot_zones_in_gebruik();
    bool eerste = true;
    for (int z = 0; z <= SLOT_ZONE_MAX; z++) {
        int nd = 0;
        for (int i = 0; i < SLOT_DEUR_MAX; i++) { int id = slot_id_op(i); if (!id) break; if (slot_deur[id - 1].zone == z) nd++; }
        if (!((gebruik >> z) & 1) && !(_zone_naam && _zone_naam[z][0])) continue;
        if (!eerste) s += ','; eerste = false;
        s += F("{\"z\":"); s += z;
        s += F(",\"naam\":"); _js_tekst(s, _zone_naam ? _zone_naam[z] : "");
        s += F(",\"n\":"); s += nd;
        s += '}';
    }
    s += F("],\"comps\":[");
    eerste = true;
    for (int c = 0; c < SLOT_COMP_MAX; c++) {
        if (!io_deel_comp_bekend(c) && slot_comp_zones_auto(c)) continue;
        if (!eerste) s += ','; eerste = false;
        char lbl[40]; io_deel_comp_label(c, lbl, sizeof(lbl));
        s += F("{\"c\":"); s += c;
        s += F(",\"naam\":"); _js_tekst(s, lbl);
        s += F(",\"zones\":"); s += (unsigned long)slot_comp_zones_eff(c);
        s += F(",\"hier\":"); s += (c == _eig()) ? 1 : 0;
        s += '}';
    }
    s += ']';
    if (online_aan && online_boot_id()[0]) {   // gastenpagina op de relay (route /slot)
        s += F(",\"link\":\"https://"); s += online_relay_host(); s += F("/slot?boot="); s += online_boot_id(); s += '"';
    }
    String sl; slot_json(sl, -1);   // deuren + modus voor het formulier
    int a = sl.indexOf(F("\"s\":["));
    if (a >= 0) { s += ','; s += sl.substring(a, sl.length() - 1); }
    s += '}';
}

#else
void slot_toegang_json(String& s) {   // alleen namen; geen slottoegang van gebruikers op dit toestel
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
    int g = slot_pin_controle(id, pin, &wacht);
    if (g == -1) {
        uit = F("{\"t\":\"slot_code_fout\",\"sec\":"); uit += wacht; uit += '}';
        return wacht ? 429 : 403;
    }
    if (nr < 0 || nr > SLOT_DEUR_MAX) nr = 0;
    if (actie == 'o' || actie == 'd') {
        if (g == SLOT_PIN_EIG) slot_zet(nr, actie == 'd', "eigenaar (online)");
        else {
            int rd = slot_toegang_actie(g, nr, actie == 'd', "online");
            if (rd) {
                uit = F("{\"t\":\"slot_fout\",\"m\":\""); uit += slot_reden_tekst(rd); uit += F("\"}");
                return 409;
            }
        }
    }
    slot_json(uit, g == SLOT_PIN_EIG ? -1 : g);
    return 200;
}

#else
int slot_online_opdracht(const char*, int, char, String& uit) { uit = F("{\"t\":\"slot_fout\",\"m\":\"Niet beschikbaar.\"}"); return 503; }
#endif

// ─── Synchronisatie (ESP-NOW, via io_deel.ino) ───────────────────────────────
// Stand  (master → slaves): [0]=0x11 [1]=comp [2]=req [3..4]=start-ID [5..6]=versie [7]=modus [8]=n
//                           [9..12]=profielzones [13..48]=zones per computer (9 x 4) [49..]=n x (id, comp, idx, zone<<1|dicht)
// Wens   (slave → master):  [0]=0x12 [1]=comp [2]=req [3]=deur (0=alle) [4]=bit0 dicht, bit1 eigenaar, bit2 zones [5]=wens-nr
//                           [6..21]=bron [22..28]=pincode ("" = zonder) [29..32]=zones (bit2; deur 0 = alleen deze zones)
// Antw   (master → slaves): [0]=0x13 [1]=voor comp [3]=wens-nr [4]=uitkomst [5]=reden [6..7]=wacht s [8]=overgeslagen
// Namen  (master → slaves): [0]=0x14 [3]=soort (0 deur, 1 zone) [4]=n, n x (nr, 15 tekens)
// Modus  (slave → master):  [0]=0x15 [1]=comp [2]=req [3]=modus [4]=wens-nr [5..11]=profielcode ("*" = eigenaar)
#if PLATFORM_ESP32
static uint16_t _ontv_boot = 0, _ontv_ver = 0;
static bool     _ontv_ooit = false;
static uint32_t _herhaal[2] = {0, 0};

static void _put32(uint8_t* b, uint32_t v) { b[0] = v; b[1] = v >> 8; b[2] = v >> 16; b[3] = v >> 24; }
static uint32_t _get32(const uint8_t* b) { return b[0] | (b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24); }

static int _stand_bouw(uint8_t* b) {
    memset(b, 0, SP_STAND_DEUR0);
    b[0] = SP_STAND; b[1] = io_eigen_comp;
    b[3] = _deel_boot & 0xFF; b[4] = _deel_boot >> 8;
    b[5] = _deel_ver & 0xFF;  b[6] = _deel_ver >> 8;
    b[7] = slot_modus;
    _put32(&b[9], slot_profiel_zones());
    for (int c = 0; c < SLOT_COMP_MAX; c++) _put32(&b[13 + 4 * c], slot_comp_zones[c]);
    int n = 0, p = SP_STAND_DEUR0;
    uint32_t a = _aanw_masker();
    for (int i = 0; i < SLOT_DEUR_MAX; i++) if ((a >> i) & 1) {
        const SlotDeur& d = slot_deur[i];
        b[p++] = i + 1; b[p++] = d.comp; b[p++] = d.idx; b[p++] = (uint8_t)((d.zone << 1) | (d.dicht ? 1 : 0)); n++;
    }
    b[8] = n;
    return p;
}

static void _antw_sturen(int comp, int nr, int uitk, int reden, uint32_t wacht, int overg) {
    uint8_t b[9]; memset(b, 0, sizeof(b));
    b[0] = SP_ANTW; b[1] = comp; b[3] = nr; b[4] = uitk; b[5] = reden;
    uint32_t w = wacht > 65535 ? 65535 : wacht; b[6] = w & 0xFF; b[7] = w >> 8; b[8] = overg;
    net_deel_naar_alle(NET_MSG_DEEL_SLOT, b, sizeof(b), -1);
}

void slot_deel_ontvang(int peer_idx, const uint8_t* d, int len) {
    (void)peer_idx;
    if (len < 5) return;
    if (d[0] == SP_WENS && net_modus == NET_MASTER && len >= 22) {
        int id = d[3];
        if (id > SLOT_DEUR_MAX) return;
        char wie[17] = "", pin[8] = "";
        memcpy(wie, &d[6], 16); wie[16] = 0;
        if (len >= 29) { memcpy(pin, &d[22], 7); pin[7] = 0; }
        char comp[32]; io_deel_comp_label(d[1], comp, sizeof(comp));
        char bron[40]; snprintf(bron, sizeof(bron), "%s", wie[0] ? wie : comp);
        bool dicht = d[4] & 1;
        int uitk = SLOT_U_OK, reden = 0, overg = 0; uint32_t wacht = 0;
        uint32_t m = id ? _masker_van(id) : ((d[4] & 4) && len >= 33 ? _zones_masker(_get32(&d[29])) : _aanw_masker());
        if (d[4] & 2) _zet_masker(m, dicht, bron);   // eigenaar (op de slave gecontroleerd) of dicht
        else uitk = _comp_actie(d[1], m, dicht, pin, bron, &overg, &reden, &wacht);
        _antw_sturen(d[1], d[5], uitk, reden, wacht, overg);
        _deel_nu = true;   // ook zonder wijziging de stand meteen terugsturen
        return;
    }
#if SLOT_CODES
    if (d[0] == SP_MODUS && net_modus == NET_MASTER && len >= 12) {
        char pp[8]; memcpy(pp, &d[5], 7); pp[7] = 0;
        int modus = d[3], prof = SLOT_PROF_GEEN, uitk = SLOT_U_OK; uint32_t w = 0;
        if (modus == SLOT_M_PROFIEL) {
            if (!strcmp(pp, "*")) prof = SLOT_PROF_EIGENAAR;
            else {
                uint8_t id[6]; _id_comp(d[1], id); prof = slot_pin_controle(id, pp, &w);
                if (prof == -1) uitk = w ? SLOT_U_WACHT : SLOT_U_CODE_FOUT;
                else if (prof == SLOT_PIN_EIG) prof = SLOT_PROF_EIGENAAR;
            }
        }
        if (uitk == SLOT_U_OK) {
            char comp[32]; io_deel_comp_label(d[1], comp, sizeof(comp));
            if (slot_modus_zet(modus, prof, comp)) uitk = SLOT_U_NIET;
        }
        _antw_sturen(d[1], d[4], uitk, 0, w, 0);
        return;
    }
#endif
    if (d[0] == SP_ZONES && net_modus == NET_MASTER && len >= 7) {
        // Een slave meldt zijn ingestelde zones; alleen overnemen als de master ze zelf niet kent (lege master).
        int c = d[1];
        if (c < SLOT_COMP_MAX && slot_comp_zones_auto(c)) {
            slot_comp_zones_zet(c, _get32(&d[3]));
            char comp[32]; io_deel_comp_label(c, comp, sizeof(comp));
            logboek_log("slot: zones van %s overgenomen van die computer", comp);
        }
        return;
    }
    if (net_modus == NET_MASTER) return;
    if (d[0] == SP_ANTW && len >= 9) {
        if (d[1] != io_eigen_comp || d[3] != _wens_nr) return;
        _antw.uitk = d[4]; _antw.reden = d[5]; _antw.wacht = d[6] | (d[7] << 8); _antw.overg = d[8];
        _antw.nr = d[3]; _antw.nieuw = true;
        if (_antw.uitk == SLOT_U_CODE_FOUT) { uint8_t pid[6]; _id_comp(_eig(), pid); pin_bewaking_registreer(pid, false); }
        // 0.2.261231.1: geen volledige hertekening meer: slot_ui_loop (pincodescherm) en het SLOTEN-scherm
        // halen het antwoord zelf op; de knoppen zelf volgen de stand (HAVEN-vak, statusbalk).
        return;
    }
    if (d[0] == SP_NAMEN && len >= 5 && slot_deur) {
        int n = d[4], soort = d[3];
        bool iets = false;
        for (int i = 0; i < n && 5 + i * 16 + 16 <= len; i++) {
            const uint8_t* it = &d[5 + i * 16];
            char nm[SLOT_NAAM_LEN]; memcpy(nm, it + 1, 15); nm[15] = 0;
            if (soort == 0 && it[0] >= 1 && it[0] <= SLOT_DEUR_MAX) {
                SlotDeur& e = slot_deur[it[0] - 1];
                if (strcmp(e.naam, nm)) { _naam_kopie(e.naam, nm); iets = true; }
            }
#if SLOT_ZONES
            else if (soort == 1 && _zone_naam && it[0] <= SLOT_ZONE_MAX && strcmp(_zone_naam[it[0]], nm)) { _naam_kopie(_zone_naam[it[0]], nm); iets = true; }
#endif
        }
        if (iets) { slot_opslaan(); scherm_bouwen = true; }
        return;
    }
    if (d[0] == SP_STAND && len >= SP_STAND_DEUR0 && slot_deur) {   // stand van de master
        uint16_t boot = d[3] | (d[4] << 8), ver = d[5] | (d[6] << 8);
        if (_ontv_ooit && boot == _ontv_boot && (int16_t)(ver - _ontv_ver) < 0) return;   // late herhaling
        _ontv_ooit = true; _ontv_boot = boot; _ontv_ver = ver;
        bool iets = false;
        if (slot_modus != d[7]) { slot_modus = d[7] < SLOT_M_N ? d[7] : SLOT_M_STANDAARD; iets = true; }
        uint32_t pz = _get32(&d[9]);
        if (pz != _prof_ontv) { _prof_ontv = pz; iets = true; }
        uint8_t ec = _eig();
        for (int c = 0; c < SLOT_COMP_MAX; c++) {
            uint32_t z = _get32(&d[13 + 4 * c]);
            // Kent de master mijn zones niet (nieuw/gewist) terwijl de eigenaar ze hier wel instelde: houden en melden.
            if (c == ec && (z & SLOT_CZ_AUTO) && !(slot_comp_zones[c] & SLOT_CZ_AUTO)) { _zones_melden = true; continue; }
            if (z != slot_comp_zones[c]) { slot_comp_zones[c] = z; iets = true; }
        }
        bool grace = _eig_m && (int32_t)(_eig_tot - (uint32_t)millis()) > 0;
        bool anders = false;   // tabel anders ingedeeld (deur verhuisd/nieuw/weg): dan pas alles hertekenen
        uint32_t aanw_nieuw = 0;   // 0.2.261231.1: eerst verzamelen, dan pas zetten (het scherm las tussendoor "geen deuren")
        int n = d[8];
        for (int i = 0; i < n && SP_STAND_DEUR0 + 4 * i + 4 <= len; i++) {
            const uint8_t* it = &d[SP_STAND_DEUR0 + 4 * i];
            if (it[0] < 1 || it[0] > SLOT_DEUR_MAX) continue;
            SlotDeur& e = slot_deur[it[0] - 1];
            if (e.comp != it[1] || e.idx != it[2]) {
                for (int j = 0; j < SLOT_DEUR_MAX; j++)   // zelfde deur onder een ander nummer (zelf aangemaakt toen de master weg was)
                    if (j != it[0] - 1 && slot_deur[j].comp == it[1] && slot_deur[j].idx == it[2]) slot_deur[j].comp = SLOT_LEEG;
                e.comp = it[1]; e.idx = it[2]; e.naam[0] = 0; iets = true; anders = true;
            }
            bool dicht = it[3] & 1; uint8_t z = it[3] >> 1;
            // Net zelf geschakelde eigen deur: een stand die de wens nog niet kende, zet hem niet terug.
            if (grace && ((_eig_m >> (it[0] - 1)) & 1) && e.comp == ec && dicht != _eig_d) dicht = _eig_d;
            if (e.zone != z) { e.zone = z > SLOT_ZONE_MAX ? 0 : z; iets = true; }
            if ((bool)e.dicht != dicht) { e.dicht = dicht; _w_sinds[it[0] - 1] = 0; _w_actief[it[0] - 1] = false; iets = true; }
            aanw_nieuw |= 1ul << (it[0] - 1);
            if (e.comp == ec && _lok_get(e.idx) != dicht) { _lok_zet(e.idx, dicht); iets = true; }
        }
        for (int i = 0; i < SLOT_DEUR_MAX; i++) {
            uint8_t a = (aanw_nieuw >> i) & 1;
            if (slot_deur[i].aanw != a) { slot_deur[i].aanw = a; anders = true; }
        }
        // 0.2.261231.1: alleen bij een andere indeling alles hertekenen. Open/dicht, zones en modus volgen de
        // knoppen zelf (HAVEN-vak, SLOTEN-scherm en statusbalk kijken elke ronde naar slot_status_som).
        if (iets || anders) { slot_opslaan(); _toepassen(); if (anders) scherm_bouwen = true; }
    }
}

static void _namen_sturen(int deel) {   // deel 0/1 = deuren 1-12/13-24, 2/3 = zones 0-11/12-16
    uint8_t b[5 + 12 * 16]; memset(b, 0, sizeof(b));
    b[0] = SP_NAMEN; b[1] = io_eigen_comp; b[3] = deel >= 2 ? 1 : 0;
    int n = 0, start = (deel & 1) * 12;
    for (int j = start; j < start + 12; j++) {
        const char* nm = nullptr;
        if (deel < 2) { if (j < SLOT_DEUR_MAX && slot_deur && slot_deur[j].comp != SLOT_LEEG) nm = slot_deur[j].naam; }
#if SLOT_ZONES
        else if (j <= SLOT_ZONE_MAX && _zone_naam) nm = _zone_naam[j];
#endif
        if (!nm) continue;
        uint8_t* it = &b[5 + n * 16];
        it[0] = deel < 2 ? j + 1 : j;
        strncpy((char*)it + 1, nm, 15);
        n++;
    }
    b[4] = n;
    if (n) net_deel_naar_alle(NET_MSG_DEEL_SLOT, b, 5 + n * 16, -1);
}

void slot_deel_loop(bool master, bool slave_ok) {
    if (!master) {
        _deel_nu = false; _naam_nu = false;
        static unsigned long gemeld = 0;
        uint8_t ec = _eig();
        if (slave_ok && _zones_melden && ec < SLOT_COMP_MAX && (!gemeld || millis() - gemeld > 10000UL)) {
            gemeld = millis() | 1; _zones_melden = false;
            uint8_t b[7] = { SP_ZONES, ec, 0, 0, 0, 0, 0 };
            _put32(&b[3], slot_comp_zones[ec]);
            net_deel_naar_master(NET_MSG_DEEL_SLOT, b, sizeof(b), true);
        }
        return;
    }
    static unsigned long laatst = 0;
    static int deel = 0;
    unsigned long nu = millis();
    bool stuur = _deel_nu || nu - laatst >= 3000UL;
    for (int i = 0; i < 2; i++) if (_herhaal[i] && (int32_t)(nu - _herhaal[i]) >= 0) { _herhaal[i] = 0; stuur = true; }
    if (!stuur) return;
    if (_deel_nu) { _herhaal[0] = nu + 150; _herhaal[1] = nu + 600; }
    bool periodiek = nu - laatst >= 3000UL;
    _deel_nu = false; laatst = nu;
    uint8_t b[SP_STAND_DEUR0 + 4 * SLOT_DEUR_MAX];
    int n = _stand_bouw(b);
    net_deel_naar_alle(NET_MSG_DEEL_SLOT, b, n, -1);
    if (_naam_nu) { _naam_nu = false; for (int i = 0; i < 4; i++) _namen_sturen(i); }
    else if (periodiek) { _namen_sturen(deel); deel = (deel + 1) % (SLOT_ZONES ? 4 : 2); }
}
#else
void slot_deel_ontvang(int, const uint8_t*, int) {}
void slot_deel_loop(bool, bool) {}
#endif
