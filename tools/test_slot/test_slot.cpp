// Headless test van slot.cpp (master en slave), met nagebootste Arduino/IO/netwerk.
#include "Arduino.h"
#include "platform_fs.h"
#include "hw_io.h"
#include "io.h"
#include "io_deel.h"
#include "bkos_net.h"
#include "pin_bewaking.h"
#include "slot.h"
#include "gast.h"
#include <stdarg.h>
#include <vector>
#include <initializer_list>
std::map<std::string, std::string> fs_data; FSmock SPIFFS;
char io_namen[MAX_IO_KANALEN][IO_NAAM_LEN]; uint8_t io_richting[MAX_IO_KANALEN], io_output[MAX_IO_KANALEN], io_input[MAX_IO_KANALEN];
bool io_gewijzigd[MAX_IO_KANALEN]; bool io_direct_aanvraag; bool scherm_bouwen; uint8_t io_eigen_comp = 0;
uint8_t net_modus = NET_MASTER; bool net_gepaard = true; char net_eigen_naam[20] = "Salon"; uint32_t stil = 0;
bool online_aan = false; const char* online_boot_id() { return ""; } const char* online_relay_host() { return ""; }
static unsigned long klok = 100000; unsigned long millis() { return klok; } unsigned long micros() { return klok * 1000; }
long random(long m) { return rand() % m; } uint32_t esp_random() { return rand(); }
bool ntp_synced() { return true; }
int LOK = 10, EXT = 2;
int io_zichtbaar() { return LOK; } int io_totaal() { return LOK + EXT; }
bool io_is_lokaal(int k) { return k >= 0 && k < LOK; }
int ext_comp = 1;
int io_comp_van(int k) { return k < LOK ? io_eigen_comp : ext_comp; }
int io_deel_idx_van(int k) { return k < LOK ? k : k - LOK; }
bool io_deel_comp_bekend(int c) { return c == 0 || c == 1; }
void io_deel_comp_label(int c, char* b, size_t n) { snprintf(b, n, c ? "Vooronder" : "Salon"); }
bool io_kanaal_input_effectief(int k) { return io_input[k]; }
std::vector<std::string> log_r; void logboek_log(const char* f, ...) { char t[256]; va_list a; va_start(a, f); vsnprintf(t, sizeof t, f, a); va_end(a); log_r.push_back(t); }
uint32_t net_master_stil_ms() { return stil; }
std::vector<std::vector<uint8_t>> naar_master, naar_alle;
void net_deel_naar_master(uint8_t, const uint8_t* d, int n, bool) { naar_master.emplace_back(d, d + n); }
void net_deel_naar_alle(uint8_t, const uint8_t* d, int n, int) { naar_alle.emplace_back(d, d + n); }
PinBewStatus pin_bewaking_status(const uint8_t*, uint32_t*) { return PINSTAT_OK; }
void pin_bewaking_registreer(const uint8_t*, bool) {}
int pin_niveau_bewaakt(const uint8_t*, const char* p, PinBewStatus* st, uint32_t* s) { if (st) *st = PINSTAT_OK; if (s) *s = 0; return !strcmp(p, "1234") ? 4 : 0; }
void pin_bewaking_id_ble(uint8_t id[6]) { memset(id, 9, 6); }
// Gebruikers (gast.h): de 4-cijferige pincodes van BKOS Offline, met hun slottoegang
static GastPin gbuf[GAST_MAX]; GastPin* gast_pin = gbuf; int gast_pin_cnt = 0; int g_opgeslagen = 0;
bool gast_opslaan() { g_opgeslagen++; return true; }
int pin_niveau(const char* c) { if (!c) return 0; if (!strcmp(c, "1234")) return 4; for (int i = 0; i < gast_pin_cnt; i++) if (!strcmp(gast_pin[i].code, c)) return 1; return 0; }
int gast_zoek(const char* c) { for (int i = 0; i < gast_pin_cnt; i++) if (c && !strcmp(gast_pin[i].code, c)) return i; return -1; }
bool gast_geldig(int i) { return i >= 0 && i < gast_pin_cnt; }
static int gebr(const char* naam, const char* code, uint32_t zones, uint32_t deuren = 0, uint8_t soort = SLOT_T_ALTIJD, uint16_t aantal = 0) {
    GastPin& g = gast_pin[gast_pin_cnt]; memset(&g, 0, sizeof g);
    snprintf(g.code, sizeof g.code, "%s", code); snprintf(g.naam, sizeof g.naam, "%s", naam); g.niveau = 1;
    g.sl_zones = zones; g.sl_deuren = deuren; g.sl_soort = soort; g.sl_aantal = aantal; g.sl_aan = 1;
    return gast_pin_cnt++;
}
static bool gebr_weg(int i) { for (int j = i; j < gast_pin_cnt - 1; j++) gast_pin[j] = gast_pin[j + 1]; gast_pin_cnt--; slot_gebr_verwijderd(i); return true; }

