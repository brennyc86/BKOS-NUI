// screen_slot.ino — SLOTEN-scherm + hangslot in de statusbalk (0.2.261229.2; deuren/zones/modi 0.2.261230.2).
// Zie screen_slot.h, slot.h en docs/SLOT.md.
#include "screen_slot.h"
#include "slot.h"
#include "screen_config.h"   // config-toetsenbord, config_ontgrendeld
#include "app_state.h"
#include "nav_bar.h"
#include "bkos_net.h"        // net_eigen_naam (bron in het logboek), net_modus
#include "io_deel.h"         // io_deel_comp_label
#include "gast.h"            // gebruikers (pincodes) met slottoegang
#include <time.h>

extern int hw_touch_drag_dy;

// Zones en codes BEHEREN op het toestel zelf alleen op de S3 (groot scherm, ruime flash). De kleine borden
// (WROOM/CYD) volgen wel de zones van hun eigen computer: ZONES-tab met modus wisselen en welke zones dit scherm
// zonder code opent, en CODE intikken op een deur (gaat naar de master). Koppelen gaat via master of webapp.
#define SL_BEHEER_HIER SLOT_CODES
#define SL_ZONES_HIER  SLOT_ZONES

#define SL_HDR_H    32
#define SL_TAB_W    (TFT_W >= 480 ? 130 : 80)
#define SL_KNOP_H   40
#define SL_RIJ_H    54
#define SL_PIL_W    (TFT_W >= 480 ? 120 : 70)
#if SL_BEHEER_HIER
#define SL_TABS     3
#else
#define SL_TABS     2
#endif
static const char* _sl_modus_kort(int m) { return m == SLOT_M_ALLES ? "ALLES" : slot_modus_naam(m); }

static int  sl_tab = 0;                 // 0 = deuren, 1 = zones (S3) / toegang-info, 2 = codes (S3)
static bool sl_beheer = false;          // geopend via CONFIG (pincode gegeven)
static int  sl_scroll = 0, sl_max_scroll = 0;
static unsigned long sl_flits_tot = 0;
static bool sl_flits_fout = false;
static char sl_flits[72] = "";
static uint32_t sl_som = 0;             // periodiek hertekenen als stand/voeler verandert
static unsigned long sl_wacht_antw = 0; // slave: wacht op antwoord van de master (0 = niet)

// Toetsenbord: 1 = deurnaam, 4 = van, 5 = tot, 6 = aantal,
// 8 = pincode eigenaar (nr = modus), 9 = profielcode, 10 = zonenaam. Een code om te openen gaat via het
// pincodescherm (pin_slot_tonen, zie "Slotknop" hieronder).
static int  sl_kb = 0;
static int  sl_kb_nr = 0;

#if SL_BEHEER_HIER
// Tab GEBRUIKERS (0.2.261230.10): slottoegang van een gebruiker (pincode van BKOS Offline, gast.h)
static int      tf_idx = -1;            // gekozen gebruiker (index in gast_pin[]), -1 = geen
static uint8_t  tf_soort = SLOT_T_ALTIJD, tf_aan = 1;
static uint32_t tf_zones = 0, tf_deuren = 0;
static uint32_t tf_van = 0, tf_tot = 0;
static uint16_t tf_aantal = 1;
// "WIE MAG": gebruikers aanvinken bij een zone (1) of deur (2); sl_wie_nr = zone of deur-id
static int      sl_wie = 0, sl_wie_nr = 0;
static void     _tf_laad(int g);
#endif
#if SL_ZONES_HIER
static char     sl_eig_pin[8] = "";
#endif

static void _sl_flits(const char* t, bool fout) {
    snprintf(sl_flits, sizeof(sl_flits), "%s", t); sl_flits_fout = fout;
    sl_flits_tot = millis() + (fout ? 4500 : 3000);
}
static bool _sl_mag_beheren() { return sl_beheer && config_ontgrendeld; }
static bool _sl_is_slave() {
#if PLATFORM_ESP32
    return net_modus == NET_SLAVE && net_gepaard;
#else
    return false;
#endif
}
static void _sl_bron(char* b, size_t n) { snprintf(b, n, "scherm %s", net_eigen_naam); }

void screen_slot_open(bool beheer) {
    sl_beheer = beheer; sl_tab = 0; sl_scroll = 0; sl_kb = 0;
#if SL_BEHEER_HIER
    sl_wie = 0;
#endif
    actief_scherm = SCREEN_SLOT; scherm_bouwen = true;
}
void screen_slot_gebruiker(int g) {
    screen_slot_open(true);
#if SL_BEHEER_HIER
    sl_tab = 2; _tf_laad(g);
#else
    (void)g;
#endif
}

static void _sl_kb_open(int soort, int nr, const char* huidig, const char* label, bool numeriek, bool geheim) {
    sl_kb = soort; sl_kb_nr = nr;
    strncpy(cfg_invoer, huidig ? huidig : "", CFG_INVOER_LEN - 1); cfg_invoer[CFG_INVOER_LEN - 1] = 0;
    snprintf(cfg_kb_label, 24, "%s", label);
    cfg_kb_numeriek = numeriek; cfg_kb_wachtwoord = geheim; cfg_bewerk_zeilnr = false; cfg_geselecteerd = -1;
    cfg_kb_info_mode = !numeriek; cfg_kb_chips = false; cfg_kb_opgeslagen = false; kb_sym = false;
    screen_config_toetsenbord_teken();
}

// Uitkomst van een actie tonen. id = de deur (0 = alle) voor de code-vraag.
static void _sl_uitkomst(int u, int id, int overg, int reden, uint32_t wacht) {
    char t[72];
    switch (u) {
    case SLOT_U_OK:
        if (overg > 0) {
            snprintf(t, sizeof(t), "%d %s overgeslagen: geen toegang zonder code%s", overg, overg == 1 ? "deur" : "deuren",
                     SL_ZONES_HIER ? " (tik CODE)" : "");
            _sl_flits(t, true);
        }
        break;
    case SLOT_U_PIN:
        _sl_flits("Geen toegang vanaf deze computer (code via webapp of 7-inch)", true);
        break;
    case SLOT_U_CODE_FOUT: _sl_flits("Deze code klopt niet", true); break;
    case SLOT_U_WACHT:
        snprintf(t, sizeof(t), "Te veel foute codes: probeer het over %lu min opnieuw", (unsigned long)max(1UL, (unsigned long)(wacht + 59) / 60));
        _sl_flits(t, true); break;
    case SLOT_U_REDEN: _sl_flits(slot_reden_tekst(reden), true); break;
    case SLOT_U_BEZIG: _sl_flits("Gevraagd aan de hoofdcomputer...", false); sl_wacht_antw = millis() | 1; break;
    default: _sl_flits(SL_BEHEER_HIER ? "Dat kan hier niet" : "Kan nu niet: codes/modus via de hoofdcomputer", true); break;
    }
    scherm_bouwen = true;
}

// ─── Slotknop (0.2.261230.9, wens Brendan): tik = wissel, lang = overzicht ─────────────────
// Eén regel voor elke slotknop (huis-/kamerpaneel, uitklappaneel, overzicht): is er iets open, dan gaat alles
// van de knop dicht; is alles dicht, dan gaat open wat deze computer mag. Mag (een deel) niet zonder code, dan
// meteen het pincodescherm: de pincode van de eigenaar opent alles van de knop, een code (6 cijfers) de sloten
// waar die code toegang toe geeft. Afsluiten vraagt nooit een code.
bool slot_pin_wacht = false;               // pincodescherm voor een slot staat open (hardware.ino stuurt tikken hierheen)
static uint32_t _sk_zones = 0, _sk_pz = 0;
static int  _sk_id = 0, _sk_pid = 0;
static bool _sk_tik = false;
static unsigned long _sk_antw_ms = 0;      // slave: wacht op het antwoord van de master op een code

