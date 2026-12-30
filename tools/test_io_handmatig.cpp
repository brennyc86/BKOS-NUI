// Pc-test van de handmatige override in het IO-scherm (geen Arduino nodig):
//   g++ -std=c++11 -I BKOS_NUI tools/test_io_handmatig.cpp -o /tmp/ovr_test && /tmp/ovr_test
// Bootst de navigatie- en interieurregels van io_verlichting_update() na met dezelfde volgorde:
// signaturen bepalen -> ovr_begin -> alle schrijfacties via ovr_auto -> ovr_einde.
#include <stdio.h>
#include "io_handmatig.h"

enum { HAVEN, ZEILEN, MOTOR, ANKER };
enum { L_UIT, L_AAN, L_AUTO };
enum { I_UIT, I_WIT, I_ROOD, I_AUTO };
enum { K_3KL, K_ANKER, K_HEK, K_NAVI, K_IL_WIT, K_IL_ROOD, K_WIT2, K_ROOD2, K_N };
static const char* naam[K_N] = {"L_3kl", "L_anker", "L_hek", "L_navi", "IL_wit", "IL_rood", "IL_wit2", "IL_rood2"};

struct Boot {
    int vaar = HAVEN, licht = L_AUTO, cfg = 0, interieur = I_AUTO;
    bool donker = false, rood_tijd = false, lamp2 = false;
    int out[K_N] = {0};
    uint16_t ovr[K_N] = {0};
};

static void update(Boot& b) {
    bool nav = b.licht == L_UIT ? false : b.licht == L_AAN ? b.vaar != HAVEN : b.donker;
    bool navigeert = b.vaar == ZEILEN || b.vaar == MOTOR;
    bool auto_rood = navigeert && nav && (b.licht == L_AAN || b.rood_tijd);
    bool int_aan = b.interieur != I_UIT;
    bool int_rood = b.interieur == I_ROOD ? true : b.interieur == I_WIT ? false : auto_rood;
    for (int k = 0; k < K_N; k++) {
        uint8_t sig = k <= K_NAVI ? ovr_sig_nav(b.vaar, b.licht, b.cfg, nav)
                    : k <= K_IL_ROOD ? ovr_sig_int(b.vaar, b.interieur, int_aan, int_rood)
                    : ovr_sig_int(b.vaar, b.interieur, b.lamp2, int_rood);
        ovr_begin(&b.ovr[k], sig);
    }
    auto zet = [&](int k, bool aan) { if (ovr_auto(&b.ovr[k], aan)) b.out[k] = aan; };
    for (int k = 0; k <= K_NAVI; k++) zet(k, false);
    if (nav) {
        if (b.vaar == ZEILEN) zet(b.cfg == 0 ? K_3KL : K_NAVI, true);
        if (b.vaar == ZEILEN && b.cfg) zet(K_HEK, true);
        if (b.vaar == ANKER) zet(K_ANKER, true);
    }
    zet(K_IL_WIT, int_aan && !int_rood);
    zet(K_IL_ROOD, int_aan && int_rood);
    zet(K_WIT2, b.lamp2 && !int_rood);
    zet(K_ROOD2, b.lamp2 && int_rood);
    for (int k = 0; k < K_N; k++) { int h = ovr_einde(&b.ovr[k]); if (h >= 0) b.out[k] = h; }
}
// Handmatig in het IO-scherm (zoals _kanaal_zet + io_handmatig_gezet)
static void hand(Boot& b, int k) { b.out[k] = !b.out[k]; ovr_markeer(&b.ovr[k], b.out[k]); update(b); }

static int fout = 0, ok = 0;
static void is(const char* wat, Boot& b, int k, int aan, bool handmatig) {
    if (b.out[k] == aan && ovr_actief(b.ovr[k]) == handmatig) { ok++; return; }
    fout++;
    printf("FOUT %s: %s staat %d (verwacht %d), handmatig %d (verwacht %d)\n", wat, naam[k], b.out[k], aan,
           (int)ovr_actief(b.ovr[k]), (int)handmatig);
}

