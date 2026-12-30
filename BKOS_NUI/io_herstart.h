#pragma once
// io_herstart.h — uitgangen stabiel houden bij een herstart (0.2.261230.7)
//
// Bewust zonder Arduino: ook op een pc te testen met een nagebootste ATtiny + schuifregisterketen
// (tools/test_io_herstart.cpp). Alles static inline, zodat de Arduino-prototypegenerator er niets mee doet.
//
// Hoe de keten werkt (BKOSS 0.5 op de ATtiny, zie refs/BKOSS):
//  - "IO\n" / "IOD\n": de ATtiny geeft eerst een parallelle klok (PCK). Die zet de inhoud van de
//    schuifregisters op de uitgangen (latch) en laadt de ingangen (IO) of de module-ID's (IOD) in.
//    Na een afgeronde sessie is de schuifregisterinhoud gelijk aan de uitgangen, dus deze eerste
//    klok verandert niets.
//  - Elk teken '0'/'1' = één seriële klok: dat bit schuift de uitgangsketen in, en de ATtiny stuurt
//    het bit terug dat op dat moment uit de ingangsketen komt (IO: de ingang/terugkoppeling van
//    kanaal s bij stap s; IOD: het ID-bit).
//  - '\n' sluit af met een tweede parallelle klok: wat dan in de schuifregisters staat, komt op de
//    uitgangen. Na T geschoven bits staat op positie p het bit dat bij stap T-1-p is gestuurd.
//
// Uitlezen zonder te schakelen (wens Brendan, 30 dec 2026): de uitgangen zelf zijn niet terug te lezen,
// alleen de ingangslijn (terugkoppeling). Daarom in één IO-sessie:
//   1. K plaatsvervangende bits sturen en zo de ingangen 0..K-1 inlezen;
//   2. daarna K bits: voor positie p = K-1 .. 0 het bit dat er moet staan (de gespiegelde ingang, of de
//      bekende stand uit RTC-geheugen / een andere boordcomputer). Na 2K bits staan precies die bits op
//      posities 0..K-1; alles van fase 1 is voorbij het eind van de keten geschoven.
//   3. komt er tijdens stap 2 een 1 binnen op de ingang, dan zijn er meer dan K kanalen: K wordt het
//      aantal tot nu toe ingelezen bits (die zijn allemaal bekend) en stap 2 wordt herhaald. Alles wat
//      eerder is gestuurd valt dan voorbij positie K. Te groot inschatten kost alleen tijd.
//   Kanalen voorbij K waarvan geen enkele ingang 1 gaf, krijgen een 0 (de plaatsvervanger): dat klopt
//   als hun terugkoppeling werkt (ingang 0 = uitgang uit).
#include <stdint.h>
#include <string.h>

#define IHS_MAX_K     240     // MAX_IO_KANALEN
#define IHS_MAX_STAP  768     // k0 + k0 + 240 ruim
#define IHS_BLOK      8       // bits per keer naar de ATtiny (zelfde blokken als io_detect)
#define IHS_VENSTER   16      // max. bits onderweg (UART-buffer van de ATtiny niet laten overlopen)
#define IHS_WACHT_MS  400     // per antwoordteken (zelfde als io_detect)

// Verbinding met de ATtiny (S3/CYD: IO_SERIAL; pc-test: de nagebootste keten)
struct IhsBus {
    void* ctx;
    void (*stuur)(void* ctx, const char* tekens, int n);   // n tekens '0'/'1' versturen
    int  (*lees)(void* ctx, int wacht_ms);                  // volgend teken, -1 = niets binnen wacht_ms
};

// Bit voor positie p in de spiegelfase; in = teruggelezen ingang van p (0/1)
typedef int (*IhsBitFn)(void* ctx, int p, int in);
// Bit voor positie p in het afsluitende patroon van de ID-detectie
typedef int (*IhsPatroonFn)(void* ctx, int p);

struct IhsResultaat {
    bool ok;          // de ATtiny antwoordde
    bool verlengd;    // tijdens het terugschrijven kwam een 1 binnen: meer kanalen dan eerst aangenomen
    int  k;           // posities 0..k-1 staan nu op het gekozen patroon
    int  stappen;     // totaal geschoven bits
    int  gemist;      // antwoorden die niet kwamen (0 = alles in orde)
    uint8_t in[IHS_MAX_K / 8];    // teruggelezen ingangen 0..k-1
    uint8_t uit[IHS_MAX_K / 8];   // gelatchte stand 0..k-1
};