static int goed = 0, fout = 0;
#define CHECK(c) do { if (c) goed++; else { fout++; printf("FOUT r%d: %s\n", __LINE__, #c); } } while (0)
static void kan(int k, const char* n, bool in) { snprintf(io_namen[k], IO_NAAM_LEN, "%s", n); io_richting[k] = in ? IO_RICHTING_IN : IO_RICHTING_UIT; }
static void tik(int ms = 1100) { klok += ms; slot_loop(); }
static int deur(int comp, int idx) { for (int i = 0; i < SLOT_DEUR_MAX; i++) { int id = slot_id_op(i); if (!id) break; if (slot_deur[id-1].comp == comp && slot_deur[id-1].idx == idx) return id; } return 0; }
static void opzet() {
    memset(io_namen, 0, sizeof io_namen); memset(io_richting, 0, sizeof io_richting); memset(io_output, 0, sizeof io_output); memset(io_input, 0, sizeof io_input);
    kan(0, "**SLOT", false); kan(1, "**SLOT_1", false); kan(2, "**SLOT_2", false); kan(3, "**SLOT_2", false);
    kan(4, "**SLOT_2_v", true); kan(5, "**SLOT_2_v", true); kan(6, "**L_hek", false);
    kan(10, "**SLOT_1", false); kan(11, "**SLOT", true);   // computer 1: deur zone 1 + (ingang) geen deur
}
static int overg, reden; static uint32_t wacht;
static int zet(int id, bool d, const char* pin = "") { overg = reden = 0; wacht = 0; return slot_scherm_zet(id, d, pin, "scherm Salon", &overg, &reden, &wacht); }

