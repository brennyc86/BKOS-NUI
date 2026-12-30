// kamerpaneel.cpp — kamerpaneel per scherm (0.2.261230.6). Zie kamerpaneel.h en docs/SLOT.md.
#include <Arduino.h>
#include "kamerpaneel.h"
#include "platform.h"
#include "platform_fs.h"
#include "hw_io.h"
#include "io.h"
#include "io_deel.h"
#include "bkos_net.h"
#include "slot.h"
#include "paneel.h"     // paneel_label()

// screen_main.h trekt de hele schermlaag mee; alleen deze twee zijn nodig
int  paneel_icoon(const char* naam);
bool paneel_naam_is_exterieur(const char* naam);

#define KP_BESTAND "/bkos_kamerpaneel.csv"
#define KP_PAK_KOP (4 + KP_LAMP_BYTES)

KamerPaneel kamer_eigen;
bool        kamer_modus = false;

static KamerPaneel* _kp_ander[IO_DEEL_MAX_COMP];   // kopieën van de andere computers (heap, bij eerste ontvangst)
static uint32_t     _kp_versie = 1;                // verandert bij elke eigen wijziging (opnieuw versturen)

// ─── Basis ──────────────────────────────────────────────────────────────────
bool kamer_lamp(const KamerPaneel* k, int nr) {
    if (!k || nr < 1 || nr > KP_LAMP_BYTES * 8) return false;
    return (k->lamp[(nr - 1) >> 3] >> ((nr - 1) & 7)) & 1;
}
void kamer_lamp_zet(KamerPaneel* k, int nr, bool aan) {
    if (!k || nr < 1 || nr > KP_LAMP_BYTES * 8) return;
    uint8_t b = 1 << ((nr - 1) & 7);
    if (aan) k->lamp[(nr - 1) >> 3] |= b; else k->lamp[(nr - 1) >> 3] &= ~b;
}
int kamer_app_aantal(const KamerPaneel* k) {
    int n = 0;
    if (k) for (int i = 0; i < KP_APP_MAX; i++) if (k->app[i][0]) n++;
    return n;
}
const char* kamer_app_naam(const KamerPaneel* k, int idx) {
    if (!k) return "";
    int n = 0;
    for (int i = 0; i < KP_APP_MAX; i++) if (k->app[i][0]) { if (n == idx) return k->app[i]; n++; }
    return "";
}
bool kamer_app_heeft(const KamerPaneel* k, const char* naam) {
    if (!k || !naam || !naam[0]) return false;
    for (int i = 0; i < KP_APP_MAX; i++) if (k->app[i][0] && strncmp(k->app[i], naam, IO_NAAM_LEN) == 0) return true;
    return false;
}
bool kamer_app_zet(KamerPaneel* k, const char* naam, bool aan) {
    if (!k || !naam || !naam[0]) return true;
    if (aan) {
        if (kamer_app_heeft(k, naam)) return true;
        for (int i = 0; i < KP_APP_MAX; i++) if (!k->app[i][0]) {
            strncpy(k->app[i], naam, IO_NAAM_LEN - 1); k->app[i][IO_NAAM_LEN - 1] = 0; return true;
        }
        return false;   // vol
    }
    for (int i = 0; i < KP_APP_MAX; i++) if (k->app[i][0] && strncmp(k->app[i], naam, IO_NAAM_LEN) == 0) {
        for (int j = i; j < KP_APP_MAX - 1; j++) memcpy(k->app[j], k->app[j + 1], IO_NAAM_LEN);
        memset(k->app[KP_APP_MAX - 1], 0, IO_NAAM_LEN);
        return true;
    }
    return true;
}

static int _eigen_nr() {   // computernummer van dit scherm (standalone/nog onbekend: 0)
    int c = slot_eigen_comp();
    return (c >= 0 && c < IO_DEEL_MAX_COMP) ? c : 0;
}
const KamerPaneel* kamer_van(int comp) {
    if (comp < 0 || comp == _eigen_nr() || comp == io_eigen_comp) return &kamer_eigen;
    if (comp >= IO_DEEL_MAX_COMP) return nullptr;
    return _kp_ander[comp];
}
uint32_t kamer_slot_zones(int comp) {
    // Zones die de eigenaar aan die computer gaf (slot_comp_zones_eff: zonder zone 0, niet ingesteld = geen).
    return slot_comp_zones_eff(comp < 0 ? slot_eigen_comp() : comp);
}

