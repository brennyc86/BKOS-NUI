#pragma once
// io_handmatig.h — handmatige schakeling (override) van een uitgang die BKOS zelf stuurt
// (vaarmodus-relais, **L_ navigatieverlichting, **IL_ interieurverlichting en lampgroepen).
// Bewust zonder Arduino: ook op een pc te testen (tools/test_io_handmatig.cpp). Alles static inline,
// zodat de Arduino-prototypegenerator er niets mee doet.
//
// Werking (zie io_verlichting_update() in io.ino):
//  - Schakel je zo'n uitgang in het IO-scherm, dan wordt hij "handmatig": BKOS laat die stand staan,
//    ook als dat een combinatie is die normaal niet kan (ankerlicht tijdens zeilen, wit + rood samen).
//  - Per kanaal hoort er een signatuur bij: alles waaruit BKOS de automatische stand van dat kanaal
//    berekent (vaarmodus, verlichtingsinstelling, donker/licht, interieurmodus, lampgroep aan/kleur).
//    Wordt de verlichting opnieuw berekend met DEZELFDE signatuur (de minuutlus, een andere lampgroep
//    die schakelt, een herhaald netwerkbericht), dan blijft de handmatige stand staan.
//    Verandert de signatuur (gebeurtenis: andere vaarmodus, andere verlichtingsmodus, AUTO die bij
//    donker/licht de verlichting herziet, die lampgroep zelf geschakeld), dan vervalt de override en
//    krijgt het kanaal weer de automatische stand.
//  - De signatuur is per GROEP gelijk (alle navigatielichten delen er een, net als de hoofdverlichting):
//    gaat bij donker de zeilverlichting aan, dan wordt ook een handmatig ankerlicht weer herzien.
//  - Zet je een handmatig kanaal terug op wat BKOS toch al zou doen, dan is het weer gewoon automatisch.
#include <stdint.h>

// Eén uint16_t per kanaal: laag byte = toestand/signatuur, bit 8 = handmatige stand, bit 9 = automatische stand
#define OVR_NIEUW     0x01u     // net handmatig gezet: neem bij de eerstvolgende berekening de signatuur over
#define OVR_SIG_BIT   0x80u     // elke echte signatuur heeft dit bit (nooit gelijk aan 0 of OVR_NIEUW)
#define OVR_HAND_AAN  0x100u
#define OVR_AUTO_AAN  0x200u

static inline uint8_t ovr_sig_modus(uint8_t vaar) {
    return (uint8_t)(OVR_SIG_BIT | (vaar & 3));
}
static inline uint8_t ovr_sig_nav(uint8_t vaar, uint8_t licht, uint8_t cfg, bool nav_aan) {
    return (uint8_t)(OVR_SIG_BIT | (vaar & 3) | ((licht & 3) << 2) | ((cfg & 3) << 4) | (nav_aan ? 0x40 : 0));
}
// Hoofdverlichting (aan = int_aan, rood = int_rood) en lampgroep N (aan = lamp_aan[N], rood = io_lamp_rood(N))
static inline uint8_t ovr_sig_int(uint8_t vaar, uint8_t interieur, bool aan, bool rood) {
    return (uint8_t)(OVR_SIG_BIT | (vaar & 3) | ((interieur & 3) << 2) | (aan ? 0x10 : 0) | (rood ? 0x20 : 0));
}

static inline bool ovr_actief(uint16_t e) { return (e & 0xFF) != 0; }
static inline bool ovr_hand_aan(uint16_t e) { return (e & OVR_HAND_AAN) != 0; }

// Gebruiker schakelt het kanaal handmatig naar `aan`.
static inline void ovr_markeer(uint16_t* e, bool aan) {
    *e = (uint16_t)(OVR_NIEUW | (aan ? OVR_HAND_AAN : 0));
}

// Begin van een herberekening. sig = huidige signatuur van het kanaal (0 = BKOS stuurt dit kanaal niet).
static inline void ovr_begin(uint16_t* e, uint8_t sig) {
    if (!ovr_actief(*e)) { *e = 0; return; }
    if (!sig) { *e = 0; return; }
    uint8_t s = (uint8_t)(*e & 0xFF);
    uint16_t hand = (uint16_t)(*e & OVR_HAND_AAN);
    if (s == OVR_NIEUW || s == sig) *e = (uint16_t)(hand | sig);   // automatische stand wordt opnieuw ingevuld
    else *e = 0;                                                    // gebeurtenis: terug naar automatisch
}

// De berekening wil het kanaal op `aan` zetten. true = gewoon schrijven (geen override).
static inline bool ovr_auto(uint16_t* e, bool aan) {
    if (!ovr_actief(*e)) return true;
    if (aan) *e |= OVR_AUTO_AAN; else *e &= (uint16_t)~OVR_AUTO_AAN;
    return false;
}

// Einde van de herberekening: -1 = geen override, anders de stand voor de uitgang (0 uit, 1 aan).
// Gelijk aan de automatische stand: override vervalt (er valt niets meer te onthouden).
static inline int ovr_einde(uint16_t* e) {
    if (!ovr_actief(*e)) return -1;
    bool hand = ovr_hand_aan(*e), au = (*e & OVR_AUTO_AAN) != 0;
    if (hand == au) *e = 0;
    return hand ? 1 : 0;
}
