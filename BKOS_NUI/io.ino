#include "io_deel.h"   // gedeelde IO: kanalen van andere computers achter de eigen kanalen
#include "io.h"
#include "io_herstart.h"    // herstart zonder te schakelen (pc-test: tools/test_io_herstart.cpp)
#include "io_handmatig.h"   // override bij handmatig schakelen in het IO-scherm (pc-test: tools/test_io_handmatig.cpp)
#include <ctype.h>
#include "app_state.h"
#include "meteo.h"
#include "hw_scherm.h"
#include "bkos_net.h"
#include "melding.h"
#include "lamp.h"
#include "slot.h"     // slot_drijf() in io_drijf_hoog()
#include "wifi.h"   // ntp_synced() — fail-safe "neem donker aan" zolang de tijd niet bekend is
#include "gast.h"   // NIVEAU_GAST/LOGE/DELER/EIGENAAR — io_min_niveau_voor_naam/_voor_lamp()
#include "io_diag.h" // flikker-diagnoselog — io_diag_log_drive()/_log_input() hieronder in io_cyclus()
#include "paneel.h"      // paneel_knop[]/paneel_aantal() — vaarpaneel-vinkje/migratie
#include "huispaneel.h"  // huispaneel_knop[]/huispaneel_aantal() — huispaneel-vinkje/migratie
#include "logboek.h"     // logboek_log() — warme herstart van de uitgangen
#if PLATFORM_ESP32
#include <Preferences.h>   // ketenlengte van de laatste ID-detectie (alleen bij wijziging geschreven)
#include "esp_system.h"  // esp_reset_reason() — warme herstart
#endif

byte licht_cfg_idx = 0;
bool interieur_kleur_rood = false;  // laatst berekende interieurkleur (true=rood, wit anders) — voor UI

// IO-protocol-timing richting de ATtiny (BKOSS) — zie io_tune_pck_ms/
// io_tune_sck_ms (hw_io.h/.ino), nu runtime instelbaar en persistent i.p.v.
// hardcoded, zodat de poorttest-app (bkos.io.*Timing*) stap voor stap een
// betrouwbare waarde kan opzoeken zonder telkens een nieuwe firmwarebuild.
// Zie io_cyclus() hieronder voor de volledige analyse van WAAROM dit nodig
// is (ATtiny's eigen ~30ms parallelle-klok-puls + ~7ms/teken pollinglus).

volatile bool io_direct_aanvraag = false;
volatile bool io_handmatig_aanvraag = false;
volatile bool io_staat_gewijzigd = false;

// io_actief is een gewone (niet-volatile, niet-atomaire) bool, maar wordt
// vanuit TWEE verschillende FreeRTOS-taken als reentrancy-guard gebruikt:
// io_cyclus() zelf (draait op Core 0 in _io_achtergrond_taak()) en
// io_handmatige_herscan() (aangeroepen vanuit de GUI-taak op Core 1, o.a.
// bkos.io.rescan()). Beide deden tot nu toe een kale "if (io_actief) return;
// io_actief = true;" — een klassieke check-then-act-race: als beide taken
// de check tegelijk (op de andere core, dus écht gelijktijdig, geen
// preemption-giswerk) doorlopen vóór een van beide io_actief al op true kon
// zetten, claimen ze allebei de "exclusieve" IO_SERIAL-bus en interleaven
// hun UART-verkeer naar de ATtiny — precies wat deze vlag moest voorkomen.
// _io_actief_claim() maakt het check+set atomair via een portMUX-kritieke
// sectie (zelfde patroon als melding.ino's _q_mux), zonder io_actief zelf
// van type te veranderen — alle overige (niet-racy, puur informatieve)
// leesplekken van io_actief blijven ongewijzigd werken.
#if PLATFORM_ESP32
static portMUX_TYPE _io_actief_mux = portMUX_INITIALIZER_UNLOCKED;
#define IO_ACTIEF_LOCK()    portENTER_CRITICAL(&_io_actief_mux)
#define IO_ACTIEF_UNLOCK()  portEXIT_CRITICAL(&_io_actief_mux)
#else
#define IO_ACTIEF_LOCK()
#define IO_ACTIEF_UNLOCK()
#endif

static inline bool _io_actief_claim() {
    bool gelukt = false;
    IO_ACTIEF_LOCK();
    if (!io_actief) { io_actief = true; gelukt = true; }
    IO_ACTIEF_UNLOCK();
    return gelukt;
}

// ─── Warme herstart: uitgangen meteen terug naar de laatst bekende stand (0.2.261209.2) ─────────
// Na elke IO-cyclus gaat de uitgangsstand (plus de verlichtingsstand waaruit io_verlichting_update() hem
// berekent) naar RTC-geheugen, dat een herstart overleeft (geen koude start). Na een onverwachte
// herstart (crash, waakhond, spanningsdip, software-herstart/OTA) wordt die stand teruggezet VÓÓR de
// eerste IO-verkeer, zodat lampen en bv. de TV niet eerst uit en daarna weer aan gaan.
// Ingangen blijven veilig: de drive loopt nog steeds uitsluitend via io_drijf_hoog().
static inline bool io_drijf_hoog(int kanaal);   // verderop gedefinieerd (enige drive-beslispunt)
static bool    _iw_hersteld    = false;   // deze start is de stand uit het RTC-geheugen teruggezet
static int     _iw_voorloop_n  = 0;       // aantal eigen kanalen in die stand (voor io_warm_voorloop)
static uint8_t _iw_auto_bekend = 0, _iw_nav_auto = 0, _iw_int_auto = 0;   // laatste "donker?"-uitkomst met bekende tijd
static void    _io_warm_bewaar(int n);
bool io_warm_hersteld() { return _iw_hersteld; }

// ─── HC GPIO helpers (Pico + WROOM) ──────────────────────────────────────
#if PLATFORM_PICO || PLATFORM_WROOM

static void _pck_puls() {
    digitalWrite(HC_PCK, LOW);  delayMicroseconds(100);
    digitalWrite(HC_PCK, HIGH); delayMicroseconds(100);
}

// Leest 1 byte (LSB eerst) van de HC_ID pin via seriële klok
static byte _lees_id_byte() {
    byte id = 0;
    for (int bit = 0; bit < 8; bit++) {
        digitalWrite(HC_SCK, LOW);  delayMicroseconds(10);
        if (digitalRead(HC_ID)) id |= (1 << bit);
        delayMicroseconds(10);
        digitalWrite(HC_SCK, HIGH); delayMicroseconds(10);
    }
    return id;
}

#endif // PLATFORM_PICO || PLATFORM_WROOM

void io_bkoss_check() {
#if PLATFORM_PICO || PLATFORM_WROOM
    bkoss_actief = false;  // geen ATtiny: HC shift-register IO
    return;
#else
    bkoss_actief = false;
    memset(bkoss_versie, 0, BKOSS_VERSIE_LEN);

    while (IO_SERIAL.available()) IO_SERIAL.read();
    IO_SERIAL.print("?\n");   // BKOSS antwoordt: "BKOS Serial 3217 V 0.4\r\n"

    String resp = "";
    unsigned long t = millis();
    while (millis() - t < 500) {
        while (IO_SERIAL.available()) {
            char c = IO_SERIAL.read();
            if (c == '\n') {
                resp.trim();
                if (resp.startsWith("BKOS Serial ")) {
                    bkoss_actief = true;
                    String info = resp.substring(12);  // "3217 V 0.4"
                    strncpy(bkoss_versie, info.c_str(), BKOSS_VERSIE_LEN - 1);
                }
                return;
            }
            if (c != '\r') resp += c;
        }
        vTaskDelay(pdMS_TO_TICKS(1));  // idle task moet kunnen draaien; yield() volstaat niet
    }
    // Timeout — BKOSS reageert niet
#endif
}

// Warme herstart: stond de ATtiny bij de herstart nog midden in een IO-cyclus (de ESP viel weg tussen "IO" en
// de afsluitende '\n'), dan schuift het volgende teken dat hij ziet ('?' van io_bkoss_check, of bootruis) een
// half register in de uitgangen (zichtbaar als knipperende lampen). Daarom eerst het volledige, herstelde
// patroon sturen plus '\n': zat hij midden in een cyclus, dan staan de laatste n bits goed en zet de afsluitende
// klokpuls precies de oude stand vast. Stond hij gewoon te wachten, dan leest hij "0101..." als onbekend
// commando en negeert hij het.
static void io_warm_voorloop() {
#if !(PLATFORM_PICO || PLATFORM_WROOM)
    int n = _iw_voorloop_n;
    if (!_iw_hersteld || n <= 0) return;
    while (IO_SERIAL.available()) IO_SERIAL.read();
    for (int i = 0; i < n; i++) {
        IO_SERIAL.print(io_drijf_hoog(n - 1 - i) ? '1' : '0');   // zelfde volgorde en beslispunt als io_cyclus()
        IO_SERIAL.flush();
        delay(io_tune_sck_ms);
        if ((i & 7) == 7) { delay(70); while (IO_SERIAL.available()) IO_SERIAL.read(); }   // ATtiny-buffer niet laten overlopen
    }
    IO_SERIAL.print('\n');
    IO_SERIAL.flush();
    delay(io_tune_pck_ms + 100);
    while (IO_SERIAL.available()) IO_SERIAL.read();
#endif
}

// ─── Herstart zonder te schakelen (0.2.261230.7, wens Brendan) ───────────────────────────────────────
// Zie io_herstart.h voor hoe de keten werkt. Volgorde bij het opstarten (alleen S3/CYD, ATtiny-brug):
//   1. Warme herstart met geldige RTC-stand: die stand (bestond al, 0.2.261209.2).
//   2. Markering op de ATtiny ("AT TIMEOUT" = 11) weg: de ATtiny is net aangezet, dus de hele keten had geen
//      stroom. Dan gewoon de opstartstand per kanaal (IO_BOOT_UIT/AAN/ONTHOUD), zoals altijd.
//   3. Anders eerst een andere boordcomputer vragen (ESP-NOW) die onze laatste stand kent.
//   4. Niets gevonden: de stand spiegelen uit de terugkoppeling (ingangslijn).
// In alle gevallen loopt eerst een IO-sessie die minstens 40 kanalen inleest en precies terugschrijft wat er
// moet staan (io_boot_spiegel), en daarna de ID-detectie die datzelfde patroon weer afschuift: geen van beide
// parallelle klokslagen verandert dan iets. Er wordt niets naar flash geschreven.
// Wat daarna anders is dan de automatische stand (een handmatig geschakelde uitgang) wordt weer als handmatig
// overgenomen in io_boot_stand_vasthouden() (vlak voor de IO-taak start).
static uint8_t  _ihs_bron     = IHS_BRON_GEEN;
static int      _ihs_marker   = -1;      // 1 = ATtiny hield stroom, 0 = vers aangezet, -1 = onbekend
static int      _ihs_boot_k   = 0;       // posities die de spiegelsessie zette (alleen tijdens het opstarten)
static int      _ihs_bekend_n = 0;       // posities met een bekende stand (RTC/partner)
static uint8_t  _ihs_fysiek[MAX_IO_KANALEN / 8];   // stand die na het opstarten op de uitgangen staat
static int      _ihs_fysiek_n = 0;
static uint8_t* _ihs_oud_out  = nullptr; // io_output[] vóór de spiegel (opstartstand per kanaal)
static char     _ihs_verslag[100] = "";  // laatste uitkomst (INFO/logboek)
const char* io_herstart_verslag() { return _ihs_verslag; }

// io_output[p] zo zetten dat io_drijf_hoog(p) == hoog (soort normaal/omgekeerd behouden; geblokkeerd blijft)
static void _ihs_zet_fysiek(int p, bool hoog) {
    uint8_t o = io_output[p];
    if (o == IO_GEBLOKKEERD || o == IO_INV_GEBLOKKEERD) return;
    bool inv = (o == IO_INV_UIT || o == IO_INV_AAN);
    io_output[p] = hoog ? (inv ? IO_INV_UIT : IO_AAN) : (inv ? IO_INV_AAN : IO_UIT);
}

