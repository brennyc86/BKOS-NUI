#pragma once
// slot_regels.h — regels voor de elektrische sloten (0.2.261229.2, zones vanaf 0.2.261230.2), bewust zonder
// Arduino: ook op een pc te testen (tools/test_slot_regels.cpp). Alles static inline, zodat de
// Arduino-prototypegenerator er niets mee doet.
//
// Model (zie docs/SLOT.md): ELKE uitgang met een slotnaam is een eigen deur of luik (eigen naam, eigen stand).
// Het nummer in de naam is de ZONE (ruimte) van die deur:
//   **SLOT        uitgang in zone 0 = algemene toegang tot de boot
//   **SLOT_<n>    uitgang in zone n (1..SLOT_ZONE_MAX), bv. de slaapkamer of een bakskist
//   een INGANG met dezelfde naam, of met _v erachter (**SLOT_v, **SLOT_2_v) = voeler van een deur in die zone
//   (bij meer deuren in één zone op dezelfde computer: de 1e voeler hoort bij de 1e deur, enz.).
// Uitgang AAN = dicht (stroom op het slot), uitgang UIT = open. Stroom weg (lege accu, storing) = open (fail-safe).
//
// Toegang voor anderen: per persoon een eigen pincode van 6 cijfers (de eigenaars- en gastcodes zijn 4 cijfers,
// dus ze kunnen nooit botsen), alleen als gezouten SHA-256 bewaard. Soorten: altijd, periode van-tot,
// een aantal keer openen, of alleen afsluiten. Een code geldt voor een set zones.
#include <stdint.h>
#include <string.h>
#include <stddef.h>

#define SLOT_ZONE_MAX  16          // zones 1..16; zone 0 = algemeen
#define SLOT_ZONES_N   (SLOT_ZONE_MAX + 1)
#define SLOT_PIN_LEN   6
#define SLOT_ALLE_ZONES 0xFFFFFFFFul   // ook zones die er later bij komen

