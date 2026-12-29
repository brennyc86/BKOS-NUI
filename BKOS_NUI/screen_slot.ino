// screen_slot.ino — SLOTEN-scherm + hangslot in de statusbalk (0.2.261229.2). Zie screen_slot.h en slot.h.
#include "screen_slot.h"
#include "slot.h"
#include "screen_config.h"   // config-toetsenbord, config_ontgrendeld
#include "app_state.h"
#include "nav_bar.h"
#include "bkos_net.h"        // net_eigen_naam (bron in het logboek)
#include <time.h>

extern int hw_touch_drag_dy;

// Toegang beheren op het toestel zelf alleen op de S3 (groot scherm, ruime flash). Op de kleinere
// platforms gaat dat via de webapp; slotbediening en namen werken overal.
#define SL_BEHEER_HIER (PLATFORM_ESP32 && !PLATFORM_WROOM && !PLATFORM_CYD)

#define SL_HDR_H    32
#define SL_TAB_W    (TFT_W >= 480 ? 130 : 80)
#define SL_KNOP_H   40
#define SL_RIJ_H    54
#define SL_PIL_W    (TFT_W >= 480 ? 120 : 70)

static int  sl_tab = 0;                 // 0 = overzicht, 1 = toegang
static bool sl_beheer = false;          // geopend via CONFIG (pincode gegeven)
static int  sl_scroll = 0, sl_max_scroll = 0;
static unsigned long sl_flits_tot = 0;
static bool sl_flits_fout = false;
static char sl_flits[64] = "";
static uint32_t sl_som = 0;             // periodiek hertekenen als stand/voeler verandert

// Toetsenbord: 1 = slotnaam, 2 = naam persoon, 3 = code, 4 = van, 5 = tot, 6 = aantal
static int  sl_kb = 0;
static int  sl_kb_nr = 0;

// Formulier toegang
static int      tf_idx = -1;            // -1 = nieuw
static char     tf_naam[SLOT_PERSOON_LEN] = "";
static char     tf_code[SLOT_PIN_LEN + 1] = "";
static uint8_t  tf_soort = SLOT_T_ALTIJD;
static uint16_t tf_sloten = SLOT_ALLE_SLOTEN;
static uint32_t tf_van = 0, tf_tot = 0;
static uint16_t tf_aantal = 1;
static char     sl_nieuwe_code[48] = "";   // na aanmaken één keer tonen (daarna alleen nog als hash bewaard)

static void _sl_flits(const char* t, bool fout) {
    snprintf(sl_flits, sizeof(sl_flits), "%s", t); sl_flits_fout = fout;
    sl_flits_tot = millis() + (fout ? 4000 : 2500);
}
static bool _sl_mag_beheren() { return sl_beheer && config_ontgrendeld; }
static void _sl_bron(char* b, size_t n) { snprintf(b, n, "scherm %s", net_eigen_naam); }

void screen_slot_open(bool beheer) {
    sl_beheer = beheer; sl_tab = 0; sl_scroll = 0; sl_kb = 0;
    actief_scherm = SCREEN_SLOT; scherm_bouwen = true;
}

// ─── Hangslot in de statusbalk ───────────────────────────────────────────────
static bool sl_sb_vast = false;
void slot_sb_druk() { sl_sb_vast = true; }
void slot_sb_los(int dx, int dy) {
    if (!sl_sb_vast) return;
    sl_sb_vast = false;
    if (abs(dx) > 25 || abs(dy) > 25) return;   // geveegd: niets doen
    char b[40]; _sl_bron(b, sizeof(b));
    slot_alle_wissel(b);
    scherm_bouwen = true;
}
bool slot_sb_lang() {
    if (!sl_sb_vast) return false;
    sl_sb_vast = false;
    screen_slot_open(false);
    return true;
}

