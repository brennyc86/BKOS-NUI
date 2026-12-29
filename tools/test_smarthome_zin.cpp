// Pc-test van de zinsontleding voor spraakbediening (geen Arduino nodig):
//   g++ -std=c++11 -I BKOS_NUI tools/test_smarthome_zin.cpp -o /tmp/shz_test && /tmp/shz_test
#include <stdio.h>
#include "smarthome_zin.h"
static int fout = 0, ok = 0;
static void t(const char* zin, int actie, int licht, int alles, int modus, const char* rest) {
    ShZin z; shz_ontleed(zin, &z);
    bool goed = z.actie == actie && z.licht == (bool)licht && z.alles == (bool)alles && z.modus == modus && !strcmp(z.rest, rest);
    if (goed) ok++; else { fout++; printf("FOUT '%s': actie %d licht %d alles %d modus %d rest '%s'\n", zin, z.actie, z.licht, z.alles, z.modus, z.rest); }
}
static void s(const char* zin, int slot, int dicht, int open, const char* rest) {
    ShZin z; shz_ontleed(zin, &z);
    bool goed = z.slot == (bool)slot && z.slot_dicht == (bool)dicht && z.slot_open == (bool)open && !strcmp(z.rest, rest);
    if (goed) ok++; else { fout++; printf("FOUT slot '%s': slot %d dicht %d open %d rest '%s'\n", zin, z.slot, z.slot_dicht, z.slot_open, z.rest); }
}
static void g(const char* a, const char* b, bool verwacht) {
    if (shz_naam_gelijk(a, b) == verwacht) ok++; else { fout++; printf("FOUT gelijk '%s' '%s'\n", a, b); }
}
int main() {
    t("Lampen salon rood", SHZ_ROOD, 1, 0, -1, "salon");
    t("lampen vooronder aan", SHZ_AAN, 1, 0, -1, "vooronder");
    t("Zet alle verlichting uit.", SHZ_UIT, 1, 1, -1, "");
    t("licht wit", SHZ_WIT, 1, 0, -1, "");
    t("licht-rood", SHZ_ROOD, 1, 0, -1, "");
    t("Hé Siri, doe het licht in de salon aan", SHZ_AAN, 1, 0, -1, "salon");
    t("rood licht aan in de kajuit", SHZ_ROOD, 1, 0, -1, "kajuit");
    t("vaarmodus zeilen", SHZ_GEEN, 0, 0, 1, "zeilen");
    t("Haven", SHZ_GEEN, 0, 0, 0, "haven");
    t("we gaan op de motor varen", SHZ_GEEN, 0, 0, 2, "motor");
    t("vaarmodus automatisch", SHZ_GEEN, 0, 0, 4, "automatisch");
    t("motor aan", SHZ_AAN, 0, 0, 2, "motor");
    t("tv aan", SHZ_AAN, 0, 0, -1, "tv");
    t("tv-uit", SHZ_UIT, 0, 0, -1, "tv");
    t("USB uitzetten", SHZ_UIT, 0, 0, -1, "usb");
    t("230 volt aan", SHZ_AAN, 0, 0, -1, "230 v");
    t("omvormer uit", SHZ_UIT, 0, 0, -1, "omvormer");
    t("dek licht aan", SHZ_AAN, 1, 0, -1, "dek");
    t("", SHZ_GEEN, 0, 0, -1, "");
    // Kleur per lampgroep (0.2.261228): één groep wit, of alles rood
    t("lampen vooronder wit", SHZ_WIT, 1, 0, -1, "vooronder");
    // Sloten (0.2.261229.2): alleen afsluiten mag via spraak
    s("doe de deur op slot", 1, 0, 0, "");
    s("sloten dicht", 1, 1, 0, "");
    s("voordeur afsluiten", 1, 1, 0, "voordeur");
    s("vergrendel de kajuit", 1, 1, 0, "kajuit");
    s("sluit het slot", 1, 1, 0, "");
    s("slot open", 1, 0, 1, "");
    s("ontgrendel de deur", 1, 0, 1, "");
    s("open de sloten", 1, 0, 1, "");
    s("deur openen", 1, 0, 1, "");
    s("tv aan", 0, 0, 0, "tv");
    s("luik open", 0, 0, 1, "luik");
    t("alle lampen rood", SHZ_ROOD, 1, 1, -1, "");
    // Geen weigerlijst op naam meer: dit zijn gewone uitgangen (de firmware beslist per poort, VIA SPRAAK)
    t("marifoon aan", SHZ_AAN, 0, 0, -1, "marifoon");
    t("stuurautomaat uit", SHZ_UIT, 0, 0, -1, "stuurautomaat");
    t("zet de ankerlier aan", SHZ_AAN, 0, 0, -1, "ankerlier");
    t("lier uit", SHZ_UIT, 0, 0, -1, "lier");
    g("230 v", "**230", true);  g("omvormer", "**230", true); g("230", "230V", true);
    g("tv", "**tv", true);      g("televisie", "**TV", true);  g("dek", "**E_dek", true);
    g("deklicht", "**E_dek", true); g("salon", "Salon", true); g("voor onder", "vooronder", true);
    g("tv", "**tv2", false);    g("", "**tv", false);          g("usb", "**USB", true);
    char b[64];
    shz_json_veld("{\"zin\":\"lampen \\\"salon\\\" r\\u00f3od\",\"k\":\"x\"}", "zin", b, sizeof(b));
    if (!strcmp(b, "lampen \"salon\" r\xc3\xb3od")) ok++; else { fout++; printf("FOUT json '%s'\n", b); }
    t(b, SHZ_ROOD, 1, 0, -1, "salon");        // "róod": accent weg, telt als rood
    printf("geslaagd %d mislukt %d\n", ok, fout);
    return fout ? 1 : 0;
}