#if !(PLATFORM_PICO || PLATFORM_WROOM)
static void _ihs_ser_stuur(void*, const char* t, int n) {
    IO_SERIAL.write((const uint8_t*)t, (size_t)n);
    IO_SERIAL.flush();
}
static int _ihs_ser_lees(void*, int wacht_ms) {
    unsigned long t = millis();
    while (!IO_SERIAL.available()) {
        if (millis() - t >= (unsigned long)wacht_ms) return -1;
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    return IO_SERIAL.read();
}
static void _ihs_leeg() { while (IO_SERIAL.available()) IO_SERIAL.read(); }

// "AT TIMEOUT ?" → 10 (standaard, ATtiny net aangezet) of 11 (onze markering: hij hield stroom). Daarna de
// markering (opnieuw) zetten. Een oudere BKOSS zonder dit commando antwoordt niet: onbekend (-1).
static int _ihs_marker_check() {
    _ihs_leeg();
    IO_SERIAL.print("AT TIMEOUT ?\n");
    IO_SERIAL.flush();
    char buf[24]; int n = 0;
    unsigned long t = millis();
    while (millis() - t < 250) {
        while (IO_SERIAL.available() && n < (int)sizeof(buf) - 1) buf[n++] = (char)IO_SERIAL.read();
        vTaskDelay(pdMS_TO_TICKS(2));
    }
    buf[n] = 0;
    int r = ihs_marker_uitkomst(buf);
    if (r != 1) {
        IO_SERIAL.print("AT TIMEOUT =11\n");
        IO_SERIAL.flush();
        delay(150);
        _ihs_leeg();
    }
    return r;
}

// Hoogste kanaal dat iets ingesteld heeft (naam, richting, opstartgedrag): die vallen altijd binnen de
// spiegel, zodat bv. een slot-uitgang nooit een plaatsvervangende 0 krijgt.
static int _ihs_hoogst_ingesteld() {
    int h = -1;
    for (int i = 0; i < MAX_IO_KANALEN; i++) {
        char std[IO_NAAM_LEN];
        snprintf(std, sizeof(std), "IO %d", i);
        if (strcmp(io_namen[i], std) != 0 || io_richting[i] || io_boot_gedrag[i]) h = i;
    }
    return h;
}

// Ketenlengte van de laatste geslaagde ID-detectie (NVS, alleen geschreven als hij verandert: in de praktijk
// alleen als er een module bij of af gaat). Bovengrens voor de spiegel: achter het eind van de keten leest de
// ingangslijn vaak enen ("inputs lezen ff"), en zonder grens zou elke start dan tot 240 kanalen doorlezen (~4 s).
static int _ihs_keten_lees() {
#if PLATFORM_ESP32
    Preferences p;
    if (!p.begin("ioherst", true)) return 0;
    int v = p.getUChar("keten", 0);
    p.end();
    return v;
#else
    return 0;
#endif
}
static void _ihs_keten_bewaar(int n) {
#if PLATFORM_ESP32
    if (n <= 0 || n > MAX_IO_KANALEN) return;
    static int laatst = -1;
    if (laatst < 0) laatst = _ihs_keten_lees();
    if (laatst == n) return;
    Preferences p;
    if (!p.begin("ioherst", false)) return;
    p.putUChar("keten", (uint8_t)n);
    p.end();
    laatst = n;
#endif
}

// Spiegelfase: bit voor positie p. Ingang nooit, slot volgt de bewaarde slotstand, bekende stand (RTC,
// partner, koude start) via io_drijf_hoog, anders de teruggelezen terugkoppeling.
static int _ihs_bit_cb(void*, int p, int in) {
    if (p < 0 || p >= MAX_IO_KANALEN) return 0;
    if (io_richting[p] == IO_RICHTING_IN) return 0;
    if (slot_drijf(p) >= 0) return io_drijf_hoog(p) ? 1 : 0;
    bool bekend = (_ihs_bron == IHS_BRON_KOUD) ||
                  ((_ihs_bron == IHS_BRON_RTC || _ihs_bron == IHS_BRON_PARTNER) && p < _ihs_bekend_n);
    if (!bekend) _ihs_zet_fysiek(p, in != 0);
    return io_drijf_hoog(p) ? 1 : 0;
}
static int _ihs_patroon_cb(void*, int p) { return (p >= 0 && p < MAX_IO_KANALEN && io_drijf_hoog(p)) ? 1 : 0; }

static const char* _ihs_bron_naam(uint8_t b) {
    switch (b) {
        case IHS_BRON_KOUD:    return "koude start (opstartstand)";
        case IHS_BRON_RTC:     return "RTC-geheugen";
        case IHS_BRON_PARTNER: return "andere boordcomputer";
        case IHS_BRON_SPIEGEL: return "terugkoppeling gespiegeld";
        default:               return "geen";
    }
}

// Stand van een andere boordcomputer (ESP-NOW, zie net_boot_stand_vragen in bkos_net.ino).
// Pakket: [0 magic, 1..4 nonce, 5 comp, 6 cnt, 7 vaarmodus, 8 licht, 9 cfg, 10 interieur, 11 donker-vlaggen,
//          12..13 leeftijd s, 14..26 lampen (bit n), 27.. io_output per kanaal (4 bits)]
static bool _ihs_partner_vragen() {
#if PLATFORM_ESP32
    uint8_t b[220];
    int n = net_boot_stand_vragen(b, sizeof(b));
    if (n < 27) return false;
    int cnt = b[6];
    if (cnt <= 0 || cnt > MAX_IO_KANALEN || n < 27 + (cnt + 1) / 2) return false;
    if (b[7] > 3 || b[8] > 2 || b[10] > 3) return false;
    for (int p = 0; p < cnt; p++) {
        uint8_t v = (b[27 + (p >> 1)] >> ((p & 1) * 4)) & 0x0F;
        io_output[p] = (v > IO_INV_GEBLOKKEERD) ? IO_UIT : v;
    }
    vaar_modus = b[7]; licht_instelling = b[8]; licht_cfg_idx = b[9]; interieur_modus = b[10];
    for (int nr = 1; nr <= LAMP_MAX && nr < 104; nr++) lamp_aan[nr] = (b[14 + nr / 8] >> (nr % 8)) & 1;
    if (b[11] & 1) { _iw_auto_bekend = 1; _iw_nav_auto = (b[11] >> 1) & 1; _iw_int_auto = (b[11] >> 2) & 1; }
    _iw_hersteld  = true;   // zelfde gevolgen als een warme herstart: lampen + vaarmodus niet opnieuw afleiden
    _ihs_bekend_n = cnt;
    logboek_log("IO: stand van computer %u overgenomen: %d kanalen, %u s oud", (unsigned)b[5], cnt,
                (unsigned)(b[12] | (b[13] << 8)));
    return true;
#else
    return false;
#endif
}

static void io_boot_spiegel() {
    if (!_ihs_oud_out) _ihs_oud_out = (uint8_t*)malloc(MAX_IO_KANALEN);
    if (_ihs_oud_out) memcpy(_ihs_oud_out, io_output, MAX_IO_KANALEN);
    int k0 = 40;   // minstens 5 modules (Brendan)
    k0 = max(k0, io_kanalen_cfg);
    k0 = max(k0, _ihs_hoogst_ingesteld() + 1);
    if (_ihs_bron == IHS_BRON_RTC || _ihs_bron == IHS_BRON_PARTNER) k0 = max(k0, _ihs_bekend_n);
    k0 = min(ihs_rond8(k0), MAX_IO_KANALEN);
    int keten = _ihs_keten_lees();
    int cap = (io_kanalen_max > 0) ? max(k0, ihs_rond8(io_kanalen_max))
            : (keten > 0)          ? max(k0, ihs_rond8(keten))
            :                        MAX_IO_KANALEN;
    cap = min(cap, MAX_IO_KANALEN);

    _ihs_leeg();
    IO_SERIAL.print("IO\n");
    IO_SERIAL.flush();
    delay(io_tune_pck_ms);   // ATtiny: commando lezen + eerste PCK (verandert niets, zie io_herstart.h)
    _ihs_leeg();
    IhsBus bus = {nullptr, _ihs_ser_stuur, _ihs_ser_lees};
    IhsResultaat* rp = (IhsResultaat*)malloc(sizeof(IhsResultaat));   // heap: DRAM-BSS op de classic ESP32 is krap
    if (!rp) { IO_SERIAL.print('\n'); IO_SERIAL.flush(); delay(io_tune_pck_ms); _ihs_leeg(); return; }   // nog niets geschoven
    IhsResultaat& r = *rp;
    unsigned long t0 = millis();
    ihs_spiegel(bus, k0, cap, _ihs_bit_cb, nullptr, &r);
    IO_SERIAL.print('\n');   // tweede PCK: zet precies wat er al stond
    IO_SERIAL.flush();
    delay(io_tune_pck_ms);
    _ihs_leeg();
    unsigned long duur = millis() - t0;
    if (!r.ok) {
        if (_ihs_oud_out) memcpy(io_output, _ihs_oud_out, MAX_IO_KANALEN);
        _ihs_boot_k = 0;
        snprintf(_ihs_verslag, sizeof(_ihs_verslag), "geen antwoord van de ATtiny (%s)", _ihs_bron_naam(_ihs_bron));
        logboek_log("IO: herstart-spiegel: geen antwoord van de ATtiny");
        free(rp);
        return;
    }
    _ihs_boot_k = r.k;
    for (int p = 0; p < r.k; p++) io_input[p] = ihs_bit(r.in, p);
    // Posities K .. 2K-1 kregen de plaatsvervangende 0 (die bestaan alleen als de ID-detectie straks meer
    // kanalen vindt dan K): io_output daarop afstemmen, anders schakelt de ID-detectie ze alsnog.
    for (int p = r.k; p < 2 * r.k && p < MAX_IO_KANALEN; p++) {
        if (io_richting[p] == IO_RICHTING_IN || slot_drijf(p) >= 0) continue;
        bool bekend = (_ihs_bron == IHS_BRON_KOUD) ||
                      ((_ihs_bron == IHS_BRON_RTC || _ihs_bron == IHS_BRON_PARTNER) && p < _ihs_bekend_n);
        if (!bekend) _ihs_zet_fysiek(p, false);
    }
    int aan = 0;
    for (int p = 0; p < r.k; p++) aan += ihs_bit(r.uit, p);
    snprintf(_ihs_verslag, sizeof(_ihs_verslag), "%s: %d kanalen, %d aan, %d bits, %lu ms%s%s",
             _ihs_bron_naam(_ihs_bron), r.k, aan, r.stappen, duur,
             r.verlengd ? ", meer modules gezien" : "", r.gemist ? ", antwoorden gemist" : "");
    logboek_log("IO: herstart-stand %s (ATtiny %s, %d gemist)", _ihs_verslag,
                _ihs_marker == 1 ? "hield stroom" : _ihs_marker == 0 ? "net aangezet" : "onbekend", r.gemist);
    free(rp);
}

// Na de ID-detectie: wat staat er nu fysiek op de eigen kanalen; posities buiten de eigen kanalen terug naar
// de opstartwaarde (die waren alleen nodig om de keten stil te houden). Gespiegeld: vaarmodus uit de relais.
static void _ihs_na_detect() {
    int n = io_zichtbaar();
    for (int p = 0; p < n; p++) ihs_zet(_ihs_fysiek, p, io_drijf_hoog(p) ? 1 : 0);
    _ihs_fysiek_n = n;
    if (_ihs_oud_out) for (int p = n; p < MAX_IO_KANALEN; p++) io_output[p] = _ihs_oud_out[p];
    _ihs_boot_k = 0;
    if (_ihs_bron != IHS_BRON_SPIEGEL) return;
    int m = -1, aantal = 0;
    for (int p = 0; p < n; p++) {
        if (io_richting[p] == IO_RICHTING_IN || !ihs_bit(_ihs_fysiek, p)) continue;
        int v = io_naam_is(p, "**haven") ? MODE_HAVEN : io_naam_is(p, "**zeilen") ? MODE_ZEILEN :
                io_naam_is(p, "**motor") ? MODE_MOTOR : io_naam_is(p, "**anker") ? MODE_ANKER : -1;
        if (v < 0) continue;
        if (v != m) { m = v; aantal++; }
    }
    if (aantal == 1 && m != vaar_modus) {
        logboek_log("IO: vaarmodus %d overgenomen uit het relais dat aan staat (was %d)", m, (int)vaar_modus);
        vaar_modus = m;
    }
}
#endif

void io_boot() {
    io_warm_voorloop();
    io_bkoss_check();
#if !(PLATFORM_PICO || PLATFORM_WROOM)
    _ihs_marker = _ihs_marker_check();
    if (_iw_hersteld)            { _ihs_bron = IHS_BRON_RTC; _ihs_bekend_n = _iw_voorloop_n; }
    else if (_ihs_marker == 0)   { _ihs_bron = IHS_BRON_KOUD; _ihs_bekend_n = MAX_IO_KANALEN; }
    else if (_ihs_partner_vragen()) _ihs_bron = IHS_BRON_PARTNER;
    else                           _ihs_bron = IHS_BRON_SPIEGEL;
    io_boot_spiegel();
#endif
    // io_detect() ALTIJD uitvoeren. Het heeft eigen timeouts (~0,5s) en breekt
    // direct af als er geen ATtiny antwoordt — het kan dus niet hangen, ook niet
    // bij testen zonder IO-hardware. Op de S3-build is IO_SERIAL = hardware UART0
    // (CDCOnBoot=default), geen USB CDC, dus IO_SERIAL.flush() blokkeert nooit.
    //
    // REGRESSIE-FIX (v0.1.5 werkte, latere builds niet): de gate
    // `if (bkoss_actief) io_detect()` brak ALLE IO zodra de "?"-versiehandshake
    // faalde (boot-timing of een ATtiny met afwijkend versie-antwoord) terwijl de
    // ATtiny wél was aangesloten. io_detect() liep dan niet → io_kanalen_cnt bleef
    // 0 → io_zichtbaar()==0 → io_cyclus() deed niets. In v0.1.5 liep io_detect()
    // altijd; dit herstelt dat gedrag.
    io_detect();
    // Vinden we kanalen, dan is de ATtiny aantoonbaar aanwezig → markeer actief,
    // ook als de versiestring niet (correct) terugkwam. Zo kloppen IO, splash,
    // INFO en CONFIG, en werkt io_attiny_slaap().
    if (io_kanalen_cnt > 0) bkoss_actief = true;
#if !(PLATFORM_PICO || PLATFORM_WROOM)
    _ihs_na_detect();
#endif
}

// Zelfde als io_detect(), maar veilig aan te roepen terwijl het systeem al
// normaal draait (de achtergrond-IO-taak op Core 0 kan op elk moment een
// io_cyclus() starten die dezelfde gedeelde IO_SERIAL-bus gebruikt). Claimt
// io_actief — exact de vlag die io_cyclus() zelf als reentrancy-guard
// gebruikt — zodat de twee elkaar nooit interleaven. Wacht tot 1s op een
// vrije bus; geeft daarna op (false) i.p.v. voor altijd te blokkeren.
bool io_handmatige_herscan() {
    unsigned long t0 = millis();
    while (!_io_actief_claim()) {
        if (millis() - t0 >= 1000) return false;
        vTaskDelay(pdMS_TO_TICKS(2));
    }
    io_detect();
    if (io_kanalen_cnt > 0) bkoss_actief = true;
    io_actief = false;
    return true;
}

// ─── Handmatige stappen (zie io.h) ────────────────────────────────────────────
static bool          _stap_sessie = false;
static unsigned long _stap_t0     = 0;
static char          _stap_txt[140];
static char          _stap_patroon[240];   // bitstream van deze sessie (gemaakt bij START via io_drijf_hoog: veilig)
static int           _stap_n = 0, _stap_verstuurd = 0;
static volatile bool _stap_in_gebruik = false;   // een Lua-aanroep is bezig: de watchdog (Core 0) blijft er dan af
static char          _stap_auto_txt[140] = "";   // melding als de watchdog de sessie zelf afsloot (eenmalig uit te lezen)

bool io_stap_actief() { return _stap_sessie; }
void io_stap_voortgang(int* v, int* t) { if (v) *v = _stap_verstuurd; if (t) *t = _stap_n; }

#if PLATFORM_PICO || PLATFORM_WROOM
const char* io_stap_start()          { return "niet beschikbaar op dit platform"; }
const char* io_stap_bits(int)        { return "niet beschikbaar op dit platform"; }
const char* io_stap_latch()          { return "niet beschikbaar op dit platform"; }
const char* io_stap_abort()          { return "niet beschikbaar op dit platform"; }
static void io_stap_watchdog() {}
const char* io_stap_auto_tekst() { return ""; }
#else
const char* io_stap_start() {
    _stap_in_gebruik = true;
    struct G { ~G() { _stap_in_gebruik = false; } } g_;
    if (_stap_sessie) return "Sessie loopt al: eerst LATCH of ABORT";
    if (!_io_actief_claim()) return "IO is bezig, probeer opnieuw";
    _stap_sessie = true; _stap_t0 = millis();
    _stap_n = io_zichtbaar(); if (_stap_n > 240) _stap_n = 240;
    for (int i = 0; i < _stap_n; i++) _stap_patroon[i] = io_drijf_hoog(_stap_n - 1 - i) ? '1' : '0';   // veilig: zelfde pad als een gewone cyclus
    _stap_verstuurd = 0;
    while (IO_SERIAL.available()) IO_SERIAL.read();
    IO_SERIAL.print("IO\n");
    IO_SERIAL.flush();
    delay(io_tune_pck_ms);                       // ATtiny leest het commando en slaat zijn eerste PCK-puls
    int stale = 0; while (IO_SERIAL.available()) { IO_SERIAL.read(); stale++; }
    // Patroon dat deze sessie gaat doorschuiven (kanaal k = bit k), als hex per module: dat is wat er "AAN" staat.
    uint8_t uitb[30] = {0};
    for (int k = 0; k < _stap_n; k++) if (_stap_patroon[_stap_n - 1 - k] == '1') uitb[k >> 3] |= (uint8_t)(1 << (k & 7));
    char hx[64]; io_diag_hex(uitb, _stap_n, hx);
    snprintf(_stap_txt, sizeof(_stap_txt), "START ok: eerste PCK geslagen. Patroon UIT=%s (%d kanalen, bit k = kanaal k)", hx, _stap_n);
    return _stap_txt;
}

// Stuurt `nb` volgende bits van het sessiepatroon (zonder pauze) en verzamelt de antwoorden van de ATtiny.
static int _stap_stuur(int nb, uint8_t* inb) {
    if (nb <= 0) return 0;
    IO_SERIAL.write((const uint8_t*)(_stap_patroon + _stap_verstuurd), nb);
    IO_SERIAL.flush();
    _stap_verstuurd += nb;
    int got = 0;
    unsigned long t = millis(), maxw = (unsigned long)nb * 10UL + 600UL;
    while (got < nb && millis() - t < maxw) {
        if (IO_SERIAL.available()) {
            char ch = IO_SERIAL.read();
            if (inb && ch == '1' && got < 240) inb[got >> 3] |= (uint8_t)(1 << (got & 7));
            got++;
        } else vTaskDelay(pdMS_TO_TICKS(1));
    }
    return got;
}

const char* io_stap_bits(int aantal) {
    _stap_in_gebruik = true;
    struct G { ~G() { _stap_in_gebruik = false; } } g_;
    if (!_stap_sessie) return "Eerst START";
    int rest = _stap_n - _stap_verstuurd;
    if (rest <= 0) return "Alle bits zijn al verstuurd: doe nu LATCH";
    int nb = (aantal <= 0 || aantal > rest) ? rest : aantal;
    uint8_t inb[30] = {0};
    unsigned long t0 = millis();
    int got = _stap_stuur(nb, inb);
    char hx[64]; io_diag_hex(inb, nb, hx);
    snprintf(_stap_txt, sizeof(_stap_txt), "BITS ok: +%d bits (%d/%d verstuurd), %d antwoorden in %lums, IN=%s (nog GEEN PCK)",
             nb, _stap_verstuurd, _stap_n, got, (unsigned long)(millis() - t0), hx);
    return _stap_txt;
}

static const char* _stap_sluit(const char* kop) {
    // Een half doorgeschoven register zou bij de laatste PCK-puls een verkeerd uitgangspatroon vastleggen
    // (alles opgeschoven). Daarom eerst de resterende bits sturen. Zijn er nog GEEN bits gestuurd, dan is er
    // niets opgeschoven en is de PCK-puls onschuldig (de uitgangen houden hun huidige stand).
    int aanvul = 0;
    if (_stap_verstuurd > 0 && _stap_verstuurd < _stap_n) { aanvul = _stap_n - _stap_verstuurd; _stap_stuur(aanvul, nullptr); }
    IO_SERIAL.print('\n');
    IO_SERIAL.flush();
    delay(io_tune_pck_ms);                       // ATtiny slaat zijn laatste PCK-puls
    int extra = 0; while (IO_SERIAL.available()) { IO_SERIAL.read(); extra++; }
    _stap_sessie = false;
    io_actief = false;
    if (aanvul > 0) snprintf(_stap_txt, sizeof(_stap_txt), "%s: eerst %d resterende bits aangevuld, laatste PCK geslagen, %d extra bytes terug", kop, aanvul, extra);
    else            snprintf(_stap_txt, sizeof(_stap_txt), "%s: laatste PCK geslagen, %d extra bytes terug", kop, extra);
    return _stap_txt;
}
const char* io_stap_latch() { _stap_in_gebruik = true; const char* r = _stap_sessie ? _stap_sluit("LATCH ok") : "Geen sessie: eerst START"; _stap_in_gebruik = false; return r; }
const char* io_stap_abort() { _stap_in_gebruik = true; const char* r = _stap_sessie ? _stap_sluit("ABORT") : "Geen sessie"; _stap_in_gebruik = false; return r; }

// Eenmalig uitleesbaar: tekst als de watchdog de sessie zelf heeft afgesloten ("" = niet gebeurd).
const char* io_stap_auto_tekst() {
    static char kopie[140];
    strlcpy(kopie, _stap_auto_txt, sizeof(kopie));
    _stap_auto_txt[0] = '\0';
    return kopie;
}

// Veiligheid: een vergeten sessie houdt de IO-bus vast. Sluit af na 120 s of zodra de app dicht is (was 30 s: te kort om
// rustig te kijken tussen de stappen, en de afsluiting stuurt zelf de resterende bits + PCK, dus zichtbaar op de lamp).
static void io_stap_watchdog() {
    if (_stap_in_gebruik || !_stap_sessie) return;
    bool tijd = (millis() - _stap_t0 > 120000UL), app_weg = !io_diag_opname_actief();
    if (!tijd && !app_weg) return;
    _stap_sluit(tijd ? "AUTO-AFSLUITING na 120 s" : "AUTO-AFSLUITING (app dicht)");
    strlcpy(_stap_auto_txt, _stap_txt, sizeof(_stap_auto_txt));
}
#endif

// Opstart-vaarmodus a.d.h.v. actief ingangskanalen (zie io.h). Wordt in
// hardware.ino aangeroepen ná een "stille" io_cyclus(true) — die heeft de
// actuele ingangsstand net in io_input[] gezet zonder er al iets mee te doen
// (geen actie/melding, geen scherm/net-aanraking vóór de rest van hw_setup()
// klaar is). Deze functie kijkt vervolgens gewoon naar die ingangsstand.
void io_boot_vaarmodus_bepalen() {
    if (!vaarmodus_auto) return;   // zelfde schakelaar als de live automatische wissel
    int n = io_zichtbaar();
    bool wil_motor = false, wil_zeilen = false, wil_anker = false, wil_haven = false;
    for (int i = 0; i < n; i++) {
        if (io_richting[i] != IO_RICHTING_IN || !io_input[i]) continue;
        switch (io_actie_aan[i]) {
            case IO_ACTIE_MODUS_MOTOR:  wil_motor  = true; break;
            case IO_ACTIE_MODUS_ZEILEN: wil_zeilen = true; break;
            case IO_ACTIE_MODUS_ANKER:  wil_anker  = true; break;
            case IO_ACTIE_MODUS_HAVEN:  wil_haven  = true; break;
            default: break;
        }
    }
    // Prioriteit bij meerdere gelijktijdig actieve kanalen: motor, zeilen, anker, haven.
    if      (wil_motor)  vaar_modus = MODE_MOTOR;
    else if (wil_zeilen) vaar_modus = MODE_ZEILEN;
    else if (wil_anker)  vaar_modus = MODE_ANKER;
    else if (wil_haven)  vaar_modus = MODE_HAVEN;
    // Geen enkel zo geconfigureerd kanaal actief: vaar_modus blijft op de
    // opstartwaarde uit state_load() (boot_vaar_modus, of de onthouden stand).
}

void io_detect() {
#if PLATFORM_PICO || PLATFORM_WROOM
    // HC GPIO: parallel klok zet modules in detectiemodus,
    // daarna 8 klokpulsen per module om het ID via HC_ID uit te lezen.
    io_aparaten_cnt = 0;
    io_kanalen_cnt  = 0;
    _pck_puls();
    for (int m = 0; m < MAX_MODULES; m++) {
        byte id = _lees_id_byte();
        if (id == 0 || id == 255) break;
        io_aparaten[io_aparaten_cnt++] = id;
        io_kanalen_cnt += (id == MODULE_LOGICA16 || id == MODULE_SCHAKEL16) ? 16 : 8;
    }
    return;
#else
    // Werk in tijdelijke buffers zodat de globale staat geldig blijft
    // terwijl de ATtiny in IOD-modus is (outputs zouden anders wegvallen).
    byte tmp_aparaten[MAX_MODULES];
    int  tmp_aparaten_cnt = 0;
    int  tmp_kanalen_cnt  = 0;

    while (IO_SERIAL.available()) IO_SERIAL.read();
    IO_SERIAL.print("IOD\n");
    IO_SERIAL.flush();
    delay(10);
    while (IO_SERIAL.available()) IO_SERIAL.read();

    // Per module 8 klokpulsen in één burst, dan de 8 ID-bits terug (io_herstart.h, zelfde als voorheen)
    IhsBus bus = {nullptr, _ihs_ser_stuur, _ihs_ser_lees};
    tmp_aparaten_cnt = ihs_ids_lezen(bus, tmp_aparaten, MAX_MODULES);
    for (int m = 0; m < tmp_aparaten_cnt; m++) {
        byte id = tmp_aparaten[m];
        tmp_kanalen_cnt += (id == MODULE_LOGICA16 || id == MODULE_SCHAKEL16) ? 16 : 8;
    }
    _ihs_keten_bewaar(tmp_kanalen_cnt);

    // 0.2.261209.2: de detectie schuift via de uitgangslijn alleen nullen door ("00000000" per module), en de
    // afsluitende '\n' laat de ATtiny een klokpuls geven die dat register vastzet: ALLE uitgangen gingen dan even
    // uit tot de eerstvolgende io_cyclus (bij elke herstart en elke herscan: lampen knipperen, TV valt weg).
    // Daarom vóór de '\n' het actuele uitgangspatroon nog doorschuiven, precies zoals io_cyclus() het stuurt:
    // de laatste n bits in de keten zijn dan de gewenste stand. Ingangen: io_drijf_hoog() (altijd laag).
    // 0.2.261230.7: ook als de ID's niet te lezen zijn (voorheen werd dan niets afgeschoven en schoof de latch
    // alle uitgangen een module op), en bij het opstarten minstens zo ver als de spiegelsessie kwam.
    int n = 0;
    if (tmp_kanalen_cnt > 0) n = (io_kanalen_cfg > 0) ? max(tmp_kanalen_cnt, io_kanalen_cfg) : tmp_kanalen_cnt;
    else                     n = io_zichtbaar();   // ID onleesbaar: de bekende eigen kanalen
    if (io_kanalen_max > 0) n = min(n, io_kanalen_max);
    if (_ihs_boot_k > n) n = _ihs_boot_k;
    if (io_ext_begrensd && n > io_ext_basis) n = io_ext_basis;
    n = min(n, MAX_IO_KANALEN);
    if (n > 0) ihs_patroon_schuiven(bus, n, _ihs_patroon_cb, nullptr);

    IO_SERIAL.print('\n');
    delay(100);
    while (IO_SERIAL.available()) IO_SERIAL.read();

    // Schrijf pas na voltooide detectie — geen tussentijdse n=0 toestand
    memcpy(io_aparaten, tmp_aparaten, tmp_aparaten_cnt);
    io_aparaten_cnt = tmp_aparaten_cnt;
    io_kanalen_cnt  = tmp_kanalen_cnt;
#endif
}

// ─── Dynamo-bekrachtiging op **motor ─────────────────────────────────────────
// Het kanaal **motor is een INGANG: het voelt aan de dynamo (D+) of de motor
// draait. Bij een ontbrekende laadlampdraad bekrachtigt de dynamo zichzelf niet,
// waardoor D+ laag blijft ook als de motor wel loopt. Daarom zet deze routine
// periodiek heel kort spanning op datzelfde kanaal; loopt de motor, dan neemt de
// dynamo het over en blijft D+ hoog nadat wij hebben losgelaten.
//
// Volgorde: 1 cyclus aan-zetten → 1s wachten → 3 cycli op rij los-zetten
// (DYN_LOSLAAT_CYCLI) → 4s wachten → meten. Meten gebeurt pas op een verse
// io_cyclus ná het loslaten, zodat we onze eigen drive niet terugmeten. Dit
// herhaalt zich bij elk interval. Buiten deze sequentie (DYN_RUST) blijft
// het kanaal continu bewaakt via de gewone hartslag-cycli, met een 3-op-rij-
// bevestiging tegen spookwaarnemingen — zie io_dynamo_bewaking() verderop.
#define DYN_PULS_MS       1000UL  // duur van de bekrachtigingspuls
#define DYN_SETTLE_MS     4000UL  // wachttijd na loslaten vóór de meting
#define DYN_CYCLUS_MAX    3000UL  // opgeven als de IO-bus geen cyclus afrondt
#define DYN_LOSLAAT_CYCLI 3       // bevestigende cycli na het loslaten (niet 1)
#define DYN_KAND_MS       3000UL  // tijd tussen bevestigingsmetingen tijdens bewaking
#define DYN_KAND_NODIG    3       // aantal gelijke metingen op rij nodig
#define DYN_BOOT_LAAG_MS   3000UL // pin moet dit lang aaneengesloten laag zijn na opstarten
#define DYN_BOOT_POLL_MS    500UL // hoe vaak een verse meting geforceerd wordt tijdens dat venster

enum { DYN_RUST, DYN_PULS, DYN_LOSLATEN, DYN_WACHT, DYN_METEN };

byte          dynamo_puls_min = 0;      // 0=uit, anders interval in minuten
volatile bool motor_draait    = false;  // laatste detectie: dynamo levert spanning

static byte          dyn_fase           = DYN_RUST;
static int           dyn_kanaal         = -1;
static unsigned long dyn_puls_start     = 0;
static unsigned long dyn_los_ms         = 0;
static unsigned long dyn_verzoek        = 0;
static unsigned long dyn_laatste        = 0;
static byte          dyn_loslaat_teller = 0;  // aantal reeds gedraaide loslaat-cycli

// Idle-bewaking (alleen tijdens DYN_RUST): 3-op-rij-bevestiging tegen
// spookwaarnemingen. dyn_kand_teller==0 betekent "niets in behandeling".
static byte          dyn_kand_waarde       = 0;
static byte          dyn_kand_teller       = 0;
static unsigned long dyn_kand_volgende     = 0;
static unsigned long dyn_kand_verzoek      = 0;
static bool          dyn_kand_cyclus_bezig = false;

// Boot-instelvenster: bij opstarten kan deze pin (D+, ruisgevoelig) een tijdje
// hoog uitlezen vóórdat hij daadwerkelijk settelt. Zolang dat zo is, mag noch
// de puls-timer, noch io_dynamo_bewaking() met dit kanaal aan de slag.
static bool          dyn_boot_klaar        = false;
static unsigned long dyn_boot_laag_sinds   = 0;   // 0 = nog geen lage meting in de huidige reeks
static unsigned long dyn_boot_laatste_poll = 0;
static unsigned long dyn_boot_verzoek      = 0;
static bool          dyn_boot_bezig        = false;

// Mag dit kanaal op dit moment door de bekrachtigingspuls hoog gehouden worden?
// Bewust een pure tijdstoets: ook als de toestandsmachine zou blijven hangen,
// vervalt de drive vanzelf na DYN_PULS_MS. De puls kan dus nooit blijven staan.
static bool io_dynamo_drijft(int kanaal) {
    if (dyn_fase != DYN_PULS || dyn_kanaal < 0 || kanaal != dyn_kanaal) return false;
    return (millis() - dyn_puls_start < DYN_PULS_MS);
}

// Is dit het actieve dynamokanaal? Zo ja, dan mag io_cyclus() NOOIT op de
// eerste ruwe io_input-overgang een actie/melding afvuren — niet tijdens de
// puls-sequentie (dan zien we onze eigen spanning, en de meting vlak erna is
// nog te ruisgevoelig) en ook niet in rust zonder bevestiging (dan moet eerst
// io_dynamo_bewaking() de 3-op-rij-bevestiging doorlopen tegen spookwaar-
// nemingen). Alle actie/melding-afvuring voor dit kanaal loopt uitsluitend
// via _dyn_actie_vuur(), aangeroepen vanuit io_dynamo_bewaking() — nooit
// vanuit io_cyclus() zelf en niet direct vanuit de puls-sequentie.
static bool io_dynamo_bezig(int kanaal) {
    return (dynamo_puls_min > 0 && kanaal == io_dynamo_kanaal());
}

// Vuurt de geconfigureerde actie/melding voor het dynamokanaal af, en werkt
// motor_draait bij. De status wordt uitsluitend bepaald door de idle-
// bewaking (DYN_KAND, 3 metingen op rij), niet door de puls-sequentie zelf.
static void _dyn_actie_vuur(int kanaal, bool nieuw) {
    if (nieuw == motor_draait) return;
    io_actie_uitvoeren(nieuw ? io_actie_aan[kanaal] : io_actie_uit[kanaal],
                       io_actie_param[kanaal]);
    if ((nieuw  && (io_alert[kanaal] == IO_ALERT_BIJ_AAN || io_alert[kanaal] == IO_ALERT_BEIDE)) ||
        (!nieuw && (io_alert[kanaal] == IO_ALERT_BIJ_UIT || io_alert[kanaal] == IO_ALERT_BEIDE)))
        melding_io_trigger(kanaal, nieuw);
    motor_draait = nieuw;
}

// ─── Veiligheid: bepaalt of een kanaal fysiek HOOG mag worden aangestuurd ─────
// Dit is het ENIGE beslispunt voor de uitgangsdrive (zowel HC-register als
// ATtiny). Een kanaal dat als INGANG is geconfigureerd wordt hier altijd als
// LAAG behandeld, ongeacht wat io_output[] bevat. Zo kan een ingang nooit per
// ongeluk stroom krijgen — ook niet als vaarmodus/verlichtingslogica de
// io_output[] van een ingangskanaal zou zetten. Veiligheid: een ingang mag
// nooit uitgangsfunctionaliteit krijgen.
//
// Eén uitzondering: de dynamo-bekrachtiging op **motor (zie hierboven). Die
// mag een ingang hoog trekken, maar uitsluitend het kanaal dat de sequentie
// zelf heeft gekozen en uitsluitend binnen het tijdvenster van de puls.
// io_output[] speelt daarbij geen rol — een ingang volgt nooit io_output[].
static inline bool io_drijf_hoog(int kanaal) {
    if (io_richting[kanaal] == IO_RICHTING_IN) return io_dynamo_drijft(kanaal);
    // Slot-uitgang (**SLOT/**SLOT_<n>): volgt uitsluitend de slotstand (slot.cpp), nooit io_output[] dat
    // elders (IO-tab, paneel, Lua, ESP-NOW) beschreven kan zijn. Een ingang komt hier nooit (regel hierboven).
    { int s = slot_drijf(kanaal); if (s >= 0) return s != 0; }
    byte out = io_output[kanaal];
    return (out == IO_AAN || out == IO_INV_UIT || out == IO_INV_GEBLOKKEERD);
}

void io_cyclus(bool stil) {
    if (!_io_actief_claim()) return;

    int n = io_zichtbaar();   // Respecteert io_kanalen_cfg override
    if (n == 0) { io_actief = false; return; }
    io_diag_cyclus_tick();

#if PLATFORM_PICO || PLATFORM_WROOM
    // HC shift register cyclus (Pico + WROOM)
    // Parallelle klok laadt huidige uitgangswaarden
    _pck_puls();

    for (int i = 0; i < n; i++) {
        int i_uit = n - (i + 1);  // uitgang: omgekeerde volgorde (shift register)

        digitalWrite(HC_SCK, LOW);
        delayMicroseconds(10);

        // Uitgang zetten (omgekeerd) — ingangskanalen worden nooit aangestuurd
        bool gedreven = io_drijf_hoog(i_uit);
        digitalWrite(HC_UIT, gedreven ? HIGH : LOW);
        io_diag_log_drive(i_uit, gedreven);

        // Ingang lezen (gewone volgorde)
        bool nieuw = digitalRead(HC_IN);
        if (nieuw != io_input[i]) {
            io_diag_log_input(i, nieuw);
            // Het dynamokanaal (io_dynamo_bezig) vuurt hier nooit een actie af:
            // tijdens de puls-sequentie is dat onze eigen drive, en in rust
            // moet io_dynamo_bewaking() eerst de 3-op-rij-bevestiging doorlopen.
            if (!stil && io_richting[i] == IO_RICHTING_IN && !io_dynamo_bezig(i)) {
                io_actie_uitvoeren(nieuw ? io_actie_aan[i] : io_actie_uit[i],
                                   io_actie_param[i]);
                if ((nieuw  && (io_alert[i] == IO_ALERT_BIJ_AAN || io_alert[i] == IO_ALERT_BEIDE)) ||
                    (!nieuw && (io_alert[i] == IO_ALERT_BIJ_UIT || io_alert[i] == IO_ALERT_BEIDE)))
                    melding_io_trigger(i, nieuw);
            }
            io_input[i] = nieuw;
            io_gewijzigd[i] = true;
        }

        delayMicroseconds(10);
        digitalWrite(HC_SCK, HIGH);
        delayMicroseconds(10);
    }

    // Afsluitende parallel klok stuurt nieuwe uitgangswaarden door naar registers
    _pck_puls();

    io_runned    = true;
    io_actief    = false;
    io_gecheckt  = millis();
    io_diag_auto_verwerk();
    return;
#else
    // Gewijzigd-vlaggen wissen zodat io_loop weet dat outputs verstuurd zijn
    for (int i = 0; i < n; i++) io_gewijzigd[i] = false;

    uint32_t diag_t0 = millis();
    uint8_t  diag_tmo = 0, diag_extra = 0, diag_stale = 0;
    uint8_t  diag_uit[30] = {0}, diag_in[30] = {0};   // volledige momentopname: wat gestuurd/teruggelezen is
    while (IO_SERIAL.available()) { IO_SERIAL.read(); if (diag_stale < 255) diag_stale++; }
    IO_SERIAL.print("IO\n");
    IO_SERIAL.flush();
    // De ATtiny (BKOSS) doet vóór hij ook maar één bit leest eerst een eigen
    // parallelle-klok-puls (3× p_delay=10ms ≈ 30ms) — deze wachttijd
    // (io_tune_pck_ms) moet dat ruim overtreffen, anders begint onze burst al
    // te versturen vóórdat de ATtiny start met lezen.
    delay(io_tune_pck_ms);
    while (IO_SERIAL.available()) { IO_SERIAL.read(); if (diag_stale < 255) diag_stale++; }

    // Stuur ALLE outputs in één keer (omgekeerde volgorde voor shift registers).
    // De ATtiny verwerkt pas per volledige module (8 bits) en stuurt dan de inputs
    // terug — bit-voor-bit interleaven geeft een 1-positie verschuiving.
    // Gepaced via io_tune_sck_ms om de ATtiny's UART-ontvangbuffer niet te
    // laten overlopen.
    for (int i = 0; i < n; i++) {
        // Ingangskanalen worden nooit aangestuurd (altijd '0')
        int  kanaal   = n - 1 - i;
        bool gedreven = io_drijf_hoog(kanaal);
        io_diag_log_drive(kanaal, gedreven);
        if (gedreven && kanaal < 240) diag_uit[kanaal >> 3] |= (uint8_t)(1 << (kanaal & 7));
        IO_SERIAL.print(gedreven ? '1' : '0');
        IO_SERIAL.flush();
        delay(io_tune_sck_ms);
    }

    // Lees ALLE inputs nadat de ATtiny alle outputs heeft verwerkt
    for (int i = 0; i < n; i++) {
        unsigned long t = millis();
        while (!IO_SERIAL.available() && millis() - t < 200) vTaskDelay(pdMS_TO_TICKS(1));

        char c = '0';
        if (IO_SERIAL.available()) c = IO_SERIAL.read();
        else if (diag_tmo < 255) diag_tmo++;

        bool nieuw = (c == '1');
        if (nieuw && i < 240) diag_in[i >> 3] |= (uint8_t)(1 << (i & 7));
        if (nieuw != io_input[i]) {
            io_diag_log_input(i, nieuw);
            // Het dynamokanaal (io_dynamo_bezig) vuurt hier nooit een actie af:
            // tijdens de puls-sequentie is dat onze eigen drive, en in rust
            // moet io_dynamo_bewaking() eerst de 3-op-rij-bevestiging doorlopen.
            if (!stil && io_richting[i] == IO_RICHTING_IN && !io_dynamo_bezig(i)) {
                io_actie_uitvoeren(
                    nieuw ? io_actie_aan[i] : io_actie_uit[i],
                    io_actie_param[i]);
                if ((nieuw  && (io_alert[i] == IO_ALERT_BIJ_AAN || io_alert[i] == IO_ALERT_BEIDE)) ||
                    (!nieuw && (io_alert[i] == IO_ALERT_BIJ_UIT || io_alert[i] == IO_ALERT_BEIDE)))
                    melding_io_trigger(i, nieuw);
            }
            io_input[i] = nieuw;
            io_gewijzigd[i] = true;
        }
    }

    IO_SERIAL.print('\n');
    delay(io_tune_pck_ms);  // de ATtiny's afsluitende slag_pck() heeft dezelfde settle-tijd nodig
    while (IO_SERIAL.available()) { IO_SERIAL.read(); if (diag_extra < 255) diag_extra++; }
    io_diag_cyclus_einde(diag_t0, diag_tmo, diag_extra, diag_stale, n, diag_uit, diag_in);

    _io_warm_bewaar(n);   // stand die nu fysiek op de uitgangen staat → RTC (warme herstart)
    io_runned = true;
    io_actief = false;
    io_gecheckt = millis();
    io_diag_auto_verwerk();   // na het UART-gedeelte; stuurt zelf een rapport bij een gedetecteerde dip
#endif
}

// ─── FreeRTOS IO-taak (alleen ESP32, Core 0) ─────────────────────────────────
// io_cyclus() blokkeert ~70ms (UART naar ATtiny). Door dit op Core 0 te draaien
// blijft Core 1 (UI loop) altijd responsief.
#if PLATFORM_ESP32
static void _io_achtergrond_taak(void*) {
    static bool          bevestig_actief = false;
    static unsigned long bevestig_start  = 0;

    for (;;) {
        io_stap_watchdog();
        // 0.2.261129.3: elke computer stuurt altijd zijn EIGEN modules aan, ook een gekoppelde slave
        // (gedeelde IO, io_deel.h). Voorheen stopte een slave hiermee zodra hij gekoppeld was.
        {
            unsigned long nu = millis();

            if (io_diag_pauze_actief()) {
                // Flikkerlog-app open met "reguliere cycli gepauzeerd": alleen cycli die de app zelf vraagt.
                if (io_handmatig_aanvraag) {
                    io_handmatig_aanvraag = false;
                    io_diag_reden = 1;
                    io_cyclus();
                    io_staat_gewijzigd = true;
                }
                vTaskDelay(10 / portTICK_PERIOD_MS);
                continue;
            }
            if (io_handmatig_aanvraag) { io_handmatig_aanvraag = false; io_direct_aanvraag = true; }

            bool aanvraag  = io_direct_aanvraag;
            bool gewijzigd = false;
            int  n         = io_zichtbaar();
            for (int i = 0; i < n; i++) {
                if (io_gewijzigd[i]) { gewijzigd = true; break; }
            }

            unsigned long hartslag_ms = tft_actief
                ? (unsigned long)io_heartbeat_aan * 1000UL
                : (unsigned long)io_heartbeat_uit * 1000UL;
            bool minimum_ok    = (nu - io_gecheckt >= IO_MIN_INTERVAL);
            bool tijd_verlopen = (nu - io_gecheckt >= hartslag_ms);

            if (aanvraag || (gewijzigd && minimum_ok) || tijd_verlopen) {
                if (aanvraag) io_direct_aanvraag = false;
                bool was_wijziging = ((aanvraag || gewijzigd) && !tijd_verlopen);
                io_diag_reden = (aanvraag || gewijzigd) ? 1 : 0;
                io_cyclus();
                io_staat_gewijzigd = true;
                if (net_modus == NET_MASTER) net_io_sturen();
                if (was_wijziging) {
                    bevestig_actief = true;
                    bevestig_start  = nu;
                }
            }
            if (bevestig_actief && (nu - bevestig_start >= 2000UL)) {
                bevestig_actief = false;
                io_diag_reden = 2;
                io_cyclus();
                io_staat_gewijzigd = true;
                if (net_modus == NET_MASTER) net_io_sturen();
            }

            io_dynamo_loop();   // dynamo-bekrachtiging op **motor
        }
        vTaskDelay(10 / portTICK_PERIOD_MS);
    }
}
#endif

void io_setup_taak() {
#if PLATFORM_ESP32
    xTaskCreatePinnedToCore(
        _io_achtergrond_taak,
        "io_taak",
        6144,
        nullptr,
        2,       // hogere prioriteit dan loopTask (1) zodat het niet uitgehongerd raakt
        nullptr,
        0        // Core 0 — zelfde core als WiFi/ESP-NOW
    );
#endif
}

void io_loop() {
#if PLATFORM_ESP32
    // IO cyclus loopt in _io_achtergrond_taak op Core 0.
    // Hier alleen schermnotificatie verwerken vanuit Core 1.
    if (io_staat_gewijzigd) {
        io_staat_gewijzigd = false;
        io_runned          = true;
    }
    {
        static unsigned long zekering_gecheckt = 0;
        unsigned long nu = millis();
        if (nu - zekering_gecheckt >= 5000) {
            zekering_gecheckt = nu;
            io_zekering_check();   // elke computer bewaakt zijn eigen kanalen (gedeelde IO)
        }
    }
    {
        static unsigned long boot_onthoud_gecheckt = 0;
        unsigned long nu = millis();
        if (nu - boot_onthoud_gecheckt >= 5000) {
            boot_onthoud_gecheckt = nu;
            if (hw_io_boot_onthouden_bijwerken())
                hw_io_cfg_opslaan();
        }
    }
#else
    // Pico: io_cyclus() is snel (GPIO, geen UART) — gewoon in de main loop

    unsigned long nu = millis();

    static bool          bevestig_actief = false;
    static unsigned long bevestig_start  = 0;

    bool gewijzigd = false;
    int n = io_zichtbaar();
    for (int i = 0; i < n; i++) {
        if (io_gewijzigd[i]) { gewijzigd = true; break; }
    }

    unsigned long hartslag_ms = tft_actief
        ? (unsigned long)io_heartbeat_aan * 1000UL
        : (unsigned long)io_heartbeat_uit * 1000UL;

    bool minimum_ok    = (nu - io_gecheckt >= IO_MIN_INTERVAL);
    bool tijd_verlopen = (nu - io_gecheckt >= hartslag_ms);

    if ((gewijzigd && minimum_ok) || tijd_verlopen) {
        bool was_wijziging = (gewijzigd && !tijd_verlopen);
        io_cyclus();
        if (was_wijziging) {
            bevestig_actief = true;
            bevestig_start  = nu;
        }
    }

    if (bevestig_actief && (nu - bevestig_start >= 2000UL)) {
        bevestig_actief = false;
        io_cyclus();
    }

    {
        static unsigned long zekering_gecheckt = 0;
        if (nu - zekering_gecheckt >= 5000) {
            zekering_gecheckt = nu;
            io_zekering_check();
        }
    }
    {
        static unsigned long boot_onthoud_gecheckt = 0;
        if (nu - boot_onthoud_gecheckt >= 5000) {
            boot_onthoud_gecheckt = nu;
            if (hw_io_boot_onthouden_bijwerken()) hw_io_cfg_opslaan();
        }
    }

    io_dynamo_loop();   // dynamo-bekrachtiging op **motor
#endif
}

// ─── Dynamo-bekrachtiging: toestandsmachine ──────────────────────────────────
// Wordt aangeroepen vanaf dezelfde plek als io_cyclus() (Core 0 op ESP32, main
// loop op Pico), zodat io_gecheckt en io_input[] niet over cores gelezen worden.
// Beide aanroeppunten liggen al binnen de master/standalone/ongekoppeld-check,
// dus een gekoppelde slave pulst nooit — die heeft geen eigen IO-hardware.

// Het **motor-kanaal, maar alleen als het ook echt als ingang is ingesteld.
// Staat het op UITGANG, dan is het het gewone vaarmodus-relais en blijven we
// eraf: bekrachtigen heeft daar geen betekenis.
int io_dynamo_kanaal() {
    int n = io_zichtbaar();
    if (n > MAX_IO_KANALEN) n = MAX_IO_KANALEN;
    for (int i = 0; i < n; i++)
        if (io_richting[i] == IO_RICHTING_IN && io_naam_is(i, NAAM_PREFIX_MOTOR)) return i;
    return -1;
}

// Forceer een io_cyclus: op ESP32 pikt de achtergrondtaak io_direct_aanvraag op,
// op Pico kijkt io_loop() naar io_gewijzigd[]. Zonder dit zou een puls van 1s
// tussen twee hartslagen (30s/120s) door vallen en de hardware nooit bereiken.
static void _dyn_cyclus_forceren(int kanaal) {
    if (kanaal >= 0 && kanaal < MAX_IO_KANALEN) io_gewijzigd[kanaal] = true;
    io_direct_aanvraag = true;
}

// Is er een io_cyclus afgerond ná het gegeven moment? Strikt groter: een cyclus
// die in dezelfde milliseconde als het verzoek afrondt, was al onderweg vóór wij
// de vlag zetten en bevat dus nog de oude uitgangsstand.
static bool _dyn_cyclus_klaar(unsigned long sinds) {
    return ((long)(io_gecheckt - sinds) > 0);
}

// Effectieve ingangsstand voor weergave/logica. Voor het **motor-dynamokanaal
// geeft dit de laatst BEVESTIGDE meting (motor_draait) terug in plaats van de
// ruwe io_input[]: tijdens en vlak na de bekrachtigingspuls zelf staat de ruwe
// ingang kort hoog omdat WIJ die spanning zetten — dat zegt niets over de
// dynamo. motor_draait wordt alleen bijgewerkt in rust (io_dynamo_loop, DYN_RUST)
// en na de meting 4s ná het loslaten (DYN_METEN), dus is dit altijd de laatst
// geverifieerde, stabiele waarde. Voor elk ander kanaal is dit gewoon io_input[].
bool io_kanaal_input_effectief(int kanaal) {
    if (kanaal == io_dynamo_kanaal()) return motor_draait;
    return io_input[kanaal];
}

// Bootgate: forceert elke DYN_BOOT_POLL_MS een verse io_cyclus en houdt bij hoe
// lang de aflezing aaneengesloten laag is. Elke hoge meting reset de reeks. Pas
// zodra de reeks DYN_BOOT_LAAG_MS aaneengesloten laag heeft gestaan, geeft dit
// blijvend true terug (eenmalig venster — géén doorlopende herhaling nadien).
static bool io_dynamo_boot_gate(int kanaal) {
    if (dyn_boot_klaar) return true;
    unsigned long nu = millis();

    if (!dyn_boot_bezig) {
        if (nu - dyn_boot_laatste_poll < DYN_BOOT_POLL_MS) return false;
        dyn_boot_laatste_poll = nu;
        dyn_boot_verzoek      = nu;
        dyn_boot_bezig        = true;
        _dyn_cyclus_forceren(kanaal);
        return false;
    }
    if (!_dyn_cyclus_klaar(dyn_boot_verzoek)) {
        if (nu - dyn_boot_verzoek > DYN_CYCLUS_MAX) dyn_boot_bezig = false;  // opnieuw proberen
        return false;
    }
    dyn_boot_bezig = false;

    if (io_input[kanaal]) {
        dyn_boot_laag_sinds = 0;                          // hoog: reeks opnieuw beginnen
    } else if (dyn_boot_laag_sinds == 0) {
        dyn_boot_laag_sinds = nu;                          // eerste lage meting van deze reeks
    } else if (nu - dyn_boot_laag_sinds >= DYN_BOOT_LAAG_MS) {
        dyn_boot_klaar = true;
    }
    return dyn_boot_klaar;
}

// Idle-bewaking: buiten de puls-sequentie (alleen tijdens DYN_RUST aangeroepen)
// blijft dit kanaal continu in de gaten gehouden via de gewone hartslag-cycli
// (io_input[] wordt sowieso al elke 30-120s ververst), zodat een echte
// statuswijziging niet hoeft te wachten op het volgende geplande interval.
// Tegen spookwaarnemingen (ruis op de D+-lijn) wordt een afwijking pas
// geaccepteerd na DYN_KAND_NODIG (3) metingen op rij die hetzelfde zeggen,
// elk DYN_KAND_MS (3s) uit elkaar — wijkt een tussentijdse meting af, dan
// begint de telling gewoon opnieuw met die nieuwe waarde als kandidaat.
static void io_dynamo_bewaking(int kanaal) {
    unsigned long nu = millis();

    if (dyn_kand_teller == 0) {
        // Niets in behandeling: alleen kijken of de (door de gewone hartslag
        // ververste) io_input inmiddels afwijkt van de laatst bevestigde stand.
        bool huidig = io_input[kanaal];
        if (huidig == motor_draait) return;
        dyn_kand_waarde   = huidig;
        dyn_kand_teller   = 1;
        dyn_kand_volgende = nu + DYN_KAND_MS;
        return;
    }

    if (!dyn_kand_cyclus_bezig) {
        if (nu < dyn_kand_volgende) return;
        dyn_kand_verzoek      = nu;
        dyn_kand_cyclus_bezig = true;
        _dyn_cyclus_forceren(kanaal);
        return;
    }

    if (!_dyn_cyclus_klaar(dyn_kand_verzoek)) {
        if (nu - dyn_kand_verzoek > DYN_CYCLUS_MAX) {
            // Geen cyclus binnengekomen: laat deze poging vallen, probeer opnieuw.
            dyn_kand_cyclus_bezig = false;
            dyn_kand_volgende     = nu + DYN_KAND_MS;
        }
        return;
    }

    dyn_kand_cyclus_bezig = false;
    bool vers = io_input[kanaal];
    if (vers == dyn_kand_waarde) {
        dyn_kand_teller++;
        if (dyn_kand_teller >= DYN_KAND_NODIG) {
            _dyn_actie_vuur(kanaal, dyn_kand_waarde);   // 3 op rij gelijk: geaccepteerd
            dyn_kand_teller = 0;
            return;
        }
        dyn_kand_volgende = nu + DYN_KAND_MS;
    } else {
        // Afwijkende meting: begin opnieuw met deze nieuwe waarde als kandidaat.
        dyn_kand_waarde   = vers;
        dyn_kand_teller   = 1;
        dyn_kand_volgende = nu + DYN_KAND_MS;
    }
}

void io_dynamo_loop() {
    unsigned long nu = millis();

    if (dynamo_puls_min == 0) {          // functie uit: nooit pulsen
        dyn_fase              = DYN_RUST;
        dyn_kanaal            = -1;
        dyn_kand_teller       = 0;
        dyn_kand_cyclus_bezig = false;
        return;
    }

    switch (dyn_fase) {
        case DYN_RUST: {
            int k = io_dynamo_kanaal();
            if (k < 0) {
                motor_draait          = false;
                dyn_kand_teller       = 0;
                dyn_kand_cyclus_bezig = false;
                return;
            }

            // Vlak na opstarten kan deze pin nog een tijdje hoog uitlezen
            // (restlading/ruis op de D+-lijn) — pas als hij minstens 3s
            // aaneengesloten laag heeft gestaan mag er iets mee gebeuren.
            if (!io_dynamo_boot_gate(k)) return;

            // Idle-bewaking blijft actief zolang we niet aan een nieuwe puls
            // beginnen — reageert op echte veranderingen tussen twee geplande
            // intervallen door, met een 3-op-rij-bevestiging tegen ruis.
            io_dynamo_bewaking(k);

            if (nu - dyn_laatste < (unsigned long)dynamo_puls_min * 60000UL) return;

            // Bewaking pauzeren: een eventuele lopende bevestiging is nu
            // achterhaald, de aankomende puls levert zo meteen een verse,
            // gevalideerde meting op. dyn_kand_cyclus_bezig MOET ook mee
            // resetten — anders denkt de eerstvolgende bewakingsronde na
            // deze puls dat een allang-vervallen cyclus-aanvraag nog loopt,
            // en slaat hij zijn eigen verse cyclus-aanvraag over.
            dyn_kand_teller       = 0;
            dyn_kand_cyclus_bezig = false;
            dyn_kanaal      = k;
            dyn_puls_start  = nu;
            dyn_fase        = DYN_PULS;
            _dyn_cyclus_forceren(k);
            break;
        }

        case DYN_PULS:
            if (nu - dyn_puls_start < DYN_PULS_MS) return;
            // io_dynamo_drijft() geeft vanaf nu false: volgende cyclus laat los
            dyn_fase           = DYN_LOSLATEN;
            dyn_loslaat_teller = 0;
            dyn_verzoek        = nu;
            _dyn_cyclus_forceren(dyn_kanaal);
            break;

        // Niet met één cyclus genoegen nemen: draai DYN_LOSLAAT_CYCLI (3) losse,
        // volledig afgeronde cycli op rij die allemaal '0' voor dit kanaal
        // versturen, vóór we verdergaan. Eén enkele cyclus bleek in de praktijk
        // niet altijd genoeg om het kanaal fysiek weer laag te krijgen.
        case DYN_LOSLATEN:
            if (!_dyn_cyclus_klaar(dyn_verzoek)) {
                if (nu - dyn_verzoek > DYN_CYCLUS_MAX) { dyn_fase = DYN_RUST; dyn_laatste = nu; }
                return;
            }
            dyn_los_ms = io_gecheckt;    // laatst bevestigde loslaat-cyclus
            dyn_loslaat_teller++;
            if (dyn_loslaat_teller < DYN_LOSLAAT_CYCLI) {
                dyn_verzoek = nu;
                _dyn_cyclus_forceren(dyn_kanaal);
                return;    // blijf in DYN_LOSLATEN voor de volgende cyclus
            }
            dyn_fase = DYN_WACHT;
            break;

        case DYN_WACHT:
            if (nu - dyn_los_ms < DYN_SETTLE_MS) return;
            dyn_verzoek = nu;
            dyn_fase    = DYN_METEN;
            _dyn_cyclus_forceren(dyn_kanaal);
            break;

        case DYN_METEN:
            if (!_dyn_cyclus_klaar(dyn_verzoek)) {
                if (nu - dyn_verzoek > DYN_CYCLUS_MAX) { dyn_fase = DYN_RUST; dyn_laatste = nu; }
                return;
            }
            // De kanaalindeling kan tussentijds veranderd zijn (rediscovery loopt
            // elke 30s, de sequentie duurt ~5s): alleen meten als dit nog steeds
            // hetzelfde **motor-ingangskanaal is.
            if (dyn_kanaal != io_dynamo_kanaal()) { dyn_fase = DYN_RUST; dyn_laatste = nu; return; }

            // Deze verse meting, 4s na loslaten, bepaalt NIET zelf de status —
            // vlak na de puls is dit kanaal (D+ lijn) een bekende ruisbron, dus
            // één enkele meting hier kan net zo goed spookwaarneming zijn. De
            // puls dient uitsluitend om de dynamo te bekrachtigen; de status
            // wordt uitsluitend bepaald buiten de puls om, door de gewone
            // idle-bewaking (3 metingen op rij, elk 3s uit elkaar) die na
            // terugkeer naar DYN_RUST gewoon verder observeert.
            dyn_laatste  = nu;
            dyn_fase     = DYN_RUST;
            break;
    }
}

// ─── Naamherkenning ──────────────────────────────────────────────────────────
// Vergelijkt tolerant: spaties vooraan/achteraan tellen niet mee en hoofd-/
// kleine letters maken niet uit. Een kanaal "**usb " reageert dus net zo goed
// op "**USB" als een kanaal dat exact zo getypt is.
static const char* _naam_kop(const char* s) {
    while (*s == ' ') s++;
    return s;
}

static bool _naam_prefix(const char* naam, const char* prefix) {
    naam   = _naam_kop(naam);
    prefix = _naam_kop(prefix);
    int pl = strlen(prefix);
    while (pl > 0 && prefix[pl - 1] == ' ') pl--;   // spaties achteraan negeren
    if (pl == 0) return false;                      // lege prefix matcht niets
    for (int i = 0; i < pl; i++) {
        if (naam[i] == '\0') return false;
        if (tolower((unsigned char)naam[i]) != tolower((unsigned char)prefix[i])) return false;
    }
    return true;
}

bool io_naam_is(int kanaal, const char* prefix) {
    return _naam_prefix(io_namen[kanaal], prefix);
}

// Zoals io_naam_is, maar de "**"-markering is optioneel aan beide kanten.
// Alleen voor door de gebruiker ingevoerde apparaatnamen (PANEEL-knoppen, Lua):
// een knop "USB" vindt zo ook kanaal "**USB" en omgekeerd. De vaste
// systeemnamen (**L_..., **haven, ...) blijven io_naam_is gebruiken, zodat een
// kanaal dat gewoon "motor" heet niet ineens door de vaarmodus wordt geschakeld.
static const char* _naam_zonder_ster(const char* s) {
    s = _naam_kop(s);
    if (s[0] == '*' && s[1] == '*') s += 2;
    return s;
}

bool io_naam_match(int kanaal, const char* naam) {
    if (_naam_prefix(io_namen[kanaal], naam)) return true;
    return _naam_prefix(_naam_zonder_ster(io_namen[kanaal]), _naam_zonder_ster(naam));
}

// ─── Genummerde IL-lampgroepen ("**IL_wit<N>"/"**IL_rood<N>", N=1..99) ───────
// Geeft voor kanaal `kanaal` terug: -1 = exact "**<kleur_prefix>" (ongenummerd,
// bestaand gedrag: volgt altijd de kleur), 1..99 = lampnummer uit de suffix,
// 0 = geen match (naam begint niet met kleur_prefix, of de suffix is geen
// zuiver 1-2-cijferig getal 1-99).
static int _il_kleur_lamp_nr(int kanaal, const char* kleur_prefix) {
    if (!io_naam_is(kanaal, kleur_prefix)) return 0;
    const char* s = io_namen[kanaal];
    while (*s == ' ') s++;
    s += strlen(kleur_prefix);
    if (*s == '\0') return -1;
    int nr = 0, digits = 0;
    while (s[digits] >= '0' && s[digits] <= '9' && digits < 2) { nr = nr * 10 + (s[digits] - '0'); digits++; }
    s += digits;
    while (*s == ' ') s++;
    if (digits == 0 || *s != '\0' || nr < 1 || nr > LAMP_MAX) return 0;
    return nr;
}

// Herkent de VIRTUELE schakelnaam "**IL_<N>" (N=1..99, geen kleur) zoals
// gebruikt door een PANEEL-knop, de webapp of Lua. Geeft 0 terug als `naam`
// niet dit patroon volgt (dan gaat io_apparaat_toggle/staat3 gewoon door met
// de normale kanaal-naam-matching). Tolerant zoals io_naam_match: "**" mag
// weggelaten worden, hoofdletterongevoelig.
int io_il_lamp_nr(const char* naam) {
    const char* s = naam;
    while (*s == ' ') s++;
    if (s[0] == '*' && s[1] == '*') s += 2;
    const char* p = "IL_";
    for (int i = 0; i < 3; i++) {
        if (s[i] == '\0' || tolower((unsigned char)s[i]) != tolower((unsigned char)p[i])) return 0;
    }
    s += 3;
    int nr = 0, digits = 0;
    while (s[digits] >= '0' && s[digits] <= '9' && digits < 2) { nr = nr * 10 + (s[digits] - '0'); digits++; }
    s += digits;
    while (*s == ' ') s++;
    if (digits == 0 || *s != '\0' || nr < 1 || nr > LAMP_MAX) return 0;
    return nr;
}

int io_il_kanaal_lamp_nr(int kanaal) {
    int wit_nr = _il_kleur_lamp_nr(kanaal, "**IL_wit");
    if (wit_nr >= 1) return wit_nr;
    int rood_nr = _il_kleur_lamp_nr(kanaal, "**IL_rood");
    if (rood_nr >= 1) return rood_nr;
    return 0;
}

bool io_lamp_effectief_aan(int nr) {
    // Scant io_output[] (al door io_verlichting_update() correct bepaald,
    // incl. kleurmodus) i.p.v. die logica hier te herhalen — blijft zo
    // gegarandeerd in sync met wat er daadwerkelijk aangestuurd wordt.
    int n = io_totaal();   // ook lampen op andere computers (gedeelde IO)
    for (int i = 0; i < n && i < MAX_IO_KANALEN; i++) {
        if (io_il_kanaal_lamp_nr(i) == nr && io_output[i] == IO_AAN) return true;
    }
    return false;
}

// Ongenummerd exact "**IL_wit"/"**IL_rood" (_il_kleur_lamp_nr() == -1) — zie
// io_verlichting_update() voor hoe dit onderscheiden wordt van de genummerde
// lampgroepen hierboven.
bool io_hoofdverlichting_aanwezig() {
    int n = io_totaal();   // ook lampen op andere computers (gedeelde IO)
    for (int i = 0; i < n && i < MAX_IO_KANALEN; i++) {
        if (_il_kleur_lamp_nr(i, "**IL_wit") == -1 || _il_kleur_lamp_nr(i, "**IL_rood") == -1) return true;
    }
    return false;
}

bool io_hoofdverlichting_aan() {
    int n = io_totaal();   // ook lampen op andere computers (gedeelde IO)
    for (int i = 0; i < n && i < MAX_IO_KANALEN; i++) {
        bool is_hoofd = (_il_kleur_lamp_nr(i, "**IL_wit") == -1) || (_il_kleur_lamp_nr(i, "**IL_rood") == -1);
        if (is_hoofd && io_output[i] == IO_AAN) return true;
    }
    return false;
}

void io_hoofdverlichting_toggle() {
    interieur_modus = (interieur_modus == INTERIEUR_UIT) ? INTERIEUR_AUTO : INTERIEUR_UIT;
}

String io_naam_clean(int kanaal) {
    String s = String(io_namen[kanaal]);
    s.trim();
    return s;
}

byte io_licht_staat(int kanaal) {
    bool sig = io_kanaal_input_effectief(kanaal);
    // Een ingang heeft geen "koelt af"/"geen signaal"-nuance — dat hoort bij een
    // uitgang die net is losgelaten en waarvan het relais nog naijlt. Voor een
    // ingang (zoals **motor) is er niets om na te ijlen: toon gewoon de stand.
    if (io_richting[kanaal] == IO_RICHTING_IN)
        return sig ? LSTATE_ECHT_AAN : LSTATE_ECHT_UIT;
    bool uit = (io_output[kanaal] == IO_UIT || io_output[kanaal] == IO_INV_UIT);
    if (uit && !sig)  return LSTATE_ECHT_UIT;
    if (uit && sig)   return LSTATE_KOELT_AF;
    if (!uit && !sig) return LSTATE_GEEN_SIGNAAL;
    return LSTATE_ECHT_AAN;
}

// Tijdsgebaseerde helpers voor LICHT_AUTO. Zolang de klok nog nooit gesynchro-
// niseerd is (geen NTP-fix gehad) OF er nog geen zonsondergangtijd bekend is
// (geen weerdata opgehaald), kunnen we simpelweg niet weten of het dag of
// nacht is — dan uit voorzorg AANNEMEN dat het donker is (liever onnodig
// navigatie-/deklicht aan dan geen licht als het toch nacht blijkt: bij ANKER
// betekent dit licht aan, bij ZEILEN/MOTOR licht aan + interieur op rood).
// `time(nullptr)` zonder ntp_synced() geeft een zinloze waarde (sinds-boot-
// seconden of epoch 0), dus die vergelijking mag dan sowieso niet gebeuren.
static bool _tijd_onbekend() { return !ntp_synced() || meteo_zonsondergang <= 0; }

// Zonder bekende tijd "neem donker aan" — behalve na een warme herstart: dan de laatste uitkomst van vóór de
// herstart aanhouden tot tijd en zonsondergang weer bekend zijn (anders sprongen navigatie-/rode lampen na elke
// herstart overdag even aan).
static bool _nav_licht_auto_aan() {
    if (_tijd_onbekend()) return (_iw_hersteld && _iw_auto_bekend) ? (_iw_nav_auto != 0) : true;
    time_t nu = time(nullptr);
    bool r = !meteo_is_dag && (nu >= meteo_zonsondergang + (long)licht_nav_offset_min * 60L);
    _iw_nav_auto = r; _iw_auto_bekend = 1;
    return r;
}

static bool _int_rood_auto_aan() {
    if (_tijd_onbekend()) return (_iw_hersteld && _iw_auto_bekend) ? (_iw_int_auto != 0) : true;
    time_t nu = time(nullptr);
    bool r = !meteo_is_dag && (nu >= meteo_zonsondergang + (long)licht_int_offset_min * 60L);
    _iw_int_auto = r; _iw_auto_bekend = 1;
    return r;
}

// Tijdelijke handmatige kleuroverrule op INTERIEUR_AUTO — voor het HAVEN-
// dashboard: WIT/ROOD daar verlaat AUTO nooit (blijft "AUTO" op het
// vaardashboard), maar overrult tijdelijk welke kleur auto momenteel geeft.
// Vervalt vanzelf zodra vaar_modus verandert (zie io_verlichting_update()) —
// zowel bij een handmatige als een automatische modus-wissel, want beide
// lopen via dezelfde vaar_modus-toewijzing.
static int  _int_overrule            = -1;   // -1 = geen overrule, 0 = wit, 1 = rood
static byte _int_overrule_vaarmodus  = 255;  // vaar_modus toen de overrule werd gezet

// Kleur per lampgroep (zie io.h). _lk_afw = groepen die de ANDERE kleur hebben dan _lk_basis
// (de hoofdkleur toen ze gekozen werden: 0 wit, 1 rood, -1 = geen afwijkingen).
#define LK_BYTES 13
static uint8_t _lk_afw[LK_BYTES];
static int8_t  _lk_basis = -1;
static bool _lk_bit(int nr) { return nr >= 1 && nr < LK_BYTES * 8 && ((_lk_afw[nr >> 3] >> (nr & 7)) & 1); }
static bool _lk_leeg() { for (int i = 0; i < LK_BYTES; i++) if (_lk_afw[i]) return false; return true; }
void io_lamp_kleur_wis() {
    if (_lk_basis < 0 && _lk_leeg()) return;
    memset(_lk_afw, 0, sizeof(_lk_afw)); _lk_basis = -1;
    logboek_log("lampkleur: alle groepen weer gelijk");
}
bool io_lamp_rood(int nr) {
    if (_lk_basis >= 0 && _lk_bit(nr)) return _lk_basis == 0;   // afwijkend: de andere kleur dan de basis
    return interieur_kleur_rood;
}
int io_lamp_kleur_afwijking(int nr) {
    if (_lk_basis < 0 || !_lk_bit(nr)) return -1;
    return _lk_basis == 0 ? 1 : 0;
}
int io_lamp_kleur_afwijkingen() {
    if (_lk_basis < 0) return 0;
    int n = 0;
    for (int nr = 1; nr <= LAMP_MAX; nr++) if (_lk_bit(nr)) n++;
    return n;
}
void io_lamp_kleur_zet(int nr, bool rood) {
    if (nr < 1 || nr > LAMP_MAX) return;
    int hoofd = interieur_kleur_rood ? 1 : 0;
    if (_lk_basis >= 0 && _lk_basis != hoofd) { memset(_lk_afw, 0, sizeof(_lk_afw)); _lk_basis = -1; }   // verouderd
    if ((int)rood == hoofd) _lk_afw[nr >> 3] &= (uint8_t)~(1 << (nr & 7));
    else { _lk_afw[nr >> 3] |= (uint8_t)(1 << (nr & 7)); _lk_basis = (int8_t)hoofd; }
    if (_lk_leeg()) _lk_basis = -1;
    logboek_log("lampkleur: groep %d %s", nr, rood ? "rood" : "wit");
}
void io_lamp_kleur_export(uint8_t* bits13, uint8_t* basis) {
    if (_lk_basis < 0) { memset(bits13, 0, LK_BYTES); *basis = 0; return; }
    memcpy(bits13, _lk_afw, LK_BYTES); *basis = (uint8_t)(_lk_basis + 1);
}
void io_lamp_kleur_import(const uint8_t* bits13, uint8_t basis) {
    if (basis < 1 || basis > 2) { memset(_lk_afw, 0, sizeof(_lk_afw)); _lk_basis = -1; return; }
    memcpy(_lk_afw, bits13, LK_BYTES); _lk_basis = (int8_t)(basis - 1);
    if (_lk_leeg()) _lk_basis = -1;
}

// ─── Warme herstart: opslaan/terugzetten (zie het blok bovenaan dit bestand) ──────────────────────
#if PLATFORM_ESP32
#define IO_WARM_MAGIC 0xB0057A7EUL
#define IO_WARM_NIB   (MAX_IO_KANALEN / 2)
#define IO_WARM_LAMP  ((LAMP_MAX + 8) / 8)
struct IoWarm {
    uint32_t magic, volgnr;
    uint16_t n, reserve;
    uint8_t  vaar_modus, interieur_modus, licht_instelling, licht_cfg_idx;
    int8_t   int_overrule;
    uint8_t  int_overrule_vm, auto_bekend, nav_auto, int_auto;
    uint8_t  out[IO_WARM_NIB];      // io_output[] per kanaal, 4 bits (waarden 0..5)
    uint8_t  lamp[IO_WARM_LAMP];    // lamp_aan[] als bits
    uint32_t crc;
    // Als lidfuncties (niet als losse functies met IoWarm in de signatuur: de Arduino-prototypegenerator zet die
    // bovenaan het bestand, vóór deze struct, en dan breekt de build).
    uint32_t bereken_crc() const {
        const uint8_t* p = (const uint8_t*)this;
        uint32_t h = 2166136261UL;
        for (size_t i = 0; i < offsetof(IoWarm, crc); i++) { h ^= p[i]; h *= 16777619UL; }
        return h;
    }
    bool geldig() const { return magic == IO_WARM_MAGIC && n <= MAX_IO_KANALEN && crc == bereken_crc(); }
};
static RTC_NOINIT_ATTR IoWarm   _iw[2];          // twee vakken om en om: een herstart midden in het schrijven laat het andere heel
static RTC_NOINIT_ATTR uint32_t _iw_reeks_magic;
static RTC_NOINIT_ATTR uint32_t _iw_reeks;       // warme herstellingen op rij zonder 10 min stabiel draaien
static uint32_t _iw_volg = 0;
static IoWarm   _iw_laatst;                      // laatst geschreven inhoud (RAM), om niet onnodig te schrijven
static portMUX_TYPE _iw_mux = portMUX_INITIALIZER_UNLOCKED;

static void _io_warm_bewaar(int n) {
    if (n < 0) n = 0;
    if (n > MAX_IO_KANALEN) n = MAX_IO_KANALEN;
    if (_iw_reeks && millis() > 600000UL) _iw_reeks = 0;   // 10 min stabiel: reeks voorbij
    IoWarm w;
    memset(&w, 0, sizeof(w));
    w.magic = IO_WARM_MAGIC;
    w.n = (uint16_t)n;
    w.vaar_modus = vaar_modus; w.interieur_modus = interieur_modus;
    w.licht_instelling = licht_instelling; w.licht_cfg_idx = licht_cfg_idx;
    w.int_overrule = (int8_t)_int_overrule; w.int_overrule_vm = _int_overrule_vaarmodus;
    w.auto_bekend = _iw_auto_bekend; w.nav_auto = _iw_nav_auto; w.int_auto = _iw_int_auto;
    for (int i = 0; i < n; i++) w.out[i >> 1] |= (uint8_t)((io_output[i] & 0x0F) << ((i & 1) * 4));
    for (int i = 0; i <= LAMP_MAX; i++) if (lamp_aan[i]) w.lamp[i >> 3] |= (uint8_t)(1 << (i & 7));
    portENTER_CRITICAL(&_iw_mux);
    bool zelfde = (_iw_volg != 0 && memcmp(&w.n, &_iw_laatst.n, offsetof(IoWarm, crc) - offsetof(IoWarm, n)) == 0);
    if (!zelfde) {
        w.volgnr = ++_iw_volg;
        w.crc = w.bereken_crc();
        _iw_laatst = w;
    }
    portEXIT_CRITICAL(&_iw_mux);
    if (!zelfde) _iw[w.volgnr & 1] = w;
}

void io_warm_herstel() {
    esp_reset_reason_t r = esp_reset_reason();
    bool warm = (r == ESP_RST_SW || r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT ||
                 r == ESP_RST_WDT || r == ESP_RST_BROWNOUT || r == ESP_RST_EXT);
    if (_iw_reeks_magic != IO_WARM_MAGIC) { _iw_reeks_magic = IO_WARM_MAGIC; _iw_reeks = 0; }
    const IoWarm* w = nullptr;
    bool g0 = _iw[0].geldig(), g1 = _iw[1].geldig();
    if (g0 && g1) w = (_iw[1].volgnr > _iw[0].volgnr) ? &_iw[1] : &_iw[0];
    else if (g0)  w = &_iw[0];
    else if (g1)  w = &_iw[1];
    _iw_volg = w ? w->volgnr : 0;   // nieuwe vakken altijd met een hoger volgnummer (anders wint later een oude stand)
    if (!warm) w = nullptr;
    if (!w) {
        _iw_reeks = 0;
        if (warm) logboek_log("IO: herstart zonder bruikbare stand in RTC-geheugen: opstartstand per kanaal");
        return;
    }
    if (_iw_reeks >= 4) {   // nooit een zelfversterkende lus (bv. een uitgang die zelf de spanningsdip veroorzaakt)
        logboek_log("IO: %lu herstarts op rij binnen 10 min: uitgangen NIET hersteld, opstartstand per kanaal", (unsigned long)_iw_reeks);
        return;
    }
    _iw_reeks++;
    int n = w->n, aan = 0;
    for (int i = 0; i < n; i++) {
        uint8_t v = (w->out[i >> 1] >> ((i & 1) * 4)) & 0x0F;
        if (v > IO_INV_GEBLOKKEERD) v = IO_UIT;
        io_output[i] = v;
        if (v == IO_AAN || v == IO_INV_AAN) aan++;
    }
    vaar_modus = w->vaar_modus; interieur_modus = w->interieur_modus;
    licht_instelling = w->licht_instelling; licht_cfg_idx = w->licht_cfg_idx;
    _int_overrule = w->int_overrule; _int_overrule_vaarmodus = w->int_overrule_vm;
    _iw_auto_bekend = w->auto_bekend; _iw_nav_auto = w->nav_auto; _iw_int_auto = w->int_auto;
    for (int i = 0; i <= LAMP_MAX; i++) lamp_aan[i] = (w->lamp[i >> 3] >> (i & 7)) & 1;
    _iw_voorloop_n = n;
    _iw_hersteld = true;
    logboek_log("IO: warme herstart: %d uitgangen (%d aan) + verlichtingsstand teruggezet (reeks %lu)",
                n, aan, (unsigned long)_iw_reeks);
}

// lamp_laden() zet lamp_aan[] normaal op de opstartstand; na een warme herstart één keer niet (die stand is hersteld).
bool io_warm_lamp_behouden() {
    static bool gebruikt = false;
    if (!_iw_hersteld || gebruikt) return false;
    gebruikt = true;
    return true;
}
#else
static void _io_warm_bewaar(int) {}
void io_warm_herstel() {}
bool io_warm_lamp_behouden() { return false; }
#endif

void interieur_kleur_overrulen(bool rood) {
    io_lamp_kleur_wis();   // bewust de hoofdkleur gekozen: losse groepen weer gelijk
    int gewenst = rood ? 1 : 0;
    if (interieur_modus == INTERIEUR_AUTO && _int_overrule == gewenst) {
        _int_overrule = -1;  // zelfde kleur nogmaals gekozen: overrule opheffen, terug naar echte auto
    } else {
        // Een kleurkeuze mag nooit zelf de hoofdverlichting AANZETTEN — staat
        // 'm UIT, dan blijft dat zo en wordt alleen de gewenste kleur onthouden
        // voor zodra iemand 'm (via ALLES AAN of het hoofdscherm) weer aanzet.
        // Stond 'm al aan (AUTO/WIT/ROOD), dan gaat 'm naar AUTO zodat de
        // overrule hieronder ook echt toegepast wordt (io_verlichting_update()).
        if (interieur_modus != INTERIEUR_UIT) interieur_modus = INTERIEUR_AUTO;
        _int_overrule           = gewenst;
        _int_overrule_vaarmodus = vaar_modus;
    }
}

int interieur_overrule_kleur() { return _int_overrule; }
byte interieur_overrule_vaarmodus() { return _int_overrule_vaarmodus; }
void interieur_overrule_zet(int kleur, byte vaarmodus) { _int_overrule = kleur; _int_overrule_vaarmodus = vaarmodus; }

bool io_motor_draait_ergens() {
    int n = io_totaal();
    for (int k = 0; k < n && k < MAX_IO_KANALEN; k++)
        if (io_richting[k] == IO_RICHTING_IN && io_naam_is(k, "**motor") && io_kanaal_input_effectief(k)) return true;
    return false;
}
bool io_walstroom_ergens() {
    int n = io_totaal();
    for (int k = 0; k < n && k < MAX_IO_KANALEN; k++)
        if (io_richting[k] == IO_RICHTING_IN && io_naam_is(k, "**walstroom") && io_kanaal_input_effectief(k)) return true;
    return false;
}
// Zelfde tijdregels als de AUTO-verlichting hieronder (onbekende tijd = donker aannemen).
int licht_dagfase() {
    if (!_nav_licht_auto_aan()) return 0;
    return _int_rood_auto_aan() ? 2 : 1;
}

// ─── Handmatige schakeling in het IO-scherm (override), zie io_handmatig.h ────────────────────────
// Per eigen kanaal één uint16_t (heap, 480 B): BKOS laat een handmatig gezette uitgang staan tot er een
// gebeurtenis is die dat kanaal normaal zelf zou schakelen (andere signatuur). Niet bewaard over een herstart.
static uint16_t* _ovr = nullptr;
static bool _ovr_klaar() {
    if (!_ovr) _ovr = (uint16_t*)calloc(MAX_IO_KANALEN, sizeof(uint16_t));
    return _ovr != nullptr;
}
static bool _is_nav_naam(int i) {
    return io_naam_is(i, "**L_3kl") || io_naam_is(i, "**L_navi") || io_naam_is(i, "**L_stoom") ||
           io_naam_is(i, "**L_hek") || io_naam_is(i, "**L_anker");
}
static bool _is_modus_naam(int i) {
    return io_naam_is(i, "**haven") || io_naam_is(i, "**zeilen") || io_naam_is(i, "**motor") || io_naam_is(i, "**anker");
}
// Signatuur van alles waaruit io_verlichting_update() de stand van kanaal i berekent (0 = BKOS stuurt het niet).
static uint8_t _ovr_sig(int i, bool nav_ok, bool int_aan, bool int_rood) {
    if (_is_modus_naam(i)) return ovr_sig_modus(vaar_modus);
    if (_is_nav_naam(i))   return ovr_sig_nav(vaar_modus, licht_instelling, licht_cfg_idx, nav_ok);
    int w = _il_kleur_lamp_nr(i, "**IL_wit"), r = _il_kleur_lamp_nr(i, "**IL_rood");
    if (w == -1 || r == -1) return ovr_sig_int(vaar_modus, interieur_modus, int_aan, int_rood);
    int nr = (w >= 1) ? w : r;
    if (nr >= 1) return ovr_sig_int(vaar_modus, interieur_modus, lamp_aan[nr], io_lamp_rood(nr));
    return 0;
}
// Automatische stand schrijven, behalve als het kanaal handmatig staat (dan alleen onthouden wat BKOS wilde).
static inline void _vl_zet(int i, uint8_t v) {
    if (_ovr && !ovr_auto(&_ovr[i], v == IO_AAN)) return;
    io_output[i] = v;
}

bool io_handmatig_lokaal(int k) {
    return _ovr && k >= 0 && k < io_zichtbaar() && k < MAX_IO_KANALEN && ovr_actief(_ovr[k]);
}

void io_handmatig_gezet(int k) {
    if (k < 0 || k >= io_zichtbaar() || k >= MAX_IO_KANALEN) return;
    if (io_richting[k] == IO_RICHTING_IN) return;            // ingang: nooit
    if (!_ovr_sig(k, false, false, false)) return;            // geen kanaal dat BKOS zelf stuurt: niets te onthouden
    if (!_ovr_klaar()) return;
    ovr_markeer(&_ovr[k], io_output[k] == IO_AAN || io_output[k] == IO_INV_AAN);
    io_verlichting_update();   // signatuur van nu vastleggen (zelfde berekening als elke volgende keer)
}

void io_verlichting_update() {
    int n = io_zichtbaar();

    // --- Navigatielichten ---
    // LICHT_UIT: alles uit.
    // LICHT_AAN: HAVEN = alles uit; overige modi = aan.
    // LICHT_AUTO: tijdgestuurd via nav offset.
    bool nav_licht_ok;
    if      (licht_instelling == LICHT_UIT)  nav_licht_ok = false;
    else if (licht_instelling == LICHT_AAN)  nav_licht_ok = (vaar_modus != MODE_HAVEN);
    else                                      nav_licht_ok = _nav_licht_auto_aan();

    // --- Interieurverlichting ---
    // Onafhankelijk instelbaar (interieur_modus, hoofdscherm) — losgekoppeld van
    // de buitenverlichting (licht_instelling/nav_licht_ok hierboven). AUTO volgt
    // hetzelfde principe als voorheen de enige optie was: rood behoudt nachtzicht
    // tijdens varen (ZEILEN/MOTOR) na zonsondergang, wit overdag/in de haven.
    // Rood volgt de navigatieverlichting: staat die uit (instelling UIT, HAVEN/
    // ANKER, of nog dag), dan is het interieur wit. Enige uitzondering is de
    // schemerperiode (AUTO): nav-licht al aan, interieur nog even wit tot
    // licht_int_offset_min verstreken is. Bij LICHT_AAN geen schemeruitzondering.
    bool navigeert = (vaar_modus == MODE_ZEILEN || vaar_modus == MODE_MOTOR);
    bool auto_rood = navigeert && nav_licht_ok &&
                     (licht_instelling == LICHT_AAN || _int_rood_auto_aan());
    if (_int_overrule >= 0) {
        // UIT (hoofdverlichting gewoon uit, bv. via ALLES UIT) mag de overrule
        // NIET ongeldig maken — dat zou een kleurkeuze laten "vergeten" zodra
        // iemand de lampen weer aanzet (gemeld: ALLES AAN gaf dan weer wit
        // i.p.v. de eerder gekozen rood). Alleen een bewuste WIT/ROOD-keuze op
        // het hoofdscherm zelf (interieur_modus expliciet niet AUTO én niet
        // UIT) of een vaarmodus-wissel maakt de overrule ongeldig.
        if ((interieur_modus != INTERIEUR_AUTO && interieur_modus != INTERIEUR_UIT)
                || _int_overrule_vaarmodus != vaar_modus) {
            _int_overrule = -1;
        } else {
            // Ongeacht AUTO of UIT toepassen: genummerde lampen (lamp_aan[])
            // zijn onafhankelijk van hoofdverlichting-aan/uit en moeten de
            // gekozen kleur ook volgen als de hoofdverlichting zelf uit staat.
            auto_rood = (_int_overrule == 1);  // overrult alleen de KLEUR, nooit int_aan hieronder
        }
    }
    bool int_aan, int_rood;
    switch (interieur_modus) {
        case INTERIEUR_UIT:  int_aan = false; int_rood = auto_rood; break;
        case INTERIEUR_WIT:  int_aan = true;  int_rood = false;     break;
        case INTERIEUR_ROOD: int_aan = true;  int_rood = true;      break;
        default:              int_aan = true;  int_rood = auto_rood; break;  // INTERIEUR_AUTO
    }
    interieur_kleur_rood = int_rood;  // voor UI (lampje-icoon PANEEL-knop) — zie screen_main.ino
    // Kleur per lampgroep: is de hoofdkleur gewisseld sinds de afwijkingen gekozen zijn, dan is alles
    // weer gelijk. Een slave die de master volgt wist niet zelf: de master beslist en stuurt het lamppakket
    // (anders zou een slave die heel even een andere hoofdkleur berekent de keuze op de hele boot wissen).
    if (_lk_basis >= 0 && _lk_basis != (int8_t)int_rood && !io_deel_lamp_volgt_master()) io_lamp_kleur_wis();

    // Clamp cfg index op geldig bereik per modus (vóór de signaturen: die bevatten licht_cfg_idx)
    byte max_cfg = 0;
    if      (vaar_modus == MODE_ZEILEN) max_cfg = 1;
    else if (vaar_modus == MODE_MOTOR)  max_cfg = 2;
    else if (vaar_modus == MODE_ANKER)  max_cfg = 1;
    if (licht_cfg_idx > max_cfg) licht_cfg_idx = 0;

    // Handmatige schakelingen: zelfde signatuur = blijft staan (herhaalde lus, andere lampgroep, ...),
    // andere signatuur = gebeurtenis voor dat kanaal (vaarmodus, verlichtingsmodus, donker/licht) = vervalt.
    bool ovr = (_ovr != nullptr);
    if (ovr) {
        for (int i = 0; i < MAX_IO_KANALEN; i++) {
            if (!_ovr[i]) continue;
            if (i >= n || io_richting[i] == IO_RICHTING_IN) { _ovr[i] = 0; continue; }
            ovr_begin(&_ovr[i], _ovr_sig(i, nav_licht_ok, int_aan, int_rood));
        }
    }

    // Modi relais
    for (int i = 0; i < n; i++) {
        if (io_richting[i] == IO_RICHTING_IN) continue;  // ingang: nooit aansturen
        if (io_naam_is(i, "**haven"))  _vl_zet(i, (vaar_modus == MODE_HAVEN)  ? IO_AAN : IO_UIT);
        if (io_naam_is(i, "**zeilen")) _vl_zet(i, (vaar_modus == MODE_ZEILEN) ? IO_AAN : IO_UIT);
        if (io_naam_is(i, "**motor"))  _vl_zet(i, (vaar_modus == MODE_MOTOR)  ? IO_AAN : IO_UIT);
        if (io_naam_is(i, "**anker"))  _vl_zet(i, (vaar_modus == MODE_ANKER)  ? IO_AAN : IO_UIT);
    }

    // Alle navigatielichten eerst uit
    for (int i = 0; i < n; i++) {
        if (io_richting[i] == IO_RICHTING_IN) continue;  // ingang: nooit aansturen
        if (_is_nav_naam(i)) _vl_zet(i, IO_UIT);
    }

    // Navigatielichten per modus + configuratie (alleen als nav_licht_ok)
    if (nav_licht_ok) {
        for (int i = 0; i < n; i++) {
            if (io_richting[i] == IO_RICHTING_IN) continue;  // ingang: nooit aansturen
            switch (vaar_modus) {
                case MODE_ZEILEN:
                    if (licht_cfg_idx == 0) {
                        if (io_naam_is(i, "**L_3kl")) _vl_zet(i, IO_AAN);
                    } else {
                        if (io_naam_is(i, "**L_navi") || io_naam_is(i, "**L_hek")) _vl_zet(i, IO_AAN);
                    }
                    break;
                case MODE_MOTOR:
                    if (licht_cfg_idx == 0) {
                        if (io_naam_is(i, "**L_stoom") || io_naam_is(i, "**L_hek") ||
                            io_naam_is(i, "**L_navi"))  _vl_zet(i, IO_AAN);
                    } else if (licht_cfg_idx == 1) {
                        if (io_naam_is(i, "**L_navi") || io_naam_is(i, "**L_anker")) _vl_zet(i, IO_AAN);
                    } else {
                        if (io_naam_is(i, "**L_3kl") || io_naam_is(i, "**L_stoom")) _vl_zet(i, IO_AAN);
                    }
                    break;
                case MODE_ANKER:
                    if (licht_cfg_idx == 0) {
                        if (io_naam_is(i, "**L_anker")) _vl_zet(i, IO_AAN);
                    } else {
                        if (io_naam_is(i, "**L_stoom") || io_naam_is(i, "**L_hek")) _vl_zet(i, IO_AAN);
                    }
                    break;
                default: break;
            }
        }
    }

    // Interieur verlichting — ongenummerd ("**IL_wit"/"**IL_rood" exact) is de
    // hoofdverlichting: aan/uit via int_aan (interieur_modus), kleur via
    // int_rood. Genummerd ("**IL_wit<N>"/"**IL_rood<N>") is een los te
    // schakelen lamp(groep): aan/uit via lamp_aan[N] (níet int_aan — een
    // losgekoppelde lamp mag onafhankelijk van de hoofdverlichting aan/uit),
    // maar volgt wél dezelfde kleur, tenzij die groep een eigen kleur heeft (io_lamp_rood, kleur per lampgroep).
    for (int i = 0; i < n; i++) {
        if (io_richting[i] == IO_RICHTING_IN) continue;  // ingang: nooit aansturen
        int wit_nr  = _il_kleur_lamp_nr(i, "**IL_wit");
        int rood_nr = _il_kleur_lamp_nr(i, "**IL_rood");
        if      (wit_nr  == -1) _vl_zet(i, (int_aan && !int_rood) ? IO_AAN : IO_UIT);
        else if (wit_nr  >=  1) _vl_zet(i, (lamp_aan[wit_nr]  && !io_lamp_rood(wit_nr))  ? IO_AAN : IO_UIT);
        else if (rood_nr == -1) _vl_zet(i, (int_aan &&  int_rood) ? IO_AAN : IO_UIT);
        else if (rood_nr >=  1) _vl_zet(i, (lamp_aan[rood_nr] &&  io_lamp_rood(rood_nr)) ? IO_AAN : IO_UIT);
    }

    // Handmatige stand terugzetten (gelijk aan wat BKOS nu zou doen: geen override meer nodig)
    if (ovr) {
        for (int i = 0; i < n; i++) {
            if (!_ovr[i] || io_richting[i] == IO_RICHTING_IN) continue;
            int h = ovr_einde(&_ovr[i]);
            if (h >= 0) io_output[i] = h ? IO_AAN : IO_UIT;
        }
    }

    // Markeer gewijzigd zodat de IO-taak meteen schrijft. Sinds de gedeelde IO (0.2.261129.3) drijft
    // ELKE computer zijn eigen modules, ook een gekoppelde slave (n = io_zichtbaar() = alleen eigen
    // kanalen). Tot 0.2.261129.10 stond hier nog "op een gekoppelde slave regelt de master de
    // hardware": de slave zette zijn lampen dan pas om bij een volgende schrijfactie (uit/aan).
    for (int i = 0; i < n; i++) io_gewijzigd[i] = true;
    io_direct_aanvraag = true;
}

// Donker-uitkomst voor de stand die een andere computer bij zijn opstart vraagt (bit0 bekend, bit1 navigatie,
// bit2 interieur rood). Alleen met bekende tijd, of de bewaarde uitkomst van vóór een herstart.
uint8_t io_donker_vlaggen() {
    if (_tijd_onbekend()) {
        if (!(_iw_hersteld && _iw_auto_bekend)) return 0;
        return (uint8_t)(1 | (_iw_nav_auto ? 2 : 0) | (_iw_int_auto ? 4 : 0));
    }
    return (uint8_t)(1 | (_nav_licht_auto_aan() ? 2 : 0) | (_int_rood_auto_aan() ? 4 : 0));
}

// Vlak voor de IO-taak start (hardware.ino): alles is geladen (vaarmodus, verlichting, lampgroepen). Een
// uitgang die BKOS zelf stuurt en die nu anders staat dan de automatische stand, stond vóór de herstart
// handmatig: weer als handmatig overnemen, zodat de eerste cyclus niets omzet. Geen flash.
void io_boot_stand_vasthouden() {
#if !(PLATFORM_PICO || PLATFORM_WROOM)
    uint8_t bron = _ihs_bron;
    if (bron != IHS_BRON_RTC && bron != IHS_BRON_PARTNER && bron != IHS_BRON_SPIEGEL) return;
    int n = min(io_zichtbaar(), _ihs_fysiek_n);
    if (n <= 0) return;
    if (bron == IHS_BRON_SPIEGEL && _ihs_marker != 1) {
        // Niet zeker dat de keten stroom hield (oudere BKOSS zonder markering) en alles staat uit: behandelen
        // als koude start, dus de opstartstand per kanaal (IO_BOOT_AAN/ONTHOUD) alsnog toepassen.
        bool iets = false;
        for (int p = 0; p < n && !iets; p++) if (ihs_bit(_ihs_fysiek, p)) iets = true;
        if (!iets) {
            if (_ihs_oud_out) for (int p = 0; p < n; p++)
                if (io_richting[p] != IO_RICHTING_IN && slot_drijf(p) < 0) io_output[p] = _ihs_oud_out[p];
            logboek_log("IO: alles stond uit en de ATtiny-markering is onbekend: opstartstand per kanaal");
            io_verlichting_update();
            return;
        }
    }
    if (bron == IHS_BRON_SPIEGEL) {
        // Lampgroepen met een eigen kanaal: aan als een van hun kanalen aan staat
        uint8_t gezien[(LAMP_MAX + 8) / 8], aan[(LAMP_MAX + 8) / 8];
        memset(gezien, 0, sizeof(gezien)); memset(aan, 0, sizeof(aan));
        for (int p = 0; p < n; p++) {
            if (io_richting[p] == IO_RICHTING_IN) continue;
            int nr = io_il_kanaal_lamp_nr(p);
            if (nr < 1 || nr > LAMP_MAX) continue;
            ihs_zet(gezien, nr, 1);
            if (ihs_bit(_ihs_fysiek, p)) ihs_zet(aan, nr, 1);
        }
        for (int nr = 1; nr <= LAMP_MAX; nr++) if (ihs_bit(gezien, nr)) lamp_aan[nr] = ihs_bit(aan, nr);
    }
    io_verlichting_update();   // automatische stand met alles wat nu bekend is
    if (!_ovr_klaar()) return;
    int hand = 0, terug = 0;
    for (int p = 0; p < n; p++) {
        if (io_richting[p] == IO_RICHTING_IN || slot_drijf(p) >= 0) continue;
        bool f = ihs_bit(_ihs_fysiek, p) != 0;
        if (io_drijf_hoog(p) == f) continue;
        if (_ovr_sig(p, false, false, false)) {
            // Gespiegeld en uit: bij een navigatielicht kan dat ook "geen terugkoppeling" zijn. Dan liever de
            // automatische stand (aan) dan op zee zonder navigatieverlichting.
            if (bron == IHS_BRON_SPIEGEL && !f && _is_nav_naam(p)) continue;
            _ihs_zet_fysiek(p, f);
            ovr_markeer(&_ovr[p], io_output[p] == IO_AAN || io_output[p] == IO_INV_AAN);
            hand++;
        } else {
            _ihs_zet_fysiek(p, f);   // gewone uitgang: die stuurt BKOS niet zelf, stand gewoon houden
            terug++;
        }
    }
    if (hand) io_verlichting_update();   // signatuur van nu vastleggen (zoals io_handmatig_gezet)
    if (hand || terug)
        logboek_log("IO: na de herstart %d uitgang(en) weer handmatig overgenomen, %d gewone teruggezet (%s)",
                    hand, terug, _ihs_bron_naam(bron));
#endif
}

void io_zekering_check() {
    static int           geen_sig_teller    = 0;
    static unsigned long geen_sig_eerste_ms = 0;

    if (vaar_modus == MODE_HAVEN) { geen_sig_teller = 0; return; }

    bool gevonden = false;
    for (int i = 0; i < io_zichtbaar(); i++) {   // alleen eigen kanalen (gedeelde IO)
        if ((io_naam_is(i, "**L_3kl") || io_naam_is(i, "**L_navi") ||
             io_naam_is(i, "**L_stoom") || io_naam_is(i, "**L_hek") ||
             io_naam_is(i, "**L_anker")) &&
            io_output[i] == IO_AAN && !io_handmatig_lokaal(i) &&   // handmatig: niet zelf van configuratie wisselen
            io_licht_staat(i) == LSTATE_GEEN_SIGNAAL) {
            gevonden = true;
            break;
        }
    }

    if (!gevonden) { geen_sig_teller = 0; return; }

    if (geen_sig_teller == 0) geen_sig_eerste_ms = millis();
    geen_sig_teller++;

    // Pas overschakelen na 3 waarnemingen én minimaal 10 seconden
    if (geen_sig_teller >= 3 && (millis() - geen_sig_eerste_ms) >= 10000UL) {
        geen_sig_teller = 0;
        licht_cfg_idx++;
        io_verlichting_update();
    }
}

int io_min_niveau_voor_naam(const char* naam) {
    if (!io_min_niveau) return NIVEAU_GAST;  // (onwaarschijnlijke) malloc-mislukking: geen restrictie
    int lamp_nr = io_il_lamp_nr(naam);
    if (lamp_nr > 0) return io_min_niveau_voor_lamp(lamp_nr);

    int n = io_zichtbaar();
    int hoogste = NIVEAU_GAST;
    for (int i = 0; i < n; i++) {
        if (io_richting[i] == IO_RICHTING_IN) continue;
        if (io_naam_match(i, naam) && io_min_niveau[i] > hoogste) hoogste = io_min_niveau[i];
    }
    return hoogste;
}

int io_min_niveau_voor_lamp(int nr) {
    if (!io_min_niveau) return NIVEAU_GAST;
    int n = io_zichtbaar();
    int hoogste = NIVEAU_GAST;
    for (int i = 0; i < n; i++) {
        if (io_il_kanaal_lamp_nr(i) == nr && io_min_niveau[i] > hoogste) hoogste = io_min_niveau[i];
    }
    return hoogste;
}

byte io_apparaat_staat3(const char* prefix) {
    int lamp_nr = io_il_lamp_nr(prefix);
    if (lamp_nr > 0) return lamp_aan[lamp_nr] ? 2 : 0;

    int n = io_totaal();   // eigen kanalen + die van de andere computers (gedeelde IO)
    int gevonden = 0, aan = 0;
    for (int i = 0; i < n; i++) {
        if (io_richting[i] == IO_RICHTING_IN) continue;  // ingang: geen uitgangsapparaat
        if (io_naam_match(i, prefix)) {
            gevonden++;
            if (io_output[i] == IO_AAN || io_output[i] == IO_INV_AAN) aan++;
        }
    }
    if (gevonden == 0 || aan == 0) return 0;
    if (aan == gevonden) return 2;
    return 1;
}

bool io_apparaat_gevonden(const char* prefix) {
    int n = io_totaal();
    for (int i = 0; i < n; i++) {
        if (io_richting[i] == IO_RICHTING_IN) continue;
        if (io_naam_match(i, prefix)) return true;
    }
    return false;
}

// ─── Zichtbare paneelknoppen (0.2.261129.6) ──────────────────────────────────
// Een knop (USB, water, 230, lampgroep, ...) verschijnt op het vaar- of huispaneel alleen als hij
// in de paneelinstellingen staat ÉN er ergens in het netwerk een uitgang voor bestaat — op deze
// computer of (via gedeelde IO) op een andere. Valt de koppeling weg, dan verdwijnen de knoppen
// van de andere computer vanzelf: zo zie je op elk scherm meteen of de verbinding er is.
bool io_paneel_knop_aanwezig(const char* naam) {
    if (!naam || !naam[0]) return false;
    int lamp_nr = io_il_lamp_nr(naam);
    if (lamp_nr > 0) {   // virtuele lampgroep: bestaat als er een **IL_wit<N>/**IL_rood<N> is
        int n = io_totaal();
        for (int i = 0; i < n; i++) if (io_il_kanaal_lamp_nr(i) == lamp_nr) return true;
        return false;
    }
    return io_apparaat_gevonden(naam);
}

int paneel_zichtbaar_aantal() {
    int n = paneel_aantal(), c = 0;
    for (int i = 0; i < n; i++) if (io_paneel_knop_aanwezig(paneel_knop_naam(i))) c++;
    return c;
}
const char* paneel_zichtbaar_naam(int idx) {
    int n = paneel_aantal(), c = 0;
    for (int i = 0; i < n; i++) {
        const char* nm = paneel_knop_naam(i);
        if (!io_paneel_knop_aanwezig(nm)) continue;
        if (c++ == idx) return nm;
    }
    return "";
}
int huispaneel_zichtbaar_aantal() {
    int n = huispaneel_aantal(), c = 0;
    for (int i = 0; i < n; i++) if (io_paneel_knop_aanwezig(huispaneel_knop_naam(i))) c++;
    return c;
}
const char* huispaneel_zichtbaar_naam(int idx) {
    int n = huispaneel_aantal(), c = 0;
    for (int i = 0; i < n; i++) {
        const char* nm = huispaneel_knop_naam(i);
        if (!io_paneel_knop_aanwezig(nm)) continue;
        if (c++ == idx) return nm;
    }
    return "";
}

void io_apparaat_toggle(const char* prefix) {
    int lamp_nr = io_il_lamp_nr(prefix);
    if (lamp_nr > 0) {
        lamp_aan[lamp_nr] = !lamp_aan[lamp_nr];
        // Zet meteen door naar de fysieke **IL_wit<N>/**IL_rood<N>-kanalen
        // (welke van de twee hangt af van de huidige verlichtingskleur).
        // De andere computers volgen via io_deel_loop (lampstand-bericht).
        io_verlichting_update();
        return;
    }

    byte s    = io_apparaat_staat3(prefix);
    byte nieuw = (s > 0) ? IO_UIT : IO_AAN;
    int  n     = io_totaal();
    for (int i = 0; i < n; i++) {
        if (io_richting[i] == IO_RICHTING_IN) continue;  // ingang: nooit aansturen
        if (!io_naam_match(i, prefix)) continue;
        if (slot_is_uitgang(i)) continue;   // slot: nooit via een paneelknop/spraak/naam, alleen via de slotlogica
        if (io_is_lokaal(i)) {
            io_output[i]    = nieuw;
            io_gewijzigd[i] = true;
            io_handmatig_gezet(i);   // bv. een paneelknop op **L_anker: handmatige stand respecteren
        } else {
            io_deel_zet(i, nieuw);   // kanaal van een andere computer: opdracht naar die computer
        }
    }
}

// ─── Huispaneel/vaarpaneel vinkjes ─────────────────────────────────────────
// Exacte naamgelijkheid: spaties (voor+achter) genegeerd, "**" optioneel aan
// beide kanten, hoofdletterongevoelig — bewust strenger dan io_naam_match()
// (prefix-match, gebruikt voor het samen-schakelen van knoppen) zodat het
// aanvinken op één kanaal niet onbedoeld andere, toevallig-met-hetzelfde-
// begin-genoemde kanalen meekoppelt.
static bool _naam_exact_gelijk(const char* a, const char* b) {
    a = _naam_zonder_ster(a);
    b = _naam_zonder_ster(b);
    int la = strlen(a); while (la > 0 && a[la - 1] == ' ') la--;
    int lb = strlen(b); while (lb > 0 && b[lb - 1] == ' ') lb--;
    if (la != lb) return false;
    for (int i = 0; i < la; i++)
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return false;
    return true;
}

bool io_naam_gelijk(int kanaal_a, int kanaal_b) {
    if (kanaal_a < 0 || kanaal_a >= MAX_IO_KANALEN || kanaal_b < 0 || kanaal_b >= MAX_IO_KANALEN) return false;
    return _naam_exact_gelijk(io_namen[kanaal_a], io_namen[kanaal_b]);
}

// Compacte-naamlijst-hulpfuncties, gedeeld door paneel_knop[]/huispaneel_knop[]
// (beide char[][IO_NAAM_LEN], alleen de bovengrens verschilt — die grens komt
// hier binnen als parameter i.p.v. via het arraytype).
static int _paneelnaam_index(char arr[][IO_NAAM_LEN], int max_n, const char* naam) {
    for (int i = 0; i < max_n && arr[i][0]; i++)
        if (_naam_exact_gelijk(arr[i], naam)) return i;
    return -1;
}

static bool _paneelnaam_toevoegen(char arr[][IO_NAAM_LEN], int max_n, const char* naam) {
    int n = 0;
    while (n < max_n && arr[n][0]) n++;
    if (n >= max_n) return false;
    strncpy(arr[n], naam, IO_NAAM_LEN - 1);
    arr[n][IO_NAAM_LEN - 1] = '\0';
    return true;
}

static void _paneelnaam_verwijderen(char arr[][IO_NAAM_LEN], int max_n, int idx) {
    int n = 0;
    while (n < max_n && arr[n][0]) n++;
    for (int i = idx; i < n - 1; i++) strncpy(arr[i], arr[i + 1], IO_NAAM_LEN);
    if (n > 0) arr[n - 1][0] = '\0';
}

bool io_paneel_vinkje_toepassen(int kanaal, bool huis, bool vaar) {
    if (kanaal < 0 || kanaal >= MAX_IO_KANALEN || !io_huispaneel || !io_vaarpaneel) return true;

    // Vaarpaneel: een NIEUWE naam weigeren als de lijst al vol is (9) — vóór
    // er iets gewijzigd wordt, zodat een weigering de bestaande staat niet
    // half aanpast.
    if (vaar && !io_vaarpaneel[kanaal]) {
        int idx = _paneelnaam_index(paneel_knop, PANEEL_KNOP_MAX, io_namen[kanaal]);
        if (idx < 0 && paneel_aantal() >= PANEEL_KNOP_MAX) return false;
    }

    // Vlag toepassen op dit kanaal + alle exact gelijknamige kanalen.
    int n = io_zichtbaar();
    for (int i = 0; i < n; i++) {
        if (i == kanaal || io_naam_gelijk(i, kanaal)) {
            io_huispaneel[i] = huis;
            io_vaarpaneel[i] = vaar;
        }
    }

    // Ordelijsten bijwerken: naam toevoegen (append) als de vlag nu aan
    // staat en er nog geen entry was, verwijderen (compact schuiven) als
    // de vlag nu uit staat.
    int hidx = _paneelnaam_index(huispaneel_knop, HUISPANEEL_KNOP_MAX, io_namen[kanaal]);
    if (huis && hidx < 0)       _paneelnaam_toevoegen(huispaneel_knop, HUISPANEEL_KNOP_MAX, io_namen[kanaal]);
    else if (!huis && hidx >= 0) _paneelnaam_verwijderen(huispaneel_knop, HUISPANEEL_KNOP_MAX, hidx);

    int vidx = _paneelnaam_index(paneel_knop, PANEEL_KNOP_MAX, io_namen[kanaal]);
    if (vaar && vidx < 0)       _paneelnaam_toevoegen(paneel_knop, PANEEL_KNOP_MAX, io_namen[kanaal]);
    else if (!vaar && vidx >= 0) _paneelnaam_verwijderen(paneel_knop, PANEEL_KNOP_MAX, vidx);

    return true;
}

// Eenmalige migratie — zie io.h voor de volledige toelichting. Moet ná
// io_detect() draaien (io_zichtbaar() is pas dan betrouwbaar); wordt
// aangeroepen vanuit io_boot() (hardware.ino), ná paneel_laden()/
// huispaneel_laden() zijn geladen.
void io_paneel_migratie_indien_nodig() {
    if (!io_vaarpaneel || !io_huispaneel) return;
    int n = io_zichtbaar();
    for (int i = 0; i < n; i++) if (io_vaarpaneel[i]) return;  // al gemigreerd (of bewust leeg)
    int pn = paneel_aantal();
    if (pn == 0) return;

    for (int p = 0; p < pn; p++) {
        const char* naam = paneel_knop_naam(p);
        for (int i = 0; i < n; i++) {
            if (io_richting[i] == IO_RICHTING_IN) continue;
            if (io_naam_match(i, naam)) { io_huispaneel[i] = true; io_vaarpaneel[i] = true; }
        }
        if (_paneelnaam_index(huispaneel_knop, HUISPANEEL_KNOP_MAX, naam) < 0)
            _paneelnaam_toevoegen(huispaneel_knop, HUISPANEEL_KNOP_MAX, naam);
    }
    hw_io_cfg_opslaan();
    huispaneel_opslaan();
}

int io_zichtbaar() {
    int n = (io_kanalen_cfg > 0)
            ? max(io_kanalen_cnt, io_kanalen_cfg)
            : io_kanalen_cnt;
    if (io_kanalen_max > 0) n = min(n, io_kanalen_max);   // bovengrens: detectie zag meer modules dan er echt zijn
    // Gedeelde IO (io_deel.h): vanaf io_ext_basis staan kopieën van kanalen van ANDERE computers.
    // io_cyclus mag die nooit aansturen, dus nooit verder tellen dan io_ext_basis — ook niet als een
    // herscan intussen meer eigen kanalen vond (io_deel_loop bouwt het gebied dan eerst opnieuw op).
    if (io_ext_begrensd && n > io_ext_basis) n = io_ext_basis;
    return min(n, MAX_IO_KANALEN);
}

const char* io_module_naam(byte id) {
    switch (id) {
        case MODULE_LOGICA8:   return "LOGICA8";
        case MODULE_LOGICA16:  return "LOGICA16";
        case MODULE_HUB8:      return "HUB8";
        case MODULE_HUB_AN:    return "HUB-AN";
        case MODULE_HUB_UART:  return "HUB-UART";
        case MODULE_SCHAKEL8:  return "SCHAKEL8";
        case MODULE_SCHAKEL16: return "SCHAKEL16";
        default:               return "onbekend";
    }
}

// Moduleletter: A voor module 0, B voor module 1, ... Z, dan AA, AB, ... —
// dezelfde opbouw als Excel-kolomletters. MAX_MODULES(30) blijft ver onder de
// 26 enkele letters bij de meeste installaties, maar bij zeer veel modules
// blijft het label toch kort en uniek.
static void _module_letter(int idx, char* buf, size_t buflen) {
    char tmp[6]; int n = 0;
    int v = idx;
    do {
        tmp[n++] = 'A' + (v % 26);
        v = v / 26 - 1;
    } while (v >= 0 && n < (int)sizeof(tmp) - 1);
    int w = (n < (int)buflen - 1) ? n : (int)buflen - 1;
    for (int i = 0; i < w; i++) buf[i] = tmp[n - 1 - i];
    buf[w] = '\0';
}

// Geeft de module-index (0-gebaseerd) terug waarin `kanaal` valt, en zet
// (indien niet-nullptr) *rest_uit op de positie binnen die module (0-gebaseerd).
// Zelfde virtuele-8-kanaals-modules-fallback als io_kanaal_label() voorbij de
// laatst gedetecteerde module.
static int _io_kanaal_module_intern(int kanaal, int* rest_uit) {
    int rest       = kanaal;
    int module_idx = 0;
    for (;;) {
        int grootte = 8;
        if (module_idx < io_aparaten_cnt) {
            byte id = io_aparaten[module_idx];
            grootte = (id == MODULE_LOGICA16 || id == MODULE_SCHAKEL16) ? 16 : 8;
        }
        if (rest < grootte) break;
        rest -= grootte;
        module_idx++;
    }
    if (rest_uit) *rest_uit = rest;
    return module_idx;
}

// Publieke versie — ook gebruikt door de Lua-binding bkos.io.moduleOf() (zie
// task "IO-controle alleen binnen 1 module relevant"): de kortsluitingscheck
// in de poorttest-app moet alleen poorten binnen dezelfde module als kandidaat
// zien, niet overal op het hele systeem.
int io_kanaal_module(int kanaal) {
    if (kanaal < 0) return -1;
    return _io_kanaal_module_intern(kanaal, nullptr);
}

// Weergavelabel voor een kanaal: letter per module (A, B, C...) + nummer
// binnen de module vanaf 1 (A1..A8, B1..B8, ...; A1..A16 bij een 16-kanaals
// module). Kanalen die alleen via io_kanalen_cfg (handmatige override) zichtbaar
// zijn — dus voorbij de laatst gedetecteerde module — worden als opeenvolgende
// virtuele 8-kanaals modules genummerd; dat is de gebruikelijke modulegrootte.
void io_kanaal_label(int kanaal, char* buf, size_t buflen) {
    if (kanaal < 0) { if (buflen) buf[0] = '\0'; return; }
    if (!io_is_lokaal(kanaal) && kanaal < io_totaal()) { io_deel_label(kanaal, buf, buflen); return; }
    int rest;
    int module_idx = _io_kanaal_module_intern(kanaal, &rest);
    char letter[6];
    _module_letter(module_idx, letter, sizeof(letter));
    // Gedeelde IO actief: computernummer ervoor (0A1 = master, 1A1 = eerste slave)
    if (io_deel_actief()) snprintf(buf, buflen, "%u%s%d", (unsigned)io_eigen_comp, letter, rest + 1);
    else                  snprintf(buf, buflen, "%s%d", letter, rest + 1);
}

void io_actie_uitvoeren(uint8_t actie, uint8_t param) {
    // Automatisch vaarmodus-wisselen vanuit een ingangskanaal (bv. **motor)
    // staat helemaal los van handmatige bediening — de ronde knop op het
    // hoofdscherm bepaalt of dit blok hieronder iets mag doen. Handmatig een
    // modus kiezen zet vaarmodus_auto zelf niet uit (zie screen_main.ino).
    if (!vaarmodus_auto) {
        switch (actie) {
            case IO_ACTIE_MODUS_HAVEN:
            case IO_ACTIE_MODUS_ZEILEN:
            case IO_ACTIE_MODUS_MOTOR:
            case IO_ACTIE_MODUS_ANKER:
                return;
            default: break;
        }
    }
    switch (actie) {
        case IO_ACTIE_MODUS_HAVEN:
            if (vaar_modus == MODE_HAVEN)  break;
            vaar_modus = MODE_HAVEN;  scherm_bouwen = true;
            // Automatische overgang naar haven: open het HAVEN-dashboard, ongeacht
            // welk scherm op dat moment actief was (zie screen_haven.h).
            actief_scherm = SCREEN_HAVEN;
            io_verlichting_update(); net_app_staat_sturen(); break;
        case IO_ACTIE_MODUS_ZEILEN:
            if (vaar_modus == MODE_ZEILEN) break;
            vaar_modus = MODE_ZEILEN; scherm_bouwen = true;
            // Vertrek uit de haven tijdens een automatische wissel: alleen het
            // HAVEN-dashboard zelf wordt verlaten, andere schermen (CONFIG/METEO/…)
            // worden niet weggekaapt.
            if (actief_scherm == SCREEN_HAVEN) actief_scherm = SCREEN_MAIN;
            io_verlichting_update(); net_app_staat_sturen(); break;
        case IO_ACTIE_MODUS_MOTOR:
            if (vaar_modus == MODE_MOTOR)  break;
            vaar_modus = MODE_MOTOR;  scherm_bouwen = true;
            if (actief_scherm == SCREEN_HAVEN) actief_scherm = SCREEN_MAIN;
            io_verlichting_update(); net_app_staat_sturen(); break;
        case IO_ACTIE_MODUS_ANKER:
            if (vaar_modus == MODE_ANKER)  break;
            vaar_modus = MODE_ANKER;  scherm_bouwen = true;
            io_verlichting_update(); net_app_staat_sturen(); break;
        case IO_ACTIE_OUTPUT_AAN:
            if (param < MAX_IO_KANALEN && io_richting[param] != IO_RICHTING_IN) {
                io_output[param]    = IO_AAN;
                io_gewijzigd[param] = true;
            }
            break;
        case IO_ACTIE_OUTPUT_UIT:
            if (param < MAX_IO_KANALEN && io_richting[param] != IO_RICHTING_IN) {
                io_output[param]    = IO_UIT;
                io_gewijzigd[param] = true;
            }
            break;
        default: break;
    }
}

// bkoss_versie heeft het formaat "<type> V <versie>" (bv. "3217 V 0.5"),
// zie io_bkoss_check(). AT SLAAP werd pas in BKOSS-firmware v0.5 echt
// uitgevoerd — in v0.4 riep de SLAAP-tak per ongeluk alleen het
// versienummer terug (bugfix: brennyc86/BKOSS). Op een oudere/onbekende
// ATtiny sturen we AT SLAAP dus niet: BKOS-NUI zou anders denken dat de
// ATtiny slaapt/wakker is terwijl er niets gebeurt.
bool io_attiny_slaap_ondersteund() {
    if (!bkoss_actief) return false;
    int idx = String(bkoss_versie).indexOf(" V ");
    if (idx < 0) return false;
    return String(bkoss_versie).substring(idx + 3).toFloat() >= 0.5f;
}

void io_attiny_slaap(bool aan) {
    // Slaap: "AT SLAAP" → ATtiny gaat naar STANDBY.
    // Wake:  "WAKKER"   → ATtiny antwoordt "GEREED"/"LETS GO".
    // ATtiny wekt ook automatisch op elke inkomende UART byte.
#if !PLATFORM_PICO && !PLATFORM_WROOM
    if (!io_attiny_slaap_ondersteund()) return;
    while (IO_SERIAL.available()) IO_SERIAL.read();  // buffer leegmaken
    if (aan) {
        IO_SERIAL.print("AT SLAAP\n");
        delay(50);
        while (IO_SERIAL.available()) IO_SERIAL.read();  // versie-respons weggooien
    } else {
        IO_SERIAL.print("WAKKER\n");
        delay(50);
        while (IO_SERIAL.available()) IO_SERIAL.read();  // "GEREED"/"LETS GO" weggooien
    }
#endif
}
