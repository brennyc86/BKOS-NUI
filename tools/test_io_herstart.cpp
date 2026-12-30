// Pc-test van de herstart zonder schakelen (io_herstart.h, 0.2.261230.7). Geen Arduino nodig:
//   g++ -std=c++14 -O1 -I BKOS_NUI tools/test_io_herstart.cpp -o /tmp/ihs_test && /tmp/ihs_test
// Bootst BKOSS 0.5 (refs/BKOSS/BKOSS.ino) na met een keten van schuifregisters: per positie een uitgangs-
// schuifregister + latch (595-achtig, PCK zet de schuifinhoud op de uitgang) en een ingangsregister (165-achtig,
// PCK laadt de ingangen, daarna schuift het naar de ATtiny), plus de ID-keten. Daarna dezelfde opstartvolgorde
// als io.ino: spiegelsessie (IO) -> ID-detectie (IOD) met het patroon erachter -> eerste gewone io_cyclus.
// Controle: bij elke parallelle klok verandert geen enkele uitgang (behalve, met opzet getest en gemeld,
// uitgangen zonder terugkoppeling als er geen bekende stand is), een ingang wordt nooit hoog gestuurd en een
// dicht slot blijft dicht.
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <deque>
#include <vector>
#include "io_herstart.h"

#define MAXP 512
struct Sim {
    int L = 0;                          // posities in de keten (8 per module)
    int sr[MAXP] = {0}, out[MAXP] = {0}, r165[MAXP] = {0}, rid[MAXP] = {0};
    int ids[64] = {0}; int mods = 0;
    bool fb[MAXP] = {0};                // uitgang met terugkoppeling (ingang = uitgang)
    bool ingang[MAXP] = {0}; int sensor[MAXP] = {0};
    int voorbij = 0;                    // ingangslijn achter het eind: 0, 1 of 2 = ruis
    bool id_dood = false;               // ID-lijn leest altijd 0
    int timeout = 10;
    int mode = 0;                       // 0 wacht, 1 IO, 2 IOD
    std::string cmd;
    std::deque<char> rx;
    // controle
    int latches = 0, wijz = 0, wijz_zonder_fb = 0; bool ingang_hoog = false;
    std::vector<int> beschermd;         // posities die NOOIT mogen veranderen
    std::string fouten;

    int voorbij_bit() { return voorbij == 2 ? (rand() & 1) : voorbij; }
    int inval(int p) { return ingang[p] ? sensor[p] : (fb[p] ? out[p] : 0); }
    void pck() {
        latches++;
        for (int p = 0; p < L; p++) {
            if (sr[p] != out[p]) {
                if (fb[p] || ingang[p]) wijz++; else wijz_zonder_fb++;
                for (int b : beschermd) if (b == p) { char t[80]; snprintf(t, sizeof t, " pos%d(%d->%d)@latch%d", p, out[p], sr[p], latches); fouten += t; }
            }
            out[p] = sr[p];
            if (ingang[p] && out[p]) ingang_hoog = true;
        }
        for (int p = 0; p < L; p++) r165[p] = inval(p);
        for (int p = 0; p < L; p++) rid[p] = id_dood ? 0 : ((ids[p / 8] >> (p % 8)) & 1);
    }
    void antwoord(const char* s) { while (*s) rx.push_back(*s++); }
    void teken(char c) {
        if (mode) {
            if (c == '0' || c == '1') {
                int lees = mode == 1 ? (L ? r165[0] : voorbij_bit()) : (L ? rid[0] : 1);
                rx.push_back(lees ? '1' : '0');
                for (int q = L - 1; q >= 1; q--) sr[q] = sr[q - 1];
                if (L) sr[0] = c == '1';
                for (int q = 0; q + 1 < L; q++) { r165[q] = r165[q + 1]; rid[q] = rid[q + 1]; }
                if (L) { r165[L - 1] = voorbij_bit(); rid[L - 1] = 1; }
            } else if (c == '\n' || c == '\r') {
                antwoord("\n\r\n"); pck(); mode = 0;
            }
            return;
        }
        if (c != '\n') { cmd += c; return; }
        std::string k = cmd; cmd.clear();
        while (!k.empty() && (k.back() == ' ' || k.back() == '\r')) k.pop_back();
        if (k == "IO") { mode = 1; pck(); }
        else if (k == "IOD") { mode = 2; pck(); }
        else if (k == "?") antwoord("BKOS Serial 3217 V 0.5\r\n");
        else if (k == "AT TIMEOUT ?") antwoord(std::to_string(timeout).c_str());
        else if (k.rfind("AT TIMEOUT =", 0) == 0) { timeout = atoi(k.c_str() + 12); antwoord("AT TIMEOUT => "); antwoord(std::to_string(timeout).c_str()); }
    }
    void stuur(const char* s) { while (*s) teken(*s++); }
};