static void _sk_pin(uint32_t zones, int id, const char* mld, bool fout) {
#if SL_ZONES_HIER
    _sk_pz = zones; _sk_pid = id; slot_pin_wacht = true;
    pin_slot_tonen(mld, fout);
#else
    (void)zones; (void)id; (void)mld; (void)fout;
#endif
}
// Uitkomst met een ingetikte code: klaar, wachten op de master, of de melding in het pincodescherm.
static void _sk_uitkomst(int u, int reden, uint32_t wacht) {
    char t[40];
    switch (u) {
    case SLOT_U_OK: slot_pin_wacht = false; _sk_antw_ms = 0; pin_overlay_actief = false; scherm_bouwen = true; return;
    case SLOT_U_BEZIG: _sk_antw_ms = millis() | 1; _sk_pin(_sk_pz, _sk_pid, "EVEN WACHTEN...", false); return;
    case SLOT_U_CODE_FOUT: snprintf(t, sizeof(t), "ONJUISTE CODE"); break;
    case SLOT_U_WACHT: snprintf(t, sizeof(t), "TE VAAK FOUT: WACHT %lu MIN", (unsigned long)max(1UL, (unsigned long)(wacht + 59) / 60)); break;
    case SLOT_U_REDEN: snprintf(t, sizeof(t), "%s", slot_reden_tekst(reden)); break;
    default: snprintf(t, sizeof(t), "CODES VIA DE HOOFDCOMPUTER"); break;
    }
    _sk_antw_ms = 0;
    _sk_pin(_sk_pz, _sk_pid, t, true);
}
static void _sk_actie(uint32_t zones, int id, bool dicht, const char* pin) {
    char b[40]; _sl_bron(b, sizeof(b));
    int overg = 0, reden = 0; uint32_t wacht = 0;
    int u = slot_knop_zet(zones, id, dicht, pin, b, &overg, &reden, &wacht);
    if (pin[0]) { _sk_uitkomst(u, reden, wacht); return; }
    if (u == SLOT_U_PIN || (u == SLOT_U_OK && overg > 0 && !dicht)) {   // (een deel) mag niet zonder code: pincodescherm
        char t[32] = "";
        if (u == SLOT_U_OK) snprintf(t, sizeof(t), "NOG %d MET CODE", overg);
        _sk_pin(zones, id, t, false);
    }
}
// zones: SLOT_ZONES_ALLE = hele boot, anders de sloten van een kamer; id > 0 = één deur.
void slot_knop_wissel(uint32_t zones, int id) {
    int st = id ? (slot_bestaat(id) ? (slot_is_dicht(id) ? 3 : 1) : 0) : slot_staat_zones(zones);
    if (st) _sk_actie(zones, id, st != 3, "");
}
void slot_tik_uitstellen(uint32_t zones, int id) { _sk_zones = zones; _sk_id = id; _sk_tik = true; }
void slot_tik_los(int dx, int dy) {
    if (!_sk_tik) return;
    _sk_tik = false;
    if (dx > 25 || dx < -25 || dy > 25 || dy < -25) return;   // geveegd: geen tik
    slot_knop_wissel(_sk_zones, _sk_id);
}
bool slot_lang_indruk() {
    if (!_sk_tik) return false;
    _sk_tik = false;
    screen_slot_open(false);   // overzicht van alle sloten
    return true;
}
// Tik terwijl het pincodescherm voor een slot openstaat (hardware.ino, vóór alle schermen).
void slot_pin_run(int x, int y) {
    if (!pin_overlay_run(x, y)) return;
    if (!pin_slot_code[0]) { slot_pin_wacht = false; _sk_antw_ms = 0; scherm_bouwen = true; return; }   // ANNUL
    char p[7]; memcpy(p, pin_slot_code, sizeof(p)); pin_slot_code[0] = 0;
    int st = _sk_pid ? 3 : slot_staat_zones(_sk_pz);
    if (!st) { slot_pin_wacht = false; scherm_bouwen = true; return; }
    _sk_actie(_sk_pz, _sk_pid, false, p);
    memset(p, 0, sizeof(p));
}
// Elke GUI-ronde: antwoord van de master op een code (slave), en het scherm terug als het pincodescherm weg is.
void slot_ui_loop() {
    if (slot_pin_wacht && !pin_overlay_actief) { slot_pin_wacht = false; _sk_antw_ms = 0; }
    if (!_sk_antw_ms) return;
    int u, reden, overg; uint32_t wacht;
    if (slot_antwoord(&u, &reden, &wacht, &overg)) { _sk_uitkomst(u == SLOT_U_PIN ? SLOT_U_CODE_FOUT : u, reden, wacht); return; }
    if (millis() - _sk_antw_ms > 6000UL) { _sk_antw_ms = 0; _sk_pin(_sk_pz, _sk_pid, "GEEN ANTWOORD HOOFDCOMPUTER", true); }
}

// Inhoud van een slotknop (achtergrond tekent de aanroeper): hangslot in de slotkleur, naam, en rechtsboven een
// lampje: groen = gaat zonder code open, rood = code nodig. staat: 1 open, 2 deels, 3 dicht.
void slot_knop_inhoud(int x, int y, int w, int h, int staat, bool let_op, bool direct, const char* naam, uint16_t tk) {
    uint16_t k = slot_staat_kleur(staat, let_op);
    int ts = ((int)strlen(naam) * 12 + 8 <= w && h >= 100) ? 2 : 1;
    int th = 8 * ts;
    // 0.2.261231.1: zo groot als past (vierkante knop 59 px → 2x, 81 px → 3x). Het hangslot is 21x zijn schaal
    // hoog als hij open staat (beugel omhoog): blok van 21*sc gecentreerd tussen de bovenrand en de naam.
    int sc = constrain((h - th - 17) / 21, 1, 5);
    while (sc > 1 && 16 * sc > w - 12) sc--;
    int top = y + 2 + (h - th - 9 - 21 * sc) / 2;
    int cy = top + 13 * sc;
    slot_icoon(x + (w - 16 * sc) / 2, cy, staat == 3, k, sc);
    char t[SLOT_NAAM_LEN + 8]; snprintf(t, sizeof(t), "%s", naam);
    int maxc = max(1, (w - 6) / (6 * ts)); if ((int)strlen(t) > maxc) t[maxc] = 0;
    tft.setTextSize(ts); tft.setTextColor(let_op ? k : tk);
    tft.setCursor(x + (w - (int)strlen(t) * 6 * ts) / 2, y + h - th - 5); tft.print(t);
    int r = w >= 100 ? 6 : 4, lx = x + w - r - 6, ly = y + r + 6;
    tft.fillCircle(lx, ly, r, direct ? C_GREEN : C_RED_BRIGHT);
    tft.drawCircle(lx, ly, r, C_BLACK);
}

// ─── Tekenen ─────────────────────────────────────────────────────────────────
static void _sl_header() {
    tft.fillRect(0, CONTENT_Y, TFT_W, SL_HDR_H, C_SURFACE2);
#if SL_BEHEER_HIER
    const char* tabs[SL_TABS] = { "SLOTEN", "ZONES", "GEBRUIKERS" };
#elif SL_ZONES_HIER
    const char* tabs[SL_TABS] = { "SLOTEN", "ZONES" };
#else
    const char* tabs[SL_TABS] = { "SLOTEN", "TOEGANG" };
#endif
    for (int i = 0; i < SL_TABS; i++) {
        int x = 6 + i * (SL_TAB_W + 6);
        bool act = (sl_tab == i);
        tft.fillRoundRect(x, CONTENT_Y + 3, SL_TAB_W, SL_HDR_H - 6, 5, act ? C_CYAN : C_SURFACE);
        tft.setTextSize(TFT_W >= 480 ? 2 : 1); tft.setTextColor(act ? C_BG : C_TEXT);
        int tw = strlen(tabs[i]) * (TFT_W >= 480 ? 12 : 6);
        tft.setCursor(x + (SL_TAB_W - tw) / 2, CONTENT_Y + (SL_HDR_H - (TFT_W >= 480 ? 16 : 8)) / 2);
        tft.print(tabs[i]);
    }
#if SL_BEHEER_HIER
    char m[40], pn[SLOT_PERSOON_LEN + 4]; slot_profiel_naam(pn, sizeof(pn));
    if (slot_modus == SLOT_M_PROFIEL) snprintf(m, sizeof(m), "PROFIEL: %s", pn); else snprintf(m, sizeof(m), "%s", slot_modus_naam(slot_modus));
    tft.setTextSize(1); tft.setTextColor(slot_modus == SLOT_M_ALLES ? C_AMBER : C_TEXT_DIM);
    tft.setCursor(TFT_W - 8 - strlen(m) * 6, CONTENT_Y + 12); tft.print(m);
#elif SL_ZONES_HIER
    {   // klein bord: modus rechts in de kop, als hij past
        int md = slot_modus_eff(); const char* m = _sl_modus_kort(md);
        int x = TFT_W - 6 - strlen(m) * 6, vrij = 6 + SL_TABS * (SL_TAB_W + 6);
        if (x >= vrij) { tft.setTextSize(1); tft.setTextColor(md == SLOT_M_ALLES ? C_AMBER : C_TEXT_DIM); tft.setCursor(x, CONTENT_Y + 12); tft.print(m); }
    }
#endif
}

static void _sl_flits_teken() {
    if (sl_flits_tot <= millis()) return;
    tft.fillRect(0, NAV_Y - 22, TFT_W, 22, sl_flits_fout ? C_RED_BRIGHT : C_GREEN);
    tft.setTextSize(1); tft.setTextColor(C_BG);
    tft.setCursor(10, NAV_Y - 15); tft.print(sl_flits);
}

static int _sl_lijst_top() { return CONTENT_Y + SL_HDR_H + 6 + SL_KNOP_H + 8; }