// ─── Opslaan ────────────────────────────────────────────────────────────────
void kamer_laden() {
    memset(&kamer_eigen, 0, sizeof(kamer_eigen));
    kamer_modus = false;
    if (!SPIFFS.exists(KP_BESTAND)) return;
    File f = SPIFFS.open(KP_BESTAND, "r");
    if (!f) return;
    while (f.available()) {
        String l = f.readStringUntil('\n'); l.trim();
        if (l.length() < 2 || l[1] != ',') continue;
        String w = l.substring(2);
        switch (l[0]) {
            case 'K': {   // K,<ingesteld>,<modus>,<ov>
                int a = w.indexOf(','), b = a >= 0 ? w.indexOf(',', a + 1) : -1;
                kamer_eigen.ingesteld = w.toInt() ? 1 : 0;
                if (a >= 0) kamer_modus = w.substring(a + 1).toInt() != 0;
                if (b >= 0) kamer_eigen.ov = w.substring(b + 1).toInt() ? 1 : 0;
                break;
            }
            case 'L': kamer_lamp_zet(&kamer_eigen, w.toInt(), true); break;
            case 'A': kamer_app_zet(&kamer_eigen, w.c_str(), true); break;
        }
    }
    f.close();
}
bool kamer_opslaan() {
    _kp_versie++;
    File f = SPIFFS.open(KP_BESTAND, "w");
    if (!f) return false;
    f.printf("K,%d,%d,%d\n", kamer_eigen.ingesteld, kamer_modus ? 1 : 0, kamer_eigen.ov);
    for (int nr = 1; nr <= KP_LAMP_BYTES * 8; nr++) if (kamer_lamp(&kamer_eigen, nr)) f.printf("L,%d\n", nr);
    for (int i = 0; i < KP_APP_MAX; i++) if (kamer_eigen.app[i][0]) f.printf("A,%s\n", kamer_eigen.app[i]);
    f.close();
    return true;
}
void kamer_modus_zet(bool kamer) {
    if (kamer_modus == kamer) return;
    kamer_modus = kamer;
    kamer_opslaan();
}

// ─── Kandidaten (instelscherm) ──────────────────────────────────────────────
static bool _kandidaat(int k) {
    if (k < 0 || k >= MAX_IO_KANALEN || io_richting[k] == IO_RICHTING_IN) return false;
    const char* n = io_namen[k];
    if (n[0] != '*' || n[1] != '*' || !n[2]) return false;   // alleen functienamen (**...)
    if (io_il_lamp_nr(n) > 0 || io_il_kanaal_lamp_nr(k) != 0) return false;   // lampen: apart
    if (strncmp(n, "**IL_", 5) == 0 || strncmp(n, "**L_", 4) == 0) return false;   // verlichting/navigatielichten
    if (slot_is_uitgang(k)) return false;   // sloten: via de zones
    for (int j = 0; j < k; j++) if (io_richting[j] != IO_RICHTING_IN && strncmp(io_namen[j], n, IO_NAAM_LEN) == 0) return false;   // dubbel
    return true;
}
int kamer_kandidaat_aantal() {
    int n = 0, t = io_totaal();
    for (int k = 0; k < t; k++) if (_kandidaat(k)) n++;
    return n;
}
const char* kamer_kandidaat_naam(int i) {
    int n = 0, t = io_totaal();
    for (int k = 0; k < t; k++) if (_kandidaat(k)) { if (n == i) return io_namen[k]; n++; }
    return "";
}

