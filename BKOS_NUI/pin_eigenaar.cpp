// pin_eigenaar.cpp — hoofdpincode als gezouten hash (zie pin_eigenaar.h en pin_hash.h).
// Bewust een .cpp: geen Arduino-prototypegenerator.
#include <Arduino.h>
#include "platform.h"
#include "platform_fs.h"
#include "pin_eigenaar.h"
#include "logboek.h"
#if PLATFORM_ESP32
#include "esp_system.h"  // esp_random()
#endif

#define PIN_BESTAND "/bkos_pin.txt"

static char     _rec[PIN_REC_LEN + 1] = "";
static bool     _geladen = false;     // _rec/_leeg zijn bijgewerkt
static bool     _leeg = true;         // geen (geldig) bestand: standaardpincode 0000
static uint32_t _gen = 1;             // verandert bij elke nieuwe pincode (geheugensteun hieronder)

// Kleine geheugensteun: de laatste vergelijking (1000 rondes SHA-256 kost een paar ms; een webverzoek
// vraagt de pincode soms meerdere keren na elkaar). Alleen in het geheugen, nooit opgeslagen.
static char     _m_in[5] = "";
static bool     _m_res = false;
static uint32_t _m_gen = 0;
#if PLATFORM_ESP32
static portMUX_TYPE _mux = portMUX_INITIALIZER_UNLOCKED;
  #define _PIN_LOCK()   portENTER_CRITICAL(&_mux)
  #define _PIN_UNLOCK() portEXIT_CRITICAL(&_mux)
#else
  #define _PIN_LOCK()
  #define _PIN_UNLOCK()
#endif

static void _zout_maak(uint8_t z[PIN_ZOUT_LEN]) {
    for (int i = 0; i < PIN_ZOUT_LEN; i += 4) {
#if PLATFORM_ESP32
        uint32_t r = esp_random();
#else
        uint32_t r = ((uint32_t)random(0x7FFFFFFF) << 1) ^ (uint32_t)micros() ^ ((uint32_t)millis() << 16);
#endif
        for (int j = 0; j < 4 && i + j < PIN_ZOUT_LEN; j++) z[i + j] = (uint8_t)(r >> (8 * j));
    }
}

static void _rec_van_pin(const char* pin, char* uit) {
    uint8_t z[PIN_ZOUT_LEN], h[32];
    _zout_maak(z);
    pin_hash_bereken(z, pin, h);
    pin_rec_maak(z, h, uit);
}

// Eerste regel van het bestand, getrimd (max n-1 tekens). false = geen bestand.
static bool _bestand_lees(char* buf, int n) {
    buf[0] = 0;
    File f = SPIFFS.open(PIN_BESTAND, "r");
    if (!f) return false;
    String s = f.readStringUntil('\n');
    f.close();
    s.trim();
    strncpy(buf, s.c_str(), n - 1); buf[n - 1] = 0;
    return true;
}

// Veilig schrijven: eerst een tijdelijk bestand, teruglezen, pas dan het echte vervangen.
static bool _bestand_schrijf(const char* rec) {
    const char* tmp = PIN_BESTAND ".tmp";
    File f = SPIFFS.open(tmp, "w");
    if (!f) return false;
    f.print(rec); f.print('\n');
    f.close();
    char terug[PIN_REC_LEN + 8] = "";
    {
        File g = SPIFFS.open(tmp, "r");
        if (!g) return false;
        String s = g.readStringUntil('\n'); g.close(); s.trim();
        strncpy(terug, s.c_str(), sizeof(terug) - 1);
    }
    if (strcmp(terug, rec) != 0) { SPIFFS.remove(tmp); return false; }
    SPIFFS.remove(PIN_BESTAND);
    if (!SPIFFS.rename(tmp, PIN_BESTAND)) {
        // rename mislukt: dan rechtstreeks schrijven (het tijdelijke bestand blijft als reserve staan)
        File h = SPIFFS.open(PIN_BESTAND, "w");
        if (!h) return false;
        h.print(rec); h.print('\n'); h.close();
    }
    return true;
}

static void _zet_cache(const char* rec) {
    _PIN_LOCK();
    memcpy(_rec, rec, PIN_REC_LEN); _rec[PIN_REC_LEN] = 0;
    _leeg = false; _geladen = true; _gen++;
    _PIN_UNLOCK();
}