static void _sl_overzicht_teken() {
    int y = CONTENT_Y + SL_HDR_H + 6;
    int n = slot_aantal();
    int hw = (TFT_W - 24) / 2;
    ui_knop(8, y, hw, SL_KNOP_H, "ALLES DICHT", n ? C_SURFACE2 : C_SURFACE, n ? C_GREEN : C_TEXT_DIM);
    ui_knop(16 + hw, y, hw, SL_KNOP_H, "ALLES OPEN", n ? C_SURFACE2 : C_SURFACE, n ? C_AMBER : C_TEXT_DIM);
    int top = _sl_lijst_top();
    if (!n) {
        tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM);
        const char* uitleg[] = {
            "Nog geen slot gevonden. Elke UITGANG met een slotnaam is een eigen deur of luik:",
            "**SLOT = algemene toegang tot de boot, **SLOT_2 = zone 2 (bv. slaapkamer, bakskist).",
            "Uitgang AAN = dicht, UIT = open: zonder stroom gaat het slot open.",
            "Voeler (optioneel): een INGANG met dezelfde naam, of met _v erachter (**SLOT_2_v).",
        };
        for (int i = 0; i < 4; i++) { tft.setCursor(12, top + 6 + i * 16); tft.print(uitleg[i]); }
        sl_max_scroll = 0;
        return;
    }
    int y0 = top - sl_scroll;
    for (int i = 0; i < n; i++) {
        int id = slot_id_op(i);
        int ry = y0 + i * SL_RIJ_H;
        if (ry + SL_RIJ_H <= top || ry >= NAV_Y) continue;
        bool d = slot_is_dicht(id), w = slot_waarschuwing(id), mag = slot_scherm_mag_open(id);
        int v = slot_voeler(id);
        tft.fillRoundRect(8, ry, TFT_W - 16, SL_RIJ_H - 6, 6, (i % 2) ? C_BG : C_SURFACE);
        if (w) tft.drawRoundRect(8, ry, TFT_W - 16, SL_RIJ_H - 6, 6, C_RED_BRIGHT);
        slot_icoon(16, ry + (SL_RIJ_H - 6) / 2 + 2, d, slot_staat_kleur(d ? 3 : 1, w), 2);
        char lbl[SLOT_NAAM_LEN + 8]; slot_label(id, lbl, sizeof(lbl));
        tft.setTextSize(2); tft.setTextColor(C_TEXT);
        tft.setCursor(60, ry + 6); tft.print(lbl);
        tft.setTextSize(1);
        tft.setCursor(60, ry + 28);
        char zl[SLOT_NAAM_LEN]; slot_zone_label(slot_zone(id), zl, sizeof(zl));
        tft.setTextColor(C_CYAN); tft.print(zl); tft.print("  ");
        if (w)          { tft.setTextColor(C_RED_BRIGHT); tft.print("LET OP: voeler bevestigt niet"); }
        else if (v < 0) { tft.setTextColor(C_TEXT_DIM);   tft.print(d ? "dicht" : "open"); }
        else if (v == 1){ tft.setTextColor(d ? C_GREEN : C_AMBER); tft.print(d ? "dicht, voeler bevestigt" : "open, voeler meldt dicht"); }
        else            { tft.setTextColor(d ? C_AMBER : C_TEXT_DIM); tft.print(d ? "dicht, voeler nog niet" : "open"); }
        int bx = TFT_W - 16 - SL_PIL_W;
#if SL_BEHEER_HIER
        if (_sl_mag_beheren() && !_sl_is_slave()) {   // instellingen: wie mag deze deur (op/van slot: knop op het scherm)
            int n = 0; for (int g = 0; g < gast_pin_cnt; g++) if (slot_gebr_heeft(g, id)) n++;
            char t[16]; snprintf(t, sizeof(t), "WIE (%d)", n);
            ui_knop(bx, ry + 6, SL_PIL_W, SL_RIJ_H - 18, t, C_SURFACE2, C_CYAN);
            continue;
        }
#endif
        if (!d) ui_knop(bx, ry + 6, SL_PIL_W, SL_RIJ_H - 18, "DICHT", C_GREEN, C_BG);
        else if (mag) ui_knop(bx, ry + 6, SL_PIL_W, SL_RIJ_H - 18, "OPEN", C_SURFACE3, C_AMBER);
        else ui_knop(bx, ry + 6, SL_PIL_W, SL_RIJ_H - 18, SL_ZONES_HIER ? "CODE" : "OPEN", C_SURFACE2, C_TEXT_DIM);
    }
    int inhoud = n * SL_RIJ_H;
    sl_max_scroll = max(0, top + inhoud - (int)NAV_Y);
    sl_scroll = constrain(sl_scroll, 0, sl_max_scroll);
    if (sl_max_scroll > 0) ui_scrollbar(TFT_W - UI_SB_W, top, NAV_Y - top, sl_scroll, sl_max_scroll);
    if (top + inhoud + 14 < NAV_Y) {
        tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM); tft.setCursor(12, top + inhoud + 4);
        tft.print(_sl_mag_beheren() ? (SL_BEHEER_HIER ? "Tik op een naam om hem te wijzigen. WIE = welke gebruikers deze deur mogen openen." : "Tik op een naam om hem te wijzigen.")
                                    : "Namen wijzigen: CONFIG > BOOT > SLOTEN (pincode), tik dan op de naam.");
    }
}

#if SL_BEHEER_HIER
#define TF_Y0      (CONTENT_Y + SL_HDR_H + 6)
#define TF_RIJ     40
#define TF_LIJST   (TF_Y0 + 5 * TF_RIJ + 4)
#define ZN_LBL_W   190
#define ZN_WIE_W   96

// Zones die in de lijsten staan: in gebruik of met een naam (zone 0 alleen als er een deur in zit)
static int _sl_zone_op(int i, bool met0) {
    uint32_t g = slot_zones_in_gebruik();
    for (int z = met0 ? 0 : 1; z <= SLOT_ZONE_MAX; z++) {
        char zl[SLOT_NAAM_LEN]; slot_zone_label(z, zl, sizeof(zl));
        bool naam = strncmp(zl, "zone ", 5) != 0 && z != 0;
        if (((g >> z) & 1) || naam) { if (i-- == 0) return z; }
    }
    return -1;
}
static int _sl_zone_aantal(bool met0) { int n = 0; while (_sl_zone_op(n, met0) >= 0) n++; return n; }
static int _sl_comp_op(int i) {
    for (int c = 0; c < SLOT_COMP_MAX; c++) if (io_deel_comp_bekend(c)) { if (i-- == 0) return c; }
    return -1;
}
static int _sl_comp_aantal() { int n = 0; while (_sl_comp_op(n) >= 0) n++; return n; }