static inline int  ihs_bit(const uint8_t* b, int i) { return (b[i >> 3] >> (i & 7)) & 1; }
static inline void ihs_zet(uint8_t* b, int i, int v) {
    if (v) b[i >> 3] |= (uint8_t)(1u << (i & 7)); else b[i >> 3] &= (uint8_t)~(1u << (i & 7));
}
static inline int ihs_rond8(int n) { return (n + 7) & ~7; }

// Wacht tot `doel` antwoorden binnen zijn. Een antwoord dat te lang uitblijft telt als 0 (gemist).
static inline void _ihs_ontvang_tot(const IhsBus& bus, uint8_t* lees, int* R, int doel, int* gemist) {
    while (*R < doel) {
        int c = bus.lees(bus.ctx, IHS_WACHT_MS);
        if (c < 0) { (*gemist)++; (*R)++; continue; }
        if (c != '0' && c != '1') continue;           // ruis/regeleinde: geen bit
        if (*R < IHS_MAX_STAP) ihs_zet(lees, *R, c == '1');
        (*R)++;
    }
}

// Stuurt `n` bits; bit j wordt door `bit_j` bepaald. Houdt hoogstens IHS_VENSTER bits onderweg.
template <typename F>
static inline void _ihs_stuur_reeks(const IhsBus& bus, int n, F bit_j, uint8_t* lees, int* S, int* R, int* gemist) {
    char buf[IHS_BLOK];
    for (int j = 0; j < n; ) {
        int stuk = n - j < IHS_BLOK ? n - j : IHS_BLOK;
        _ihs_ontvang_tot(bus, lees, R, *S - (IHS_VENSTER - stuk), gemist);
        for (int i = 0; i < stuk; i++) buf[i] = bit_j(j + i) ? '1' : '0';
        bus.stuur(bus.ctx, buf, stuk);
        *S += stuk; j += stuk;
    }
}

// Spiegelsessie. Verwacht: "IO\n" is al verstuurd en de eerste PCK is gegeven (zie io_boot_spiegel in io.ino).
// k0 = eerste schatting (minstens 40 = 5 modules), cap = maximum (io_kanalen_max of 240). Daarna stuurt de
// aanroeper '\n' (de tweede PCK). Bij ok == false (geen enkel antwoord) is er niets geschoven dat telt.
static inline void ihs_spiegel(const IhsBus& bus, int k0, int cap, IhsBitFn bit_fn, void* bctx, IhsResultaat* r) {
    memset(r, 0, sizeof(*r));
    if (cap > IHS_MAX_K) cap = IHS_MAX_K;
    if (cap < 8) cap = 8;
    int K = ihs_rond8(k0 < 8 ? 8 : k0);
    if (K > cap) K = cap;
    uint8_t lees[IHS_MAX_STAP / 8];
    memset(lees, 0, sizeof(lees));
    int S = 0, R = 0, gemist = 0;

    // Is er wel een ATtiny? Eerste blok sturen en op het eerste antwoord wachten.
    {
        char buf[IHS_BLOK]; memset(buf, '0', sizeof(buf));
        bus.stuur(bus.ctx, buf, IHS_BLOK); S = IHS_BLOK;
        int c;
        do { c = bus.lees(bus.ctx, IHS_WACHT_MS); } while (c >= 0 && c != '0' && c != '1');
        if (c < 0) { r->ok = false; r->stappen = S; return; }
        ihs_zet(lees, 0, c == '1'); R = 1;
    }
    r->ok = true;
    // Fase 1: plaatsvervangers tot K ingangen onderweg zijn
    _ihs_stuur_reeks(bus, K - S, [](int) { return 0; }, lees, &S, &R, &gemist);
    for (;;) {
        _ihs_ontvang_tot(bus, lees, &R, S, &gemist);   // alle ingangen 0..S-1 bekend
        int begin = S, kk = K;
        uint8_t* uit = r->uit;
        _ihs_stuur_reeks(bus, kk, [&](int j) {
            int p = kk - 1 - j;
            int b = bit_fn(bctx, p, ihs_bit(lees, p)) ? 1 : 0;
            ihs_zet(uit, p, b);
            return b;
        }, lees, &S, &R, &gemist);
        _ihs_ontvang_tot(bus, lees, &R, S, &gemist);
        bool een = false;
        for (int s = begin; s < S && s < IHS_MAX_STAP; s++) if (ihs_bit(lees, s)) { een = true; break; }
        if (!een || K >= cap || S + cap > IHS_MAX_STAP) break;
        K = S < cap ? S : cap;   // alle ingangen 0..K-1 zijn al ingelezen
        r->verlengd = true;
    }
    r->k = K;
    r->stappen = S;
    r->gemist = gemist;
    for (int p = 0; p < K; p++) ihs_zet(r->in, p, ihs_bit(lees, p));
}

