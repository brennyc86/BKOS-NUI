#pragma once
// pin_hash.h — de hoofdpincode (eigenaar, 4 cijfers) als gezouten hash (0.2.261231.1, wens Brendan).
// Bewust zonder Arduino (alles static inline): ook op een pc te testen (tools/test_pin_hash.cpp) en op elk bord
// gelijk (S3, WROOM, CYD, Pico). De SHA-256 komt uit slot_regels.h (eigen, draagbare code).
//
// Opslag in /bkos_pin.txt:  "h1:<zout, 16 hex>:<hash, 64 hex>"
//   hash = SHA-256(zout + "bkos-pin:" + pincode), daarna PIN_HASH_RONDES-1 keer SHA-256(zout + vorige hash).
// Een oud bestand met de pincode leesbaar (4 cijfers) wordt bij het lezen omgezet (screen_config.ino).
//
// Eerlijk: 4 cijfers = 10.000 mogelijkheden. Wie het bestand (of een ESP-NOW-pakket) in handen heeft, kan ze
// op een pc toch allemaal proberen; de hash zorgt dat de pincode niet zomaar leesbaar in een bestand, back-up
// of pakket staat. De echte rem blijft de blokkade bij foute pogingen op het toestel (pin_bewaking).
#include <stdint.h>
#include <string.h>
#include <stddef.h>
#include "slot_regels.h"

#define PIN_HASH_RONDES 1000
#define PIN_REC_LEN     84     // 3 + 16 + 1 + 64
#define PIN_ZOUT_LEN    8

static inline bool pin_vorm4(const char* p) {
    if (!p || strlen(p) != 4) return false;
    for (int i = 0; i < 4; i++) if (p[i] < '0' || p[i] > '9') return false;
    return true;
}

static inline void pin_hash_bereken(const uint8_t zout[PIN_ZOUT_LEN], const char* pin, uint8_t uit[32]) {
    SlotSha s; slot_sha_begin(&s);
    slot_sha_voeg(&s, zout, PIN_ZOUT_LEN);
    slot_sha_voeg(&s, (const uint8_t*)"bkos-pin:", 9);
    slot_sha_voeg(&s, (const uint8_t*)pin, strlen(pin));
    slot_sha_eind(&s, uit);
    for (int i = 1; i < PIN_HASH_RONDES; i++) {
        slot_sha_begin(&s); slot_sha_voeg(&s, zout, PIN_ZOUT_LEN); slot_sha_voeg(&s, uit, 32); slot_sha_eind(&s, uit);
    }
}

static inline void pin_hex_maak(const uint8_t* b, int n, char* uit) {
    static const char H[] = "0123456789abcdef";
    for (int i = 0; i < n; i++) { uit[2 * i] = H[b[i] >> 4]; uit[2 * i + 1] = H[b[i] & 15]; }
    uit[2 * n] = 0;
}
static inline int pin_hex_waarde(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static inline bool pin_hex_lees(const char* s, uint8_t* b, int n) {
    for (int i = 0; i < n; i++) {
        int a = pin_hex_waarde(s[2 * i]), c = pin_hex_waarde(s[2 * i + 1]);
        if (a < 0 || c < 0) return false;
        b[i] = (uint8_t)(a * 16 + c);
    }
    return true;
}

// Record maken / lezen. uit moet PIN_REC_LEN + 1 groot zijn.
static inline void pin_rec_maak(const uint8_t zout[PIN_ZOUT_LEN], const uint8_t h[32], char* uit) {
    memcpy(uit, "h1:", 3);
    pin_hex_maak(zout, PIN_ZOUT_LEN, uit + 3);
    uit[19] = ':';
    pin_hex_maak(h, 32, uit + 20);
}
static inline bool pin_rec_lees(const char* rec, uint8_t zout[PIN_ZOUT_LEN], uint8_t h[32]) {
    if (!rec || strlen(rec) < PIN_REC_LEN || strncmp(rec, "h1:", 3) != 0 || rec[19] != ':') return false;
    return pin_hex_lees(rec + 3, zout, PIN_ZOUT_LEN) && pin_hex_lees(rec + 20, h, 32);
}

// Klopt `pin` bij dit record? Vergelijkt zonder vroeg te stoppen.
static inline bool pin_rec_klopt(const char* rec, const char* pin) {
    uint8_t zout[PIN_ZOUT_LEN], h[32], x[32];
    if (!pin_vorm4(pin) || !pin_rec_lees(rec, zout, h)) return false;
    pin_hash_bereken(zout, pin, x);
    return slot_hash_gelijk(x, h);
}
