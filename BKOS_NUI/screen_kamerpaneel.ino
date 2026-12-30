#include "screen_kamerpaneel.h"
#include "kamerpaneel.h"
#include "io_deel.h"
#include "io.h"
#include "lamp.h"
#include "paneel.h"
#include "slot.h"
#include "app_state.h"
#include "nav_bar.h"

extern int hw_touch_drag_dy;

#define KS_HDR_H     30
#define KS_ROW_H     (SCREEN_SMALL ? 34 : 42)
#define KS_TOP       (CONTENT_Y + KS_HDR_H + 22)
#define KS_KLAAR_H   (KS_ROW_H - 4)
#define KS_KLAAR_Y   (NAV_Y - KS_KLAAR_H - 8)
#define KS_BOT       (KS_KLAAR_Y - 8)
#define KS_MAX_RIJ   (LAMP_MAX + 48)

// Rijsoorten: <0 = kopje, 1..99 = lampgroep, 100 = OVERIGE LAMPEN, 200+i = apparaat-kandidaat i, 300 = slotinfo
#define KS_KOP_LAMP  (-1)
#define KS_KOP_APP   (-2)
#define KS_KOP_SLOT  (-3)
#define KS_OVERIG    100
#define KS_APP       200
#define KS_SLOTINFO  300

static int* ks_rij = nullptr;
static int  ks_cnt = 0;
static int  ks_scroll = 0, ks_max_scroll = 0;
static unsigned long ks_vol_tot = 0;

static void _ks_bouw() {
    if (!ks_rij) ks_rij = (int*)malloc(KS_MAX_RIJ * sizeof(int));
    ks_cnt = 0;
    if (!ks_rij) return;
    ks_rij[ks_cnt++] = KS_KOP_LAMP;
    int n = io_totaal();
    int nrs[LAMP_MAX]; int nn = 0;
    for (int i = 0; i < n && nn < LAMP_MAX; i++) {
        int nr = io_il_kanaal_lamp_nr(i);
        if (nr < 1) continue;
        bool al = false;
        for (int j = 0; j < nn; j++) if (nrs[j] == nr) { al = true; break; }
        if (!al) nrs[nn++] = nr;
    }
    for (int a = 0; a < nn; a++) for (int b = a + 1; b < nn; b++) if (nrs[b] < nrs[a]) { int t = nrs[a]; nrs[a] = nrs[b]; nrs[b] = t; }
    for (int i = 0; i < nn && ks_cnt < KS_MAX_RIJ - 40; i++) ks_rij[ks_cnt++] = nrs[i];
    if (io_hoofdverlichting_aanwezig()) ks_rij[ks_cnt++] = KS_OVERIG;
    ks_rij[ks_cnt++] = KS_KOP_APP;
    int kn = kamer_kandidaat_aantal();
    for (int i = 0; i < kn && ks_cnt < KS_MAX_RIJ - 3; i++) ks_rij[ks_cnt++] = KS_APP + i;
    if (slot_aantal() > 0) { ks_rij[ks_cnt++] = KS_KOP_SLOT; ks_rij[ks_cnt++] = KS_SLOTINFO; }
}

static void _ks_vinkje(int x, int y, int s, bool aan) {
    if (aan) tft.fillRoundRect(x, y, s, s, 4, C_CYAN);
    else     tft.drawRoundRect(x, y, s, s, 4, C_TEXT_DIM);
    if (aan) {
        for (int d = 0; d < 2; d++) {
            tft.drawLine(x + s / 5, y + s / 2 + d, x + s * 2 / 5, y + s * 3 / 4 + d, C_BG);
            tft.drawLine(x + s * 2 / 5, y + s * 3 / 4 + d, x + s * 4 / 5, y + s / 4 + d, C_BG);
        }
    }
}