static void _sl_zones_teken() {
    int y = CONTENT_Y + SL_HDR_H + 6, bw = (TFT_W - 16 - 2 * 6) / 3;
    for (int m = 0; m < SLOT_M_N; m++) {
        bool sel = slot_modus == m;
        ui_knop(8 + m * (bw + 6), y, bw, SL_KNOP_H, slot_modus_naam(m), sel ? C_CYAN : C_SURFACE2, sel ? C_BG : C_TEXT);
    }
    y += SL_KNOP_H + 4;
    tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM); tft.setCursor(10, y + 2);
    if (slot_modus == SLOT_M_ALLES) tft.print("Alle computers openen en sluiten alles (handig als je alleen aan boord bent).");
    else if (slot_modus == SLOT_M_PROFIEL) { char pn[SLOT_PERSOON_LEN + 4]; slot_profiel_naam(pn, sizeof(pn)); tft.print("Alle computers gedragen zich als "); tft.print(pn); tft.print("; buiten dat profiel: code."); }
    else tft.print("Elke computer opent zone 'algemeen' + de zones die je hem hier geeft; voor de rest een code. Afsluiten mag altijd.");
    y += 16;
    if (_sl_is_slave()) {
        tft.setCursor(10, y + 10); tft.setTextColor(C_TEXT);
        tft.print("Zones per computer en namen beheer je op de hoofdcomputer (master) of in de webapp.");
        sl_max_scroll = 0; return;
    }
    int nc = _sl_comp_aantal(), nz = _sl_zone_aantal(true);
    int cw = nc ? min(150, (TFT_W - 16 - ZN_LBL_W - UI_SB_W - ZN_WIE_W) / nc) : 0;
    tft.setTextColor(C_TEXT_DIM);
    tft.setCursor(TFT_W - UI_SB_W - ZN_WIE_W + 4, y + 4); tft.print("gebruikers");
    for (int i = 0; i < nc; i++) {   // kop: computers
        char lbl[40]; io_deel_comp_label(_sl_comp_op(i), lbl, sizeof(lbl));
        int maxc = max(1, (cw - 6) / 6); if ((int)strlen(lbl) > maxc) lbl[maxc] = 0;
        tft.setCursor(8 + ZN_LBL_W + i * cw + 3, y + 4); tft.print(lbl);
    }
    int top = y + 16;
    if (!nz) { tft.setCursor(10, top + 8); tft.print("Nog geen sloten. Noem een uitgang **SLOT of **SLOT_<zone>."); sl_max_scroll = 0; return; }
    int y0 = top - sl_scroll;
    for (int i = 0; i < nz; i++) {
        int z = _sl_zone_op(i, true), ry = y0 + i * TF_RIJ;
        if (ry + TF_RIJ <= top || ry >= NAV_Y) continue;
        char zl[SLOT_NAAM_LEN]; slot_zone_label(z, zl, sizeof(zl));
        char t[24]; if (z) snprintf(t, sizeof(t), "%d %s", z, zl); else snprintf(t, sizeof(t), "%s", zl);
        ui_knop(8, ry, ZN_LBL_W - 6, TF_RIJ - 6, t, C_SURFACE, C_CYAN);
        for (int j = 0; j < nc; j++) {
            int c = _sl_comp_op(j);
            bool aan = z == 0 || ((slot_comp_zones_eff(c) >> z) & 1);
            ui_knop(8 + ZN_LBL_W + j * cw, ry, cw - 6, TF_RIJ - 6, z == 0 ? "altijd" : (aan ? "JA" : "-"),
                    aan ? (z == 0 ? C_SURFACE2 : C_GREEN) : C_SURFACE2, aan && z ? C_BG : C_TEXT_DIM);
        }
        int n = 0; for (int g = 0; g < gast_pin_cnt; g++) if ((gast_pin[g].sl_zones >> z) & 1) n++;
        char wt[12]; snprintf(wt, sizeof(wt), "WIE (%d)", n);
        ui_knop(TFT_W - UI_SB_W - ZN_WIE_W, ry, ZN_WIE_W - 6, TF_RIJ - 6, wt, C_SURFACE2, C_CYAN);
    }
    sl_max_scroll = max(0, top + nz * TF_RIJ - (int)NAV_Y);
    sl_scroll = constrain(sl_scroll, 0, sl_max_scroll);
    if (sl_max_scroll > 0) ui_scrollbar(TFT_W - UI_SB_W, top, NAV_Y - top, sl_scroll, sl_max_scroll);
}

static void _tf_reset() {
    tf_idx = -1; tf_soort = SLOT_T_ALTIJD; tf_aan = 1; tf_zones = 0; tf_deuren = 0;
    uint32_t nu = (uint32_t)time(nullptr);
    tf_van = ntp_synced() ? nu - nu % 3600 : 0; tf_tot = tf_van ? tf_van + 2 * 86400 : 0; tf_aantal = 1;
}
static void _tf_laad(int g) {
    _tf_reset();
    if (g < 0 || g >= gast_pin_cnt) return;
    const GastPin& u = gast_pin[g];
    tf_idx = g; tf_soort = u.sl_soort; tf_aan = u.sl_aan; tf_zones = u.sl_zones; tf_deuren = u.sl_deuren;
    if (u.sl_van) tf_van = u.sl_van;
    if (u.sl_tot) tf_tot = u.sl_tot;
    tf_aantal = u.sl_aantal ? u.sl_aantal : 1;
}

static void _tf_veld(int x, int y, int w, const char* lbl, const char* waarde, bool leeg) {
    tft.fillRoundRect(x, y, w, TF_RIJ - 6, 5, C_SURFACE);
    tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM);
    tft.setCursor(x + 8, y + (TF_RIJ - 6 - 8) / 2); tft.print(lbl);
    tft.setTextSize(2); tft.setTextColor(leeg ? C_DARK_GRAY : C_TEXT);
    tft.setCursor(x + 8 + (strlen(lbl) + 1) * 6, y + (TF_RIJ - 6 - 16) / 2); tft.print(waarde);
}

// Knoppen (zones of deuren) in rijen: label links (TF_LBL_W), dan max `per` knoppen per rij
#define TF_LBL_W 84
#define TF_KNOP_W 96   // PROFIEL / PAUZE (7 tekens x 12 px past)
static int _tf_per_rij() { return max(1, (TFT_W - 16 - TF_LBL_W) / 112); }
static int _tf_deur_rijen() { int n = slot_aantal(); return n ? (n + _tf_per_rij() - 1) / _tf_per_rij() : 0; }
static int _tf_zone_rijen() { int n = _sl_zone_aantal(true); return n ? (n + _tf_per_rij() - 1) / _tf_per_rij() : 0; }
static int _tf_lijst_top() {
    if (tf_idx < 0) return TF_Y0 + 30;
    return TF_Y0 + (4 + max(1, _tf_zone_rijen()) + max(1, _tf_deur_rijen())) * TF_RIJ + 4;
}
static void _tf_knoppen(int y, bool zones) {
    int n = zones ? _sl_zone_aantal(true) : slot_aantal(), per = _tf_per_rij();
    int bw = (TFT_W - 16 - TF_LBL_W) / per;
    tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM); tft.setCursor(10, y + 14); tft.print(zones ? "ZONES:" : "LOS SLOT:");
    if (!n) { tft.setCursor(8 + TF_LBL_W, y + 14); tft.print("-"); return; }
    for (int i = 0; i < n; i++) {
        int bx = 8 + TF_LBL_W + (i % per) * bw, by = y + (i / per) * TF_RIJ;
        char lbl[SLOT_NAAM_LEN + 8]; bool aan, via = false;
        if (zones) { int z = _sl_zone_op(i, true); slot_zone_label(z, lbl, sizeof(lbl)); aan = (tf_zones >> z) & 1; }
        else { int id = slot_id_op(i); slot_label(id, lbl, sizeof(lbl)); aan = (tf_deuren >> (id - 1)) & 1; via = !aan && ((tf_zones >> slot_zone(id)) & 1); }
        int maxc = max(1, (bw - 14) / 6); if ((int)strlen(lbl) > maxc) lbl[maxc] = 0;
        uint16_t bg = aan ? C_GREEN : (via ? C_SURFACE3 : C_SURFACE2);
        ui_rrect_gevuld(bx, by, bw - 6, TF_RIJ - 6, bg);
        tft.setTextSize(1); tft.setTextColor(aan ? C_BG : (via ? C_GREEN : C_TEXT));
        tft.setCursor(bx + (bw - 6 - (int)strlen(lbl) * 6) / 2, by + (TF_RIJ - 6 - 8) / 2); tft.print(lbl);
    }
}