static Sim* g;
static void bus_stuur(void*, const char* t, int n) { for (int i = 0; i < n; i++) g->teken(t[i]); }
static int bus_lees(void*, int) { if (g->rx.empty()) return -1; char c = g->rx.front(); g->rx.pop_front(); return c; }
static IhsBus BUS = {nullptr, bus_stuur, bus_lees};

// ESP-kant, zoals io.ino
struct Esp {
    int richting[IHS_MAX_K] = {0};      // 1 = ingang
    int slot[IHS_MAX_K];                // -1 geen slot, anders bewaarde stand (1 = dicht)
    int bekend[IHS_MAX_K];              // -1 onbekend, anders bekende stand (RTC/partner)
    int drive[IHS_MAX_K] = {0};
    int max_kanalen = 0;                // io_kanalen_max
    int keten = 0;                      // ketenlengte van de vorige ID-detectie (NVS)
    int hoogst_ingesteld = -1;
    Esp() { for (int i = 0; i < IHS_MAX_K; i++) { slot[i] = -1; bekend[i] = -1; } }
};
static Esp* e;
static int bit_cb(void*, int p, int in) {
    if (e->richting[p]) return 0;
    if (e->slot[p] >= 0) return e->drive[p] = e->slot[p];
    if (e->bekend[p] >= 0) return e->drive[p] = e->bekend[p];
    return e->drive[p] = in;
}
static int patroon_cb(void*, int p) { return p < IHS_MAX_K ? e->drive[p] : 0; }

struct Uitkomst { int k, stappen, mods, n; bool verlengd; };
static Uitkomst opstarten() {
    Uitkomst u = {};
    for (int p = 0; p < IHS_MAX_K; p++) e->drive[p] = e->slot[p] >= 0 ? e->slot[p] : 0;   // opstartstand
    // 1. spiegelsessie
    int k0 = 40; if (e->hoogst_ingesteld + 1 > k0) k0 = e->hoogst_ingesteld + 1;
    k0 = ihs_rond8(k0); if (k0 > IHS_MAX_K) k0 = IHS_MAX_K;
    int cap = e->max_kanalen > 0 ? (ihs_rond8(e->max_kanalen) > k0 ? ihs_rond8(e->max_kanalen) : k0)
            : e->keten > 0       ? (ihs_rond8(e->keten) > k0 ? ihs_rond8(e->keten) : k0)
            :                      IHS_MAX_K;
    g->stuur("IO\n"); g->rx.clear();
    static IhsResultaat r;
    ihs_spiegel(BUS, k0, cap, bit_cb, nullptr, &r);
    g->stuur("\n"); g->rx.clear();
    u.k = r.k; u.stappen = r.stappen; u.verlengd = r.verlengd;
    for (int p = r.k; p < 2 * r.k && p < IHS_MAX_K; p++)
        if (!e->richting[p] && e->slot[p] < 0 && e->bekend[p] < 0) e->drive[p] = 0;
    // 2. ID-detectie met het patroon erachter
    g->stuur("IOD\n"); g->rx.clear();
    uint8_t ids[30];
    int m = ihs_ids_lezen(BUS, ids, 30);
    int n = m * 8;
    if (e->max_kanalen > 0 && n > e->max_kanalen) n = e->max_kanalen;
    int n_eigen = n;
    if (r.k > n) n = r.k;
    if (n > 0) ihs_patroon_schuiven(BUS, n, patroon_cb, nullptr);
    g->stuur("\n"); g->rx.clear();
    u.mods = m; u.n = n_eigen;
    // 3. eerste gewone io_cyclus over de eigen kanalen
    if (n_eigen > 0) {
        g->stuur("IO\n");
        for (int i = 0; i < n_eigen; i++) g->teken(e->drive[n_eigen - 1 - i] ? '1' : '0');
        g->stuur("\n"); g->rx.clear();
    }
    return u;
}

