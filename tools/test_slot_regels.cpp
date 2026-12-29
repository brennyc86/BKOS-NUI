// Pc-test van de slotregels (geen Arduino nodig):
//   g++ -std=c++11 -I BKOS_NUI tools/test_slot_regels.cpp -o /tmp/slot_test && /tmp/slot_test
#include <stdio.h>
#include "slot_regels.h"

static int goed = 0, fout = 0;
#define CHECK(c) do { if (c) goed++; else { fout++; printf("FOUT r%d: %s\n", __LINE__, #c); } } while (0)

static void hex(const uint8_t* b, char* uit) { for (int i = 0; i < 32; i++) sprintf(uit + 2 * i, "%02x", b[i]); }

int main() {
    bool v;
    // Namen
    CHECK(slot_naam_ontleed("**SLOT", &v) == 1 && !v);
    CHECK(slot_naam_ontleed("**slot", &v) == 1);
    CHECK(slot_naam_ontleed("**SLOT_2", &v) == 2 && !v);
    CHECK(slot_naam_ontleed("**SLOT_16", &v) == 16);
    CHECK(slot_naam_ontleed("**SLOT_17", &v) == 0);
    CHECK(slot_naam_ontleed("**SLOT_0", &v) == 0);
    CHECK(slot_naam_ontleed("**SLOT_2_v", &v) == 2 && v);
    CHECK(slot_naam_ontleed("**SLOT_v", &v) == 1 && v);
    CHECK(slot_naam_ontleed("**SLOT_12_V", &v) == 12 && v);
    CHECK(slot_naam_ontleed("SLOT", &v) == 0);          // zonder ** geen systeemnaam
    CHECK(slot_naam_ontleed("**SLOTEN", &v) == 0);
    CHECK(slot_naam_ontleed("**SLOT_2x", &v) == 0);
    CHECK(slot_naam_ontleed("**SLOT_", &v) == 0);
    CHECK(slot_naam_ontleed(" **SLOT_3 ", &v) == 3);
    CHECK(slot_naam_ontleed("**IL_wit1", &v) == 0);

    // SHA-256 testvectoren
    uint8_t h[32]; char s[65];
    slot_sha256((const uint8_t*)"abc", 3, h); hex(h, s);
    CHECK(!strcmp(s, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    slot_sha256((const uint8_t*)"", 0, h); hex(h, s);
    CHECK(!strcmp(s, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
    const char* lang = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    slot_sha256((const uint8_t*)lang, strlen(lang), h); hex(h, s);
    CHECK(!strcmp(s, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));

    // Pincode-hash: zelfde zout + pin = zelfde hash, ander zout of andere pin = anders
    uint8_t z1[8] = {1,2,3,4,5,6,7,8}, z2[8] = {8,7,6,5,4,3,2,1}, a[32], b[32];
    slot_pin_hash(z1, "583920", a); slot_pin_hash(z1, "583920", b); CHECK(slot_hash_gelijk(a, b));
    slot_pin_hash(z2, "583920", b); CHECK(!slot_hash_gelijk(a, b));
    slot_pin_hash(z1, "583921", b); CHECK(!slot_hash_gelijk(a, b));

    // Pincode-vorm
    CHECK(slot_pin_vorm("583920") == 0);
    CHECK(slot_pin_vorm("1234") == 1);
    CHECK(slot_pin_vorm("12345a") == 1);
    CHECK(slot_pin_vorm("1234567") == 1);
    CHECK(slot_pin_vorm("111111") == 2);
    CHECK(slot_pin_vorm("123456") == 2);
    CHECK(slot_pin_vorm("987654") == 2);
    CHECK(slot_pin_vorm("123457") == 0);

    // Toegangsregels
    SlotRegel r = {SLOT_T_ALTIJD, 1, 0x0003, 0, 0, 0};   // slot 1 en 2
    CHECK(slot_regel_mag(&r, 1, true, 0, false) == SLOT_R_OK);
    CHECK(slot_regel_mag(&r, 2, false, 0, false) == SLOT_R_OK);
    CHECK(slot_regel_mag(&r, 3, true, 0, false) == SLOT_R_GEEN_SLOT);
    CHECK(slot_regel_mag(&r, 0, true, 0, false) == SLOT_R_GEEN_SLOT);
    r.aan = 0; CHECK(slot_regel_mag(&r, 1, false, 0, true) == SLOT_R_UIT); r.aan = 1;
    r.sloten = SLOT_ALLE_SLOTEN; CHECK(slot_regel_mag(&r, 16, true, 0, true) == SLOT_R_OK);

    SlotRegel p = {SLOT_T_PERIODE, 1, SLOT_ALLE_SLOTEN, 1000, 2000, 0};
    CHECK(slot_regel_mag(&p, 1, true, 999, true) == SLOT_R_NOG_NIET);
    CHECK(slot_regel_mag(&p, 1, false, 999, true) == SLOT_R_NOG_NIET);
    CHECK(slot_regel_mag(&p, 1, true, 1000, true) == SLOT_R_OK);
    CHECK(slot_regel_mag(&p, 1, true, 1999, true) == SLOT_R_OK);
    CHECK(slot_regel_mag(&p, 1, true, 2000, true) == SLOT_R_VERLOPEN);
    CHECK(slot_regel_mag(&p, 1, false, 2500, true) == SLOT_R_VERLOPEN);
    CHECK(slot_regel_mag(&p, 1, true, 1500, false) == SLOT_R_TIJD_ONBEKEND);   // klok onbekend: niet openen
    CHECK(slot_regel_mag(&p, 1, false, 1500, false) == SLOT_R_OK);             // wel afsluiten

    SlotRegel n = {SLOT_T_AANTAL, 1, 0x0001, 0, 0, 2};
    CHECK(slot_regel_mag(&n, 1, true, 0, false) == SLOT_R_OK);
    n.aantal = 0;
    CHECK(slot_regel_mag(&n, 1, true, 0, false) == SLOT_R_OP);
    CHECK(slot_regel_mag(&n, 1, false, 0, false) == SLOT_R_OK);   // afsluiten blijft mogen

    SlotRegel d = {SLOT_T_DICHT, 1, SLOT_ALLE_SLOTEN, 0, 0, 0};
    CHECK(slot_regel_mag(&d, 4, true, 0, true) == SLOT_R_ALLEEN_DICHT);
    CHECK(slot_regel_mag(&d, 4, false, 0, true) == SLOT_R_OK);

    SlotRegel x = {9, 1, SLOT_ALLE_SLOTEN, 0, 0, 0};
    CHECK(slot_regel_mag(&x, 1, false, 0, true) == SLOT_R_UIT);   // onbekende soort: niets

    // Datum-invoer DDMMUUMM (lokale tijd, tz +3600)
    uint32_t nu = 1798588800u;   // 2026-12-30 00:00:00 UTC
    CHECK(slot_dagen_sinds_1970(1970, 1, 1) == 0);
    CHECK(slot_dagen_sinds_1970(2026, 12, 30) == 20817);
    uint32_t t = slot_tijd_uit_invoer("31121430", nu, 3600, 2026);   // 31 dec 14:30 lokaal = 13:30 UTC
    CHECK(t == 1798588800u + 86400u + 13u * 3600u + 30u * 60u);
    t = slot_tijd_uit_invoer("02011000", nu, 3600, 2026);            // 2 jan: volgend jaar
    CHECK(t == (uint32_t)slot_dagen_sinds_1970(2027, 1, 2) * 86400u + 9u * 3600u);
    CHECK(slot_tijd_uit_invoer("29122300", nu, 3600, 2026) != 0);    // gisteren: nog binnen een dag
    CHECK(slot_tijd_uit_invoer("32011000", nu, 3600, 2026) == 0);
    CHECK(slot_tijd_uit_invoer("3112243", nu, 3600, 2026) == 0);
    CHECK(slot_tijd_uit_invoer("31122400", nu, 3600, 2026) == 0);
    CHECK(slot_tijd_uit_invoer("29021200", nu, 3600, 2026) == (uint32_t)slot_dagen_sinds_1970(2028, 2, 29) * 86400u + 11u * 3600u);

    printf("%d goed, %d fout\n", goed, fout);
    return fout ? 1 : 0;
}