static void _sl_codes_teken() {
    if (!_sl_mag_beheren() || _sl_is_slave()) {
        int y = CONTENT_Y + SL_HDR_H + 20;
        tft.setTextSize(2); tft.setTextColor(C_TEXT);
        tft.setCursor(16, y); tft.print(_sl_is_slave() ? "Gebruikers beheer je op de hoofdcomputer." : "Gebruikers beheren vraagt de pincode.");
        tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM);
        tft.setCursor(16, y + 30); tft.print("Open dit scherm via CONFIG > BOOT > SLOTEN (na de pincode),");
        tft.setCursor(16, y + 44); tft.print("of in de webapp / BKOS Online: INSTELL. > TOEGANG.");
        if (!_sl_is_slave()) ui_knop(16, y + 70, 220, 44, "NAAR CONFIG", C_SURFACE2, C_CYAN);
        return;
    }
    int y = TF_Y0, hw = (TFT_W - 24) / 2;
    if (tf_idx < 0 || tf_idx >= gast_pin_cnt) {
        tf_idx = -1;
        tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM);
        tft.setCursor(10, y + 2); tft.print("Tik op een gebruiker: kies zijn zones en/of losse sloten. De pincode van de eigenaar opent alles.");
        tft.setCursor(10, y + 14); tft.print("Gebruikers (4-cijferige pincodes van BKOS Offline) maak je in CONFIG > BOOT > GASTEN of in de webapp.");
    } else {
        const GastPin& u = gast_pin[tf_idx];
        char t[GAST_NAAM_LEN + 24]; snprintf(t, sizeof(t), "%s  (%s)", u.naam[0] ? u.naam : u.code, niveau_naam(u.niveau));
        tft.fillRoundRect(8, y, TFT_W - 16, TF_RIJ - 6, 5, C_SURFACE3);
        tft.setTextSize(2); tft.setTextColor(C_CYAN); tft.setCursor(16, y + 9); tft.print(t);
        y += TF_RIJ;
        int pw = (TFT_W - 16 - 3 * 6) / 4;
        for (int i = 0; i < SLOT_T_SOORTEN; i++) {
            bool sel = (tf_soort == i);
            ui_knop(8 + i * (pw + 6), y, pw, TF_RIJ - 6, slot_soort_naam(i), sel ? C_CYAN : C_SURFACE2, sel ? C_BG : C_TEXT);
        }
        y += TF_RIJ;
        if (tf_soort == SLOT_T_PERIODE) {
            char a[16], b[16]; slot_tijd_tekst(tf_van, a, sizeof(a)); slot_tijd_tekst(tf_tot, b, sizeof(b));
            _tf_veld(8, y, hw, "Van:", ntp_synced() ? a : "klok onbekend", !tf_van);
            _tf_veld(16 + hw, y, hw, "Tot:", ntp_synced() ? b : "klok onbekend", !tf_tot);
        } else if (tf_soort == SLOT_T_AANTAL) {
            char t2[24]; snprintf(t2, sizeof(t2), "%u keer openen", tf_aantal);
            _tf_veld(8, y, TFT_W - 16 - 2 * 70, "Aantal:", t2, false);
            ui_knop(TFT_W - 8 - 2 * 64 - 6, y, 64, TF_RIJ - 6, "-", C_SURFACE2, C_TEXT);
            ui_knop(TFT_W - 8 - 64, y, 64, TF_RIJ - 6, "+", C_SURFACE2, C_TEXT);
        } else {
            tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM); tft.setCursor(12, y + 14);
            tft.print(tf_soort == SLOT_T_DICHT ? "Mag alleen afsluiten, nooit openen." : "Mag altijd openen en afsluiten.");
        }
        y += TF_RIJ;
        _tf_knoppen(y, true);  y += max(1, _tf_zone_rijen()) * TF_RIJ;
        _tf_knoppen(y, false); y += max(1, _tf_deur_rijen()) * TF_RIJ;
        int aw = TFT_W - 16 - 130 - 8;
        ui_knop(8, y, aw, TF_RIJ - 4, "OPSLAAN", C_CYAN, C_BG);
        ui_knop(16 + aw, y, 130, TF_RIJ - 4, "SLUITEN", C_SURFACE3, C_TEXT);
    }
    int top = _tf_lijst_top();
    int y0 = top - sl_scroll;
    if (!gast_pin_cnt) {
        tft.setTextSize(1); tft.setTextColor(C_DARK_GRAY); tft.setCursor(14, y0 + 6);
        tft.print("Nog geen gebruikers. Maak ze in CONFIG > BOOT > GASTEN (pincode van 4 cijfers).");
    }
    for (int i = 0; i < gast_pin_cnt; i++) {
        int ry = y0 + i * 40;
        if (ry + 40 <= top || ry >= NAV_Y) continue;
        const GastPin& u = gast_pin[i];
        bool prof = slot_modus == SLOT_M_PROFIEL && slot_profiel == i, heeft = u.sl_zones || u.sl_deuren;
        tft.fillRect(8, ry, TFT_W - 16, 36, (tf_idx == i) ? C_SURFACE3 : ((i % 2) ? C_BG : C_SURFACE));
        tft.setTextSize(2); tft.setTextColor(!heeft ? C_TEXT_DIM : (u.sl_aan ? C_CYAN : C_AMBER));
        tft.setCursor(14, ry + 10); tft.print(u.naam[0] ? u.naam : u.code);
        char oms[80]; slot_toegang_omschrijving(i, oms, sizeof(oms));
        if (strlen(oms) > 44) oms[44] = 0;
        tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM); tft.setCursor(200, ry + 14); tft.print(oms);
        int bx = TFT_W - 16 - TF_KNOP_W;
        if (heeft) {
            ui_knop(bx - TF_KNOP_W - 6, ry + 3, TF_KNOP_W, 30, "PROFIEL", prof ? C_CYAN : C_SURFACE2, prof ? C_BG : C_TEXT);
            ui_knop(bx, ry + 3, TF_KNOP_W, 30, u.sl_aan ? "PAUZE" : "AAN", C_SURFACE2, C_TEXT);
        }
    }
    sl_max_scroll = max(0, top + gast_pin_cnt * 40 - (int)NAV_Y);
    sl_scroll = constrain(sl_scroll, 0, sl_max_scroll);
}

// "WIE MAG": gebruikers aanvinken bij een zone of deur (twee kanten van dezelfde gegevens als tab GEBRUIKERS)
static void _sl_wie_teken() {
    int y = CONTENT_Y + 8;
    char nm[SLOT_NAAM_LEN + 8];
    if (sl_wie == 1) slot_zone_label(sl_wie_nr, nm, sizeof(nm)); else slot_label(sl_wie_nr, nm, sizeof(nm));
    char t[48]; snprintf(t, sizeof(t), "WIE MAG %s %s", sl_wie == 1 ? "ZONE" : "SLOT", nm);
    tft.setTextSize(2); tft.setTextColor(C_CYAN); tft.setCursor(12, y + 10); tft.print(t);
    ui_knop(TFT_W - 16 - 130, y, 130, 36, "KLAAR", C_CYAN, C_BG);
    tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM); tft.setCursor(12, y + 42);
    tft.print("De eigenaar (hoofdpincode) mag altijd alles. Soort/periode per gebruiker: tab GEBRUIKERS.");
    int top = y + 58, y0 = top - sl_scroll;
    if (!gast_pin_cnt) { tft.setCursor(12, top + 8); tft.print("Nog geen gebruikers: CONFIG > BOOT > GASTEN."); sl_max_scroll = 0; return; }
    for (int i = 0; i < gast_pin_cnt; i++) {
        int ry = y0 + i * 44;
        if (ry + 44 <= top || ry >= NAV_Y) continue;
        const GastPin& u = gast_pin[i];
        bool aan, via = false;
        if (sl_wie == 1) aan = (u.sl_zones >> sl_wie_nr) & 1;
        else { aan = (u.sl_deuren >> (sl_wie_nr - 1)) & 1; via = !aan && ((u.sl_zones >> slot_zone(sl_wie_nr)) & 1); }
        tft.fillRect(8, ry, TFT_W - 16, 40, (i % 2) ? C_BG : C_SURFACE);
        tft.setTextSize(2); tft.setTextColor(C_TEXT); tft.setCursor(16, ry + 12); tft.print(u.naam[0] ? u.naam : u.code);
        tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM); tft.setCursor(260, ry + 16); tft.print(niveau_naam(u.niveau));
        ui_knop(TFT_W - 16 - UI_SB_W - 150, ry + 3, 150, 34, aan ? "MAG" : (via ? "VIA ZONE" : "-"),
                aan ? C_GREEN : C_SURFACE2, aan ? C_BG : (via ? C_GREEN : C_TEXT_DIM));
    }
    sl_max_scroll = max(0, top + gast_pin_cnt * 44 - (int)NAV_Y);
    sl_scroll = constrain(sl_scroll, 0, sl_max_scroll);
    if (sl_max_scroll > 0) ui_scrollbar(TFT_W - UI_SB_W, top, NAV_Y - top, sl_scroll, sl_max_scroll);
}
static void _sl_wie_run(int x, int y) {
    int yk = CONTENT_Y + 8, top = yk + 58;
    if (y >= yk && y < yk + 36 && x >= TFT_W - 16 - 130) { sl_wie = 0; sl_scroll = 0; scherm_bouwen = true; return; }
    if (y < top || y >= NAV_Y) return;
    if (sl_max_scroll > 0 && x >= TFT_W - UI_SB_W) {
        int dir = ui_scrollbar_klik(x, y, TFT_W - UI_SB_W, top, NAV_Y - top);
        if (dir) { sl_scroll = constrain(sl_scroll + dir * 44, 0, sl_max_scroll); scherm_bouwen = true; }
        return;
    }
    int i = (y - top + sl_scroll) / 44;
    if (i < 0 || i >= gast_pin_cnt || x < TFT_W - 16 - UI_SB_W - 150) return;
    const GastPin& u = gast_pin[i];
    bool aan = sl_wie == 1 ? ((u.sl_zones >> sl_wie_nr) & 1) : ((u.sl_deuren >> (sl_wie_nr - 1)) & 1);
    if (!slot_gebr_bit(i, sl_wie == 1, sl_wie_nr, !aan)) _sl_flits("Opslaan mislukt (opslag vol?)", true);
    if (tf_idx == i) _tf_laad(i);
    scherm_bouwen = true;
}
#elif SL_ZONES_HIER
// Klein bord: modus wisselen + welke zones dit scherm zonder code opent. Koppelen gebeurt op de master/webapp.
static void _sl_knop_k(int x, int y, int w, int h, const char* t, uint16_t bg, uint16_t fg) {
    if ((int)strlen(t) * 12 + 8 <= w) { ui_knop(x, y, w, h, t, bg, fg); return; }
    tft.fillRoundRect(x, y, w, h, 6, bg);
    tft.setTextSize(1); tft.setTextColor(fg);
    tft.setCursor(x + (w - (int)strlen(t) * 6) / 2, y + (h - 8) / 2); tft.print(t);
}
static int _sl_kz_top() { return CONTENT_Y + SL_HDR_H + 6 + SL_KNOP_H + 4 + 3 * 12 + 4; }
static void _sl_zones_teken() {
    int y = CONTENT_Y + SL_HDR_H + 6, bw = (TFT_W - 16 - 2 * 6) / 3, md = slot_modus_eff();
    bool slave = _sl_is_slave();
    for (int m = 0; m < SLOT_M_N; m++) {
        bool sel = md == m;
        _sl_knop_k(8 + m * (bw + 6), y, bw, SL_KNOP_H, m == SLOT_M_ALLES ? "ALLE TOEGANG" : slot_modus_naam(m), sel ? C_CYAN : C_SURFACE2, sel ? C_BG : (slave ? C_TEXT : C_DARK_GRAY));
    }
    y += SL_KNOP_H + 4;
    tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM);
    const char* r1; const char* r2; const char* r3;
    if (!slave)                    { r1 = "Klein scherm zonder hoofdcomputer:"; r2 = "alle toegang (codes alleen op 7-inch)."; r3 = ""; }
    else if (!slot_volgt_master()) { r1 = "Hoofdcomputer niet bereikbaar:"; r2 = "eigen deuren met de laatste zones."; r3 = "Pincode eigenaar werkt hier ook."; }
    else                           { r1 = "Wisselen: pincode eigenaar."; r2 = "Zones koppelen: op de hoofdcomputer"; r3 = "of in de webapp (INSTELL. > TOEGANG)."; }
    tft.setCursor(10, y);      tft.print(r1);
    tft.setCursor(10, y + 12); tft.print(r2);
    tft.setCursor(10, y + 24); tft.print(r3);
    int top = _sl_kz_top(), rh = 18;
    // kop: deze computer
    char lbl[40]; io_deel_comp_label(io_eigen_comp != IO_DEEL_ONBEKEND ? io_eigen_comp : 0, lbl, sizeof(lbl));
    uint8_t ec = io_eigen_comp;
    uint32_t cz = slot_comp_zones_eff(ec), g = slot_zones_in_gebruik() | cz | 1;
    int y0 = top - sl_scroll, n = 0;
    tft.setTextColor(C_TEXT);
    if (y0 >= top) { tft.setCursor(10, y0 + 4); tft.print(lbl); tft.print(" opent zonder code:"); }
    n++;
    for (int z = 0; z <= SLOT_ZONE_MAX; z++) {
        if (!((g >> z) & 1)) continue;
        int ry = y0 + n * rh; n++;
        if (ry < top || ry + rh > NAV_Y) continue;
        char zl[SLOT_NAAM_LEN]; slot_zone_label(z, zl, sizeof(zl));
        bool ja = slot_comp_mag_open(md, z, cz, slot_profiel_zones());
        tft.fillRect(8, ry, TFT_W - 16 - UI_SB_W, rh - 2, (n % 2) ? C_SURFACE : C_BG);
        tft.setTextColor(C_CYAN); tft.setCursor(14, ry + 4);
        if (z) { tft.print(z); tft.print(" "); }
        tft.print(zl);
        const char* a = ja ? (z == 0 ? "altijd" : "zonder code") : "met code";
        tft.setTextColor(ja ? C_GREEN : C_TEXT_DIM);
        tft.setCursor(TFT_W - 16 - UI_SB_W - strlen(a) * 6, ry + 4); tft.print(a);
    }
    sl_max_scroll = max(0, top + n * rh - (int)NAV_Y);
    sl_scroll = constrain(sl_scroll, 0, sl_max_scroll);
    if (sl_max_scroll > 0) ui_scrollbar(TFT_W - UI_SB_W, top, NAV_Y - top, sl_scroll, sl_max_scroll);
}
#else
static void _sl_toegang_teken() {
    int y = CONTENT_Y + SL_HDR_H + 20;
    tft.setTextSize(1); tft.setTextColor(C_TEXT);
    tft.setCursor(10, y);      tft.print("Zones, modi en codes voor anderen");
    tft.setCursor(10, y + 14); tft.print("zijn er alleen op de 7-inch (master).");
}
#endif