int main() {
    {   // Brendans voorbeeld: in de schemer alvast het ankerlicht aan tijdens zeilen
        Boot b; b.vaar = ZEILEN; update(b);
        is("start zeilen overdag", b, K_3KL, 0, false);
        hand(b, K_ANKER);
        is("ankerlicht handmatig aan", b, K_ANKER, 1, true);
        for (int i = 0; i < 5; i++) update(b);                 // minuutlus, andere schakelingen
        is("minuutlus laat ankerlicht staan", b, K_ANKER, 1, true);
        b.lamp2 = true; update(b);                              // andere lampgroep schakelt
        is("lampgroep raakt ankerlicht niet", b, K_ANKER, 1, true);
        b.donker = true; update(b);                             // AUTO: donker -> zeilverlichting
        is("donker: zeilverlichting aan", b, K_3KL, 1, false);
        is("donker: ankerlicht herzien", b, K_ANKER, 0, false);
    }
    {   // witte lamp erbij terwijl alles rood is
        Boot b; b.vaar = ZEILEN; b.donker = true; b.rood_tijd = true; update(b);
        is("rood bij nacht", b, K_IL_ROOD, 1, false);
        is("wit uit bij nacht", b, K_IL_WIT, 0, false);
        hand(b, K_IL_WIT);
        is("wit handmatig erbij", b, K_IL_WIT, 1, true);
        is("rood blijft", b, K_IL_ROOD, 1, false);
        b.cfg = 1; update(b);                                    // navigatieverlichting wisselt, interieur niet
        is("nav-wissel raakt interieur niet", b, K_IL_WIT, 1, true);
        b.interieur = I_WIT; update(b);                          // bewust de verlichtingsmodus aangepast
        is("verlichtingsmodus WIT", b, K_IL_WIT, 1, false);
        is("rood uit na WIT", b, K_IL_ROOD, 0, false);
    }
    {   // vaarmodus-wissel herziet alles
        Boot b; b.vaar = ZEILEN; b.donker = true; update(b);
        hand(b, K_ANKER); hand(b, K_3KL);
        is("anker aan", b, K_ANKER, 1, true);
        is("3kl handmatig uit", b, K_3KL, 0, true);
        b.vaar = ANKER; update(b);
        is("anker-modus: ankerlicht automatisch", b, K_ANKER, 1, false);
        is("anker-modus: 3kl uit", b, K_3KL, 0, false);
    }
    {   // terugzetten naar wat BKOS toch doet = weer automatisch
        Boot b; b.vaar = ZEILEN; update(b);
        hand(b, K_ANKER); hand(b, K_ANKER);
        is("twee keer = automatisch", b, K_ANKER, 0, false);
    }
    {   // lampgroep zelf schakelen is een gebeurtenis voor die groep
        Boot b; b.vaar = HAVEN; update(b);
        hand(b, K_ROOD2);
        is("rood2 handmatig in haven", b, K_ROOD2, 1, true);
        update(b);
        is("rood2 blijft", b, K_ROOD2, 1, true);
        b.lamp2 = true; update(b);
        is("groep 2 aan: wit2 automatisch", b, K_WIT2, 1, false);
        is("groep 2 aan: rood2 herzien", b, K_ROOD2, 0, false);
    }
    {   // AUTO interieur naar rood bij donker = herzien
        Boot b; b.vaar = MOTOR; b.donker = true; update(b);
        hand(b, K_IL_ROOD);
        is("rood alvast handmatig", b, K_IL_ROOD, 1, true);
        b.rood_tijd = true; update(b);
        is("auto rood: geen override meer", b, K_IL_ROOD, 1, false);
        is("auto rood: wit uit", b, K_IL_WIT, 0, false);
    }
    {   // licht-instelling UIT zet ook een handmatige nav-lamp terug
        Boot b; b.vaar = ANKER; b.donker = true; update(b);
        hand(b, K_HEK);
        is("hek erbij", b, K_HEK, 1, true);
        b.licht = L_UIT; update(b);
        is("licht UIT: hek uit", b, K_HEK, 0, false);
        is("licht UIT: anker uit", b, K_ANKER, 0, false);
    }
    {   // herstart (0.2.261230.7, io_boot_stand_vasthouden): de overrides zijn weg, de fysieke stand niet.
        // Vóór de herstart: zeilen, ankerlicht handmatig aan, 3kl handmatig uit.
        Boot voor; voor.vaar = ZEILEN; voor.donker = true; update(voor);
        hand(voor, K_ANKER); hand(voor, K_3KL);
        int fysiek[K_N]; for (int k = 0; k < K_N; k++) fysiek[k] = voor.out[k];
        // Na de herstart: zelfde instellingen, geen overrides, automatische stand berekend
        Boot na; na.vaar = ZEILEN; na.donker = true; update(na);
        // Overnemen: wat anders staat dan automatisch weer als handmatig markeren, dan opnieuw rekenen
        for (int k = 0; k < K_N; k++)
            if (na.out[k] != fysiek[k]) { na.out[k] = fysiek[k]; ovr_markeer(&na.ovr[k], fysiek[k]); }
        update(na);
        for (int k = 0; k < K_N; k++)
            if (na.out[k] != fysiek[k]) { fout++; printf("FOUT herstart: %s schakelt (%d -> %d)\n", naam[k], fysiek[k], na.out[k]); }
            else ok++;
        is("herstart: anker weer handmatig", na, K_ANKER, 1, true);
        is("herstart: 3kl weer handmatig uit", na, K_3KL, 0, true);
        is("herstart: wit gewoon automatisch", na, K_IL_WIT, voor.out[K_IL_WIT], false);
        na.vaar = ANKER; update(na);   // gebeurtenis: daarna gewoon automatisch
        is("herstart, daarna anker-modus: anker automatisch", na, K_ANKER, 1, false);
        is("herstart, daarna anker-modus: 3kl automatisch uit", na, K_3KL, 0, false);
    }
    printf("%d goed, %d fout\n", ok, fout);
    return fout ? 1 : 0;
}
