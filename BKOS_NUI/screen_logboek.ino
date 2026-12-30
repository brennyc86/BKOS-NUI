// screen_logboek.ino — LOGBOEK-scherm (0.2.261230.1). Zie screen_logboek.h.
#include "screen_logboek.h"
#include "tocht.h"
#include "autolog.h"
#include "app_state.h"
#include "nav_bar.h"

extern int hw_touch_drag_dy;

#define LB_HDR_H   32
#define LB_TAB_W   (TFT_W >= 480 ? 130 : 80)
#define LB_RIJ_H   (TFT_W >= 480 ? 46 : 40)
#define LB_KOP_LEN 64
#define LB_SUB_LEN 96

#if BKOS_LOGBOEK   // alleen de 7-inch (platform.h)
static int      lb_tab = 0;   // 0 = tochten, 1 = wifi
static int      lb_scroll = 0, lb_max_scroll = 0;
static uint32_t lb_som = 0;

static int _lb_aantal() { return lb_tab == 0 ? tocht_aantal() : autolog_aantal(); }

static void _lb_kop() {
    tft.fillRect(0, CONTENT_Y, TFT_W, LB_HDR_H, C_SURFACE2);
    const char* tabs[2] = { "TOCHTEN", "WIFI" };
    int ts = TFT_W >= 480 ? 2 : 1, cw = ts * 6;
    for (int i = 0; i < 2; i++) {
        int x = 6 + i * (LB_TAB_W + 6);
        bool act = (lb_tab == i);
        tft.fillRoundRect(x, CONTENT_Y + 3, LB_TAB_W, LB_HDR_H - 6, 5, act ? C_CYAN : C_SURFACE);
        tft.setTextSize(ts); tft.setTextColor(act ? C_BG : C_TEXT);
        tft.setCursor(x + (LB_TAB_W - (int)strlen(tabs[i]) * cw) / 2, CONTENT_Y + (LB_HDR_H - 8 * ts) / 2);
        tft.print(tabs[i]);
    }
}

// Tekst passend afkappen op de beschikbare breedte (textSize 1 = 6 px per teken)
static void _lb_print(int x, int y, int w, const char* t) {
    char b[LB_SUB_LEN];
    int max_c = w / 6;
    if (max_c >= (int)sizeof(b)) max_c = sizeof(b) - 1;
    if (max_c < 2) return;
    strncpy(b, t, max_c); b[max_c] = 0;
    if ((int)strlen(t) > max_c) b[max_c - 1] = '.';
    tft.setCursor(x, y); tft.print(b);
}