// ─── Zones op een slave, ook zonder (werkende) master — en het kleine bord (WROOM/CYD) ───────────────
// Doel (Brendan, 30-12-2026): een scherm in een kamer opent de zones van zijn eigen computer altijd zonder code,
// ook bij een lege master of zonder ESP-NOW. Zo kan niemand zichzelf opsluiten.
struct D4 { uint8_t id, comp, idx, zone, dicht; };
static void stand(int modus, const uint32_t* cz, std::initializer_list<D4> ds, uint16_t ver) {
    std::vector<uint8_t> p(49, 0);
    p[0] = 0x11; p[3] = 7; p[5] = ver & 0xFF; p[6] = ver >> 8; p[7] = modus; p[8] = ds.size();
    for (int c = 0; c < 9; c++) for (int b = 0; b < 4; b++) p[13 + 4 * c + b] = (cz[c] >> (8 * b)) & 0xFF;
    for (auto& d : ds) { p.push_back(d.id); p.push_back(d.comp); p.push_back(d.idx); p.push_back((d.zone << 1) | d.dicht); }
    slot_deel_ontvang(0, p.data(), p.size());
}
static int zones_test() {
    const bool klein = !SLOT_CODES;   // WROOM/CYD: geen codes op het toestel zelf
    memset(io_namen, 0, sizeof io_namen); memset(io_richting, 0, sizeof io_richting); memset(io_output, 0, sizeof io_output);
    kan(0, "**SLOT_1", false);   // kamerdeur (eigen IO van dit kamerscherm)
    kan(1, "**SLOT_2", false);   // bakskist (eigen IO, maar niet van deze kamer)
    kan(10, "**SLOT", false); kan(11, "**SLOT_3", false);   // op de master: kajuitdeur (zone 0), zone 3
    fs_data.clear(); LOK = 10; EXT = 2;

    // A. Nieuw kamerscherm, nooit gekoppeld (geen master). Toegang hangt nooit af van de fysieke aansluiting:
    //    niet ingesteld = geen eigen zones. 7-inch: STANDAARD → code/eigenaar nodig; klein bord zonder ooit een
    //    master gezien te hebben: ALLE TOEGANG (zijn standaardmodus).
    net_modus = NET_SLAVE; net_gepaard = false; io_eigen_comp = 1; ext_comp = 0; stil = 0xFFFFFFFF;
    slot_laden(); tik();
    CHECK(!slot_volgt_master() && slot_aantal() == 2);
    int kamer = deur(1, 0), kist = deur(1, 1);
    CHECK(kamer && kist && slot_comp_zones_auto(1) && slot_comp_zones_eff(1) == 0);
    CHECK(zet(kamer, true) == SLOT_U_OK && slot_drijf(0) == 1);   // afsluiten mag altijd
    CHECK(zet(kamer, false) == (klein ? SLOT_U_OK : SLOT_U_PIN));
    CHECK(zet(kamer, false, "1234") == SLOT_U_OK && slot_drijf(0) == 0);   // pincode eigenaar, lokaal

    // B. Gekoppeld aan een master die computer 1 zone 1 gaf (bakskist niet)
    net_gepaard = true; stil = 100;
    uint32_t cz[9] = { SLOT_CZ_AUTO, 1ul << 1, 0, 0, 0, 0, 0, 0, 0 };
    stand(SLOT_M_STANDAARD, cz, { {1, 0, 0, 0, 0}, {2, 1, 0, 1, 1}, {3, 1, 1, 2, 1}, {4, 0, 1, 3, 1} }, 1);
    CHECK(slot_volgt_master() && slot_aantal() == 4 && slot_drijf(0) == 1 && slot_drijf(1) == 1);
    CHECK(slot_comp_zones[1] == (1ul << 1) && !slot_comp_zones_auto(1));
    CHECK(slot_scherm_mag_open(2) && !slot_scherm_mag_open(3) && !slot_scherm_mag_open(4) && slot_scherm_mag_open(1));
    // Eigen kamerdeur: meteen zelf open (niet wachten op de master), de wens gaat er wel achteraan
    naar_master.clear();
    CHECK(zet(2, false) == SLOT_U_OK && slot_drijf(0) == 0 && naar_master.size() == 1 && naar_master[0][0] == 0x12);
    stand(SLOT_M_STANDAARD, cz, { {1, 0, 0, 0, 0}, {2, 1, 0, 1, 1}, {3, 1, 1, 2, 1}, {4, 0, 1, 3, 1} }, 2);
    CHECK(!slot_is_dicht(2) && slot_drijf(0) == 0);   // oude stand (wens nog niet verwerkt) zet hem niet terug
    klok += 4000;
    stand(SLOT_M_STANDAARD, cz, { {1, 0, 0, 0, 0}, {2, 1, 0, 1, 1}, {3, 1, 1, 2, 1}, {4, 0, 1, 3, 1} }, 3);
    CHECK(slot_is_dicht(2) && slot_drijf(0) == 1);    // daarna geldt de master weer (hij sloot hem bewust)
    CHECK(zet(2, false) == SLOT_U_OK && slot_drijf(0) == 0);
    CHECK(zet(3, false) == SLOT_U_PIN && slot_drijf(1) == 1);   // bakskist: niet van deze kamer
    // Afsluiten van een eigen deur: ook meteen zelf
    CHECK(zet(2, true) == SLOT_U_OK && slot_drijf(0) == 1);
    CHECK(zet(2, false) == SLOT_U_OK && slot_drijf(0) == 0);
    // Kamerpaneel (.6): slotknop van de kamer = deuren in de zones van deze computer (zone 1), niet zone 0/3
    CHECK(slot_staat_zones(1ul << 1) == 1 && slot_staat_zones(SLOT_ZONES_ALLE) == slot_staat_alle());
    { int o = 0;
      CHECK(slot_zones_zet(1ul << 1, -1, "kamer", &o) == SLOT_U_OK && slot_drijf(0) == 1 && slot_is_dicht(2) && slot_staat_zones(1ul << 1) == 3);
      CHECK(slot_zones_zet(1ul << 1, -1, "kamer", &o) == SLOT_U_OK && o == 0 && slot_drijf(0) == 0);
      CHECK(slot_zones_zet(1ul << 3, 0, "kamer", &o) == SLOT_U_PIN && o == 1);   // zone 3 hoort niet bij deze kamer
      CHECK(slot_staat_zones(1ul << 5) == 0 && slot_zones_zet(1ul << 5, 1, "kamer", &o) == SLOT_U_NIET); }
    // Slotknop (.9) op de slave: de code gaat met de zones van de knop naar de master
    { int o = 0, rd = 0; uint32_t wt = 0; naar_master.clear();
      CHECK(slot_knop_direct(1ul << 1, 0) && !slot_knop_direct((1ul << 1) | (1ul << 3), 0) && !slot_knop_direct(SLOT_ZONES_ALLE, 4));
      CHECK(slot_knop_zet((1ul << 2) | (1ul << 3), 0, false, "5839", "knop", &o, &rd, &wt) == SLOT_U_BEZIG);
      CHECK(naar_master.size() == 1 && naar_master[0].size() == 33 && (naar_master[0][4] & 4) && naar_master[0][3] == 0 &&
            naar_master[0][29] == ((1 << 2) | (1 << 3)) && naar_master[0][30] == 0); }
    // Code op het kleine scherm: gaat naar de master
    CHECK(zet(3, false, "5839") == SLOT_U_BEZIG && !strcmp((char*)&naar_master.back()[22], "5839"));
    CHECK(zet(3, false, "1234") == SLOT_U_OK && (naar_master.back()[4] & 2));   // pincode eigenaar, hier gecontroleerd
    // Modus wisselen vanaf dit scherm: pincode eigenaar, dan vraagt hij het de master
    CHECK(slot_modus_scherm(SLOT_M_ALLES, "9999", "") == SLOT_U_CODE_FOUT);
    CHECK(slot_modus_scherm(SLOT_M_ALLES, "1234", "") == SLOT_U_BEZIG && naar_master.back()[0] == 0x15 && naar_master.back()[3] == SLOT_M_ALLES);

    // C. Lege master (gewist/nieuw): kent mijn zones niet → ik houd ze en meld ze
    uint32_t leeg[9]; for (auto& v : leeg) v = SLOT_CZ_AUTO;
    stand(SLOT_M_STANDAARD, leeg, { {1, 0, 0, 0, 0}, {2, 1, 0, 1, 0}, {3, 1, 1, 2, 1}, {4, 0, 1, 3, 1} }, 4);
    CHECK(slot_comp_zones[1] == (1ul << 1) && slot_scherm_mag_open(2) && !slot_scherm_mag_open(3));
    naar_master.clear(); slot_deel_loop(false, true);
    CHECK(naar_master.size() == 1 && naar_master[0][0] == 0x16 && naar_master[0][1] == 1 && naar_master[0][3] == 2);
    CHECK(zet(2, true) == SLOT_U_OK && zet(2, false) == SLOT_U_OK && slot_drijf(0) == 0);

    // D. Geen ESP-NOW meer (master > 30 s stil): beslist zelf over zijn eigen deuren met de laatst bekende zones
    zet(2, true); zet(3, true);
    stil = 40000; tik();
    CHECK(!slot_volgt_master() && slot_aantal() == 2);
    kamer = deur(1, 0); kist = deur(1, 1);   // nummers komen nu van de master
    CHECK(kamer == 2 && kist == 3);
    CHECK(zet(kamer, false) == SLOT_U_OK && slot_drijf(0) == 0);       // kamer: altijd naar buiten
    CHECK(zet(kist, false) == SLOT_U_PIN && slot_drijf(1) == 1);
    CHECK(zet(kist, false, "5839") == SLOT_U_CODE_FOUT);   // gebruikers kent alleen de master
    CHECK(zet(kist, false, "1234") == SLOT_U_OK && slot_drijf(1) == 0);   // pincode eigenaar wel
    zet(0, true); overg = 0;
    CHECK(slot_alle_wissel("hangslot", &overg) == SLOT_U_OK && overg == 1 && slot_drijf(0) == 0 && slot_drijf(1) == 1);
    CHECK(slot_modus_scherm(SLOT_M_ALLES, "1234", "") == (klein ? SLOT_U_NIET : SLOT_U_OK));
    // Herstart zonder master: de bewaarde zones blijven gelden
    zet(0, true); slot_laden(); tik();
    CHECK(slot_comp_zones[1] == (1ul << 1) && slot_drijf(0) == 1);
    CHECK(zet(deur(1, 0), false) == SLOT_U_OK && slot_drijf(0) == 0);

    // E. Master-kant: lege master neemt de gemelde zones over, een ingestelde master niet
    fs_data.clear(); net_modus = NET_MASTER; io_eigen_comp = 0; ext_comp = 1; stil = 0;
    memset(io_namen, 0, sizeof io_namen);
    kan(0, "**SLOT", false); kan(1, "**SLOT_3", false); kan(10, "**SLOT_1", false); kan(11, "**SLOT_2", false);
    slot_laden(); tik();
    CHECK(slot_aantal() == 4 && slot_comp_zones_auto(1) && slot_comp_zones_eff(1) == 0);   // niet: zones van zijn IO
    CHECK(slot_modus_eff() == (klein ? SLOT_M_ALLES : SLOT_M_STANDAARD));   // klein bord als master: ALLE TOEGANG
    uint8_t zm[7] = { 0x16, 1, 0, 1 << 3, 0, 0, 0 };
    slot_deel_ontvang(0, zm, 7);
    CHECK(slot_comp_zones[1] == (1ul << 3) && !slot_comp_zones_auto(1));
    zm[3] = 1 << 1; slot_deel_ontvang(0, zm, 7);
    CHECK(slot_comp_zones[1] == (1ul << 3));   // ingesteld: de master blijft de baas
    // wens van computer 1 voor zone 3 (op de master): mag nu zonder code
    int z3 = deur(0, 1), z1 = deur(1, 0);
    zet(0, true); naar_alle.clear();
    uint8_t w[33] = {0}; w[0] = 0x12; w[1] = 1; w[3] = (uint8_t)z3; w[5] = 1; strcpy((char*)&w[6], "Hut");
    slot_deel_ontvang(0, w, 29);
    CHECK(!slot_is_dicht(z3) && naar_alle.back()[4] == SLOT_U_OK);
    // zone 1 zit fysiek op computer 1, maar is hem niet toegewezen: geen toegang (7-inch master: STANDAARD)
    w[3] = (uint8_t)z1; w[5] = 2; slot_deel_ontvang(0, w, 29);
    CHECK(klein ? !slot_is_dicht(z1) : (slot_is_dicht(z1) && naar_alle.back()[4] == SLOT_U_PIN));
    // stand naar de slaves bevat de AUTO-markering voor computers die nog niet zijn ingesteld
    naar_alle.clear(); klok += 4000; slot_deel_loop(true, false);
    bool st = false;
    for (auto& p : naar_alle) if (p[0] == 0x11) { st = true; CHECK((p[13 + 4 * 2 + 3] & 0x80) && !(p[13 + 4 + 3] & 0x80)); }
    CHECK(st);
    printf("zones (%s): %d goed, %d fout\n", klein ? "klein bord" : "7-inch", goed, fout);
    return fout ? 1 : 0;
}

