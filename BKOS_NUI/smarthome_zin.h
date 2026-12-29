#pragma once
// smarthome_zin.h — een gesproken Nederlandse zin ontleden ("lampen salon rood", "vaarmodus zeilen", "usb uit").
// Bewust zonder Arduino: ook op een pc te testen (tools/test_smarthome_zin.cpp). Alles static inline,
// zodat de Arduino-prototypegenerator er niets mee doet.
//
// Uitkomst: een actie (aan/uit/wit/rood), of er een lichtwoord in zat (lampen/licht/verlichting),
// "alles", een vaarmodus, en de overgebleven woorden (de naam van een lampgroep of apparaat).
// Welke naam bij welke lamp of uitgang hoort, beslist smarthome.ino.
#include <string.h>
#include <stdint.h>
#include <stddef.h>

#define SHZ_GEEN 0
#define SHZ_AAN  1
#define SHZ_UIT  2
#define SHZ_WIT  3
#define SHZ_ROOD 4
#define SHZ_MODUS_AUTO 4   // naast MODE_HAVEN..MODE_ANKER (0..3)

struct ShZin {
    uint8_t actie;        // SHZ_*
    bool    licht;        // lamp/lampen/licht/verlichting genoemd
    bool    alles;        // alle/alles/overal
    bool    modus_woord;  // vaarmodus/modus/varen genoemd
    int8_t  modus;        // -1, of 0 haven 1 zeilen 2 motor 3 anker 4 automatisch
    char    rest[48];     // overige woorden met spaties, bv. "salon" of "230 v"
    bool    slot;         // slot/sloten/deur genoemd, of afsluiten/vergrendelen (0.2.261229.2)
    bool    slot_dicht;   // dicht/sluiten/afsluiten/vergrendelen
    bool    slot_open;    // open/openen/ontgrendelen (spraak mag een slot NOOIT openen, zie smarthome.ino)
};