void screen_kamerpaneel_teken() {
    _ks_bouw();
    sb_scherm_teken("KAMERPANEEL", C_CYAN);
    tft.fillRect(0, CONTENT_Y, TFT_W, NAV_Y - CONTENT_Y, C_BG);
    tft.fillRect(0, CONTENT_Y, TFT_W, KS_HDR_H, C_SURFACE2);
    char kn[40]; io_deel_comp_label(slot_eigen_comp() < IO_DEEL_MAX_COMP ? slot_eigen_comp() : 0, kn, sizeof(kn));
    for (char* q = kn; *q; q++) if (*q >= 'a' && *q <= 'z') *q -= 32;
    tft.setTextSize(SCREEN_SMALL ? 1 : 2); tft.setTextColor(C_CYAN);
    tft.setCursor(10, CONTENT_Y + (KS_HDR_H - (SCREEN_SMALL ? 8 : 16)) / 2); tft.print(kn);
    tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM);
    tft.setCursor(10, CONTENT_Y + KS_HDR_H + 7);
    tft.print(SCREEN_SMALL ? "Wat hoort bij de kamer van dit scherm?" : "Wat hoort bij de kamer waar dit scherm staat? Alleen voor dit scherm.");

    int y0 = KS_TOP - ks_scroll;
    int vs = KS_ROW_H - 18;
    for (int r = 0; r < ks_cnt; r++) {
        int t = ks_rij[r], ry = y0 + r * KS_ROW_H;
        if (ry + KS_ROW_H <= KS_TOP || ry >= KS_BOT) continue;
        if (t < 0) {
            tft.setTextSize(1); tft.setTextColor(C_CYAN);
            tft.setCursor(12, ry + KS_ROW_H - 14);
            tft.print(t == KS_KOP_LAMP ? "LAMPEN" : (t == KS_KOP_APP ? "APPARATEN" : "SLOTEN"));
            continue;
        }
        if (t == KS_SLOTINFO) {
            uint32_t z = kamer_slot_zones(-1);
            char b[64], zl[24];
            if (!z) snprintf(b, sizeof(b), "Geen zones: alleen op het huispaneel");
            else {
                int eerste = -1, n = 0;
                for (int i = 1; i < 32; i++) if ((z >> i) & 1) { if (eerste < 0) eerste = i; n++; }
                slot_zone_label(eerste, zl, sizeof(zl));
                snprintf(b, sizeof(b), n > 1 ? "Zones %s + %d andere" : "Zone %s", zl, n - 1);
            }
            tft.setTextSize(1); tft.setTextColor(C_TEXT);
            tft.setCursor(16, ry + 6); tft.print(b);
            tft.setTextColor(C_TEXT_DIM);
            tft.setCursor(16, ry + 20); tft.print("Instellen: SLOTEN > ZONES (eigenaar)");
            continue;
        }
        bool aan; char lbl[24];
        if (t < KS_OVERIG) { aan = kamer_lamp(&kamer_eigen, t); lamp_label(t, lbl, sizeof(lbl)); }
        else if (t == KS_OVERIG) { aan = kamer_eigen.ov; snprintf(lbl, sizeof(lbl), "OVERIGE LAMPEN"); }
        else { const char* nm = kamer_kandidaat_naam(t - KS_APP); aan = kamer_app_heeft(&kamer_eigen, nm); paneel_label(nm, lbl, sizeof(lbl)); }
        tft.fillRect(8, ry, TFT_W - 16 - UI_SB_W, KS_ROW_H - 4, (r % 2) ? C_SURFACE : C_BG);
        _ks_vinkje(16, ry + (KS_ROW_H - 4 - vs) / 2, vs, aan);
        tft.setTextSize(SCREEN_SMALL ? 1 : 2); tft.setTextColor(aan ? C_TEXT : C_TEXT_DIM);
        tft.setCursor(24 + vs, ry + (KS_ROW_H - 4) / 2 - (SCREEN_SMALL ? 4 : 8)); tft.print(lbl);
    }
    ks_max_scroll = max(0, (KS_TOP + ks_cnt * KS_ROW_H) - KS_BOT);
    ks_scroll = constrain(ks_scroll, 0, ks_max_scroll);
    ui_scrollbar(TFT_W - UI_SB_W, KS_TOP, KS_BOT - KS_TOP, ks_scroll, ks_max_scroll);

    tft.fillRect(0, KS_BOT, TFT_W, NAV_Y - KS_BOT, C_BG);
    tft.fillRoundRect(8, KS_KLAAR_Y, TFT_W - 16, KS_KLAAR_H, 6, C_CYAN);
    tft.setTextSize(2); tft.setTextColor(C_BG);
    tft.setCursor((TFT_W - 5 * 12) / 2, KS_KLAAR_Y + KS_KLAAR_H / 2 - 8); tft.print("KLAAR");
    if (ks_vol_tot > millis()) {
        tft.fillRect(0, KS_KLAAR_Y - 20, TFT_W, 18, C_RED_BRIGHT);
        tft.setTextSize(1); tft.setTextColor(C_BG);
        tft.setCursor(12, KS_KLAAR_Y - 15); tft.print("Vol: hoogstens 12 apparaten per kamer");
    }
    nav_bar_teken();
}

void screen_kamerpaneel_run(int x, int y, bool aanraking) {
    if (!aanraking) return;
    if (ks_max_scroll > 0 && abs(hw_touch_drag_dy) >= 25) {
        ks_scroll = constrain(ks_scroll - hw_touch_drag_dy, 0, ks_max_scroll);
        screen_kamerpaneel_teken();
        return;
    }
    if (x >= TFT_W - UI_SB_W && y < KS_BOT) {
        int dir = ui_scrollbar_klik(x, y, TFT_W - UI_SB_W, KS_TOP, KS_BOT - KS_TOP);
        if (dir) { ks_scroll = constrain(ks_scroll + dir * 30, 0, ks_max_scroll); screen_kamerpaneel_teken(); }
        return;
    }
    if (y >= KS_KLAAR_Y && y < KS_KLAAR_Y + KS_KLAAR_H) {
        kamer_modus_zet(true);
        actief_scherm = SCREEN_HAVEN; scherm_bouwen = true;
        return;
    }
    if (y < KS_TOP || y >= KS_BOT || !ks_rij) return;
    int r = (y - KS_TOP + ks_scroll) / KS_ROW_H;
    if (r < 0 || r >= ks_cnt) return;
    int t = ks_rij[r];
    if (t < 0 || t == KS_SLOTINFO) return;
    if (t < KS_OVERIG) kamer_lamp_zet(&kamer_eigen, t, !kamer_lamp(&kamer_eigen, t));
    else if (t == KS_OVERIG) kamer_eigen.ov = !kamer_eigen.ov;
    else {
        const char* nm = kamer_kandidaat_naam(t - KS_APP);
        if (!kamer_app_zet(&kamer_eigen, nm, !kamer_app_heeft(&kamer_eigen, nm))) ks_vol_tot = millis() + 3000;
    }
    kamer_eigen.ingesteld = 1;
    kamer_opslaan();
    screen_kamerpaneel_teken();
}