// ─── Tekenen ─────────────────────────────────────────────────────────────────
static void _sl_header() {
    tft.fillRect(0, CONTENT_Y, TFT_W, SL_HDR_H, C_SURFACE2);
    const char* tabs[2] = { "SLOTEN", "TOEGANG" };
    for (int i = 0; i < 2; i++) {
        int x = 6 + i * (SL_TAB_W + 6);
        bool act = (sl_tab == i);
        tft.fillRoundRect(x, CONTENT_Y + 3, SL_TAB_W, SL_HDR_H - 6, 5, act ? C_CYAN : C_SURFACE);
        tft.setTextSize(TFT_W >= 480 ? 2 : 1); tft.setTextColor(act ? C_BG : C_TEXT);
        int tw = strlen(tabs[i]) * (TFT_W >= 480 ? 12 : 6);
        tft.setCursor(x + (SL_TAB_W - tw) / 2, CONTENT_Y + (SL_HDR_H - (TFT_W >= 480 ? 16 : 8)) / 2);
        tft.print(tabs[i]);
    }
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
            "Nog geen slot gevonden.",
            "Noem een UITGANG in IO CONFIG **SLOT (of **SLOT_2, **SLOT_3 ...).",
            "Uitgang AAN = dicht, UIT = open: zonder stroom gaat het slot open.",
            "Voeler (optioneel): een INGANG met dezelfde naam, of met _v erachter",
            "(**SLOT_v, **SLOT_2_v). Actief = het slot zit echt dicht.",
        };
        for (int i = 0; i < 5; i++) { tft.setCursor(12, top + 6 + i * 16); tft.print(uitleg[i]); }
        sl_max_scroll = 0;
        return;
    }
    int y0 = top - sl_scroll;
    for (int i = 0; i < n; i++) {
        int nr = slot_nr_op(i);
        int ry = y0 + i * SL_RIJ_H;
        if (ry + SL_RIJ_H <= top || ry >= NAV_Y) continue;
        bool d = slot_dicht[nr], w = slot_waarschuwing(nr);
        int v = slot_voeler(nr);
        tft.fillRoundRect(8, ry, TFT_W - 16, SL_RIJ_H - 6, 6, (i % 2) ? C_BG : C_SURFACE);
        if (w) tft.drawRoundRect(8, ry, TFT_W - 16, SL_RIJ_H - 6, 6, C_RED_BRIGHT);
        slot_icoon(16, ry + (SL_RIJ_H - 6) / 2 + 2, d, w ? C_RED_BRIGHT : (d ? C_GREEN : C_AMBER), 2);
        char lbl[SLOT_NAAM_LEN + 8]; slot_label(nr, lbl, sizeof(lbl));
        tft.setTextSize(2); tft.setTextColor(C_TEXT);
        tft.setCursor(60, ry + 6); tft.print(lbl);
        tft.setTextSize(1);
        tft.setCursor(60, ry + 28);
        if (w)          { tft.setTextColor(C_RED_BRIGHT); tft.print("LET OP: moet dicht zijn, voeler bevestigt niet"); }
        else if (v < 0) { tft.setTextColor(C_TEXT_DIM);   tft.print(d ? "dicht (geen voeler)" : "open (geen voeler)"); }
        else if (v == 1){ tft.setTextColor(d ? C_GREEN : C_AMBER); tft.print(d ? "dicht, voeler bevestigt" : "open, maar voeler meldt dicht"); }
        else            { tft.setTextColor(d ? C_AMBER : C_TEXT_DIM); tft.print(d ? "dicht, voeler nog niet" : "open"); }
        int bx = TFT_W - 16 - SL_PIL_W;
        ui_knop(bx, ry + 6, SL_PIL_W, SL_RIJ_H - 18, d ? "OPEN" : "DICHT", d ? C_SURFACE3 : C_GREEN, d ? C_AMBER : C_BG);
    }
    int inhoud = n * SL_RIJ_H;
    sl_max_scroll = max(0, top + inhoud - (int)NAV_Y);
    sl_scroll = constrain(sl_scroll, 0, sl_max_scroll);
    if (sl_max_scroll > 0) ui_scrollbar(TFT_W - UI_SB_W, top, NAV_Y - top, sl_scroll, sl_max_scroll);
    if (!_sl_mag_beheren()) {
        tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM);
        if (top + inhoud + 14 < NAV_Y) { tft.setCursor(12, top + inhoud + 4); tft.print("Namen wijzigen: CONFIG > BOOT > SLOTEN (pincode). Tik op de naam."); }
    } else if (top + inhoud + 14 < NAV_Y) {
        tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM);
        tft.setCursor(12, top + inhoud + 4); tft.print("Tik op een naam om hem te wijzigen.");
    }
}