static int ok = 0, fout = 0;
static void check(bool c, const char* wat) { if (c) ok++; else { fout++; printf("FOUT: %s\n", wat); } }

struct Opzet {
    int mods = 3; int voorbij = 0; bool id_dood = false; int max_kanalen = 0;
    bool met_zonder_fb = false;    // ook uitgangen zonder terugkoppeling (die mogen dan uitgaan, tenzij bekend)
    bool bekend = false;           // stand bekend (RTC/partner)
    bool achter_alles_uit = false; // modules voorbij 5 alles uit
    bool keten_bekend = false;     // vorige start vond de modules al (NVS)
    int seed = 1;
};

static void scenario(const Opzet& o, const char* titel, bool toon = true) {
    srand(o.seed);
    Sim s; Esp esp; g = &s; e = &esp;
    s.L = o.mods * 8; s.mods = o.mods; s.voorbij = o.voorbij; s.id_dood = o.id_dood; esp.max_kanalen = o.max_kanalen; esp.keten = o.keten_bekend ? o.mods * 8 : 0;
    for (int m = 0; m < o.mods; m++) s.ids[m] = 130;
    int dicht_slot = -1;
    for (int p = 0; p < s.L; p++) {
        int soort = rand() % 10;
        if (soort == 0) { s.ingang[p] = true; esp.richting[p] = 1; s.sensor[p] = rand() & 1; esp.hoogst_ingesteld = p; }
        else if (soort == 1 && o.met_zonder_fb) { s.fb[p] = false; s.out[p] = rand() & 1; }
        else { s.fb[p] = true; s.out[p] = rand() & 1; }
        if (o.achter_alles_uit && p >= 40) { s.out[p] = 0; s.sensor[p] = 0; }
    }
    // een slot-uitgang (dicht) zonder voeler, ergens in module B
    dicht_slot = 8 + rand() % 8;
    s.ingang[dicht_slot] = false; esp.richting[dicht_slot] = 0; s.fb[dicht_slot] = false; s.out[dicht_slot] = 1;
    esp.slot[dicht_slot] = 1; if (dicht_slot > esp.hoogst_ingesteld) esp.hoogst_ingesteld = dicht_slot;
    for (int p = 0; p < s.L; p++) s.sr[p] = s.out[p];   // na een afgeronde sessie: schuifinhoud = uitgangen
    for (int p = 0; p < s.L; p++) s.r165[p] = s.inval(p);
    if (o.bekend) { for (int p = 0; p < s.L; p++) if (!esp.richting[p]) esp.bekend[p] = s.out[p]; esp.hoogst_ingesteld = s.L - 1; }   // k0 >= bekend_n, zoals io.ino
    int voor[MAXP]; for (int p = 0; p < s.L; p++) voor[p] = s.out[p];
    for (int p = 0; p < s.L; p++) if (s.fb[p] || p == dicht_slot || o.bekend) s.beschermd.push_back(p);

    Uitkomst u = opstarten();

    char t[256];
    snprintf(t, sizeof t, "%s: geen uitgang met terugkoppeling/slot verandert%s", titel, s.fouten.c_str());
    check(s.fouten.empty(), t);
    snprintf(t, sizeof t, "%s: ingang nooit hoog gestuurd", titel); check(!s.ingang_hoog, t);
    snprintf(t, sizeof t, "%s: dicht slot blijft dicht", titel); check(s.out[dicht_slot] == 1, t);
    int zonder_fb_aan_uit = 0;
    for (int p = 0; p < s.L; p++) if (!s.fb[p] && !s.ingang[p] && p != dicht_slot && voor[p] && !s.out[p]) zonder_fb_aan_uit++;
    if (o.bekend) { snprintf(t, sizeof t, "%s: met bekende stand verandert ook zonder terugkoppeling niets", titel); check(zonder_fb_aan_uit == 0 && s.wijz_zonder_fb == 0, t); }
    int verwacht_mods = o.id_dood ? 0 : o.mods;
    snprintf(t, sizeof t, "%s: %d modules gevonden", titel, verwacht_mods); check(u.mods == verwacht_mods, t);
    snprintf(t, sizeof t, "%s: keten volledig gedekt (k=%d >= %d of voorbij het eind)", titel, u.k, s.L);
    check(u.k >= s.L || o.achter_alles_uit || (o.max_kanalen && u.k >= o.max_kanalen), t);
    if (toon) printf("  %-44s k=%3d bits=%3d (~%4d ms) latches=%d%s%s\n", titel, u.k, u.stappen, u.stappen * 7, s.latches,
           u.verlengd ? " verlengd" : "", zonder_fb_aan_uit ? " (uitgang zonder terugkoppeling ging uit: verwacht zonder bekende stand)" : "");
}