// ─── Overzicht (lang drukken op een slotknop, wens Brendan .9): alleen grote knoppen, één per slot ─────
// Tik = wissel (met het pincodescherm als het moet). Namen, zones en codes beheren: CONFIG > BOOT > SLOTEN.
#define SO_GAP  8
#define SO_COLS (TFT_W >= 700 ? 4 : (TFT_W >= 400 ? 3 : 2))
#define SO_H    (TFT_W >= 700 ? 112 : (TFT_H >= 400 ? 96 : 76))
#define SO_TOP  (CONTENT_Y + 8)
static int _so_w() { return (TFT_W - 16 - UI_SB_W - (SO_COLS - 1) * SO_GAP) / SO_COLS; }
static void _so_teken() {
    int n = slot_aantal(), w = _so_w(), y0 = SO_TOP - sl_scroll;
    tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM);
    if (!n) {
        tft.setCursor(12, SO_TOP + 8); tft.print("Nog geen sloten. Noem een uitgang **SLOT of **SLOT_<zone>.");
        sl_max_scroll = 0; return;
    }
    for (int i = 0; i < n; i++) {
        int id = slot_id_op(i), x = 8 + (i % SO_COLS) * (w + SO_GAP), y = y0 + (i / SO_COLS) * (SO_H + SO_GAP);
        if (y + SO_H <= CONTENT_Y || y >= NAV_Y) continue;
        bool d = slot_is_dicht(id), let = slot_waarschuwing(id);
        tft.fillRoundRect(x, y, w, SO_H, 10, C_SURFACE);
        uint16_t rk = slot_staat_kleur(d ? 3 : 1, let);
        tft.drawRoundRect(x, y, w, SO_H, 10, rk); tft.drawRoundRect(x + 1, y + 1, w - 2, SO_H - 2, 9, rk);
        char lbl[SLOT_NAAM_LEN + 8]; slot_label(id, lbl, sizeof(lbl));
        slot_knop_inhoud(x, y, w, SO_H, d ? 3 : 1, let, slot_scherm_mag_open(id), lbl, C_TEXT);
    }
    int inhoud = ((n + SO_COLS - 1) / SO_COLS) * (SO_H + SO_GAP);
    sl_max_scroll = max(0, SO_TOP + inhoud + 16 - (int)NAV_Y);
    sl_scroll = constrain(sl_scroll, 0, sl_max_scroll);
    if (sl_max_scroll > 0) ui_scrollbar(TFT_W - UI_SB_W, CONTENT_Y, NAV_Y - CONTENT_Y, sl_scroll, sl_max_scroll);
    else if (SO_TOP + inhoud + 12 < NAV_Y) {
        tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM); tft.setCursor(12, NAV_Y - 14);
        tft.print(TFT_W >= 700 ? "Tik = open/dicht. Lampje groen: zonder code, rood: code nodig. Beheer: CONFIG > BOOT > SLOTEN."
                               : "Tik = open/dicht. Groen: zonder code, rood: code.");
    }
}
static void _so_run(int x, int y) {
    if (sl_max_scroll > 0 && x >= TFT_W - UI_SB_W) {
        int dir = ui_scrollbar_klik(x, y, TFT_W - UI_SB_W, CONTENT_Y, NAV_Y - CONTENT_Y);
        if (dir) { sl_scroll = constrain(sl_scroll + dir * (SO_H + SO_GAP), 0, sl_max_scroll); scherm_bouwen = true; }
        return;
    }
    int w = _so_w(), rx = x - 8, ry = y - SO_TOP + sl_scroll;
    if (rx < 0 || ry < 0 || rx % (w + SO_GAP) >= w || ry % (SO_H + SO_GAP) >= SO_H) return;
    int c = rx / (w + SO_GAP), i = (ry / (SO_H + SO_GAP)) * SO_COLS + c;
    if (c >= SO_COLS || i >= slot_aantal()) return;
    slot_knop_wissel(SLOT_ZONES_ALLE, slot_id_op(i));
    if (!slot_pin_wacht) scherm_bouwen = true;
}

static uint32_t _sl_som_nu() { return slot_status_som() ^ ((uint32_t)gast_pin_cnt << 8) ^ ((uint32_t)slot_profiel << 20); }