#if SL_BEHEER_HIER
// Formulier-indeling (alleen S3, 800x480)
#define TF_Y0      (CONTENT_Y + SL_HDR_H + 6)
#define TF_RIJ     40
#define TF_LIJST   (TF_Y0 + 5 * TF_RIJ + 4)

static void _tf_reset() {
    tf_idx = -1; tf_naam[0] = 0; tf_code[0] = 0; tf_soort = SLOT_T_ALTIJD; tf_sloten = SLOT_ALLE_SLOTEN;
    uint32_t nu = (uint32_t)time(nullptr);
    tf_van = ntp_synced() ? nu - nu % 3600 : 0; tf_tot = tf_van ? tf_van + 2 * 86400 : 0; tf_aantal = 1;
}

static void _tf_veld(int x, int y, int w, const char* lbl, const char* waarde, bool leeg) {
    tft.fillRoundRect(x, y, w, TF_RIJ - 6, 5, C_SURFACE);
    tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM);
    tft.setCursor(x + 8, y + (TF_RIJ - 6 - 8) / 2); tft.print(lbl);
    tft.setTextSize(2); tft.setTextColor(leeg ? C_DARK_GRAY : C_TEXT);
    tft.setCursor(x + 8 + (strlen(lbl) + 1) * 6, y + (TF_RIJ - 6 - 16) / 2); tft.print(waarde);
}