// ─── Netwerk ────────────────────────────────────────────────────────────────
static int _pak_bouw(const KamerPaneel* k, uint8_t comp, uint8_t* b) {
    int n = 0;
    b[0] = comp; b[1] = (k->ingesteld ? 1 : 0) | (k->ov ? 2 : 0); b[3] = 0;
    memcpy(&b[4], k->lamp, KP_LAMP_BYTES);
    for (int i = 0; i < KP_APP_MAX; i++) if (k->app[i][0]) { memcpy(&b[KP_PAK_KOP + n * IO_NAAM_LEN], k->app[i], IO_NAAM_LEN); n++; }
    b[2] = (uint8_t)n;
    return KP_PAK_KOP + n * IO_NAAM_LEN;
}
void kamer_deel_ontvang(int peer_idx, const uint8_t* d, int len) {
#if PLATFORM_ESP32
    if (len < KP_PAK_KOP) return;
    uint8_t c = d[0];
    int n = d[2];
    if (c >= IO_DEEL_MAX_COMP || c == io_eigen_comp || n > KP_APP_MAX || len < KP_PAK_KOP + n * IO_NAAM_LEN) return;
    if (net_modus == NET_MASTER && c != net_peer_comp(peer_idx)) return;   // alleen zijn eigen kamer
    if (!_kp_ander[c]) { _kp_ander[c] = (KamerPaneel*)calloc(1, sizeof(KamerPaneel)); if (!_kp_ander[c]) return; }
    KamerPaneel* k = _kp_ander[c];
    memset(k, 0, sizeof(*k));
    k->ingesteld = d[1] & 1; k->ov = (d[1] >> 1) & 1;
    memcpy(k->lamp, &d[4], KP_LAMP_BYTES);
    for (int i = 0; i < n; i++) { memcpy(k->app[i], &d[KP_PAK_KOP + i * IO_NAAM_LEN], IO_NAAM_LEN); k->app[i][IO_NAAM_LEN - 1] = 0; }
    if (net_modus == NET_MASTER) net_deel_naar_alle(NET_MSG_DEEL_KAMER, d, len, peer_idx);   // doorgeven
#else
    (void)peer_idx; (void)d; (void)len;
#endif
}
void kamer_deel_loop(bool master) {
#if PLATFORM_ESP32
    // Eigen kamer: bij een wijziging meteen, verder elke 20 s (een nieuwe computer krijgt hem zo vanzelf).
    // De master stuurt daarnaast de kamers die hij van de anderen kent opnieuw rond (elke 20 s één).
    static uint32_t vorig = 0; static unsigned long ms = 0; static int ander = 0;
    unsigned long nu = millis();
    if (_kp_versie == vorig && nu - ms < 20000UL) return;
    if (!master && io_eigen_comp == IO_DEEL_ONBEKEND) return;
    vorig = _kp_versie; ms = nu;
    uint8_t b[KP_PAK_KOP + KP_APP_MAX * IO_NAAM_LEN];
    int len = _pak_bouw(&kamer_eigen, master ? 0 : io_eigen_comp, b);
    if (master) net_deel_naar_alle(NET_MSG_DEEL_KAMER, b, len, -1);
    else        net_deel_naar_master(NET_MSG_DEEL_KAMER, b, len, false);
    if (master) {
        for (int s = 0; s < IO_DEEL_MAX_COMP; s++) {
            ander = (ander + 1) % IO_DEEL_MAX_COMP;
            if (ander && _kp_ander[ander]) {
                len = _pak_bouw(_kp_ander[ander], ander, b);
                net_deel_naar_alle(NET_MSG_DEEL_KAMER, b, len, -1);
                break;
            }
        }
    }
#else
    (void)master;
#endif
}
void kamer_deel_wis() {
    for (int c = 0; c < IO_DEEL_MAX_COMP; c++) { free(_kp_ander[c]); _kp_ander[c] = nullptr; }
}

// ─── Webapp ─────────────────────────────────────────────────────────────────
static void _js_naam(String& s, const char* t) {
    s += '"';
    for (const char* p = t; *p; p++) { if (*p == '"' || *p == '\\') s += '\\'; if ((uint8_t)*p >= 32) s += *p; }
    s += '"';
}
void kamer_json(String& s) {
    s = F("{\"t\":\"kamers\",\"eigen\":"); s += _eigen_nr();
    s += F(",\"k\":[");
    bool eerste = true;
    for (int c = 0; c < IO_DEEL_MAX_COMP; c++) {
        const KamerPaneel* k = (c == _eigen_nr()) ? &kamer_eigen : _kp_ander[c];
        if (!k) continue;
        if (!eerste) s += ','; eerste = false;
        char lbl[40]; io_deel_comp_label(c, lbl, sizeof(lbl));
        s += F("{\"c\":"); s += c;
        s += F(",\"naam\":"); _js_naam(s, lbl);
        s += F(",\"ing\":"); s += k->ingesteld;
        s += F(",\"ov\":"); s += k->ov;
        s += F(",\"z\":"); s += (unsigned long)kamer_slot_zones(c);
        s += F(",\"l\":[");
        bool e2 = true;
        for (int nr = 1; nr <= KP_LAMP_BYTES * 8; nr++) if (kamer_lamp(k, nr)) { if (!e2) s += ','; e2 = false; s += nr; }
        s += F("],\"a\":[");
        for (int i = 0; i < kamer_app_aantal(k); i++) {
            const char* naam = kamer_app_naam(k, i);
            char pl[IO_NAAM_LEN]; paneel_label(naam, pl, sizeof(pl));
            if (i) s += ',';
            s += F("{\"naam\":"); _js_naam(s, pl);
            s += F(",\"ic\":"); s += paneel_icoon(naam);
            s += F(",\"staat\":"); s += io_apparaat_staat3(naam);
            s += F(",\"licht\":"); s += paneel_naam_is_exterieur(naam) ? 1 : 0;
            s += F(",\"minNiveau\":"); s += io_min_niveau_voor_naam(naam);
            s += '}';
        }
        s += F("]}");
    }
    s += F("]}");
}
bool kamer_web_toggle(int comp, int i, int niveau) {
    const KamerPaneel* k = kamer_van(comp);
    if (!k || i < 0 || i >= kamer_app_aantal(k)) return true;
    const char* naam = kamer_app_naam(k, i);
    if (niveau < io_min_niveau_voor_naam(naam)) return false;
    net_io_apparaat_toggle(naam);
    return true;
}