void screen_slot_teken() {
    if (sl_kb) { screen_config_toetsenbord_teken(); nav_bar_teken(); return; }
    tft.fillRect(0, CONTENT_Y, TFT_W, NAV_Y - CONTENT_Y, C_BG);
    if (!sl_beheer) _so_teken(); else
#if SL_BEHEER_HIER
    if (sl_wie) _sl_wie_teken(); else
    if (sl_tab == 0) _sl_overzicht_teken(); else if (sl_tab == 1) _sl_zones_teken(); else _sl_codes_teken();
#elif SL_ZONES_HIER
    if (sl_tab == 0) _sl_overzicht_teken(); else _sl_zones_teken();
#else
    if (sl_tab == 0) _sl_overzicht_teken(); else _sl_toegang_teken();
#endif
#if SL_BEHEER_HIER
    if (sl_beheer && !sl_wie) _sl_header();   // na de lijst: gescrolde rijen lopen niet over de kop
#else
    if (sl_beheer) _sl_header();
#endif
    _sl_flits_teken();
    sb_scherm_teken("SLOTEN", C_CYAN);
    nav_bar_teken();
    sl_som = _sl_som_nu();
    for (int i = 0; i < SLOT_DEUR_MAX; i++) { int id = slot_id_op(i); if (!id) break; sl_som = sl_som * 31 + (uint32_t)(slot_voeler(id) + 1); }
}

// ─── Toetsenbord klaar ───────────────────────────────────────────────────────
static void _sl_kb_klaar() {
    const char* in = cfg_invoer;
    switch (sl_kb) {
    case 1:
        _sl_flits(slot_deur_naam_zet(sl_kb_nr, in) ? "Naam opgeslagen" : "Opslaan mislukt (opslag vol?)", false);
        break;
#if SL_BEHEER_HIER
    case 4: case 5: {
        uint32_t t = slot_tijd_invoer(in);
        if (!t) _sl_flits("Typ DDMMUUMM, bv. 31121430 = 31 dec 14:30", true);
        else if (sl_kb == 4) tf_van = t; else tf_tot = t;
        break;
    }
    case 6: { long a = atol(in); if (a >= 1 && a <= 999) tf_aantal = (uint16_t)a; break; }
    case 10: _sl_flits(slot_zone_naam_zet(sl_kb_nr, in) ? "Zonenaam opgeslagen" : "Opslaan mislukt", false); break;
#endif
#if SL_ZONES_HIER
    case 8:   // pincode eigenaar gegeven → modus (PROFIEL: nu de code van de gebruiker)
        snprintf(sl_eig_pin, sizeof(sl_eig_pin), "%s", in);
        if (sl_kb_nr == SLOT_M_PROFIEL) { _sl_kb_open(9, SLOT_M_PROFIEL, "", "Pincode gebruiker:", true, true); return; }
        _sl_uitkomst(slot_modus_scherm(sl_kb_nr, sl_eig_pin, ""), 0, 0, 0, 0);
        sl_eig_pin[0] = 0;
        break;
    case 9: {
        int u = slot_modus_scherm(SLOT_M_PROFIEL, sl_eig_pin, in);
        sl_eig_pin[0] = 0;
        _sl_uitkomst(u, 0, 0, 0, 0);
        if (u == SLOT_U_OK) _sl_flits("Modus PROFIEL", false);
        break;
    }
#endif
    }
}

// ─── Aanraken ────────────────────────────────────────────────────────────────
static void _sl_overzicht_run(int x, int y) {
    int yk = CONTENT_Y + SL_HDR_H + 6, hw = (TFT_W - 24) / 2;
    if (y >= yk && y < yk + SL_KNOP_H) {
        if (!slot_aantal()) return;
        if (x < 8 + hw + 4) _sk_actie(SLOT_ZONES_ALLE, 0, true, "");
        else if (slot_staat_alle() != 1) _sk_actie(SLOT_ZONES_ALLE, 0, false, "");
        return;
    }
    int top = _sl_lijst_top();
    if (y < top || y >= NAV_Y) return;
    if (sl_max_scroll > 0 && x >= TFT_W - UI_SB_W) {
        int dir = ui_scrollbar_klik(x, y, TFT_W - UI_SB_W, top, NAV_Y - top);
        if (dir) { sl_scroll = constrain(sl_scroll + dir * 40, 0, sl_max_scroll); scherm_bouwen = true; }
        return;
    }
    int i = (y - top + sl_scroll) / SL_RIJ_H;
    if (i < 0 || i >= slot_aantal()) return;
    int id = slot_id_op(i);
    if (x >= TFT_W - 16 - SL_PIL_W) {   // DICHT altijd; OPEN volgens modus/zones, anders code
#if SL_BEHEER_HIER
        if (_sl_mag_beheren() && !_sl_is_slave()) { sl_wie = 2; sl_wie_nr = id; sl_scroll = 0; scherm_bouwen = true; return; }
#endif
        slot_knop_wissel(SLOT_ZONES_ALLE, id);
    } else if (x >= 50 && x < TFT_W - 16 - SL_PIL_W - 10) {
        if (!_sl_mag_beheren()) { _sl_flits("Naam wijzigen: via CONFIG > BOOT > SLOTEN (pincode)", true); scherm_bouwen = true; return; }
        if (_sl_is_slave()) { _sl_flits("Namen wijzig je op de hoofdcomputer (master)", true); scherm_bouwen = true; return; }
        char lbl[24]; snprintf(lbl, sizeof(lbl), "Naam deur %d:", id);
        char huidig[SLOT_NAAM_LEN] = ""; if (slot_deur) snprintf(huidig, sizeof(huidig), "%s", slot_deur[id - 1].naam);
        _sl_kb_open(1, id, huidig, lbl, false, false);
    }
}

#if SL_ZONES_HIER
static void _sl_modus_kies(int m) {
    if (m == slot_modus && m != SLOT_M_PROFIEL) return;
    if (!config_ontgrendeld) { _sl_kb_open(8, m, "", "Pincode eigenaar:", true, true); return; }
    sl_eig_pin[0] = 0;
    if (m == SLOT_M_PROFIEL) { _sl_kb_open(9, m, "", "Code gebruiker / pincode:", true, true); return; }
    _sl_uitkomst(slot_modus_scherm(m, "", ""), 0, 0, 0, 0);
}
#endif
#if !SL_BEHEER_HIER && SL_ZONES_HIER
static void _sl_zones_run(int x, int y) {
    int yk = CONTENT_Y + SL_HDR_H + 6, bw = (TFT_W - 16 - 2 * 6) / 3;
    if (y >= yk && y < yk + SL_KNOP_H) {
        if (!_sl_is_slave()) { _sl_flits("Modi alleen met een 7-inch hoofdcomputer", true); scherm_bouwen = true; return; }
        int m = (x - 8) / (bw + 6);
        if (m >= 0 && m < SLOT_M_N) _sl_modus_kies(m);
        return;
    }
    int top = _sl_kz_top();
    if (sl_max_scroll > 0 && x >= TFT_W - UI_SB_W && y >= top && y < NAV_Y) {
        int dir = ui_scrollbar_klik(x, y, TFT_W - UI_SB_W, top, NAV_Y - top);
        if (dir) { sl_scroll = constrain(sl_scroll + dir * 40, 0, sl_max_scroll); scherm_bouwen = true; }
    }
}
#endif
#if SL_BEHEER_HIER

static void _sl_zones_run(int x, int y) {
    int yk = CONTENT_Y + SL_HDR_H + 6, bw = (TFT_W - 16 - 2 * 6) / 3;
    if (y >= yk && y < yk + SL_KNOP_H) { int m = (x - 8) / (bw + 6); if (m >= 0 && m < SLOT_M_N) _sl_modus_kies(m); return; }
    if (_sl_is_slave()) return;
    int top = yk + SL_KNOP_H + 4 + 16 + 16;
    if (y < top || y >= NAV_Y) return;
    if (sl_max_scroll > 0 && x >= TFT_W - UI_SB_W) {
        int dir = ui_scrollbar_klik(x, y, TFT_W - UI_SB_W, top, NAV_Y - top);
        if (dir) { sl_scroll = constrain(sl_scroll + dir * 40, 0, sl_max_scroll); scherm_bouwen = true; }
        return;
    }
    int i = (y - top + sl_scroll) / TF_RIJ, z = _sl_zone_op(i, true);
    if (z < 0) return;
    if (!_sl_mag_beheren()) { _sl_flits("Zones wijzigen: via CONFIG > BOOT > SLOTEN (pincode)", true); scherm_bouwen = true; return; }
    if (x < 8 + ZN_LBL_W) {
        char lbl[24]; snprintf(lbl, sizeof(lbl), z ? "Naam zone %d:" : "Naam algemene zone:", z);
        char zl[SLOT_NAAM_LEN]; slot_zone_label(z, zl, sizeof(zl));
        _sl_kb_open(10, z, strncmp(zl, "zone ", 5) && strcmp(zl, "algemeen") ? zl : "", lbl, false, false);
        return;
    }
    if (x >= TFT_W - UI_SB_W - ZN_WIE_W) { sl_wie = 1; sl_wie_nr = z; sl_scroll = 0; scherm_bouwen = true; return; }
    int nc = _sl_comp_aantal(); if (!nc || !z) return;
    int cw = min(150, (TFT_W - 16 - ZN_LBL_W - UI_SB_W - ZN_WIE_W) / nc), j = (x - 8 - ZN_LBL_W) / cw;
    int c = _sl_comp_op(j);
    if (c < 0) return;
    slot_comp_zones_zet(c, slot_comp_zones_eff(c) ^ (1ul << z));
    scherm_bouwen = true;
}