static void _sl_toegang_teken() {
    if (!_sl_mag_beheren()) {
        int y = CONTENT_Y + SL_HDR_H + 20;
        tft.setTextSize(2); tft.setTextColor(C_TEXT);
        tft.setCursor(16, y); tft.print("Toegang beheren vraagt de pincode.");
        tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM);
        tft.setCursor(16, y + 30); tft.print("Open dit scherm via CONFIG > BOOT > SLOTEN (na de pincode),");
        tft.setCursor(16, y + 44); tft.print("of beheer de toegang in de webapp (INSTELL. > TOEGANG) of in BKOS Online connect.");
        ui_knop(16, y + 70, 220, 44, "NAAR CONFIG", C_SURFACE2, C_CYAN);
        return;
    }
    int y = TF_Y0, hw = (TFT_W - 24) / 2;
    _tf_veld(8, y, hw, "Naam:", tf_naam[0] ? tf_naam : "(tik)", !tf_naam[0]);
    _tf_veld(16 + hw, y, hw, "Code:", tf_code[0] ? tf_code : (tf_idx < 0 ? "(automatisch)" : "(ongewijzigd)"), !tf_code[0]);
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
        char t[24]; snprintf(t, sizeof(t), "%u keer openen", tf_aantal);
        _tf_veld(8, y, TFT_W - 16 - 2 * 70, "Aantal:", t, false);
        ui_knop(TFT_W - 8 - 2 * 64 - 6, y, 64, TF_RIJ - 6, "-", C_SURFACE2, C_TEXT);
        ui_knop(TFT_W - 8 - 64, y, 64, TF_RIJ - 6, "+", C_SURFACE2, C_TEXT);
    } else {
        tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM); tft.setCursor(12, y + 14);
        tft.print(tf_soort == SLOT_T_DICHT ? "Mag alleen afsluiten, nooit openen." : "Mag altijd openen en afsluiten.");
    }
    y += TF_RIJ;
    {   // sloten: ALLE + per bestaand slot
        int n = slot_aantal(), k = n + 1, bw = min(140, (TFT_W - 16 - (k - 1) * 6) / k);
        bool alle = (tf_sloten == SLOT_ALLE_SLOTEN);
        ui_knop(8, y, bw, TF_RIJ - 6, "ALLE", alle ? C_CYAN : C_SURFACE2, alle ? C_BG : C_TEXT);
        for (int i = 0; i < n; i++) {
            int nr = slot_nr_op(i);
            bool aan = !alle && ((tf_sloten >> (nr - 1)) & 1);
            char lbl[SLOT_NAAM_LEN + 8]; slot_label(nr, lbl, sizeof(lbl));
            int maxc = max(1, (bw - 8) / 12); if ((int)strlen(lbl) > maxc) lbl[maxc] = 0;
            ui_knop(8 + (i + 1) * (bw + 6), y, bw, TF_RIJ - 6, lbl, aan ? C_CYAN : C_SURFACE2, aan ? C_BG : C_TEXT);
        }
    }
    y += TF_RIJ;
    int aw = (tf_idx >= 0) ? TFT_W - 16 - 130 - 8 : TFT_W - 16;
    ui_knop(8, y, aw, TF_RIJ - 4, tf_idx >= 0 ? "WIJZIGING OPSLAAN" : "CODE AANMAKEN", C_CYAN, C_BG);
    if (tf_idx >= 0) ui_knop(16 + aw, y, 130, TF_RIJ - 4, "ANNULEER", C_SURFACE3, C_TEXT);

    int top = TF_LIJST + 4;
    if (sl_nieuwe_code[0]) {
        tft.fillRect(8, top, TFT_W - 16, 20, C_SURFACE3);
        tft.setTextSize(1); tft.setTextColor(C_AMBER); tft.setCursor(14, top + 6); tft.print(sl_nieuwe_code);
        top += 24;
    }
    int y0 = top - sl_scroll;
    if (!slot_toegang_cnt) {
        tft.setTextSize(1); tft.setTextColor(C_DARK_GRAY); tft.setCursor(14, y0 + 6);
        tft.print("Nog geen codes. Een code is 6 cijfers; je ziet hem alleen bij het aanmaken.");
    }
    for (int i = 0; i < slot_toegang_cnt; i++) {
        int ry = y0 + i * 40;
        if (ry + 40 <= top || ry >= NAV_Y) continue;
        tft.fillRect(8, ry, TFT_W - 16, 36, (tf_idx == i) ? C_SURFACE3 : ((i % 2) ? C_BG : C_SURFACE));
        tft.setTextSize(2); tft.setTextColor(slot_toegang[i].r.aan ? C_CYAN : C_TEXT_DIM);
        tft.setCursor(14, ry + 10); tft.print(slot_toegang[i].naam[0] ? slot_toegang[i].naam : "(geen naam)");
        char oms[64]; slot_toegang_omschrijving(i, oms, sizeof(oms));
        tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM); tft.setCursor(220, ry + 14); tft.print(oms);
        int bx = TFT_W - 16 - 80;
        ui_knop(bx - 86, ry + 3, 80, 30, slot_toegang[i].r.aan ? "PAUZE" : "AAN", C_SURFACE2, C_TEXT);
        ui_knop(bx, ry + 3, 80, 30, "WIS", C_RED_BRIGHT, C_BG);
    }
    sl_max_scroll = max(0, top + slot_toegang_cnt * 40 - (int)NAV_Y);
    sl_scroll = constrain(sl_scroll, 0, sl_max_scroll);
}
#else
static void _sl_toegang_teken() {
    int y = CONTENT_Y + SL_HDR_H + 20;
    tft.setTextSize(1); tft.setTextColor(C_TEXT);
    tft.setCursor(10, y);      tft.print("Toegang voor anderen beheer je op dit");
    tft.setCursor(10, y + 14); tft.print("toestel via de webapp: INSTELL. > TOEGANG.");
    char t[40]; snprintf(t, sizeof(t), "Codes ingesteld: %d", slot_toegang_cnt);
    tft.setCursor(10, y + 34); tft.print(t);
}
#endif