static inline char shz_klein(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
static inline bool shz_alnum(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }

// Kleine letters, accenten weg (é→e, ü→u, …), alles wat geen letter/cijfer is wordt één spatie.
static inline void shz_normaal(const char* in, char* uit, size_t n) {
    size_t j = 0; bool spatie = true;
    if (!n) return;
    for (const unsigned char* p = (const unsigned char*)in; p && *p && j + 1 < n; p++) {
        char c = 0;
        if (*p == 0xC3 && p[1]) {                 // UTF-8 Latin-1: à..ÿ / À..ß
            unsigned char b = p[1] | 0x20; p++;
            if      (b >= 0xA0 && b <= 0xA5) c = 'a';
            else if (b == 0xA7) c = 'c';
            else if (b >= 0xA8 && b <= 0xAB) c = 'e';
            else if (b >= 0xAC && b <= 0xAF) c = 'i';
            else if (b == 0xB1) c = 'n';
            else if (b >= 0xB2 && b <= 0xB6) c = 'o';
            else if (b >= 0xB9 && b <= 0xBC) c = 'u';
        } else if (*p < 0x80) c = shz_klein((char)*p);
        if (c && shz_alnum(c)) { uit[j++] = c; spatie = false; }
        else if (!spatie) { uit[j++] = ' '; spatie = true; }
    }
    while (j && uit[j - 1] == ' ') j--;
    uit[j] = 0;
}

static inline bool shz_in(const char* w, const char* const* lijst) {
    for (; *lijst; lijst++) if (!strcmp(w, *lijst)) return true;
    return false;
}

static inline void shz_ontleed(const char* zin, ShZin* z) {
    static const char* const VUL[] = { "hey", "hee", "he", "hoi", "siri", "boot", "bkos", "zet", "doe", "maak",
        "schakel", "mag", "wil", "ik", "je", "jij", "kun", "kan", "kunt", "graag", "even", "alsjeblieft",
        "alstublieft", "aub", "svp", "de", "het", "een", "in", "op", "van", "naar", "met", "voor", "en", "nu",
        "weer", "binnen", "s", "t", "gaan", "we", "wij", "please", "the", 0 };
    static const char* const AAN[]  = { "aan", "aanzetten", "aandoen", "inschakelen", "aanzet", "on", "open", 0 };
    static const char* const UIT[]  = { "uit", "uitzetten", "uitdoen", "uitschakelen", "uitzet", "off", 0 };
    static const char* const WIT[]  = { "wit", "witte", "white", 0 };
    static const char* const ROOD[] = { "rood", "rode", "red", 0 };
    static const char* const LICHT[] = { "lamp", "lampen", "lampje", "lampjes", "licht", "lichten", "lichtjes",
        "verlichting", "binnenlicht", "binnenlichten", "binnenverlichting", "binnenlampen", "lights", "light", 0 };
    static const char* const ALLES[] = { "alle", "alles", "allemaal", "overal", "all", 0 };
    static const char* const MODUSW[] = { "vaarmodus", "modus", "varen", "stand", 0 };
    static const char* const SLOTW[]  = { "slot", "sloten", "deur", "deuren", "vergrendeling", "lock", 0 };
    static const char* const DICHT_S[] = { "afsluiten", "afgesloten", "vergrendel", "vergrendelen", "vergrendeld", 0 };  // = slot
    static const char* const DICHT_Z[] = { "dicht", "sluit", "sluiten", "af", 0 };
    static const char* const OPEN_S[]  = { "ontgrendel", "ontgrendelen", "openen", "openmaken", "opendoen", "unlock", 0 };
    char buf[128];
    memset(z, 0, sizeof(*z)); z->modus = -1;
    shz_normaal(zin, buf, sizeof(buf));
    char* w = buf;
    while (*w) {
        char* e = w; while (*e && *e != ' ') e++;
        bool laatste = !*e; *e = 0;
        uint8_t a = SHZ_GEEN;
        if (!strcmp(w, "open")) z->slot_open = true;   // en hieronder ook gewoon "aan"
        if      (shz_in(w, SLOTW))   { z->slot = true; goto volgende; }
        else if (shz_in(w, DICHT_S)) { z->slot = true; z->slot_dicht = true; goto volgende; }
        else if (shz_in(w, DICHT_Z)) { z->slot_dicht = true; goto volgende; }
        else if (shz_in(w, OPEN_S))  { z->slot_open = true; goto volgende; }
        if      (shz_in(w, AAN))  a = SHZ_AAN;
        else if (shz_in(w, UIT))  a = SHZ_UIT;
        else if (shz_in(w, WIT))  a = SHZ_WIT;
        else if (shz_in(w, ROOD)) a = SHZ_ROOD;
        if (a) {   // "rood aan": de kleur blijft staan (rood betekent ook aan)
            if (!(a == SHZ_AAN && (z->actie == SHZ_WIT || z->actie == SHZ_ROOD))) z->actie = a;
        } else if (shz_in(w, LICHT))  z->licht = true;
        else if (shz_in(w, ALLES))    z->alles = true;
        else if (shz_in(w, MODUSW))   z->modus_woord = true;
        else if (!shz_in(w, VUL)) {
            if      (!strcmp(w, "haven")) z->modus = 0;
            else if (!strcmp(w, "zeilen") || !strcmp(w, "zeil") || !strcmp(w, "zeilend")) z->modus = 1;
            else if (!strcmp(w, "motor") || !strcmp(w, "motoren") || !strcmp(w, "motorvaren")) z->modus = 2;
            else if (!strcmp(w, "anker") || !strcmp(w, "ankeren") || !strcmp(w, "geankerd")) z->modus = 3;
            else if (!strcmp(w, "automatisch") || !strcmp(w, "auto")) z->modus = SHZ_MODUS_AUTO;
            const char* t = !strcmp(w, "volt") ? "v" : w;   // "230 volt" → "230 v"
            size_t l = strlen(z->rest), tl = strlen(t);
            if (l + tl + 2 < sizeof(z->rest)) {
                if (l) z->rest[l++] = ' ';
                memcpy(z->rest + l, t, tl + 1);
            }
        }
    volgende:
        if (laatste) break;
        w = e + 1;
    }
}

// Naam (van een lampgroep, uitgang of de overgebleven woorden) → vergelijkbare vorm: zonder "**" en "E_",
// kleine letters, zonder spaties, zonder "licht/lamp/verlichting" aan het eind, met vaste synoniemen
// (230 v / omvormer / stopcontact → 230, televisie → tv).
static inline void shz_sleutel(const char* naam, char* uit, size_t n) {
    char b[64];
    while (*naam == ' ') naam++;
    if (naam[0] == '*' && naam[1] == '*') naam += 2;
    if ((naam[0] == 'E' || naam[0] == 'e') && naam[1] == '_') naam += 2;
    shz_normaal(naam, b, sizeof(b));
    size_t j = 0;
    for (const char* p = b; *p && j + 1 < n; p++) if (*p != ' ') uit[j++] = *p;
    uit[j] = 0;
    static const char* const ACHTER[] = { "verlichting", "lampen", "licht", "lamp", 0 };
    for (const char* const* a = ACHTER; *a; a++) {
        size_t al = strlen(*a);
        if (j > al && !strcmp(uit + j - al, *a)) { j -= al; uit[j] = 0; break; }
    }
    if (j >= 2 && uit[j - 1] == 'v' && uit[j - 2] >= '0' && uit[j - 2] <= '9') uit[--j] = 0;   // 230v → 230
    static const char* const S230[] = { "omvormer", "inverter", "stopcontact", "stopcontacten", "230volt", 0 };
    static const char* const STV[]  = { "televisie", "tele", 0 };
    if (shz_in(uit, S230) && n > 3) strcpy(uit, "230");
    else if (shz_in(uit, STV) && n > 2) strcpy(uit, "tv");
}

static inline bool shz_naam_gelijk(const char* gezegd, const char* naam) {
    char a[48], b[48];
    shz_sleutel(gezegd, a, sizeof(a)); shz_sleutel(naam, b, sizeof(b));
    return a[0] && !strcmp(a, b);
}

// Waarde van "veld" uit een eenvoudig JSON-object ({"zin":"lampen salon rood"}); \" \\ \n \uXXXX (BMP).
static inline bool shz_json_veld(const char* js, const char* veld, char* uit, size_t n) {
    if (!js || !n) return false;
    char zoek[24]; size_t vl = strlen(veld);
    if (vl + 3 > sizeof(zoek)) return false;
    zoek[0] = '"'; memcpy(zoek + 1, veld, vl); zoek[vl + 1] = '"'; zoek[vl + 2] = 0;
    const char* p = strstr(js, zoek);
    if (!p) return false;
    p += vl + 2;
    while (*p == ' ' || *p == ':') p++;
    if (*p != '"') return false;
    p++;
    size_t j = 0;
    while (*p && *p != '"' && j + 4 < n) {
        if (*p == '\\' && p[1]) {
            p++;
            if (*p == 'u') {
                unsigned v = 0; int i = 1;
                for (; i <= 4 && p[i]; i++) {
                    char c = p[i]; v <<= 4;
                    if (c >= '0' && c <= '9') v |= c - '0';
                    else if ((c | 32) >= 'a' && (c | 32) <= 'f') v |= (c | 32) - 'a' + 10;
                    else break;
                }
                if (i <= 4) return false;
                p += 4;
                if (v < 0x80) uit[j++] = (char)v;
                else if (v < 0x800) { uit[j++] = (char)(0xC0 | (v >> 6)); uit[j++] = (char)(0x80 | (v & 0x3F)); }
                else { uit[j++] = (char)(0xE0 | (v >> 12)); uit[j++] = (char)(0x80 | ((v >> 6) & 0x3F)); uit[j++] = (char)(0x80 | (v & 0x3F)); }
            } else uit[j++] = (*p == 'n' || *p == 't' || *p == 'r') ? ' ' : *p;
            p++;
        } else uit[j++] = *p++;
    }
    uit[j] = 0;
    return true;
}