int main() {
    // markering
    check(ihs_marker_uitkomst("10") == 0, "marker 10 = vers");
    check(ihs_marker_uitkomst("11") == 1, "marker 11 = stroom gehouden");
    check(ihs_marker_uitkomst("") == -1, "geen antwoord = onbekend");
    check(ihs_marker_uitkomst("AT TIMEOUT => 11") == 1, "echo telt ook");

    const char* vb[3] = {"achter eind 0", "achter eind 1", "achter eind ruis"};
    for (int mods : {3, 5, 7}) for (int v = 0; v < 3; v++) for (int dood = 0; dood < 2; dood++) for (int seed = 1; seed <= 25; seed++) {
        for (int kb = 0; kb < 2; kb++) {
            Opzet o; o.mods = mods; o.voorbij = v; o.id_dood = dood; o.seed = seed; o.keten_bekend = kb;
            char t[96]; snprintf(t, sizeof t, "%d mod, %s, ID %s%s, #%d", mods, vb[v], dood ? "dood" : "ok", kb ? ", keten bekend" : "", seed);
            scenario(o, t, seed == 1);
        }
    }
    printf("-- met io_kanalen_max\n");
    { Opzet o; o.mods = 3; o.voorbij = 1; o.max_kanalen = 24; scenario(o, "3 modules, max 24, achter eind 1"); }
    { Opzet o; o.mods = 3; o.voorbij = 2; o.max_kanalen = 24; o.id_dood = true; scenario(o, "3 modules, max 24, ruis, ID dood"); }
    printf("-- 7 modules, modules 6-7 alles uit (geen verlenging nodig)\n");
    { Opzet o; o.mods = 7; o.voorbij = 0; o.achter_alles_uit = true; scenario(o, "7 modules, 6-7 uit"); }
    printf("-- uitgangen zonder terugkoppeling\n");
    { Opzet o; o.mods = 5; o.met_zonder_fb = true; o.seed = 3; scenario(o, "5 modules, deels zonder terugkoppeling"); }
    { Opzet o; o.mods = 5; o.met_zonder_fb = true; o.bekend = true; o.seed = 3; scenario(o, "idem, stand bekend (RTC/partner)"); }
    { Opzet o; o.mods = 7; o.met_zonder_fb = true; o.bekend = true; o.id_dood = true; o.voorbij = 2; scenario(o, "7 modules, bekend, ID dood, ruis"); }
    printf("%d goed, %d fout\n", ok, fout);
    return fout ? 1 : 0;
}