void screen_slot_teken() {
    if (sl_kb) { screen_config_toetsenbord_teken(); nav_bar_teken(); return; }
    tft.fillRect(0, CONTENT_Y, TFT_W, NAV_Y - CONTENT_Y, C_BG);
    if (sl_tab == 0) _sl_overzicht_teken(); else _sl_toegang_teken();
    _sl_header();   // na de lijst: gescrolde rijen lopen niet over de kop
    _sl_flits_teken();
    sb_scherm_teken("SLOTEN", C_CYAN);
    nav_bar_teken();
    sl_som = slot_status_som() ^ ((uint32_t)slot_toegang_cnt << 8);
    for (int nr = 1; nr <= SLOT_MAX; nr++) sl_som = sl_som * 31 + (slot_dicht[nr] ? 1 : 0) * 7 + (uint32_t)(slot_voeler(nr) + 1);
}

// ─── Toetsenbord ─────────────────────────────────────────────────────────────
static void _sl_kb_open(int soort, int nr, const char* huidig, const char* label, bool numeriek) {
    sl_kb = soort; sl_kb_nr = nr;
    strncpy(cfg_invoer, huidig ? huidig : "", CFG_INVOER_LEN - 1); cfg_invoer[CFG_INVOER_LEN - 1] = 0;
    snprintf(cfg_kb_label, 24, "%s", label);
    cfg_kb_numeriek = numeriek; cfg_kb_wachtwoord = false; cfg_bewerk_zeilnr = false; cfg_geselecteerd = -1;
    cfg_kb_info_mode = !numeriek; cfg_kb_chips = false; cfg_kb_opgeslagen = false; kb_sym = false;
    screen_config_toetsenbord_teken();
}

static void _sl_kb_klaar() {
    const char* in = cfg_invoer;
    switch (sl_kb) {
    case 1:
        if (sl_kb_nr >= 1 && sl_kb_nr <= SLOT_MAX) {
            strncpy(slot_naam[sl_kb_nr], in, SLOT_NAAM_LEN - 1); slot_naam[sl_kb_nr][SLOT_NAAM_LEN - 1] = 0;
            _sl_flits(slot_opslaan() ? "Naam opgeslagen" : "Opslaan mislukt (opslag vol?)", false);
        }
        break;
    case 2: strncpy(tf_naam, in, SLOT_PERSOON_LEN - 1); tf_naam[SLOT_PERSOON_LEN - 1] = 0; break;
    case 3:
        if (!in[0]) tf_code[0] = 0;
        else if (slot_pin_vorm(in)) _sl_flits(slot_toegang_fout_tekst(slot_pin_vorm(in) + 1), true);
        else { strncpy(tf_code, in, SLOT_PIN_LEN); tf_code[SLOT_PIN_LEN] = 0; }
        break;
    case 4: case 5: {
        uint32_t t = slot_tijd_invoer(in);
        if (!t) _sl_flits("Typ DDMMUUMM, bv. 31121430 = 31 dec 14:30", true);
        else if (sl_kb == 4) tf_van = t; else tf_tot = t;
        break;
    }
    case 6: { long a = atol(in); if (a >= 1 && a <= 999) tf_aantal = (uint16_t)a; break; }
    }
}

