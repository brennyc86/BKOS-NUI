// Pc-test van de hoofdpincode-hash (geen Arduino nodig):
//   g++ -std=c++11 -I BKOS_NUI tools/test_pin_hash.cpp -o /tmp/pin_test && /tmp/pin_test
#include <stdio.h>
#include "pin_hash.h"

static int goed = 0, fout = 0;
#define CHECK(c) do { if (c) goed++; else { fout++; printf("FOUT r%d: %s\n", __LINE__, #c); } } while (0)

int main() {
    // SHA-256("abc") bekende testwaarde
    uint8_t h[32]; char hx[65];
    slot_sha256((const uint8_t*)"abc", 3, h); pin_hex_maak(h, 32, hx);
    CHECK(strcmp(hx, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);

    uint8_t z[8] = {1, 2, 3, 4, 5, 6, 7, 8}, z2[8], h2[32];
    pin_hash_bereken(z, "1234", h);
    char rec[PIN_REC_LEN + 1]; pin_rec_maak(z, h, rec);
    CHECK(strlen(rec) == PIN_REC_LEN);
    CHECK(strncmp(rec, "h1:0102030405060708:", 20) == 0);
    CHECK(pin_rec_lees(rec, z2, h2) && memcmp(z, z2, 8) == 0 && memcmp(h, h2, 32) == 0);
    CHECK(pin_rec_klopt(rec, "1234"));
    CHECK(!pin_rec_klopt(rec, "1235"));
    CHECK(!pin_rec_klopt(rec, "0000"));
    CHECK(!pin_rec_klopt(rec, "123"));
    CHECK(!pin_rec_klopt(rec, "12345"));
    CHECK(!pin_rec_klopt(rec, "12a4"));
    CHECK(!pin_rec_klopt(rec, nullptr));
    // Ander zout = andere hash, zelfde pincode klopt toch
    uint8_t zb[8] = {9, 9, 9, 9, 9, 9, 9, 9}, hb[32]; pin_hash_bereken(zb, "1234", hb);
    CHECK(memcmp(h, hb, 32) != 0);
    char recb[PIN_REC_LEN + 1]; pin_rec_maak(zb, hb, recb);
    CHECK(pin_rec_klopt(recb, "1234"));
    // Een oude, leesbare pincode is geen record
    CHECK(!pin_rec_lees("1234", z2, h2));
    CHECK(pin_vorm4("1234") && pin_vorm4("0000") && !pin_vorm4("####") && !pin_vorm4(""));
    // Kapot record
    char kapot[PIN_REC_LEN + 1]; memcpy(kapot, rec, sizeof(kapot)); kapot[30] = 'x';
    CHECK(!pin_rec_lees(kapot, z2, h2));
    // Hoofdletters in de hex worden ook gelezen
    char hoofd[PIN_REC_LEN + 1]; memcpy(hoofd, rec, sizeof(hoofd));
    for (char* p = hoofd + 3; *p; p++) if (*p >= 'a' && *p <= 'f') *p -= 32;
    CHECK(pin_rec_klopt(hoofd, "1234"));
    printf("%d goed, %d fout\n", goed, fout);
    return fout ? 1 : 0;
}
