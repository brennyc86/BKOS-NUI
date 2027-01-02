#include "bkos_online.h"
#include "platform.h"
#if PLATFORM_ESP32 && !PLATFORM_WROOM && !PLATFORM_CYD
#include <WebSocketsClient.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include "online_ca.h"
#include "mbedtls/platform.h"   // mbedtls_platform_set_calloc_free
#if __has_include("esp_memory_utils.h")
#include "esp_memory_utils.h"     // esp_ptr_internal (IDF 5)
#else
#include "soc/soc_memory_layout.h"   // esp_ptr_internal (IDF 4.4)
#endif
#include "bkos_client.h"
#include "bkos_net.h"
#include "logboek.h"
#include "screen_info.h"
#include "gast.h"
#include "wifi.h"        // wifi_verbonden, wifi_ota_modus
#include "app_state.h"   // scherm_bouwen
#include "smarthome.h"   // s-frames: spraakopdrachten via de relay
#include "slot.h"        // l-frames: slot met een slotcode via de relay (/slot)

#define ONLINE_HOST "bkos-relay.brennycc86.workers.dev"
#define ONLINE_PAD  "/apparaat/verbind"
#define ONLINE_RAM_MIN 35000      // intern vrij nodig om een verbinding op te bouwen (grote TLS-buffers in PSRAM)

bool online_aan = false;

static char  _id[33] = "", _geheim[49] = "";
static char  _hdr[200];
static volatile bool _verbonden = false, _code_vraag = false;
static volatile unsigned long _pong_ms = 0;   // laatste "pong" van de relay (half-dode verbinding herkennen)
static volatile bool _ping_nu = false;         // meteen na verbinden pingen (relay legt dan direct een levensteken vast)
// 0.2.270102.1: vaker pingen en sneller opgeven. De relay beschouwt een boordcomputer zonder ping als dood
// (na 100 s) en kiest bij twee verbindingen de nieuwste; met 20 s ruim binnen die grens, ook als er een mist.
#define ONLINE_PING_MS 20000UL
#define ONLINE_PONG_MAX_MS 50000UL    // twee pings zonder antwoord (+ marge) → opnieuw opbouwen (was 70 s)
static volatile uint16_t _mislukt = 0;
static volatile unsigned long _los_ms = 0;    // sinds wanneer niet verbonden (start of verbinding weg); 0 = verbonden
static char  _code[8] = "";
static unsigned long _code_tot = 0;
static int   _leden = 0;
static int   _slot_c[ONLINE_KLANTEN] = {0};          // relay-klantnummer per plek (0 = vrij)
static unsigned long _slot_ms[ONLINE_KLANTEN] = {0};  // laatste bericht van die klant (oudste = verweesd)
static QueueHandle_t _in_q = nullptr, _uit_q = nullptr;
static uint32_t _weg = 0;                             // uitgaande berichten weggegooid (wachtrij vol)
static const char* volatile _status = "UIT";   // altijd een vaste tekst (geen String: taak schrijft, GUI leest)
static char _status_ram[40];