// ─── Aanraken ────────────────────────────────────────────────────────────────
static void _sl_overzicht_run(int x, int y) {
    int yk = CONTENT_Y + SL_HDR_H + 6, hw = (TFT_W - 24) / 2;
    char bron[40]; _sl_bron(bron, sizeof(bron));
    if (y >= yk && y < yk + SL_KNOP_H) {
        if (!slot_aantal()) return;
        slot_zet(0, x < 8 + hw + 4, bron);
        scherm_bouwen = true;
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
    int nr = slot_nr_op(i);
    if (x >= TFT_W - 16 - SL_PIL_W) {   // OPEN/DICHT: altijd, zonder pincode (aan boord)
        slot_zet(nr, !slot_dicht[nr], bron);
        scherm_bouwen = true;
    } else if (x >= 50 && x < TFT_W - 16 - SL_PIL_W - 10) {
        if (!_sl_mag_beheren()) { _sl_flits("Naam wijzigen: via CONFIG > BOOT > SLOTEN (pincode)", true); scherm_bouwen = true; return; }
        char lbl[24]; snprintf(lbl, sizeof(lbl), "Naam slot %d:", nr);
        _sl_kb_open(1, nr, slot_naam[nr], lbl, false);
    }
}

#if SL_BEHEER_HIER
static void _sl_toegang_run(int x, int y) {
    if (!_sl_mag_beheren()) {
        int yb = CONTENT_Y + SL_HDR_H + 20 + 70;
        if (y >= yb && y < yb + 44 && x < 240) { actief_scherm = SCREEN_CONFIG; scherm_bouwen = true; }
        return;
    }
    int yy = TF_Y0, hw = (TFT_W - 24) / 2;
    if (y >= yy && y < yy + TF_RIJ - 6) {
        if (x < 8 + hw) _sl_kb_open(2, 0, tf_naam, "Naam persoon:", false);
        else            _sl_kb_open(3, 0, tf_code, "Code (6 cijfers):", true);
        return;
    }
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
            if (x < 8 + hw) _sl_kb_open(4, 0, "", "Van DDMMUUMM:", true);
            else            _sl_kb_open(5, 0, "", "Tot DDMMUUMM:", true);
        } else if (tf_soort == SLOT_T_AANTAL) {
            if (x >= TFT_W - 8 - 64)                { if (tf_aantal < 999) tf_aantal++; scherm_bouwen = true; }
            else if (x >= TFT_W - 8 - 2 * 64 - 6)   { if (tf_aantal > 1) tf_aantal--; scherm_bouwen = true; }
            else { char t[8]; snprintf(t, sizeof(t), "%u", tf_aantal); _sl_kb_open(6, 0, t, "Aantal keer openen:", true); }
        }
        return;
    }
    yy += TF_RIJ;
    if (y >= yy && y < yy + TF_RIJ - 6) {
        int n = slot_aantal(), k = n + 1, bw = min(140, (TFT_W - 16 - (k - 1) * 6) / k);
        int i = (x - 8) / (bw + 6);
        if (i == 0) tf_sloten = SLOT_ALLE_SLOTEN;
        else if (i <= n) {
            int nr = slot_nr_op(i - 1);
            if (tf_sloten == SLOT_ALLE_SLOTEN) tf_sloten = 0;
            tf_sloten ^= (uint16_t)(1u << (nr - 1));
            if (!tf_sloten) tf_sloten = SLOT_ALLE_SLOTEN;
        }
        scherm_bouwen = true;
        return;
    }
    yy += TF_RIJ;
    if (y >= yy && y < yy + TF_RIJ - 4) {
        int aw = (tf_idx >= 0) ? TFT_W - 16 - 130 - 8 : TFT_W - 16;
        if (tf_idx >= 0 && x >= 16 + aw) { _tf_reset(); scherm_bouwen = true; return; }
        SlotRegel r; memset(&r, 0, sizeof(r));
        r.soort = tf_soort; r.aan = 1; r.sloten = tf_sloten; r.van = tf_van; r.tot = tf_tot; r.aantal = tf_aantal;
        if (tf_idx >= 0) r.aan = slot_toegang[tf_idx].r.aan;
        if (tf_soort == SLOT_T_PERIODE && (!tf_van || !tf_tot)) { _sl_flits("Periode: klok onbekend of geen van/tot", true); scherm_bouwen = true; return; }
        char pin[SLOT_PIN_LEN + 1] = "";
        int f = slot_toegang_zet(tf_idx, tf_naam, tf_code, &r, pin, sizeof(pin));
        if (f) { _sl_flits(slot_toegang_fout_tekst(f), true); scherm_bouwen = true; return; }
        if (pin[0]) snprintf(sl_nieuwe_code, sizeof(sl_nieuwe_code), "Code voor %s: %s  (noteer hem nu, later niet meer te zien)",
                             tf_naam[0] ? tf_naam : "deze persoon", pin);
        _sl_flits("Opgeslagen", false);
        _tf_reset();
        scherm_bouwen = true;
        return;
    }
    int top = TF_LIJST + 4 + (sl_nieuwe_code[0] ? 24 : 0);
    if (y < top || y >= NAV_Y) return;
    int i = (y - top + sl_scroll) / 40;
    if (i < 0 || i >= slot_toegang_cnt) return;
    int bx = TFT_W - 16 - 80;
    if (x >= bx) {
        slot_toegang_wis(i);
        if (tf_idx == i) _tf_reset(); else if (tf_idx > i) tf_idx--;
        _sl_flits("Code ingetrokken", false);
    } else if (x >= bx - 86) {
        SlotRegel r = slot_toegang[i].r; r.aan = r.aan ? 0 : 1;
        slot_toegang_zet(i, slot_toegang[i].naam, "", &r, nullptr, 0);
    } else {
        const SlotToegang& t = slot_toegang[i];
        tf_idx = i; strncpy(tf_naam, t.naam, SLOT_PERSOON_LEN); tf_code[0] = 0;
        tf_soort = t.r.soort; tf_sloten = t.r.sloten; tf_van = t.r.van; tf_tot = t.r.tot; tf_aantal = t.r.aantal ? t.r.aantal : 1;
    }
    scherm_bouwen = true;
}
#else
static void _sl_toegang_run(int, int) {}
#endif