static void _sl_codes_run(int x, int y) {
    if (!_sl_mag_beheren() || _sl_is_slave()) {
        int yb = CONTENT_Y + SL_HDR_H + 20 + 70;
        if (!_sl_is_slave() && y >= yb && y < yb + 44 && x < 240) { actief_scherm = SCREEN_CONFIG; scherm_bouwen = true; }
        return;
    }
    int yy = TF_Y0, hw = (TFT_W - 24) / 2;
    if (tf_idx >= 0) {
        yy += TF_RIJ;
        if (y >= yy && y < yy + TF_RIJ - 6) {
            int pw = (TFT_W - 16 - 3 * 6) / 4, i = (x - 8) / (pw + 6);
            if (i >= 0 && i < SLOT_T_SOORTEN) { tf_soort = (uint8_t)i; scherm_bouwen = true; }
            return;
        }
        yy += TF_RIJ;
        if (y >= yy && y < yy + TF_RIJ - 6) {
            if (tf_soort == SLOT_T_PERIODE) {
                if (!ntp_synced()) { _sl_flits("Klok onbekend: eerst de tijd ophalen", true); scherm_bouwen = true; return; }
                if (x < 8 + hw) _sl_kb_open(4, 0, "", "Van DDMMUUMM:", true, false);
                else            _sl_kb_open(5, 0, "", "Tot DDMMUUMM:", true, false);
            } else if (tf_soort == SLOT_T_AANTAL) {
                if (x >= TFT_W - 8 - 64)                { if (tf_aantal < 999) tf_aantal++; scherm_bouwen = true; }
                else if (x >= TFT_W - 8 - 2 * 64 - 6)   { if (tf_aantal > 1) tf_aantal--; scherm_bouwen = true; }
                else { char t[8]; snprintf(t, sizeof(t), "%u", tf_aantal); _sl_kb_open(6, 0, t, "Aantal keer openen:", true, false); }
            }
            return;
        }
        yy += TF_RIJ;
        for (int deel = 0; deel < 2; deel++) {   // zones, dan losse sloten
            int rijen = max(1, deel ? _tf_deur_rijen() : _tf_zone_rijen());
            if (y >= yy && y < yy + rijen * TF_RIJ) {
                int per = _tf_per_rij(), bw = (TFT_W - 16 - TF_LBL_W) / per;
                if (x < 8 + TF_LBL_W) return;
                int i = ((y - yy) / TF_RIJ) * per + (x - 8 - TF_LBL_W) / bw;
                if (!deel) { int z = _sl_zone_op(i, true); if (z >= 0 && i < _sl_zone_aantal(true)) tf_zones ^= 1ul << z; }
                else if (i < slot_aantal()) { int id = slot_id_op(i); if (id) tf_deuren ^= 1ul << (id - 1); }
                scherm_bouwen = true;
                return;
            }
            yy += rijen * TF_RIJ;
        }
        if (y >= yy && y < yy + TF_RIJ - 4) {
            int aw = TFT_W - 16 - 130 - 8;
            if (x >= 16 + aw) { _tf_reset(); sl_scroll = 0; scherm_bouwen = true; return; }
            if (tf_soort == SLOT_T_PERIODE && (!tf_van || !tf_tot)) { _sl_flits("Periode: klok onbekend of geen van/tot", true); scherm_bouwen = true; return; }
            if (!slot_gebr_zet(tf_idx, tf_soort, tf_aan, tf_zones, tf_deuren, tf_van, tf_tot, tf_aantal))
                _sl_flits(tf_soort == SLOT_T_PERIODE ? slot_toegang_fout_tekst(7) : slot_toegang_fout_tekst(5), true);
            else _sl_flits("Opgeslagen", false);
            scherm_bouwen = true;
            return;
        }
    }
    int top = _tf_lijst_top();
    if (y < top || y >= NAV_Y) return;
    int i = (y - top + sl_scroll) / 40;
    if (i < 0 || i >= gast_pin_cnt) return;
    int bx = TFT_W - 16 - TF_KNOP_W;
    bool heeft = gast_pin[i].sl_zones || gast_pin[i].sl_deuren;
    if (heeft && x >= bx) {
        const GastPin& u = gast_pin[i];
        slot_gebr_zet(i, u.sl_soort, u.sl_aan ? 0 : 1, u.sl_zones, u.sl_deuren, u.sl_van, u.sl_tot, u.sl_aantal);
        if (tf_idx == i) tf_aan = gast_pin[i].sl_aan;
    } else if (heeft && x >= bx - TF_KNOP_W - 6) {   // dit profiel kiezen (eigenaar is al ingelogd via CONFIG)
        char b[40]; _sl_bron(b, sizeof(b));
        bool uit = slot_modus == SLOT_M_PROFIEL && slot_profiel == i;
        slot_modus_zet(uit ? SLOT_M_STANDAARD : SLOT_M_PROFIEL, i, b);
        _sl_flits(uit ? "Modus STANDAARD" : "Modus PROFIEL", false);
    } else if (tf_idx == i) { _tf_reset(); sl_scroll = 0; }
    else { _tf_laad(i); sl_scroll = 0; }
    scherm_bouwen = true;
}
#endif

void screen_slot_run(int x, int y, bool aanraking) {
    if (!aanraking) {
        // Periodiek: stand/voeler veranderd of antwoord van de master → opnieuw tekenen (max 2x/s)
        static unsigned long ms = 0;
        if (sl_kb || slot_pin_wacht || millis() - ms < 500) return;
        ms = millis();
        int u, reden, overg; uint32_t wacht;
        if (slot_antwoord(&u, &reden, &wacht, &overg)) {
            sl_wacht_antw = 0;
            if (u == SLOT_U_OK) _sl_flits("Gelukt", false);
            _sl_uitkomst(u == SLOT_U_PIN ? SLOT_U_CODE_FOUT : u, 0, overg, reden, wacht);
        } else if (sl_wacht_antw && millis() - sl_wacht_antw > 6000UL) {
            sl_wacht_antw = 0; _sl_flits("Geen antwoord van de hoofdcomputer", true);
        }
        uint32_t som = _sl_som_nu();
        for (int i = 0; i < SLOT_DEUR_MAX; i++) { int id = slot_id_op(i); if (!id) break; som = som * 31 + (uint32_t)(slot_voeler(id) + 1); }
        if (som != sl_som || (sl_flits_tot && sl_flits_tot < millis())) { if (sl_flits_tot < millis()) sl_flits_tot = 0; scherm_bouwen = true; }
        return;
    }
    if (sl_kb) {
        if (screen_config_toetsenbord_run(x, y)) {
            int oud = sl_kb;
            if (cfg_kb_opgeslagen) _sl_kb_klaar();
            if (sl_kb == oud) { sl_kb = 0; cfg_kb_numeriek = false; cfg_kb_wachtwoord = false; }
            scherm_bouwen = true;
        }
        return;
    }
    if (!sl_beheer) {   // overzicht: alleen knoppen
        if (sl_max_scroll > 0 && abs(hw_touch_drag_dy) >= 25) { sl_scroll = constrain(sl_scroll - hw_touch_drag_dy, 0, sl_max_scroll); scherm_bouwen = true; return; }
        _so_run(x, y);
        return;
    }
#if SL_BEHEER_HIER
    if (sl_wie) {
        if (sl_max_scroll > 0 && abs(hw_touch_drag_dy) >= 25) { sl_scroll = constrain(sl_scroll - hw_touch_drag_dy, 0, sl_max_scroll); scherm_bouwen = true; return; }
        _sl_wie_run(x, y); return;
    }
#endif
    if (y >= CONTENT_Y && y < CONTENT_Y + SL_HDR_H) {
        int i = (x - 6) / (SL_TAB_W + 6);
        if (i >= 0 && i < SL_TABS && i != sl_tab) {
            sl_tab = i; sl_scroll = 0;
#if SL_BEHEER_HIER
            if (i == 2 && tf_idx < 0) _tf_reset();
#endif
            scherm_bouwen = true;
        }
        return;
    }
    if (sl_max_scroll > 0 && abs(hw_touch_drag_dy) >= 25) {
        sl_scroll = constrain(sl_scroll - hw_touch_drag_dy, 0, sl_max_scroll);
        scherm_bouwen = true;
        return;
    }
#if SL_ZONES_HIER
    if (sl_tab == 0) _sl_overzicht_run(x, y); else if (sl_tab == 1) _sl_zones_run(x, y);
#if SL_BEHEER_HIER
    else _sl_codes_run(x, y);
#endif
#else
    if (sl_tab == 0) _sl_overzicht_run(x, y);
#endif
}