static void _lb_lijst() {
    int top = CONTENT_Y + LB_HDR_H + 4;
    int n = _lb_aantal();
    int breed = TFT_W - 16 - UI_SB_W;
    if (!n) {
        tft.setTextSize(1); tft.setTextColor(C_TEXT_DIM);
        const char* t0[] = { "Nog geen tochten herkend.",
                             "Vertrek = de haven-WiFi langer dan 10 min weg; aankomst = ander netwerk",
                             "(10 min stabiel, motor uit) of terug in dezelfde haven met motoruren.",
                             "Verhalen en foto's: BKOS Online connect (fase 2/3)." };
        const char* t1[] = { "Nog geen WiFi-sessies.",
                             "Elke verbinding met een netwerk komt hier met duur en ruwe plek.",
                             "Plek: IP-locatie (+-25 km), of nauwkeurig als de app via Bluetooth",
                             "verbonden is (positie van de telefoon)." };
        for (int i = 0; i < 4; i++) _lb_print(12, top + 8 + i * 16, TFT_W - 24, lb_tab == 0 ? t0[i] : t1[i]);
        lb_max_scroll = 0;
        return;
    }
    char kop[LB_KOP_LEN], sub[LB_SUB_LEN];
    int y0 = top - lb_scroll;
    for (int i = 0; i < n; i++) {
        int ry = y0 + i * LB_RIJ_H;
        if (ry + LB_RIJ_H <= top || ry >= NAV_Y) continue;
        bool vlag = false;
        bool ok = lb_tab == 0 ? tocht_regel(i, kop, sizeof(kop), sub, sizeof(sub), &vlag)
                              : autolog_regel(i, kop, sizeof(kop), sub, sizeof(sub), &vlag);
        if (!ok) break;
        tft.fillRoundRect(8, ry, breed, LB_RIJ_H - 4, 5, (i % 2) ? C_BG : C_SURFACE);
        // tochten: vlag = kort ritje (gedimd); wifi: vlag = nu verbonden (cyaan accent)
        if (lb_tab == 1 && vlag) tft.fillRect(8, ry + 4, 3, LB_RIJ_H - 12, C_CYAN);
        uint16_t kk = (lb_tab == 0 && vlag) ? C_TEXT_DIM : C_TEXT;
        tft.setTextSize(1);
        tft.setTextColor(kk);
        _lb_print(16, ry + 6, breed - 16, kop);
        tft.setTextColor((lb_tab == 0 && vlag) ? C_TEXT_DARK : C_TEXT_DIM);
        _lb_print(16, ry + 6 + (LB_RIJ_H - 4) / 2, breed - 16, sub);
    }
    int inhoud = n * LB_RIJ_H;
    lb_max_scroll = max(0, top + inhoud - (int)NAV_Y);
    lb_scroll = constrain(lb_scroll, 0, lb_max_scroll);
    if (lb_max_scroll > 0) ui_scrollbar(TFT_W - UI_SB_W, top, NAV_Y - top, lb_scroll, lb_max_scroll);
}

static uint32_t _lb_som() { return (uint32_t)tocht_laatste_id() * 131u + (uint32_t)autolog_aantal() * 7u + (uint32_t)(millis() / 60000UL); }

void screen_logboek_teken() {
    tft.fillRect(0, CONTENT_Y, TFT_W, NAV_Y - CONTENT_Y, C_BG);
    _lb_lijst();
    _lb_kop();   // na de lijst: gescrolde rijen lopen niet over de kop
    sb_scherm_teken("LOGBOEK", C_CYAN);
    nav_bar_teken();
    lb_som = _lb_som();
}

void screen_logboek_run(int x, int y, bool aanraking) {
    if (!aanraking) {   // elke minuut (duur lopende sessie) of bij een nieuwe tocht/sessie opnieuw tekenen
        static unsigned long ms = 0;
        if (millis() - ms < 2000) return;
        ms = millis();
        if (_lb_som() != lb_som) scherm_bouwen = true;
        return;
    }
    if (y >= CONTENT_Y && y < CONTENT_Y + LB_HDR_H) {
        int i = (x - 6) / (LB_TAB_W + 6);
        if (i >= 0 && i < 2 && i != lb_tab) { lb_tab = i; lb_scroll = 0; scherm_bouwen = true; }
        return;
    }
    if (lb_max_scroll > 0 && x >= TFT_W - UI_SB_W) {
        int top = CONTENT_Y + LB_HDR_H + 4;
        int r = ui_scrollbar_klik(x, y, TFT_W - UI_SB_W, top, NAV_Y - top);
        int stap = (NAV_Y - top) * 3 / 4;
        if (r == -1 || r == 1) { lb_scroll = constrain(lb_scroll + r * stap, 0, lb_max_scroll); scherm_bouwen = true; return; }
    }
    if (lb_max_scroll > 0 && abs(hw_touch_drag_dy) >= 25) {
        lb_scroll = constrain(lb_scroll - hw_touch_drag_dy, 0, lb_max_scroll);
        scherm_bouwen = true;
    }
}

#else
void screen_logboek_teken() { actief_scherm = SCREEN_MAIN; scherm_bouwen = true; }
void screen_logboek_run(int, int, bool) {}
#endif