// TLS-geheugen (0.2.261130.3): mbedTLS haalde op deze core alles uit het krappe interne geheugen
// (CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC); een wss-verbinding kost dan ±40 KB intern en kwam niet tot stand
// ("TE WEINIG GEHEUGEN"). Grote blokken (recordbuffers 16 KB, certificaten) nu uit PSRAM — hetzelfde als
// IDF's eigen CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC — kleine blijven intern. Geldt voor alle TLS (ook OTA en
// meldingen). Vrijgeven met free(): werkt voor beide geheugensoorten, dus omschakelen terwijl er al een
// verbinding loopt is veilig.
static volatile int32_t _tls_intern_nu = 0, _tls_intern_piek = 0;   // bytes intern in gebruik door mbedTLS
static void* _tls_calloc(size_t n, size_t grootte) {
    size_t t = n * grootte;
    // .16: ALLEEN grote blokken (recordbuffers ±16 en ±4 KB) naar PSRAM, uitgelijnd op 64 B en afgerond op 64 B.
    // .3-.15 zette alles vanaf 256 B (eerst 1 KB) ongelijnd in PSRAM. De crypto-hardware van de S3 werkt met DMA;
    // het cache-onderhoud daarbij gaat per 64 B en raakte dan de randen van naburige blokken → beschadigde
    // heap: crashes in de taken wifi/netwerk/mdns (StoreProhibited in heap-code, gelezen bewakingswaarde 0xABBA1234).
    // .17: drempel terug naar 512 B (nog steeds uitgelijnd + afgerond, dus elk PSRAM-blok heeft zijn cachelijnen
    // voor zich alleen). Met 4 KB bleef de TLS-handshake ±10-15 KB intern kosten; de master zakte tot 5 KB vrij.
    if (t >= 512) {
        size_t r = (t + 63) & ~(size_t)63;
        void* p = heap_caps_aligned_calloc(64, 1, r, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (p) return p;
    }
    void* p = heap_caps_calloc(n, grootte, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (p) {   // 0.2.261208.1: meten hoeveel intern geheugen TLS vasthoudt (logboek bij een geheugendieptepunt)
        int32_t nu = __atomic_add_fetch(&_tls_intern_nu, (int32_t)heap_caps_get_allocated_size(p), __ATOMIC_RELAXED);
        if (nu > _tls_intern_piek) _tls_intern_piek = nu;
    }
    return p;
}

static void _tls_free(void* p) {
    if (!p) return;
    if (esp_ptr_internal(p)) __atomic_sub_fetch(&_tls_intern_nu, (int32_t)heap_caps_get_allocated_size(p), __ATOMIC_RELAXED);
    free(p);
}
uint32_t online_tls_intern_nu()   { int32_t v = _tls_intern_nu; return v > 0 ? (uint32_t)v : 0; }   // <0 kan als iets van vóór het omzetten wordt vrijgegeven
uint32_t online_tls_intern_piek() { int32_t v = _tls_intern_piek; return v > 0 ? (uint32_t)v : 0; }

static char* _ps_kopie(const char* s, size_t n) {
    char* p = (char*)heap_caps_malloc(n + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) return nullptr;
    memcpy(p, s, n); p[n] = 0;
    return p;
}

static void _hex(char* uit, int bytes) {
    for (int i = 0; i < bytes; i++) { uint8_t b = (uint8_t)esp_random(); sprintf(uit + i * 2, "%02x", b); }
    uit[bytes * 2] = 0;
}

static void _laden() {
    Preferences p; p.begin("bkos_online", false);
    online_aan = p.getBool("aan", false);
    String id = p.getString("id", ""), gh = p.getString("geheim", "");
    if (id.length() != 32 || gh.length() != 48) {   // eerste keer: eigen boot-id + geheim (blijft altijd)
        _hex(_id, 16); _hex(_geheim, 24);
        p.putString("id", _id); p.putString("geheim", _geheim);
    } else {
        strncpy(_id, id.c_str(), sizeof(_id)); strncpy(_geheim, gh.c_str(), sizeof(_geheim));
    }
    p.end();
}

static void _taak_start();
void online_zet(bool aan) {
    online_aan = aan;
    Preferences p; p.begin("bkos_online", false); p.putBool("aan", aan); p.end();
    logboek_log("online: %s", aan ? "aan" : "uit");
    if (aan) _taak_start();
}

// ─── Taak: verbinding + verzenden (kern 0) ────────────────────────────────────
static volatile TaskHandle_t _taak_h = nullptr;
static bool _nodig() { return online_aan && net_modus != NET_SLAVE; }

// .4: de taak (10 KB stack, intern geheugen) bestaat alleen zolang ONLINE TOEGANG aan staat op de master;
// anders stopt hij zichzelf en geeft alles terug (de slave had die stack voor niets).
static void _online_taak(void*) {
    auto bij_event = [](WStype_t type, uint8_t* data, size_t len) {
        if (type == WStype_CONNECTED) {
            _verbonden = true; _mislukt = 0; _pong_ms = millis(); _los_ms = 0; _ping_nu = true;
            logboek_log("online: verbonden | RAM %u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        } else if (type == WStype_DISCONNECTED) {
            if (_verbonden) { logboek_log("online: verbinding weg"); _los_ms = millis(); }
            else {
                _mislukt++;
                // .261207.1: mislukte pogingen waren onzichtbaar (na een herstart bleef de master een uur
                // offline zonder één regel in het logboek). Eerste twee per periode loggen, met het geheugen.
                if (_mislukt <= 2) logboek_log("online: verbinden mislukt (%u) | RAM %u", (unsigned)_mislukt,
                                               (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
            }
            if (!_los_ms) _los_ms = millis();
            _verbonden = false;
            char* p = _ps_kopie("X", 1);                    // alle app-klanten weg
            if (p && xQueueSend(_in_q, &p, 0) != pdTRUE) free(p);
        } else if (type == WStype_TEXT && len > 0 && len < 16000) {
            if (len == 4 && memcmp(data, "pong", 4) == 0) { _pong_ms = millis(); return; }
            char* p = _ps_kopie((const char*)data, len);
            if (p && xQueueSend(_in_q, &p, 0) != pdTRUE) free(p);
        }
    };
    WebSocketsClient* ws = new WebSocketsClient();
    ws->onEvent(bij_event);
    bool gestart = false;
    unsigned long ping_ms = 0, ram_log_ms = 0;
    uint8_t herbouw_n = 0;
    // Verbinding helemaal opnieuw opbouwen: nieuwe client, en via het gewone startpad (geheugencheck + logregel).
    // De bibliotheek probeert zelf elke 15 s opnieuw, maar na een half-dode verbinding of een netwerkwissel bleef
    // dat soms eindeloos mislukken (0.2.261205.1: na "geen antwoord van de relay" een uur lang offline).
    auto herbouw = [&](const char* reden) {
        logboek_log("online: opnieuw opbouwen (%s, %u mislukt) | RAM %u", reden, (unsigned)_mislukt,
                    (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        bool was = _verbonden;
        if (gestart) ws->disconnect();
        delete ws;
        ws = new WebSocketsClient();
        ws->onEvent(bij_event);
        gestart = false; _verbonden = false; _mislukt = 0; _los_ms = millis();
        if (herbouw_n < 4) herbouw_n++;
        if (was) {   // alle app-klanten weg (bij een gewone disconnect doet het event dat)
            char* x = _ps_kopie("X", 1);
            if (x && xQueueSend(_in_q, &x, 0) != pdTRUE) free(x);
        }
    };
    unsigned long niet_nodig_sinds = 0;
    for (;;) {
        if (!_nodig()) {   // uitgezet of slave geworden: na 3 s alles opruimen en stoppen
            if (!niet_nodig_sinds) niet_nodig_sinds = millis();
            if (millis() - niet_nodig_sinds > 3000UL) {
                if (gestart) ws->disconnect();
                delete ws;
                _verbonden = false;
                _status = !online_aan ? "UIT" : "ALLEEN OP DE MASTER";
                char* p;
                while (xQueueReceive(_uit_q, &p, 0) == pdTRUE) free(p);
                p = _ps_kopie("X", 1);
                if (p && xQueueSend(_in_q, &p, 0) != pdTRUE) free(p);
                logboek_log("online: taak gestopt");
                _taak_h = nullptr;
                vTaskDelete(NULL);
            }
        } else niet_nodig_sinds = 0;
        bool mag = online_aan && wifi_verbonden && !wifi_ota_modus && net_modus != NET_SLAVE && _id[0];
        if (!mag) {
            if (gestart) { ws->disconnect(); gestart = false; _verbonden = false; }
            _status = !online_aan ? "UIT" : net_modus == NET_SLAVE ? "ALLEEN OP DE MASTER" : !wifi_verbonden ? "GEEN INTERNET" : "WACHT";
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }
        if (!gestart) {
            size_t vrij = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
            if (vrij < ONLINE_RAM_MIN) {
                snprintf(_status_ram, sizeof(_status_ram), "TE WEINIG GEHEUGEN: %u KB", (unsigned)(vrij / 1024));
                _status = _status_ram;
                if (!ram_log_ms || millis() - ram_log_ms > 60000UL) {   // zichtbaar in het logboek (max 1x per minuut)
                    ram_log_ms = millis(); logboek_log("online: wacht op geheugen | RAM %u", (unsigned)vrij);
                }
                vTaskDelay(pdMS_TO_TICKS(5000)); continue;
            }
            ram_log_ms = 0;
            char naam[48]; const char* bn = info_boot_naam();
            int k = 0;   // scheepsnaam %-gecodeerd (header mag alleen ASCII)
            for (const char* s = bn ? bn : ""; *s && k < (int)sizeof(naam) - 4; s++) {
                uint8_t c = (uint8_t)*s;
                if (isalnum(c) || c == '-' || c == '_' || c == '.') naam[k++] = c;
                else { snprintf(naam + k, 4, "%%%02X", c); k += 3; }
            }
            naam[k] = 0;
            snprintf(_hdr, sizeof(_hdr), "x-boot-id: %s\r\nx-boot-geheim: %s\r\nx-boot-naam: %s", _id, _geheim, naam);
            // .8: NIET beginSslWithCA(): die laat _client_cert/_client_key ongeïnitialiseerd (de constructor ook),
            // en met "new" is dat heap-rommel → als clientcertificaat gebruikt: crash in de taak "online"
            // (LoadProhibited, adres 0xa5a5a5a5 e.d.) of "VERBINDEN MISLUKT". Deze variant zet ze expliciet op NULL.
            ws->beginSslWithClientKey(ONLINE_HOST, 443, ONLINE_PAD, ONLINE_CA, nullptr, nullptr);
            ws->setExtraHeaders(_hdr);
            ws->setReconnectInterval(15000);
            gestart = true; _los_ms = millis();
            logboek_log("online: verbinden | RAM %u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        }
        ws->loop();
        _status = _verbonden ? "VERBONDEN" : (_mislukt ? "VERBINDEN MISLUKT" : "VERBINDEN...");
        char* p;
        while (xQueueReceive(_uit_q, &p, 0) == pdTRUE) {
            if (_verbonden) ws->sendTXT(p, strlen(p));
            free(p);
        }
        if (_verbonden && _code_vraag) { _code_vraag = false; ws->sendTXT("k", 1); }
        if (_verbonden && (_ping_nu || millis() - ping_ms > ONLINE_PING_MS)) { _ping_nu = false; ping_ms = millis(); ws->sendTXT("ping", 4); }
        // .6: na een netwerkwissel kan de oude verbinding "half dood" blijven (relay denkt dat we online zijn,
        // er komt niets meer aan). Twee pings zonder antwoord → helemaal opnieuw opbouwen (.261207.1: was
        // disconnect() en de bibliotheek laten herverbinden; dat lukte na een herstart soms een uur lang niet).
        if (_verbonden && millis() - _pong_ms > ONLINE_PONG_MAX_MS) { herbouw("geen antwoord van de relay"); herbouw_n = 0; }
        else if (_verbonden) herbouw_n = 0;
        // Lukt opnieuw verbinden niet binnen 1-4 minuten (oplopend): client weggooien en vers beginnen
        else if (gestart && _los_ms && millis() - _los_ms > (60000UL << (herbouw_n > 2 ? 2 : herbouw_n))) herbouw("lukt niet");
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static void _taak_start() {
    if (_taak_h || !_in_q || !_nodig()) return;
    TaskHandle_t h = nullptr;
    if (xTaskCreatePinnedToCore(_online_taak, "online", 10240, nullptr, 1, &h, 0) == pdPASS) _taak_h = h;
}

void online_tls_psram() {
    static bool gedaan = false;
    if (gedaan || !psramFound()) return;
    gedaan = true;
    mbedtls_platform_set_calloc_free(_tls_calloc, _tls_free);
}

void online_setup() {
    if (_in_q) return;
    online_tls_psram();
    _laden();
    _in_q  = xQueueCreate(12, sizeof(char*));
    _uit_q = xQueueCreate(24, sizeof(char*));
    _taak_start();
}

// ─── Hoofdlus ─────────────────────────────────────────────────────────────────
static uint8_t _niveau(const char* t) {
    if (!strncmp(t, "eigenaar", 8)) return NIVEAU_EIGENAAR;
    if (!strncmp(t, "deler", 5))    return NIVEAU_DELER;
    if (!strncmp(t, "loge", 4))     return NIVEAU_LOGE;
    return NIVEAU_GAST;
}
static int _slot_van(int c) { for (int i = 0; i < ONLINE_KLANTEN; i++) if (_slot_c[i] == c) return i; return -1; }

void online_verwerk() {
    if (!_in_q) return;
    { static unsigned long st_ms = 0; if (!_taak_h && _nodig() && millis() - st_ms > 5000UL) { st_ms = millis(); _taak_start(); } }
    {   // status veranderd (verbonden/mislukt): CONFIG → TOEGANG bijwerken
        static const char* vorig = nullptr;
        const char* nu = _status;
        if (nu != vorig) { vorig = nu; if (actief_scherm == SCREEN_CONFIG) scherm_bouwen = true; }
    }
    char* p;
    for (int n = 0; n < 4 && xQueueReceive(_in_q, &p, 0) == pdTRUE; n++) {   // max 4 per ronde
        char t = p[0];
        if (t == 'X') {
            for (int i = 0; i < ONLINE_KLANTEN; i++) if (_slot_c[i]) { _slot_c[i] = 0; bkos_online_dicht(i); }
        } else if (t == 'o') {                         // o<c>|<niveau>|<naam>
            int c = atoi(p + 1); const char* a = strchr(p, '|');
            int s = _slot_van(c);
            if (s < 0) s = _slot_van(0);
            if (s < 0 && c > 0 && a) {
                // .2 (6 dec): alle plekken bezet. Een telefoon die sliep of van netwerk wisselde laat bij de
                // relay vaak een dode verbinding achter die nog een plek houdt; na drie keer werd een nieuwe
                // app-verbinding stil genegeerd: wel gegevens (rondzendingen gaan naar elke app), maar geen
                // auth_ok en geen bediening ("inlog kwijt"). Nu: de plek die het langst niets zei maakt plaats.
                s = 0;
                for (int i = 1; i < ONLINE_KLANTEN; i++) if ((long)(_slot_ms[i] - _slot_ms[s]) < 0) s = i;
                logboek_log("online: plek van klant %d vrijgemaakt", _slot_c[s]);
                _slot_c[s] = 0; bkos_online_dicht(s);
            }
            if (c > 0 && s >= 0 && a) {
                _slot_c[s] = c; _slot_ms[s] = millis();
                const char* nm = strchr(a + 1, '|');
                logboek_log("online: app-klant %d (%s)", c, nm ? nm + 1 : "?");
                bkos_online_open(s, _niveau(a + 1));
            }
        } else if (t == 'd') {
            int s = _slot_van(atoi(p + 1));
            if (s >= 0 && _slot_c[s]) { _slot_c[s] = 0; bkos_online_dicht(s); }
        } else if (t == 'm') {                         // m<c>|<bericht>
            int c = atoi(p + 1);
            int s = _slot_van(c); const char* a = strchr(p, '|');
            if (s >= 0 && _slot_c[s] && a) { _slot_ms[s] = millis(); bkos_online_rx(s, String(a + 1)); }
            else if (c > 0 && _verbonden) {
                // .261207.1: een app die de boordcomputer niet kent (aanmelding na een herstart gemist, of plek
                // verdrongen) kreeg vroeger geen enkel antwoord: wel gegevens, geen bediening. Nu: "meld je opnieuw
                // aan" → de app verbindt opnieuw en de relay stuurt een verse aanmelding (o). Max 1x per 10 s per klant.
                static int vorige_c = 0; static unsigned long vorige_ms = 0;
                if (c != vorige_c || millis() - vorige_ms > 10000UL) {
                    vorige_c = c; vorige_ms = millis();
                    char* q = (char*)heap_caps_malloc(48, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                    if (q) {
                        snprintf(q, 48, "m%d|{\"t\":\"opnieuw_aanmelden\"}", c);
                        if (xQueueSend(_uit_q, &q, 0) != pdTRUE) { free(q); _weg++; }
                    }
                    logboek_log("online: onbekende app-klant %d, opnieuw aanmelden gevraagd", c);
                }
            }
        } else if (t == 's') {                         // s<n>|<zin>  → s<n>|<code>|<tekst>
            // Spraakopdracht (Siri/Google) via de relay. De relay heeft zijn eigen spraaksleutel al
            // gecontroleerd; hier beslist de boordcomputer zelf (SMARTHOME aan + welke uitgangen mogen).
            const char* a = strchr(p, '|');
            int nr = atoi(p + 1);
            char tekst[128];
            int code = a ? smarthome_opdracht(a + 1, "online", tekst, sizeof(tekst)) : 400;
            if (!a) snprintf(tekst, sizeof(tekst), "Onbekende opdracht.");
            char* q = (char*)heap_caps_malloc(160, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (q) {
                snprintf(q, 160, "s%d|%d|%s", nr, code, tekst);
                if (xQueueSend(_uit_q, &q, 0) != pdTRUE) { free(q); _weg++; }
            }
        } else if (t == 'l') {                         // l<n>|<pin>|<nr>|<actie>  → l<n>|<code>|<json>
            // Slot via de relay-route /slot (gebruiker met zijn pincode van 4 cijfers, zonder Google-account). De relay
            // remt per IP; de boordcomputer controleert de pincode zelf en remt daarnaast over alles samen.
            int nr = atoi(p + 1);
            char pin[8] = ""; int slotnr = 0; char actie = 'q';
            const char* a = strchr(p, '|');
            const char* b = a ? strchr(a + 1, '|') : nullptr;
            const char* c = b ? strchr(b + 1, '|') : nullptr;
            if (a && b && b - a - 1 < (int)sizeof(pin)) { memcpy(pin, a + 1, b - a - 1); pin[b - a - 1] = 0; }
            if (b) slotnr = atoi(b + 1);
            if (c && c[1]) actie = c[1];
            String js;
            int code = slot_online_opdracht(pin, slotnr, actie, js);
            size_t n = js.length() + 24;
            char* q = (char*)heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!q) q = (char*)malloc(n);
            if (q) {
                snprintf(q, n, "l%d|%d|%s", nr, code, js.c_str());
                if (xQueueSend(_uit_q, &q, 0) != pdTRUE) { free(q); _weg++; }
            }
        } else if (t == 'k') {                         // k<code>|<seconden>|<leden>
            const char* a = strchr(p, '|');
            if (a && a - p - 1 < (int)sizeof(_code)) {
                memcpy(_code, p + 1, a - p - 1); _code[a - p - 1] = 0;
                _code_tot = millis() + (unsigned long)atoi(a + 1) * 1000UL;
                const char* b = strchr(a + 1, '|'); _leden = b ? atoi(b + 1) : 0;
                scherm_bouwen = true;
            }
        }
        free(p);
    }
}

void online_stuur(int slot, const String& s) {
    if (!_uit_q || !_verbonden) return;
    int c = 0;
    if (slot >= 0) { if (slot >= ONLINE_KLANTEN || !_slot_c[slot]) return; c = _slot_c[slot]; }
    char kop[8]; int kl = snprintf(kop, sizeof(kop), "m%d|", c);
    char* p = (char*)heap_caps_malloc(kl + s.length() + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) { _weg++; return; }
    memcpy(p, kop, kl); memcpy(p + kl, s.c_str(), s.length()); p[kl + s.length()] = 0;
    if (xQueueSend(_uit_q, &p, 0) != pdTRUE) { free(p); _weg++; }
}

bool        online_verbonden()  { return _verbonden; }
bool        online_klant(int s) { return s >= 0 && s < ONLINE_KLANTEN && _slot_c[s] != 0; }
const char* online_status()     { return _status; }
void        online_koppelcode_vragen() { _code[0] = 0; _code_vraag = true; }
const char* online_koppelcode() { return (_code[0] && (long)(_code_tot - millis()) > 0) ? _code : ""; }
int         online_code_rest_s(){ long r = (long)(_code_tot - millis()); return r > 0 ? (int)(r / 1000) : 0; }
int         online_leden()      { return _leden; }

const char* online_boot_id() { return _id; }
const char* online_relay_host() { return ONLINE_HOST; }
#else   // andere platforms: geen internetbediening
bool online_aan = false;
void online_tls_psram() {}
uint32_t online_tls_intern_nu()   { return 0; }
uint32_t online_tls_intern_piek() { return 0; }
void online_setup() {}
void online_zet(bool aan) {}
bool online_verbonden() { return false; }
const char* online_status() { return "NIET BESCHIKBAAR"; }
void online_koppelcode_vragen() {}
const char* online_koppelcode() { return ""; }
int online_code_rest_s() { return 0; }
int online_leden() { return 0; }
void online_verwerk() {}
void online_stuur(int slot, const String& s) {}
bool online_klant(int slot) { return false; }
const char* online_boot_id() { return ""; }
const char* online_relay_host() { return ""; }
#endif