int main(int argc, char** argv) {
    if (argc > 1 && !strcmp(argv[1], "zones")) return zones_test();
    bool slave = argc > 1 && !strcmp(argv[1], "slave");
    opzet();
    if (!slave) {
        slot_laden(); tik();
        CHECK(slot_aantal() == 5);
        int v = deur(0, 0), s1 = deur(0, 1), k1 = deur(0, 2), k2 = deur(0, 3), r1 = deur(1, 0);
        CHECK(v && s1 && k1 && k2 && r1);
        CHECK(slot_zone(v) == 0 && slot_zone(s1) == 1 && slot_zone(k1) == 2 && slot_zone(r1) == 1);
        CHECK(slot_drijf(6) == -1 && slot_drijf(4) == -1);           // geen slot / voeler
        CHECK(slot_drijf(0) == 0);                                   // open = niet gedreven
        CHECK(slot_modus == SLOT_M_STANDAARD);
        // voeler: 1e voeler bij de 1e deur in zone 2
        io_input[4] = 1; io_input[5] = 0;
        CHECK(slot_voeler(k1) == 1 && slot_voeler(k2) == 0 && slot_voeler(v) == -1);
        // alles dicht mag altijd
        CHECK(zet(0, true) == SLOT_U_OK);
        CHECK(slot_staat_alle() == 3 && slot_drijf(0) == 1 && slot_drijf(3) == 1);
        CHECK(io_output[0] == IO_AAN);
        // alles open in STANDAARD: alleen zone 0
        CHECK(zet(0, false) == SLOT_U_OK && overg == 4);
        CHECK(!slot_is_dicht(v) && slot_is_dicht(s1) && slot_is_dicht(k1) && slot_is_dicht(r1));
        // zone 1 zonder code: nee
        CHECK(zet(s1, false) == SLOT_U_PIN);
        CHECK(zet(s1, false, "0000") == SLOT_U_CODE_FOUT && slot_is_dicht(s1));
        CHECK(zet(s1, false, "1234") == SLOT_U_OK && !slot_is_dicht(s1));   // pincode eigenaar
        CHECK(zet(s1, true) == SLOT_U_OK && slot_is_dicht(s1));            // dicht altijd
        // code voor zone 2
        gast_pin_cnt = 0;
        CHECK(gebr("Jan", "5839", 1ul << 2) == 0);   // gebruiker Jan: zone 2
        CHECK(zet(k1, false, "5839") == SLOT_U_OK && !slot_is_dicht(k1));
        CHECK(zet(s1, false, "5839") == SLOT_U_REDEN && reden == SLOT_R_GEEN_SLOT);
        CHECK(zet(s1, false, "1112") == SLOT_U_CODE_FOUT);
        // alles open met code: zone 2-deuren erbij, zone 1 overgeslagen
        CHECK(zet(0, true) == SLOT_U_OK);
        CHECK(zet(0, false, "5839") == SLOT_U_OK && overg == 2);
        CHECK(!slot_is_dicht(v) && !slot_is_dicht(k1) && !slot_is_dicht(k2) && slot_is_dicht(s1) && slot_is_dicht(r1));
        // Slotknop (.9): knop voor zone 1+2 met de code van Jan (zone 2) opent alleen zone 2; zone 0 blijft buiten de knop
        { int o = 0, rd = 0; uint32_t wt = 0;
          CHECK(zet(0, true) == SLOT_U_OK);
          CHECK(!slot_knop_direct((1ul << 1) | (1ul << 2), 0) && !slot_knop_direct(SLOT_ZONES_ALLE, k1) && slot_knop_direct(SLOT_ZONES_ALLE, v));
          CHECK(slot_knop_zet((1ul << 1) | (1ul << 2), 0, false, "", "knop", &o, &rd, &wt) == SLOT_U_PIN && o == 4);
          CHECK(slot_knop_zet((1ul << 1) | (1ul << 2), 0, false, "5839", "knop", &o, &rd, &wt) == SLOT_U_OK && o == 2);
          CHECK(!slot_is_dicht(k1) && !slot_is_dicht(k2) && slot_is_dicht(s1) && slot_is_dicht(r1) && slot_is_dicht(v));
          CHECK(slot_knop_zet(SLOT_ZONES_ALLE, s1, false, "5839", "knop", &o, &rd, &wt) == SLOT_U_REDEN && slot_is_dicht(s1));
          CHECK(slot_knop_zet((1ul << 1) | (1ul << 2), 0, false, "1234", "knop", &o, &rd, &wt) == SLOT_U_OK && o == 0);   // eigenaar: alles van de knop
          CHECK(!slot_is_dicht(s1) && !slot_is_dicht(r1) && slot_is_dicht(v));
          CHECK(slot_knop_zet((1ul << 1), 0, true, "", "knop", &o, &rd, &wt) == SLOT_U_OK && slot_is_dicht(s1) && slot_is_dicht(r1) && !slot_is_dicht(k1));
          CHECK(slot_knop_zet(SLOT_ZONES_ALLE, 0, false, "9999", "knop", &o, &rd, &wt) == SLOT_U_CODE_FOUT);
          zet(0, true); zet(0, false, "5839"); }
        // zones per computer
        CHECK(slot_comp_zones_zet(0, 1ul << 1));
        CHECK(zet(s1, false) == SLOT_U_OK && !slot_is_dicht(s1));
        CHECK(zet(r1, false) == SLOT_U_OK && !slot_is_dicht(r1));   // ook de deur in zone 1 op computer 1
        CHECK(slot_comp_zones_zet(0, 0) && zet(0, true) == SLOT_U_OK);
        // profiel met een code "aantal 1" voor zone 2
        CHECK(gebr("Piet", "6402", 1ul << 2, 0, SLOT_T_AANTAL, 1) == 1);
        CHECK(slot_modus_scherm(SLOT_M_PROFIEL, "", "6402") == SLOT_U_OK && slot_modus == SLOT_M_PROFIEL && slot_profiel == 1);
        CHECK(slot_profiel_zones() == (1ul << 2));
        CHECK(zet(k1, false) == SLOT_U_OK && !slot_is_dicht(k1));   // via profiel, telt mee
        CHECK(gast_pin[1].sl_aantal == 0 && slot_profiel_zones() == 0);
        CHECK(zet(k1, true) == SLOT_U_OK && zet(k1, false) == SLOT_U_PIN);   // op: weer code nodig
        CHECK(zet(s1, false) == SLOT_U_PIN);                                 // buiten profiel
        // profiel eigenaar = alles
        CHECK(slot_modus_scherm(SLOT_M_PROFIEL, "", "1234") == SLOT_U_OK && slot_profiel == SLOT_PROF_EIGENAAR);
        CHECK(zet(s1, false) == SLOT_U_OK);
        CHECK(slot_modus_scherm(SLOT_M_STANDAARD, "9999", "") == SLOT_U_CODE_FOUT && slot_modus == SLOT_M_PROFIEL);   // foute eigenaarspin
        CHECK(slot_modus_scherm(SLOT_M_ALLES, "1234", "") == SLOT_U_OK && slot_modus == SLOT_M_ALLES);
        CHECK(zet(0, true) == SLOT_U_OK && zet(0, false) == SLOT_U_OK && overg == 0 && slot_staat_alle() == 1);
        // profiel-code wissen → terug naar STANDAARD
        CHECK(slot_modus_zet(SLOT_M_PROFIEL, 1, "test") == 0);
        CHECK(gebr_weg(1) && slot_modus == SLOT_M_STANDAARD && slot_profiel == SLOT_PROF_GEEN);
        CHECK(slot_modus_zet(SLOT_M_PROFIEL, 5, "test") != 0);   // bestaat niet
        // wens van slave 1 zonder code in STANDAARD voor zone 1: geweigerd, met antwoord
        zet(0, true); naar_alle.clear();
        uint8_t w[29] = {0}; w[0] = 0x12; w[1] = 1; w[3] = (uint8_t)r1; w[4] = 0; w[5] = 7; strcpy((char*)&w[6], "Vooronder");
        slot_deel_ontvang(0, w, sizeof w);
        CHECK(slot_is_dicht(r1));
        CHECK(!naar_alle.empty() && naar_alle.back()[0] == 0x13 && naar_alle.back()[3] == 7 && naar_alle.back()[4] == SLOT_U_PIN);
        strcpy((char*)&w[22], "5839"); w[5] = 8;               // Jan mag zone 1 niet
        slot_deel_ontvang(0, w, sizeof w);
        CHECK(slot_is_dicht(r1) && naar_alle.back()[4] == SLOT_U_REDEN);
        slot_comp_zones_zet(1, 1ul << 1); w[22] = 0; w[5] = 9;   // computer 1 krijgt zone 1
        slot_deel_ontvang(0, w, sizeof w);
        CHECK(!slot_is_dicht(r1) && naar_alle.back()[4] == SLOT_U_OK);
        // wens met zones (.9): deur 0 + bit2 = alleen de deuren in die zones
        { zet(0, true); uint8_t z[33] = {0}; z[0] = 0x12; z[1] = 1; z[4] = 4; z[5] = 10; strcpy((char*)&z[6], "Vooronder");
          strcpy((char*)&z[22], "5839"); z[29] = (1 << 2);
          slot_deel_ontvang(0, z, sizeof z);
          CHECK(!slot_is_dicht(k1) && !slot_is_dicht(k2) && slot_is_dicht(v) && naar_alle.back()[4] == SLOT_U_OK);
          zet(0, true); z[5] = 11; z[29] = (1 << 1); z[22] = 0;   // zone 1 is van computer 1: zonder code
          slot_deel_ontvang(0, z, sizeof z);
          CHECK(!slot_is_dicht(r1) && slot_is_dicht(v) && slot_is_dicht(k1)); }
        // stand naar de slaves
        naar_alle.clear(); klok += 4000; slot_deel_loop(true, false);
        bool st = false; for (auto& p : naar_alle) if (p[0] == 0x11) { st = true; CHECK(p[8] == 5 && p.size() == 49 + 20); }
        CHECK(st);
        // namen + bewaren + opnieuw laden
        CHECK(slot_deur_naam_zet(v, "Kajuitdeur") && slot_zone_naam_zet(1, "Slaapkamer"));
        char l[24]; slot_label(v, l, sizeof l); CHECK(!strcmp(l, "Kajuitdeur"));
        slot_zone_label(1, l, sizeof l); CHECK(!strcmp(l, "Slaapkamer"));
        zet(k2, true);
        slot_laden(); tik();
        CHECK(slot_is_dicht(k2) && !slot_is_dicht(r1) && slot_drijf(3) == 1);
        slot_label(v, l, sizeof l); CHECK(!strcmp(l, "Kajuitdeur"));
        CHECK(slot_comp_zones[1] == (1ul << 1) && gast_pin_cnt == 1);
        // JSON gast: alleen zone 2
        int ji = -1; uint8_t id6[6] = {1}; ji = slot_pin_controle(id6, "5839", &wacht); CHECK(ji == 0);
        String js; slot_json(js, ji); CHECK(js.indexOf("\"z\":2") >= 0 && js.indexOf("\"z\":1") < 0 && js.indexOf("\"z\":0") < 0);
        CHECK(slot_toegang_actie(ji, s1, false, "webapp") == SLOT_R_GEEN_SLOT);
        CHECK(slot_toegang_actie(ji, k2, false, "webapp") == SLOT_R_OK && !slot_is_dicht(k2));
        String jt; slot_toegang_json(jt); CHECK(jt.indexOf("\"comps\":[") >= 0 && jt.indexOf("Slaapkamer") >= 0 && jt.indexOf("\"naam\":\"Jan\"") >= 0);
        // Eigenaar via slot_pin_controle (webapp/online), foute pincode, 6 cijfers bestaan niet meer
        CHECK(slot_pin_controle(id6, "1234", &wacht) == SLOT_PIN_EIG);
        CHECK(slot_pin_controle(id6, "0000", &wacht) == -1 && slot_pin_controle(id6, "583920", &wacht) == -1);
        // Losse deur (0.2.261230.10): Kees mag alleen deur s1 (zone 1), niet r1 (ook zone 1) en niet zone 2
        { int kees = gebr("Kees", "4711", 0, 1ul << (s1 - 1));
          zet(0, true);
          CHECK(zet(s1, false, "4711") == SLOT_U_OK && !slot_is_dicht(s1));
          CHECK(zet(r1, false, "4711") == SLOT_U_REDEN && slot_is_dicht(r1));
          CHECK(slot_gebr_heeft(kees, s1) && !slot_gebr_heeft(kees, r1) && !slot_gebr_heeft(kees, k1));
          String jk; slot_json(jk, kees); char n1[12], n2[12]; snprintf(n1, 12, "\"nr\":%d,", s1); snprintf(n2, 12, "\"nr\":%d,", r1);
          CHECK(jk.indexOf(n1) >= 0 && jk.indexOf(n2) < 0);
          CHECK(slot_gebr_bit(kees, true, 1, true) && slot_gebr_heeft(kees, r1));   // zone 1 aanvinken: nu ook r1
          CHECK(slot_gebr_bit(kees, false, s1, false) && slot_gebr_bit(kees, true, 1, false) && !slot_gebr_heeft(kees, s1));
          CHECK(slot_gebr_zet(kees, SLOT_T_DICHT, 1, 1ul << 1, 0, 0, 0, 0) && zet(0, true) == SLOT_U_OK);
          CHECK(zet(s1, false, "4711") == SLOT_U_REDEN && reden == SLOT_R_ALLEEN_DICHT);
          CHECK(!slot_gebr_zet(kees, SLOT_T_PERIODE, 1, 2, 0, 100, 50, 0));   // tot vóór van
          gebr_weg(kees); }
        // nieuwe deur neemt de fysieke stand over: computer 1 meldt een 2e deur die dicht staat
        EXT = 3; kan(12, "**SLOT_2", false); io_output[12] = IO_AAN; tik();
        int r2 = deur(1, 2); CHECK(r2 && slot_is_dicht(r2));
        // migratie van het oude formaat
        fs_data.clear();
        fs_data["/bkos_sloten.csv"] = "1:1:Voordeur\n2:0:Kist\n";
        char h[65]; uint8_t z[8] = {1,2,3,4,5,6,7,8}, hh[32]; slot_pin_hash(z, "5839", hh);
        for (int i = 0; i < 32; i++) sprintf(h + 2 * i, "%02x", hh[i]);
        fs_data["/bkos_slot_toegang.csv"] = std::string("0:1:1:0:0:0:0:0102030405060708:") + h + ":Oud\n" +
                                            "0:1:4:0:0:0:0:0102030405060708:" + h + ":Weg\n";
        int oud_g = gebr("oud", "7777", 0);   // gebruiker met dezelfde naam (hoofdletters tellen niet)
        memset(io_output, 0, sizeof io_output); EXT = 2;
        slot_laden();
        CHECK(slot_drijf(0) == 1 && slot_drijf(1) == 1 && slot_drijf(2) == 0);   // oud slot 1 dicht → zone 0 en 1 dicht, meteen
        tik();
        CHECK(slot_is_dicht(deur(0, 0)) && slot_is_dicht(deur(0, 1)) && !slot_is_dicht(deur(0, 2)));
        CHECK(slot_is_dicht(deur(1, 0)));   // deur op andere computer in zone 1: ook dicht
        slot_zone_label(0, l, sizeof l); CHECK(!strcmp(l, "Voordeur"));
        slot_zone_label(2, l, sizeof l); CHECK(!strcmp(l, "Kist"));
        CHECK(gast_pin[oud_g].sl_zones == 3 && gast_pin_cnt == 2 && !fs_data.count("/bkos_slot_codes.csv") && !fs_data.count("/bkos_slot_toegang.csv"));
        CHECK(slot_pin_controle(id6, "7777", &wacht) == oud_g);   // de oude code "Oud" werkt nu met de pincode van gebruiker oud
        CHECK(fs_data["/bkos_sloten.csv"].rfind("v2", 0) == 0);
    } else {
        // Slave (computer 1): eigen kanalen 0..9, kanalen van de master (computer 0) op 10..11
        net_modus = NET_SLAVE; io_eigen_comp = 1; ext_comp = 0; stil = 100;
        slot_laden(); tik();
        CHECK(slot_volgt_master() && slot_aantal() == 0);   // tabel komt van de master
        uint8_t p[49 + 12] = {0};
        p[0] = 0x11; p[3] = 1; p[5] = 1; p[7] = SLOT_M_STANDAARD; p[8] = 3;
        p[13 + 4] = 1 << 1;                                  // zones computer 1: zone 1
        uint8_t* d = &p[49];
        d[0] = 1; d[1] = 0; d[2] = 0; d[3] = (0 << 1) | 1;    // deur 1: master kanaal 0, zone 0, dicht
        d[4] = 2; d[5] = 1; d[6] = 1; d[7] = (1 << 1) | 1;    // deur 2: eigen kanaal 1, zone 1, dicht
        d[8] = 3; d[9] = 1; d[10] = 2; d[11] = (2 << 1) | 1;  // deur 3: eigen kanaal 2, zone 2, dicht
        slot_deel_ontvang(0, p, sizeof p);
        CHECK(slot_aantal() == 3 && slot_drijf(1) == 1 && slot_drijf(2) == 1 && slot_drijf(0) == 0);
        CHECK(slot_scherm_mag_open(1) && slot_scherm_mag_open(2) && !slot_scherm_mag_open(3));
        naar_master.clear();
        CHECK(zet(3, false) == SLOT_U_PIN && naar_master.empty());           // zelf al geweigerd
        CHECK(zet(0, false) == SLOT_U_OK && overg == 1 && naar_master.size() == 1);
        CHECK(naar_master[0][0] == 0x12 && naar_master[0][3] == 0 && naar_master[0][4] == 0);
        CHECK(zet(3, false, "1234") == SLOT_U_OK && (naar_master.back()[4] & 2));   // eigenaar (eigen pincode)
        CHECK(zet(3, false, "5839") == SLOT_U_BEZIG && !strcmp((char*)&naar_master.back()[22], "5839"));
        uint8_t a[9] = {0x13, 1, 0, naar_master.back()[5], SLOT_U_CODE_FOUT, 0, 0, 0, 0};
        int u; CHECK(!slot_antwoord(&u, nullptr, nullptr, nullptr));
        slot_deel_ontvang(0, a, 9); CHECK(slot_antwoord(&u, nullptr, nullptr, nullptr) && u == SLOT_U_CODE_FOUT);
        a[1] = 2; slot_deel_ontvang(0, a, 9); CHECK(!slot_antwoord(&u, nullptr, nullptr, nullptr));   // voor een ander
        // namen
        uint8_t nm[5 + 16] = {0x14, 0, 0, 0, 1, 2}; strcpy((char*)&nm[6], "Hut");
        slot_deel_ontvang(0, nm, sizeof nm); char l[24]; slot_label(2, l, sizeof l); CHECK(!strcmp(l, "Hut"));
        // master weg: slave beslist zelf, alleen eigen deuren, laatst bekende zones
        stil = 40000; tik();
        CHECK(!slot_volgt_master() && slot_aantal() == 4 && !slot_bestaat(1));   // eigen 4 deuren, die van de master niet
        CHECK(zet(2, false) == SLOT_U_OK && slot_drijf(1) == 0);   // zone 1 mag (eigen zone)
        CHECK(zet(3, false) == SLOT_U_PIN && slot_drijf(2) == 1);
        CHECK(zet(3, false, "1234") == SLOT_U_OK && slot_drijf(2) == 0);
        // herstart van de slave: eigen deuren in de bewaarde stand, ook zonder master
        zet(3, true); stil = 0xFFFFFFFF; io_eigen_comp = IO_DEEL_ONBEKEND;
        slot_laden();
        CHECK(slot_drijf(2) == 1 && slot_drijf(1) == 0);
        tik(); CHECK(slot_is_dicht(3) && slot_deur[2].comp == 1);   // bewaard computernummer
    }
    printf("%s: %d goed, %d fout\n", slave ? "slave" : "master", goed, fout);
    return fout ? 1 : 0;
}