// ─── Naam ────────────────────────────────────────────────────────────────────
static inline char slot_klein(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

// Geeft de zone (0..SLOT_ZONE_MAX) van een kanaalnaam, of -1 (geen slotnaam). *met_v = de naam eindigt op _v.
static inline int slot_naam_zone(const char* naam, bool* met_v) {
    if (met_v) *met_v = false;
    if (!naam) return -1;
    while (*naam == ' ') naam++;
    if (naam[0] != '*' || naam[1] != '*') return -1;   // systeemnaam: altijd met **
    naam += 2;
    if (slot_klein(naam[0]) != 's' || slot_klein(naam[1]) != 'l' || slot_klein(naam[2]) != 'o' ||
        slot_klein(naam[3]) != 't') return -1;
    const char* p = naam + 4;
    int z = 0;
    if (*p == '_' && p[1] >= '0' && p[1] <= '9') {
        p++; z = 0;
        while (*p >= '0' && *p <= '9') { z = z * 10 + (*p - '0'); if (z > 99) return -1; p++; }
        if (z < 1 || z > SLOT_ZONE_MAX) return -1;
    }
    if (*p == '_' && slot_klein(p[1]) == 'v') { if (met_v) *met_v = true; p += 2; }
    while (*p == ' ') p++;
    return *p ? -1 : z;   // iets anders erachter (**SLOTEN, **SLOT_1x): geen slot
}

// ─── SHA-256 (compact, geen bibliotheek nodig; ook op de Pico) ───────────────
struct SlotSha { uint32_t h[8]; uint8_t buf[64]; uint32_t n; uint64_t len; };
static inline uint32_t slot_ror(uint32_t x, int r) { return (x >> r) | (x << (32 - r)); }
static inline void slot_sha_blok(SlotSha* s, const uint8_t* b) {
    static const uint32_t K[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
    uint32_t w[64];
    for (int i = 0; i < 16; i++)
        w[i] = ((uint32_t)b[i * 4] << 24) | ((uint32_t)b[i * 4 + 1] << 16) | ((uint32_t)b[i * 4 + 2] << 8) | b[i * 4 + 3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = slot_ror(w[i - 15], 7) ^ slot_ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = slot_ror(w[i - 2], 17) ^ slot_ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = s->h[0], bb = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4], f = s->h[5], g = s->h[6], h = s->h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = slot_ror(e, 6) ^ slot_ror(e, 11) ^ slot_ror(e, 25);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t t1 = h + S1 + ch + K[i] + w[i];
        uint32_t S0 = slot_ror(a, 2) ^ slot_ror(a, 13) ^ slot_ror(a, 22);
        uint32_t mj = (a & bb) ^ (a & c) ^ (bb & c);
        uint32_t t2 = S0 + mj;
        h = g; g = f; f = e; e = d + t1; d = c; c = bb; bb = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += bb; s->h[2] += c; s->h[3] += d; s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}
static inline void slot_sha_begin(SlotSha* s) {
    static const uint32_t H0[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
    memcpy(s->h, H0, sizeof(H0)); s->n = 0; s->len = 0;
}
static inline void slot_sha_voeg(SlotSha* s, const uint8_t* d, size_t n) {
    for (size_t i = 0; i < n; i++) {
        s->buf[s->n++] = d[i]; s->len++;
        if (s->n == 64) { slot_sha_blok(s, s->buf); s->n = 0; }
    }
}
static inline void slot_sha_eind(SlotSha* s, uint8_t uit[32]) {
    uint64_t bits = s->len * 8;
    uint8_t een = 0x80, nul = 0;
    slot_sha_voeg(s, &een, 1);
    while (s->n != 56) slot_sha_voeg(s, &nul, 1);
    uint8_t l[8]; for (int i = 0; i < 8; i++) l[i] = (uint8_t)(bits >> (56 - 8 * i));
    slot_sha_voeg(s, l, 8);
    for (int i = 0; i < 8; i++) { uit[i * 4] = s->h[i] >> 24; uit[i * 4 + 1] = s->h[i] >> 16; uit[i * 4 + 2] = s->h[i] >> 8; uit[i * 4 + 3] = s->h[i]; }
}
static inline void slot_sha256(const uint8_t* d, size_t n, uint8_t uit[32]) {
    SlotSha s; slot_sha_begin(&s); slot_sha_voeg(&s, d, n); slot_sha_eind(&s, uit);
}

// Hash van een pincode: SHA-256(zout (8 bytes) + "bkos-slot:" + pincode), 200 rondes (raden met de hash in
// handen wordt zo trager; 6 cijfers blijft natuurlijk beperkt — de echte bescherming is de blokkade bij foute pogingen).
static inline void slot_pin_hash(const uint8_t zout[8], const char* pin, uint8_t uit[32]) {
    SlotSha s; slot_sha_begin(&s);
    slot_sha_voeg(&s, zout, 8);
    slot_sha_voeg(&s, (const uint8_t*)"bkos-slot:", 10);
    slot_sha_voeg(&s, (const uint8_t*)pin, strlen(pin));
    slot_sha_eind(&s, uit);
    for (int i = 0; i < 199; i++) {
        slot_sha_begin(&s); slot_sha_voeg(&s, zout, 8); slot_sha_voeg(&s, uit, 32); slot_sha_eind(&s, uit);
    }
}
// Vergelijken zonder vroeg te stoppen (geen tijdsverschil per goed cijfer)
static inline bool slot_hash_gelijk(const uint8_t* a, const uint8_t* b) {
    uint8_t v = 0; for (int i = 0; i < 32; i++) v |= (uint8_t)(a[i] ^ b[i]); return v == 0;
}

// Pincode-vorm: precies 6 cijfers, niet allemaal hetzelfde, geen oplopende/aflopende reeks (123456, 987654).
// 0 = goed, 1 = geen 6 cijfers, 2 = te makkelijk te raden.
static inline int slot_pin_vorm(const char* pin) {
    if (!pin || strlen(pin) != SLOT_PIN_LEN) return 1;
    for (int i = 0; i < SLOT_PIN_LEN; i++) if (pin[i] < '0' || pin[i] > '9') return 1;
    bool gelijk = true, op = true, af = true;
    for (int i = 1; i < SLOT_PIN_LEN; i++) {
        if (pin[i] != pin[0]) gelijk = false;
        if (pin[i] != pin[i - 1] + 1) op = false;
        if (pin[i] != pin[i - 1] - 1) af = false;
    }
    return (gelijk || op || af) ? 2 : 0;
}

// ─── Toegangsregel ───────────────────────────────────────────────────────────
#define SLOT_T_ALTIJD   0   // altijd openen en sluiten
#define SLOT_T_PERIODE  1   // alleen tussen van en tot (unix-tijd, seconden)
#define SLOT_T_AANTAL   2   // een aantal keer openen; afsluiten mag altijd
#define SLOT_T_DICHT    3   // alleen afsluiten
#define SLOT_T_SOORTEN  4

#define SLOT_R_OK            0
#define SLOT_R_GEEN_SLOT     1   // de zone van deze deur hoort niet bij deze code
#define SLOT_R_ALLEEN_DICHT  2   // deze code mag alleen afsluiten
#define SLOT_R_NOG_NIET      3   // periode nog niet begonnen
#define SLOT_R_VERLOPEN      4   // periode voorbij
#define SLOT_R_TIJD_ONBEKEND 5   // klok nog niet bekend: openen met een periodecode kan dan niet
#define SLOT_R_OP            6   // aantal keer openen is op
#define SLOT_R_UIT           7   // code staat uit (gepauzeerd)

struct SlotRegel {
    uint8_t  soort;    // SLOT_T_*
    uint8_t  aan;      // 0 = gepauzeerd door de eigenaar
    uint32_t zones;    // bit z = zone z (0 = algemeen); SLOT_ALLE_ZONES = alle
    uint32_t van, tot; // PERIODE
    uint16_t aantal;   // AANTAL: hoe vaak nog openen
};

// Mag deze regel een deur in `zone` openen (openen=true) of afsluiten? Afsluiten is de veilige kant: dat mag met
// elke geldige code voor die zone, behalve buiten de periode (dan is de code gewoon niet geldig).
static inline int slot_regel_mag(const SlotRegel* r, int zone, bool openen, uint32_t nu, bool tijd_ok) {
    if (!r->aan) return SLOT_R_UIT;
    if (zone < 0 || zone > SLOT_ZONE_MAX || !((r->zones >> zone) & 1)) return SLOT_R_GEEN_SLOT;
    switch (r->soort) {
    case SLOT_T_ALTIJD: return SLOT_R_OK;
    case SLOT_T_PERIODE:
        if (!tijd_ok) return openen ? SLOT_R_TIJD_ONBEKEND : SLOT_R_OK;
        if (nu < r->van) return SLOT_R_NOG_NIET;
        if (nu >= r->tot) return SLOT_R_VERLOPEN;
        return SLOT_R_OK;
    case SLOT_T_AANTAL:
        if (openen && r->aantal == 0) return SLOT_R_OP;
        return SLOT_R_OK;
    case SLOT_T_DICHT:
        return openen ? SLOT_R_ALLEEN_DICHT : SLOT_R_OK;
    default: return SLOT_R_UIT;
    }
}

// Zones die deze regel NU mag openen (voor het toegangsprofiel): 0 als de code nu niet mag openen.
static inline uint32_t slot_regel_open_zones(const SlotRegel* r, uint32_t nu, bool tijd_ok) {
    uint32_t m = 0;
    for (int z = 0; z <= SLOT_ZONE_MAX; z++) if (slot_regel_mag(r, z, true, nu, tijd_ok) == SLOT_R_OK) m |= 1ul << z;
    return m;
}

// Codes van vóór de zones (0.2.261229.2/.3): bit (nr-1) = slot nr, **SLOT en **SLOT_1 waren allebei slot 1.
// Nu is **SLOT zone 0 en **SLOT_1 zone 1: oud slot 1 wordt dus zone 0 én 1.
static inline uint32_t slot_zones_uit_oud(uint32_t oud) {
    if ((oud & 0xFFFFu) == 0xFFFFu || oud == 0) return SLOT_ALLE_ZONES;
    uint32_t m = (oud & 1) ? 3u : 0u;
    for (int nr = 2; nr <= 16; nr++) if ((oud >> (nr - 1)) & 1) m |= 1ul << nr;
    return m;
}

// ─── Modi: wat mag een boordcomputer (scherm, ook van een slave) zonder pincode? ─────────────────
#define SLOT_M_STANDAARD 0   // alleen zone 0 + de zones van deze computer; de rest met een pincode
#define SLOT_M_PROFIEL   1   // als STANDAARD, plus de zones van het gekozen profiel (een gebruiker of de eigenaar)
#define SLOT_M_ALLES     2   // elke computer opent alles (eigenaar alleen aan boord)
#define SLOT_M_N         3

// Afsluiten mag op een boordcomputer altijd en overal (aanroeper); dit gaat alleen over openen.
static inline bool slot_comp_mag_open(int modus, int zone, uint32_t comp_zones, uint32_t profiel_zones) {
    if (zone == 0) return true;                        // algemene toegang: elke computer
    if (zone < 0 || zone > SLOT_ZONE_MAX) return false;
    if (modus == SLOT_M_ALLES) return true;
    if ((comp_zones >> zone) & 1) return true;
    if (modus == SLOT_M_PROFIEL && ((profiel_zones >> zone) & 1)) return true;
    return false;
}

static inline const char* slot_modus_naam(int m) {
    switch (m) {
    case SLOT_M_STANDAARD: return "STANDAARD";
    case SLOT_M_PROFIEL:   return "PROFIEL";
    case SLOT_M_ALLES:     return "ALLE TOEGANG";
    default:               return "?";
    }
}

static inline const char* slot_reden_tekst(int r) {
    switch (r) {
    case SLOT_R_OK:            return "ok";
    case SLOT_R_GEEN_SLOT:     return "Deze code geldt niet voor deze deur.";
    case SLOT_R_ALLEEN_DICHT:  return "Met deze code kun je alleen afsluiten.";
    case SLOT_R_NOG_NIET:      return "Deze code is nog niet geldig.";
    case SLOT_R_VERLOPEN:      return "Deze code is verlopen.";
    case SLOT_R_TIJD_ONBEKEND: return "De klok van de boot is nog niet bekend; openen kan nu niet.";
    case SLOT_R_OP:            return "Je hebt deze code al zo vaak gebruikt als mocht.";
    case SLOT_R_UIT:           return "Deze code staat uit.";
    default:                   return "Niet toegestaan.";
    }
}

static inline const char* slot_soort_naam(int s) {
    switch (s) {
    case SLOT_T_ALTIJD:  return "ALTIJD";
    case SLOT_T_PERIODE: return "PERIODE";
    case SLOT_T_AANTAL:  return "AANTAL";
    case SLOT_T_DICHT:   return "ALLEEN DICHT";
    default:             return "?";
    }
}

// Datum/tijd "DDMMUUMM" (zoals op het cijfertoetsenbord getypt) → unix-tijd in de lokale tijdzone van de boot.
// Het jaar is het eerste jaar waarin die datum niet meer dan een dag in het verleden ligt.
// `nu_lokaal_jaar/maand/dag` + `tz_s` (lokale tijd - UTC in seconden) komen van de aanroeper; 0 = fout.
static inline int32_t slot_dagen_sinds_1970(int j, int m, int d) {   // burgerlijke kalender
    j -= m <= 2;
    int32_t era = (j >= 0 ? j : j - 399) / 400;
    int32_t yoe = j - era * 400;
    int32_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int32_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}
static inline uint32_t slot_tijd_uit_invoer(const char* s, uint32_t nu_utc, int32_t tz_s, int jaar_nu) {
    if (!s || strlen(s) != 8) return 0;
    for (int i = 0; i < 8; i++) if (s[i] < '0' || s[i] > '9') return 0;
    int d = (s[0] - '0') * 10 + (s[1] - '0'), m = (s[2] - '0') * 10 + (s[3] - '0');
    int u = (s[4] - '0') * 10 + (s[5] - '0'), mi = (s[6] - '0') * 10 + (s[7] - '0');
    if (d < 1 || d > 31 || m < 1 || m > 12 || u > 23 || mi > 59) return 0;
    static const int DIM[12] = { 31,29,31,30,31,30,31,31,30,31,30,31 };
    if (d > DIM[m - 1]) return 0;
    for (int j = jaar_nu; j <= jaar_nu + 4; j++) {
        if (m == 2 && d == 29 && !((j % 4 == 0 && j % 100 != 0) || j % 400 == 0)) continue;
        int64_t t = (int64_t)slot_dagen_sinds_1970(j, m, d) * 86400 + u * 3600 + mi * 60 - tz_s;
        if (t > 0 && t + 86400 >= (int64_t)nu_utc) return (uint32_t)t;
    }
    return 0;
}