static void _laden() {
    if (_geladen) return;
    char s[PIN_REC_LEN + 8];
    bool er = _bestand_lees(s, sizeof(s));
    uint8_t z[PIN_ZOUT_LEN], h[32];
    if (er && pin_rec_lees(s, z, h)) { _zet_cache(s); return; }
    if (er && pin_vorm4(s)) {
        // Oude, leesbare pincode: omzetten. Werkt meteen (in het geheugen), ook als het schrijven mislukt;
        // dan blijft het oude bestand staan en volgt bij de volgende start een nieuwe poging.
        char rec[PIN_REC_LEN + 1];
        _rec_van_pin(s, rec);
        bool ok = pin_rec_klopt(rec, s) && _bestand_schrijf(rec);
        memset(s, 0, sizeof(s));
        _zet_cache(rec);
        logboek_log(ok ? "pincode eigenaar: omgezet naar een gezouten hash" : "pincode eigenaar: omzetten naar hash mislukt (oude opslag blijft, volgende start opnieuw)");
        return;
    }
    // Geen bestand of onbekende inhoud: standaardpincode 0000 (zoals het altijd was)
    _PIN_LOCK(); _leeg = true; _geladen = true; _gen++; _PIN_UNLOCK();
}

void pin_eigenaar_migreer() { _geladen = false; _laden(); }

bool pin_eigenaar_ok(const char* invoer) {
    if (!pin_vorm4(invoer)) return false;
    _laden();
    _PIN_LOCK();
    bool leeg = _leeg; uint32_t gen = _gen;
    bool memo = (_m_gen == gen && memcmp(_m_in, invoer, 5) == 0);
    bool memo_res = _m_res;
    char rec[PIN_REC_LEN + 1]; memcpy(rec, _rec, sizeof(rec));
    _PIN_UNLOCK();
    if (leeg) return strcmp(invoer, "0000") == 0;
    if (memo) return memo_res;
    bool r = pin_rec_klopt(rec, invoer);
    _PIN_LOCK();
    if (_gen == gen) { memcpy(_m_in, invoer, 5); _m_res = r; _m_gen = gen; }
    _PIN_UNLOCK();
    return r;
}

bool pin_eigenaar_zet(const char* pin) {
    if (!pin_vorm4(pin)) return false;
    char rec[PIN_REC_LEN + 1];
    _rec_van_pin(pin, rec);
    if (!_bestand_schrijf(rec)) return false;
    _zet_cache(rec);
    return true;
}

void pin_eigenaar_record(char* uit) {
    _laden();
    _PIN_LOCK();
    bool leeg = _leeg;
    if (!leeg) memcpy(uit, _rec, PIN_REC_LEN + 1);
    _PIN_UNLOCK();
    if (leeg) {   // standaardpincode: een record in het geheugen (vast zout, niets opgeslagen)
        static const uint8_t z0[PIN_ZOUT_LEN] = { 'b', 'k', 'o', 's', '0', '0', '0', '0' };
        uint8_t h[32]; pin_hash_bereken(z0, "0000", h); pin_rec_maak(z0, h, uit);
    }
}

bool pin_eigenaar_record_zet(const char* rec) {
    uint8_t z[PIN_ZOUT_LEN], h[32];
    if (!pin_rec_lees(rec, z, h)) return false;
    char nieuw[PIN_REC_LEN + 1]; pin_rec_maak(z, h, nieuw);   // genormaliseerd (kleine letters, juiste lengte)
    _laden();
    _PIN_LOCK();
    bool zelfde = !_leeg && strcmp(_rec, nieuw) == 0;
    _PIN_UNLOCK();
    if (zelfde) return true;
    _bestand_schrijf(nieuw);   // mislukt het schrijven, dan geldt het record toch (geheugen) tot de volgende start
    _zet_cache(nieuw);
    return true;
}

void pin_eigenaar_koppel_info(uint8_t zout[PIN_ZOUT_LEN], uint8_t h8[8]) {
    char rec[PIN_REC_LEN + 1]; pin_eigenaar_record(rec);
    uint8_t h[32];
    if (!pin_rec_lees(rec, zout, h)) { memset(zout, 0, PIN_ZOUT_LEN); memset(h8, 0, 8); return; }
    memcpy(h8, h, 8);
}

void pin_eigenaar_teken(const uint8_t mac[6], char uit[5]) {
    static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    char rec[PIN_REC_LEN + 1]; pin_eigenaar_record(rec);
    uint8_t d[PIN_REC_LEN + 6 + 8], h[32];
    memcpy(d, "bkos-ont", 8); memcpy(d + 8, rec, PIN_REC_LEN); memcpy(d + 8 + PIN_REC_LEN, mac, 6);
    slot_sha256(d, sizeof(d), h);
    uint32_t v = (uint32_t)h[0] | ((uint32_t)h[1] << 8) | ((uint32_t)h[2] << 16);
    uit[0] = '#'; uit[1] = A[v & 63]; uit[2] = A[(v >> 6) & 63]; uit[3] = A[(v >> 12) & 63]; uit[4] = 0;
}