// ID-detectie. Verwacht: "IOD\n" is al verstuurd. Leest per module 8 ID-bits (LSB eerst) tot 0/255 of geen
// antwoord. Geeft het aantal modules terug. Schuift nog niets af: dat doet ihs_patroon_schuiven.
static inline int ihs_ids_lezen(const IhsBus& bus, uint8_t* ids, int max_mod) {
    int m = 0;
    for (; m < max_mod; m++) {
        bus.stuur(bus.ctx, "00000000", 8);
        int id = 0; bool ok = true;
        for (int b = 0; b < 8; b++) {
            int c;
            do { c = bus.lees(bus.ctx, IHS_WACHT_MS); } while (c >= 0 && c != '0' && c != '1');
            if (c < 0) { ok = false; break; }
            if (c == '1') id |= 1 << b;
        }
        if (!ok || id == 0 || id == 255) break;
        ids[m] = (uint8_t)id;
    }
    return m;
}

// Schuift het patroon voor posities n-1 .. 0 erachteraan (zelfde volgorde als io_cyclus), in blokken van 8
// met wachten op de antwoorden. Daarna stuurt de aanroeper '\n': de tweede PCK zet dan precies dit patroon.
static inline void ihs_patroon_schuiven(const IhsBus& bus, int n, IhsPatroonFn f, void* ctx) {
    char buf[IHS_BLOK];
    for (int i = 0; i < n; i += IHS_BLOK) {
        int stuk = n - i < IHS_BLOK ? n - i : IHS_BLOK;
        for (int j = 0; j < stuk; j++) buf[j] = f(ctx, n - 1 - (i + j)) ? '1' : '0';
        bus.stuur(bus.ctx, buf, stuk);
        for (int got = 0; got < stuk; ) {
            int c = bus.lees(bus.ctx, IHS_WACHT_MS);
            if (c < 0) break;
            if (c == '0' || c == '1') got++;
        }
    }
}

// Herkomst van de stand bij het opstarten
enum {
    IHS_BRON_GEEN = 0,   // (nog) niets bepaald / geen ATtiny
    IHS_BRON_KOUD,       // de ATtiny is net aangezet (hele boot zonder stroom geweest): opstartstand per kanaal
    IHS_BRON_RTC,        // warme herstart: stand uit RTC-geheugen
    IHS_BRON_PARTNER,    // stand van een andere boordcomputer (ESP-NOW)
    IHS_BRON_SPIEGEL     // gespiegeld uit de terugkoppeling
};

// Markering op de ATtiny: zolang hij stroom houdt, onthoudt hij zijn IO-timeout. BKOS zet die op 11 (standaard
// 10, verschil onmerkbaar). Leest BKOS bij het opstarten 11 terug, dan heeft de ATtiny (en dus de keten)
// stroom gehouden en is alleen de ESP herstart.
#define IHS_MARKER_TIMEOUT 11
// Uitkomst van het antwoord op "AT TIMEOUT ?": 1 = markering staat (stroom gehouden), 0 = vers, -1 = onbekend
static inline int ihs_marker_uitkomst(const char* antwoord) {
    int v = 0, cijfers = 0;
    for (const char* p = antwoord; *p; p++) {
        if (*p >= '0' && *p <= '9') { v = v * 10 + (*p - '0'); cijfers++; }
        else if (cijfers) break;
    }
    if (!cijfers) return -1;
    return v == IHS_MARKER_TIMEOUT ? 1 : 0;
}