void screen_slot_run(int x, int y, bool aanraking) {
    if (!aanraking) {
        // Periodiek: stand/voeler veranderd → opnieuw tekenen (max 2x/s)
        static unsigned long ms = 0;
        if (sl_kb || millis() - ms < 500) return;
        ms = millis();
        uint32_t som = slot_status_som() ^ ((uint32_t)slot_toegang_cnt << 8);
        for (int nr = 1; nr <= SLOT_MAX; nr++) som = som * 31 + (slot_dicht[nr] ? 1 : 0) * 7 + (uint32_t)(slot_voeler(nr) + 1);
        if (som != sl_som || (sl_flits_tot && sl_flits_tot < millis())) { sl_flits_tot = 0; scherm_bouwen = true; }
        return;
    }
    if (sl_kb) {
        if (screen_config_toetsenbord_run(x, y)) {
            if (cfg_kb_opgeslagen) _sl_kb_klaar();
            sl_kb = 0; cfg_kb_numeriek = false; scherm_bouwen = true;
        }
        return;
    }
    if (y >= CONTENT_Y && y < CONTENT_Y + SL_HDR_H) {
        int i = (x - 6) / (SL_TAB_W + 6);
        if (i >= 0 && i < 2 && i != sl_tab) {
            sl_tab = i; sl_scroll = 0;
#if SL_BEHEER_HIER
            if (i == 1 && tf_idx < 0 && !tf_naam[0]) _tf_reset();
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
    if (sl_tab == 0) _sl_overzicht_run(x, y); else _sl_toegang_run(x, y);
}
