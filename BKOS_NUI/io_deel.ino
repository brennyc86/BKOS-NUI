// io_deel.ino — gedeelde IO tussen master en slaves. Zie io_deel.h voor het ontwerp.
#include "io_deel.h"
#include "io.h"
#include "bkos_net.h"
#include "lamp.h"
#include "slot.h"     // sloten: stand + wensen via ESP-NOW
#include "paneel.h"
#include "huispaneel.h"
#include "kamerpaneel.h"
#include "nav_bar.h"   // sb_waarschuwing_* — gedeelde meldingen
#include "post.h"      // post_ongelezen_aantal() — gedeelde meldingen
#include "logboek.h"
#include "fout_log.h"   // netwerkdiagnose versturen (0.2.261129.9)
#include "ota.h"        // alle computers updaten
#include "wifi.h"       // netwerk van de master volgen (ESP-NOW = zelfde kanaal)
#include "recovery.h"   // recovery_crash_kort — crash van een slave doorsturen (.17)
#include "wifi.h"

volatile int  io_ext_cnt      = 0;
volatile int  io_ext_basis    = 0;
volatile bool io_ext_begrensd = false;
uint8_t       io_eigen_comp   = IO_DEEL_ONBEKEND;   // master zet 0, slave hoort het van de master

int io_totaal() {
    int n = io_zichtbaar() + io_ext_cnt;
    return n > MAX_IO_KANALEN ? MAX_IO_KANALEN : n;
}

#if PLATFORM_ESP32
#include "esp_heap_caps.h"
#include <WiFi.h>
#include <esp_wifi.h>
#include "ota.h"   // BKOS_NUI_VERSIE

// ─── Opslag per computer (PSRAM waar beschikbaar) ─────────────────────────────
struct IoDeelComp {
    bool     geldig;
    uint32_t gezien_ms;
    uint8_t  cnt;
    uint8_t  mods_n;
    uint8_t  mods[30];
    uint8_t  out[MAX_IO_KANALEN];
    uint8_t  in[MAX_IO_KANALEN];
    uint8_t  richting[MAX_IO_KANALEN];
    uint8_t  hand[(MAX_IO_KANALEN + 7) / 8];   // kanalen die daar handmatig staan (alleen voor de weergave)
    char     namen[MAX_IO_KANALEN][IO_NAAM_LEN];
};
static IoDeelComp* _comp[IO_DEEL_MAX_COMP] = {nullptr};
// Diagnose-tellers (per minuut gereset, zie _diag_loop)
static uint32_t _dz_n = 0, _dz_herh = 0, _dz_ok = 0, _dz_opg = 0, _dz_lat_som = 0, _dz_lat_max = 0;   // eigen opdrachten naar een ander
static uint32_t _dz_ontv = 0, _dz_eig_som = 0, _dz_eig_max = 0;   // opdrachten van een ander voor een eigen kanaal
static uint32_t _dz_herbouw = 0, _dz_st_uit = 0, _dz_st_in = 0;
static uint32_t _eigen_zet_ms = 0;   // eigenaar: tijdstip van de laatste ontvangen opdracht (tot de toestand eruit is)

static volatile bool _herbouw_nodig = false;

// Kopie-gebied: welk kanaal van welke computer staat op io_ext_basis + j
static uint8_t _ext_comp[MAX_IO_KANALEN];
static uint8_t _ext_idx[MAX_IO_KANALEN];
static int     _ext_voor = 0;   // aantal kopie-kanalen van computers met een LAGER nummer dan deze

// Back-up van de eigen waarden op de indices die door kopieën bezet zijn
static char*    _bk_naam     = nullptr;   // [MAX_IO_KANALEN][IO_NAAM_LEN]
static uint8_t* _bk_richting = nullptr;
static uint8_t* _bk_out      = nullptr;
static uint8_t* _bk_in       = nullptr;

static void* _deel_alloc(size_t n) {
    void* p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) p = malloc(n);
    if (p) memset(p, 0, n);
    return p;
}

static bool _bk_klaar() {
    if (!_bk_naam)     _bk_naam     = (char*)_deel_alloc(MAX_IO_KANALEN * IO_NAAM_LEN);
    if (!_bk_richting) _bk_richting = (uint8_t*)_deel_alloc(MAX_IO_KANALEN);
    if (!_bk_out)      _bk_out      = (uint8_t*)_deel_alloc(MAX_IO_KANALEN);
    if (!_bk_in)       _bk_in       = (uint8_t*)_deel_alloc(MAX_IO_KANALEN);
    return _bk_naam && _bk_richting && _bk_out && _bk_in;
}

// (geen IoDeelComp in functiesignaturen: Arduino zet prototypes vóór de struct-definitie)
static bool _comp_maak(uint8_t c) {
    if (c >= IO_DEEL_MAX_COMP) return false;
    if (!_comp[c]) _comp[c] = (IoDeelComp*)_deel_alloc(sizeof(IoDeelComp));
    return _comp[c] != nullptr;
}

// Ruwe eigen kanaaltelling (zonder de begrenzing op io_ext_basis)
static int _lokaal_ruw() {
    int n = (io_kanalen_cfg > 0) ? max(io_kanalen_cnt, io_kanalen_cfg) : io_kanalen_cnt;
    if (io_kanalen_max > 0) n = min(n, io_kanalen_max);
    return min(n, MAX_IO_KANALEN);
}

// ─── Kopie-gebied opbouwen ────────────────────────────────────────────────────
// Volgorde is essentieel (io_cyclus draait gelijktijdig op kern 0 en mag nooit een kopie zien):
//   1. begrenzing aan  2. oude kopieën terugzetten naar de eigen waarden  3. basis verleggen
//   4. back-up van het nieuwe gebied  5. kopieën schrijven  6. pas dan io_ext_cnt ophogen.
static void _herbouw() {
    _herbouw_nodig = false;
    if (!_bk_klaar()) return;
    _dz_herbouw++;
    io_ext_begrensd = true;
    __sync_synchronize();

    int oud_b = io_ext_basis, oud_n = io_ext_cnt;
    io_ext_cnt = 0;
    __sync_synchronize();
    for (int j = 0; j < oud_n && oud_b + j < MAX_IO_KANALEN; j++) {
        int k = oud_b + j;
        memcpy(io_namen[k], &_bk_naam[k * IO_NAAM_LEN], IO_NAAM_LEN);
        io_richting[k] = _bk_richting[k];
        io_output[k]   = _bk_out[k];
        io_input[k]    = _bk_in[k] != 0;
    }
    __sync_synchronize();

    int L = _lokaal_ruw();
    io_ext_basis = L;
    __sync_synchronize();

    int n = 0, voor = 0;
    for (int c = 0; c < IO_DEEL_MAX_COMP; c++) {
        if (c == io_eigen_comp) continue;
        IoDeelComp* d = _comp[c];
        if (!d || !d->geldig) continue;
        for (int i = 0; i < d->cnt && L + n < MAX_IO_KANALEN; i++) {
            _ext_comp[n] = (uint8_t)c; _ext_idx[n] = (uint8_t)i;
            if (c < io_eigen_comp) voor++;
            n++;
        }
    }
    _ext_voor = voor;
    for (int j = 0; j < n; j++) {
        int k = L + j;
        memcpy(&_bk_naam[k * IO_NAAM_LEN], io_namen[k], IO_NAAM_LEN);
        _bk_richting[k] = io_richting[k];
        _bk_out[k]      = io_output[k];
        _bk_in[k]       = io_input[k] ? 1 : 0;
        IoDeelComp* d = _comp[_ext_comp[j]];
        int i = _ext_idx[j];
        memcpy(io_namen[k], d->namen[i], IO_NAAM_LEN);
        io_namen[k][IO_NAAM_LEN - 1] = 0;
        io_richting[k] = d->richting[i];
        io_output[k]   = d->out[i];
        io_input[k]    = d->in[i] != 0;
        io_gewijzigd[k] = false;
    }
    __sync_synchronize();
    io_ext_cnt = n;
    if (n == 0) io_ext_begrensd = false;
    io_runned = true;
    scherm_bouwen = true;
}

static bool _zet_wacht_op(uint8_t c, uint8_t idx);

// Alleen waarden bijwerken (zelfde indeling): geen herbouw nodig
static void _ext_waarden_bijwerken(uint8_t c) {
    IoDeelComp* d = _comp[c];
    if (!d) return;
    bool gewijzigd = false;
    int L = io_ext_basis;
    for (int j = 0; j < io_ext_cnt; j++) {
        if (_ext_comp[j] != c) continue;
        int k = L + j, i = _ext_idx[j];
        if (!_zet_wacht_op(c, i) && io_output[k] != d->out[i]) { io_output[k] = d->out[i]; gewijzigd = true; }
        bool in_ny = d->in[i] != 0;
        if (io_input[k] != in_ny) { io_input[k] = in_ny; gewijzigd = true; }
        io_richting[k] = d->richting[i];
    }
    if (gewijzigd) io_runned = true;
}

static int _ext_aantal_van(uint8_t c) {
    int n = 0;
    for (int j = 0; j < io_ext_cnt; j++) if (_ext_comp[j] == c) n++;
    return n;
}

void io_deel_wis() {
    bool iets = false;
    for (int c = 0; c < IO_DEEL_MAX_COMP; c++)
        if (_comp[c] && _comp[c]->geldig) { _comp[c]->geldig = false; iets = true; }
    if (iets || io_ext_cnt > 0) _herbouw();
}

// ─── Opvragen ─────────────────────────────────────────────────────────────────
bool io_is_lokaal(int k) { return k >= 0 && k < io_zichtbaar(); }

bool io_handmatig(int k) {   // ook voor een kanaal van een andere computer (bitmap uit zijn toestandspakket)
    if (io_is_lokaal(k)) return io_handmatig_lokaal(k);
    int j = k - io_ext_basis;
    if (j < 0 || j >= io_ext_cnt) return false;
    const IoDeelComp* d = _comp[_ext_comp[j]];
    int i = _ext_idx[j];
    return d && d->geldig && ((d->hand[i >> 3] >> (i & 7)) & 1);
}

int io_comp_van(int k) {
    if (io_is_lokaal(k)) return io_eigen_comp;
    int j = k - io_ext_basis;
    if (j >= 0 && j < io_ext_cnt) return _ext_comp[j];
    return -1;
}

int io_deel_idx_van(int k) {   // index van kanaal k op de computer waar het fysiek zit (sloten: deur-sleutel)
    if (io_is_lokaal(k)) return k;
    int j = k - io_ext_basis;
    if (j >= 0 && j < io_ext_cnt) return _ext_idx[j];
    return -1;
}

bool io_deel_comp_bekend(int c) {   // deze computer, of een andere waarvan we de kanalen hebben
    if (c < 0 || c >= IO_DEEL_MAX_COMP) return false;
    if (c == io_eigen_comp) return true;
    return _comp[c] && _comp[c]->geldig;
}

bool io_deel_actief() {
    if (io_ext_cnt > 0) return true;
    if (net_modus == NET_MASTER) {
        for (int i = 0; i < net_peers_cnt; i++) if (net_peers[i].bevestigd) return true;
        return false;
    }
    return net_gepaard && io_eigen_comp != IO_DEEL_ONBEKEND && net_modus != NET_STANDALONE;
}

int io_weergave_kanaal(int p) {
    int L = io_zichtbaar();
    if (io_ext_cnt <= 0) return p;
    if (p < _ext_voor) return io_ext_basis + p;
    if (p < _ext_voor + L) return p - _ext_voor;
    return io_ext_basis + (p - L);
}

static void _letter(int idx, char* buf, size_t buflen) {
    char tmp[6]; int n = 0; int v = idx;
    do { tmp[n++] = 'A' + (v % 26); v = v / 26 - 1; } while (v >= 0 && n < (int)sizeof(tmp) - 1);
    int w = (n < (int)buflen - 1) ? n : (int)buflen - 1;
    for (int i = 0; i < w; i++) buf[i] = tmp[n - 1 - i];
    buf[w] = '\0';
}

void io_deel_label(int k, char* buf, size_t buflen) {
    if (!buflen) return;
    int j = k - io_ext_basis;
    if (j < 0 || j >= io_ext_cnt) { buf[0] = 0; return; }
    uint8_t c = _ext_comp[j]; int rest = _ext_idx[j];
    IoDeelComp* d = _comp[c];
    int m = 0;
    for (;;) {
        int g = 8;
        if (d && m < d->mods_n) g = (d->mods[m] == MODULE_LOGICA16 || d->mods[m] == MODULE_SCHAKEL16) ? 16 : 8;
        if (rest < g) break;
        rest -= g; m++;
    }
    char l[6]; _letter(m, l, sizeof(l));
    snprintf(buf, buflen, "%u%s%d", (unsigned)c, l, rest + 1);
}

// ─── Eigen kanaal schakelen op verzoek van een andere computer ───────────────
static void _lokaal_zet(int idx, uint8_t staat) {
    if (idx < 0 || idx >= io_zichtbaar()) return;
    if (io_richting[idx] == IO_RICHTING_IN) return;   // ingang: nooit aansturen (zie io_drijf_hoog)
    if (staat == NET_IO_TOGGLE) {
        bool aan = (io_output[idx] == IO_AAN || io_output[idx] == IO_INV_AAN);
        io_output[idx] = aan ? IO_UIT : IO_AAN;
    } else {
        io_output[idx] = staat;
    }
    io_gewijzigd[idx]  = true;
    io_direct_aanvraag = true;
    io_handmatig_gezet(idx);   // handmatig geschakeld op een andere computer: ook hier respecteren
    _dz_ontv++;
    if (!_eigen_zet_ms) _eigen_zet_ms = millis() ? millis() : 1;
}

// Openstaande schakelopdrachten: herhalen tot de eigenaar de nieuwe stand meldt (0.2.261129.4).
// Altijd een ABSOLUTE stand (geen toggle) zodat een herhaling nooit terugschakelt.
#define ZET_WACHT_N   8
#define ZET_HERHAAL_MS 250UL
#define ZET_MAX_POG   8        // ~2 s
struct ZetWacht { bool actief; uint8_t c, idx, staat, pog; uint32_t volgende; uint32_t t0; };
static ZetWacht _zw[ZET_WACHT_N];
static uint32_t _zet_opgegeven_ms = 0;   // laatste keer dat een schakelopdracht niet bevestigd werd (netwerksymbool oranje)

static bool _is_aan(uint8_t o) { return o == IO_AAN || o == IO_INV_AAN; }

static void _zet_versturen(uint8_t c, uint8_t idx, uint8_t staat) {
    uint8_t d[4] = { c, idx, 0, staat };
    if (net_modus == NET_MASTER) {
        int p = net_peer_van_comp(c);
        if (p >= 0) net_deel_naar_peer(p, NET_MSG_DEEL_ZET, d, 4);
    } else {
        net_deel_naar_master(NET_MSG_DEEL_ZET, d, 4, false);   // eigen herhaling hieronder
    }
}

static bool _zet_wacht_op(uint8_t c, uint8_t idx) {
    for (int i = 0; i < ZET_WACHT_N; i++) if (_zw[i].actief && _zw[i].c == c && _zw[i].idx == idx) return true;
    return false;
}

void io_deel_zet(int k, uint8_t staat) {
    int j = k - io_ext_basis;
    if (j < 0 || j >= io_ext_cnt) return;
    if (io_richting[k] == IO_RICHTING_IN) return;
    uint8_t c = _ext_comp[j], idx = _ext_idx[j];
    if (staat == NET_IO_TOGGLE) staat = _is_aan(io_output[k]) ? IO_UIT : IO_AAN;
    io_output[k] = staat;   // meteen tonen; blijft staan tot de eigenaar het bevestigt
    io_runned = true;
    int vrij = -1;
    for (int i = 0; i < ZET_WACHT_N; i++) {
        if (_zw[i].actief && _zw[i].c == c && _zw[i].idx == idx) { vrij = i; break; }
        if (!_zw[i].actief && vrij < 0) vrij = i;
    }
    if (vrij < 0) vrij = 0;   // vol: oudste plek hergebruiken
    _zw[vrij] = { true, c, idx, staat, 0, (uint32_t)(millis() + ZET_HERHAAL_MS), (uint32_t)millis() };
    _dz_n++;
    _zet_versturen(c, idx, staat);
}

static void _zet_wacht_loop() {
    uint32_t nu = millis();
    for (int i = 0; i < ZET_WACHT_N; i++) {
        ZetWacht& w = _zw[i];
        if (!w.actief) continue;
        IoDeelComp* d = _comp[w.c];
        if (d && d->geldig && w.idx < d->cnt && _is_aan(d->out[w.idx]) == _is_aan(w.staat)) {
            uint32_t lat = nu - w.t0; _dz_ok++; _dz_lat_som += lat; if (lat > _dz_lat_max) _dz_lat_max = lat;
            w.actief = false; continue;
        }
        if ((int32_t)(nu - w.volgende) < 0) continue;
        if (++w.pog > ZET_MAX_POG) { w.actief = false; _herbouw_nodig = true; _zet_opgegeven_ms = nu ? nu : 1; _dz_opg++; continue; }
        _dz_herh++;   // opgegeven: echte stand tonen; netwerksymbool even oranje
        w.volgende = nu + ZET_HERHAAL_MS;
        _zet_versturen(w.c, w.idx, w.staat);
    }
}

// ─── Eigen toestand versturen ─────────────────────────────────────────────────
#define DEEL_STATE_CHUNK 60
#define DEEL_NAMEN_CHUNK 18

// Bouwt het toestandspakket van computer c (eigen = uit de eigen IO, anders uit de opslag).
static void _stuur_state(uint8_t c, bool eigen, int naar_peer, int behalve_peer) {
    const IoDeelComp* d = eigen ? nullptr : _comp[c];
    if (!eigen && !d) return;
    uint8_t buf[220];
    int cnt = d ? d->cnt : io_zichtbaar();
    int mods_n = d ? d->mods_n : min(io_aparaten_cnt, 30);
    for (int off = 0; off < cnt || off == 0; off += DEEL_STATE_CHUNK) {
        int ch = min(DEEL_STATE_CHUNK, cnt - off);
        if (ch < 0) ch = 0;
        int p = 0;
        buf[p++] = c; buf[p++] = (uint8_t)cnt; buf[p++] = (uint8_t)off; buf[p++] = (uint8_t)ch; buf[p++] = (uint8_t)mods_n;
        for (int m = 0; m < mods_n; m++) buf[p++] = d ? d->mods[m] : io_aparaten[m];
        for (int i = 0; i < ch; i++) buf[p++] = d ? d->out[off + i] : io_output[off + i];
        for (int i = 0; i < ch; i++) buf[p++] = d ? d->in[off + i] : (io_kanaal_input_effectief(off + i) ? 1 : 0);
        for (int i = 0; i < ch; i++) buf[p++] = d ? d->richting[off + i] : io_richting[off + i];
        // 0.2.261229: daarachter een bitmap van handmatig gezette kanalen (oudere computers lezen dit niet)
        int nb = (ch + 7) / 8;
        if (p + nb <= (int)sizeof(buf)) {
            for (int i = 0; i < nb; i++) buf[p + i] = 0;
            for (int i = 0; i < ch; i++) {
                int k = off + i;
                bool h = d ? ((d->hand[k >> 3] >> (k & 7)) & 1) : io_handmatig_lokaal(k);
                if (h) buf[p + (i >> 3)] |= (uint8_t)(1 << (i & 7));
            }
            p += nb;
        }
        if (naar_peer == -2)      net_deel_naar_master(NET_MSG_DEEL_STATE, buf, p, false);
        else if (naar_peer >= 0)  net_deel_naar_peer(naar_peer, NET_MSG_DEEL_STATE, buf, p);
        else                      net_deel_naar_alle(NET_MSG_DEEL_STATE, buf, p, behalve_peer);
        if (cnt == 0) break;
    }
}

static void _stuur_namen(uint8_t c, bool eigen, int naar_peer, int behalve_peer) {
    const IoDeelComp* d = eigen ? nullptr : _comp[c];
    if (!eigen && !d) return;
    uint8_t buf[220];
    int cnt = d ? d->cnt : io_zichtbaar();
    for (int off = 0; off < cnt; off += DEEL_NAMEN_CHUNK) {
        int ch = min(DEEL_NAMEN_CHUNK, cnt - off);
        int p = 0;
        buf[p++] = c; buf[p++] = (uint8_t)off; buf[p++] = (uint8_t)ch;
        for (int i = 0; i < ch; i++) { memcpy(&buf[p], d ? d->namen[off + i] : io_namen[off + i], IO_NAAM_LEN); p += IO_NAAM_LEN; }
        if (naar_peer == -2)      net_deel_naar_master(NET_MSG_DEEL_NAMEN, buf, p, false);
        else if (naar_peer >= 0)  net_deel_naar_peer(naar_peer, NET_MSG_DEEL_NAMEN, buf, p);
        else                      net_deel_naar_alle(NET_MSG_DEEL_NAMEN, buf, p, behalve_peer);
    }
}

// Lampgroepen + interieurstand (incl. HAVEN-kleurkeuze): samen één klein pakket.
// 0.2.261129.10: met versienummer. Alleen een NIEUWERE stand wordt overgenomen, zodat een late
// herhaling van een oude stand (ESP-NOW-retry, kruisende berichten) nooit meer een net gemaakte
// keuze terugzet. Gelijke versie van twee computers tegelijk: laagste computernummer (master) wint.
#define DEEL_LAMP_LEN     34
#define DEEL_LAMP_LEN_OUD 20   // vóór 0.2.261228: zonder kleur per groep (oudere computers lezen alleen dit deel)
// [0 auteur, 1 interieur, 2 req, 3..15 lampen-bitmap, 16 kleurkeuze+1, 17 -, 18..19 versie,
//  20..32 groepen met een eigen kleur (bitmap), 33 basiskleur van die groepen (0 geen, 1 wit, 2 rood)]
static uint16_t      _lamp_ver = 0;
static uint8_t       _lamp_aut = 0xFF;
static bool          _lamp_van_master = false;   // slave: lampstand van de master al overgenomen
static uint8_t       _lamp_laatst[DEEL_LAMP_LEN];
static bool          _lamp_laatst_geldig = false;
static uint32_t      _lamp_herhaal[2] = {0, 0};   // master: extra verzendmomenten na een wijziging

static void _lamp_bouw(uint8_t* b) {
    memset(b, 0, DEEL_LAMP_LEN);
    b[0] = _lamp_aut;
    b[1] = (uint8_t)interieur_modus;
    for (int n = 1; n <= LAMP_MAX && n < 104; n++) if (lamp_aan[n]) b[3 + n / 8] |= (uint8_t)(1 << (n % 8));
    b[16] = (uint8_t)(interieur_overrule_kleur() + 1);   // 0 = geen, 1 = wit, 2 = rood (HAVEN/huispaneel)
    b[18] = (uint8_t)(_lamp_ver & 0xFF); b[19] = (uint8_t)(_lamp_ver >> 8);
    io_lamp_kleur_export(&b[20], &b[33]);
}
// Alleen de inhoud vergelijken (niet auteur/req/versie)
static bool _lamp_inhoud_gelijk(const uint8_t* a, const uint8_t* b) {
    return a[1] == b[1] && memcmp(&a[3], &b[3], 14) == 0 && memcmp(&a[20], &b[20], 14) == 0;
}
static bool _lamp_nieuwer(uint16_t ver, uint8_t aut) {
    int16_t d = (int16_t)(ver - _lamp_ver);
    return d > 0 || (d == 0 && aut < _lamp_aut);
}

static void _lamp_toepassen(const uint8_t* b, int len) {
    bool gewijzigd = false;
    {   // kleur per lampgroep (ontbreekt bij een oudere afzender: dan geen afwijkingen)
        static const uint8_t leeg[14] = {0};
        const uint8_t* lk = (len >= DEEL_LAMP_LEN) ? &b[20] : leeg;
        uint8_t oud[14]; io_lamp_kleur_export(oud, &oud[13]);
        if (memcmp(oud, lk, 14) != 0) { io_lamp_kleur_import(lk, lk[13]); gewijzigd = true; }
    }
    for (int n = 1; n <= LAMP_MAX && n < 104; n++) {
        bool aan = (b[3 + n / 8] >> (n % 8)) & 1;
        if (lamp_aan[n] != aan) { lamp_aan[n] = aan; gewijzigd = true; }
    }
    if ((uint8_t)interieur_modus != b[1]) { interieur_modus = (decltype(interieur_modus))b[1]; gewijzigd = true; }
    int kleur = (int)b[16] - 1;
    // Kleurkeuze vastleggen bij de EIGEN vaarmodus: verschilt die heel even van die van de afzender
    // (vaarmodusbericht nog onderweg), dan zou io_verlichting_update de keuze anders meteen wissen.
    if (kleur != interieur_overrule_kleur()) { interieur_overrule_zet(kleur, vaar_modus); gewijzigd = true; }
    _lamp_ver = (uint16_t)(b[18] | (b[19] << 8));
    _lamp_aut = b[0];
    if (net_modus != NET_MASTER) _lamp_van_master = true;   // vóór io_verlichting_update: volgt nu de master (kleur per groep)
    if (gewijzigd) {
        io_verlichting_update();
        // 0.2.261231.1: HAVEN werkt zijn tegels zelf bij (alleen de tegels die anders zijn), het hoofdscherm
        // via io_runned; alleen op andere schermen nog alles opnieuw. Voorheen hertekende elke lampwissel (ook de
        // echo van je eigen tik via de master) het hele scherm, foto incl. — traag op de kleine borden.
        if (actief_scherm == SCREEN_HAVEN) { }
        else if (actief_scherm == SCREEN_MAIN) io_runned = true;
        else scherm_bouwen = true;
    }
    _lamp_bouw(_lamp_laatst); _lamp_laatst_geldig = true;   // geen echo terugsturen
    _lamp_van_master = true;
    // Kwam er hier iets anders uit dan ontvangen (bv. de master wist de losse groepskleuren omdat zijn
    // hoofdkleur al anders is), dan die uitkomst als nieuwe stand doorgeven, anders lopen de computers uiteen.
    uint8_t ontv[DEEL_LAMP_LEN]; memset(ontv, 0, sizeof(ontv));
    memcpy(ontv, b, (size_t)(len < DEEL_LAMP_LEN ? len : DEEL_LAMP_LEN));
    if (!_lamp_inhoud_gelijk(_lamp_laatst, ontv)) _lamp_laatst_geldig = false;
}

// ─── Panelen: vaarpaneel (paneel_knop) en huispaneel (huispaneel_knop), master leidend ───────────
// Een gekoppelde slave TOONT de lijsten van de master (en houdt zijn eigen lijst apart bewaard);
// valt de koppeling weg, dan komt zijn eigen lijst terug — zo zie je aan de knoppen of de koppeling
// er is. Wijzigt iemand op de slave een paneel, dan gaat dat als wens (knop erbij/eraf) naar de
// master; die bepaalt de plek, slaat op en stuurt de nieuwe lijst naar iedereen.
#define PN_VAAR 0
#define PN_HUIS 1
#define PN_CHUNK 15
static char* _pn_arr(int soort) { return soort == PN_VAAR ? &paneel_knop[0][0] : &huispaneel_knop[0][0]; }
static int   _pn_max(int soort) { return soort == PN_VAAR ? PANEEL_KNOP_MAX : HUISPANEEL_KNOP_MAX; }
static char* _pn_eigen[2]  = { nullptr, nullptr };
static char* _pn_master[2] = { nullptr, nullptr };
static bool  _pn_actief[2] = { false, false };
static bool  _pn_bypass    = false;
static bool  _pn_forceer   = false;   // master: lijsten meteen opnieuw versturen

static bool _pn_klaar(int sr) {
    size_t n = (size_t)_pn_max(sr) * IO_NAAM_LEN;
    if (!_pn_eigen[sr])  _pn_eigen[sr]  = (char*)_deel_alloc(n);
    if (!_pn_master[sr]) _pn_master[sr] = (char*)_deel_alloc(n);
    return _pn_eigen[sr] && _pn_master[sr];
}
static int _pn_zoek(const char* lijst, int max, const char* naam) {
    if (!naam || !naam[0]) return -1;
    for (int i = 0; i < max; i++) if (lijst[i * IO_NAAM_LEN] && strncmp(&lijst[i * IO_NAAM_LEN], naam, IO_NAAM_LEN) == 0) return i;
    return -1;
}
static bool _pn_toevoegen(char* lijst, int max, const char* naam) {
    if (!naam[0] || _pn_zoek(lijst, max, naam) >= 0) return false;
    for (int i = 0; i < max; i++) if (!lijst[i * IO_NAAM_LEN]) {
        strncpy(&lijst[i * IO_NAAM_LEN], naam, IO_NAAM_LEN - 1); lijst[i * IO_NAAM_LEN + IO_NAAM_LEN - 1] = 0; return true;
    }
    return false;   // vol
}
static bool _pn_verwijderen(char* lijst, int max, const char* naam) {
    int i = _pn_zoek(lijst, max, naam);
    if (i < 0) return false;
    for (; i < max - 1; i++) memcpy(&lijst[i * IO_NAAM_LEN], &lijst[(i + 1) * IO_NAAM_LEN], IO_NAAM_LEN);
    memset(&lijst[(max - 1) * IO_NAAM_LEN], 0, IO_NAAM_LEN);
    return true;
}
static bool _pn_opslaan_echt(int sr) {
    _pn_bypass = true;
    bool ok = (sr == PN_VAAR) ? paneel_opslaan() : huispaneel_opslaan();
    _pn_bypass = false;
    return ok;
}

// Slave terug naar zijn eigen panelen (koppeling weg / rol gewijzigd)
static void _pn_herstel() {
    for (int sr = 0; sr < 2; sr++) {
        if (!_pn_actief[sr]) continue;
        memcpy(_pn_arr(sr), _pn_eigen[sr], (size_t)_pn_max(sr) * IO_NAAM_LEN);
        _pn_actief[sr] = false;
        scherm_bouwen = true;
    }
}

// Aangeroepen vanuit paneel_opslaan()/huispaneel_opslaan(): -1 = gewoon opslaan, 0/1 = afgehandeld (mislukt/gelukt)
int io_deel_paneel_opslaan(int sr) {
    if (_pn_bypass || net_modus == NET_MASTER || sr < 0 || sr > 1 || !_pn_actief[sr]) return -1;
    char* a = _pn_arr(sr); int m = _pn_max(sr); size_t n = (size_t)m * IO_NAAM_LEN;
    uint8_t w[3 + IO_NAAM_LEN];
    for (int i = 0; i < m; i++) {   // erbij gekomen
        const char* nm = &a[i * IO_NAAM_LEN];
        if (!nm[0] || _pn_zoek(_pn_master[sr], m, nm) >= 0) continue;
        w[0] = sr; w[1] = 1; w[2] = 0; memset(&w[3], 0, IO_NAAM_LEN); strncpy((char*)&w[3], nm, IO_NAAM_LEN - 1);
        net_deel_naar_master(NET_MSG_DEEL_WENS, w, sizeof(w), true);
        _pn_toevoegen(_pn_eigen[sr], m, nm);
    }
    for (int i = 0; i < m; i++) {   // weggehaald
        const char* nm = &_pn_master[sr][i * IO_NAAM_LEN];
        if (!nm[0] || _pn_zoek(a, m, nm) >= 0) continue;
        w[0] = sr; w[1] = 0; w[2] = 0; memset(&w[3], 0, IO_NAAM_LEN); strncpy((char*)&w[3], nm, IO_NAAM_LEN - 1);
        net_deel_naar_master(NET_MSG_DEEL_WENS, w, sizeof(w), true);
        _pn_verwijderen(_pn_eigen[sr], m, nm);
    }
    // Eigen lijst (voor als de koppeling wegvalt) met de gewone routine bewaren
    char* tmp = (char*)malloc(n);
    if (!tmp) return 0;
    memcpy(tmp, a, n); memcpy(a, _pn_eigen[sr], n);
    bool ok = _pn_opslaan_echt(sr);
    memcpy(a, tmp, n); free(tmp);
    return ok ? 1 : 0;
}

static void _pn_versturen() {   // master → alle slaves
    uint8_t buf[4 + PN_CHUNK * IO_NAAM_LEN];
    for (int sr = 0; sr < 2; sr++) {
        int m = _pn_max(sr); const char* a = _pn_arr(sr);
        for (int off = 0; off < m; off += PN_CHUNK) {
            int ch = min(PN_CHUNK, m - off);
            buf[0] = sr; buf[1] = off; buf[2] = ch; buf[3] = m;
            memcpy(&buf[4], &a[off * IO_NAAM_LEN], (size_t)ch * IO_NAAM_LEN);
            net_deel_naar_alle(NET_MSG_DEEL_PANEEL, buf, 4 + ch * IO_NAAM_LEN, -1);
        }
    }
}

static void _pn_loop_master(unsigned long nu) {
    static uint32_t som_vorig = 0; static unsigned long som_ms = 0, stuur_ms = 0;
    bool wijz = _pn_forceer;
    if (nu - som_ms >= 1000UL) {
        som_ms = nu;
        uint32_t som = 2166136261UL;
        for (int sr = 0; sr < 2; sr++) {
            const uint8_t* a = (const uint8_t*)_pn_arr(sr);
            for (int i = 0; i < _pn_max(sr) * IO_NAAM_LEN; i++) som = (som ^ a[i]) * 16777619UL;
        }
        if (som != som_vorig) { som_vorig = som; wijz = true; }
    }
    if (wijz || nu - stuur_ms >= 10000UL) { _pn_forceer = false; stuur_ms = nu; _pn_versturen(); }
}

// ─── Meldingen + netwerkstatus voor de statusbalk (0.2.261129.8) ────────────────────────────────
// Elke computer deelt zijn naam (plek aan boord), rol, waarschuwing en ongelezen post. Zo toont elk
// scherm ook de problemen van de andere computers aan boord, met de computernaam erbij.
#define MELD_ALERT_LEN 64
#define MELD_POST_LEN  48
struct MeldComp {
    bool     geldig;
    uint32_t ms;
    uint8_t  modus;
    char     naam[NET_NAAM_LEN];
    bool     alert;
    char     alert_tekst[MELD_ALERT_LEN];
    uint8_t  post_n;
    char     post_titel[MELD_POST_LEN];
};
static MeldComp _meld[IO_DEEL_MAX_COMP];

#define MELD_LEN (4 + NET_NAAM_LEN + MELD_ALERT_LEN + MELD_POST_LEN)
static void _meld_bouw(uint8_t* b) {
    memset(b, 0, MELD_LEN);
    b[0] = io_eigen_comp; b[1] = net_modus;
    b[2] = sb_waarschuwing_actief ? 1 : 0;
    int pn = post_ongelezen_aantal(); b[3] = (uint8_t)(pn > 255 ? 255 : pn);
    strncpy((char*)&b[4], net_eigen_naam, NET_NAAM_LEN - 1);
    if (sb_waarschuwing_actief) strncpy((char*)&b[4 + NET_NAAM_LEN], sb_waarschuwing_tekst, MELD_ALERT_LEN - 1);
    if (pn > 0 && post_aantal > 0 && post_bericht) strncpy((char*)&b[4 + NET_NAAM_LEN + MELD_ALERT_LEN], post_bericht[0].titel, MELD_POST_LEN - 1);
}

static void _meld_ontvang(const uint8_t* d, int len) {
    if (len < MELD_LEN) return;
    uint8_t c = d[0];
    if (c >= IO_DEEL_MAX_COMP || c == io_eigen_comp) return;
    MeldComp& m = _meld[c];
    m.geldig = true; m.ms = millis(); m.modus = d[1]; m.alert = d[2] != 0; m.post_n = d[3];
    memcpy(m.naam, &d[4], NET_NAAM_LEN); m.naam[NET_NAAM_LEN - 1] = 0;
    memcpy(m.alert_tekst, &d[4 + NET_NAAM_LEN], MELD_ALERT_LEN); m.alert_tekst[MELD_ALERT_LEN - 1] = 0;
    memcpy(m.post_titel, &d[4 + NET_NAAM_LEN + MELD_ALERT_LEN], MELD_POST_LEN); m.post_titel[MELD_POST_LEN - 1] = 0;
}

static void _meld_loop(unsigned long nu, bool master) {
    static uint8_t vorig[MELD_LEN]; static bool geldig = false; static unsigned long ms = 0;
    uint8_t b[MELD_LEN]; _meld_bouw(b);
    bool wijz = !geldig || memcmp(b, vorig, MELD_LEN) != 0;
    if (wijz || nu - ms >= 10000UL) {
        memcpy(vorig, b, MELD_LEN); geldig = true; ms = nu;
        if (master) net_deel_naar_alle(NET_MSG_DEEL_MELD, b, MELD_LEN, -1);
        else        net_deel_naar_master(NET_MSG_DEEL_MELD, b, MELD_LEN, false);
    }
    for (int c = 0; c < IO_DEEL_MAX_COMP; c++)
        if (_meld[c].geldig && nu - _meld[c].ms > 30000UL) _meld[c].geldig = false;
}

// "Vooronder (slave 1)", "Salon (master)", of zonder naam "Slave 1" / "Master"
void io_deel_comp_label(int c, char* buf, size_t n) {
    if (!n) return;
    const char* naam = "";
    if (c == io_eigen_comp) naam = net_eigen_naam;
    else if (c >= 0 && c < IO_DEEL_MAX_COMP && _meld[c].geldig) naam = _meld[c].naam;
    else if (net_modus == NET_MASTER) { int p = net_peer_van_comp((uint8_t)c); if (p >= 0) naam = net_peers[p].naam; }
    char rol[12];
    if (c == 0) snprintf(rol, sizeof(rol), "master"); else snprintf(rol, sizeof(rol), "slave %d", c);
    if (naam[0] && strcmp(naam, "BKOS-NUI")) {
        char nm[NET_NAAM_LEN]; strncpy(nm, naam, sizeof(nm) - 1); nm[sizeof(nm) - 1] = 0;
        if (nm[0] >= 'a' && nm[0] <= 'z') nm[0] -= 32;   // "salon" -> "Salon"
        snprintf(buf, n, "%s (%s)", nm, rol);
    } else {
        snprintf(buf, n, "%s", rol);
        if (buf[0] >= 'a' && buf[0] <= 'z') buf[0] -= 32;
    }
}

// Andere computers met een waarschuwing of post, op computernummer
int io_deel_meld_aantal() {
    int n = 0;
    for (int c = 0; c < IO_DEEL_MAX_COMP; c++) if (c != io_eigen_comp && _meld[c].geldig && (_meld[c].alert || _meld[c].post_n)) n++;
    return n;
}
int io_deel_meld_comp(int i) {   // i-de computer met een melding → computernummer (-1 = geen)
    for (int c = 0; c < IO_DEEL_MAX_COMP; c++)
        if (c != io_eigen_comp && _meld[c].geldig && (_meld[c].alert || _meld[c].post_n)) { if (i-- == 0) return c; }
    return -1;
}
bool io_deel_meld_alert(int c, char* tekst, size_t n) {
    if (c < 0 || c >= IO_DEEL_MAX_COMP || !_meld[c].geldig || !_meld[c].alert) return false;
    if (n) { strncpy(tekst, _meld[c].alert_tekst, n - 1); tekst[n - 1] = 0; }
    return true;
}
int io_deel_meld_post(int c, char* titel, size_t n) {
    if (c < 0 || c >= IO_DEEL_MAX_COMP || !_meld[c].geldig) return 0;
    if (n) { strncpy(titel, _meld[c].post_titel, n - 1); titel[n - 1] = 0; }
    return _meld[c].post_n;
}
bool io_deel_ergens_alert() { for (int c = 0; c < IO_DEEL_MAX_COMP; c++) if (c != io_eigen_comp && _meld[c].geldig && _meld[c].alert) return true; return false; }
bool io_deel_ergens_post()  { for (int c = 0; c < IO_DEEL_MAX_COMP; c++) if (c != io_eigen_comp && _meld[c].geldig && _meld[c].post_n) return true; return false; }

// Netwerkstatus: 0 = geen netwerk (geen symbool), 1 = in orde, 2 = haperend (oranje), 3 = verbroken (rood)
int net_gezondheid(char* tekst, size_t n) {
    char t[80] = "";
    int g = 0;
    uint32_t nu = millis();
    bool haper = _zet_opgegeven_ms && (nu - _zet_opgegeven_ms < 60000UL);
    if (net_modus == NET_MASTER) {
        int b = 0, weg = 0, eerste_weg = -1;
        for (int i = 0; i < net_peers_cnt; i++) {
            if (!net_peers[i].bevestigd) continue;
            b++;
            if (nu - net_peers[i].laast_gezien > 8000UL) { weg++; if (eerste_weg < 0) eerste_weg = net_peers[i].comp_nr; }
        }
        if (b == 0) g = 0;
        else if (weg == 0) { g = haper ? 2 : 1; snprintf(t, sizeof(t), haper ? "%d computer(s) verbonden, opdracht niet bevestigd" : "%d computer(s) verbonden", b); }
        else {
            char lbl[40]; io_deel_comp_label(eerste_weg, lbl, sizeof(lbl));
            g = (weg == b) ? 3 : 2;
            if (weg == 1) snprintf(t, sizeof(t), "%s niet bereikbaar", lbl);
            else          snprintf(t, sizeof(t), "%d van %d computers niet bereikbaar", weg, b);
        }
    } else if (net_master_bekend()) {
        char lbl[40]; io_deel_comp_label(0, lbl, sizeof(lbl));
        uint32_t stil = net_master_stil_ms();
        if (!net_gepaard)              { g = 3; snprintf(t, sizeof(t), "Geen verbinding met %s", lbl); }
        else if (stil > 8000UL)        { g = 2; snprintf(t, sizeof(t), "%s reageert traag", lbl); }
        else if (io_eigen_comp == IO_DEEL_ONBEKEND) { g = 2; snprintf(t, sizeof(t), "Verbonden, wacht op computernummer"); }
        else                           { g = haper ? 2 : 1; snprintf(t, sizeof(t), haper ? "Verbonden met %s, opdracht niet bevestigd" : "Verbonden met %s", lbl); }
    }
    // 0.2.261130.10: ESP-NOW werkt alleen op hetzelfde wifi-kanaal. Zit de ene computer op een ander
    // netwerk (bv. master op de havenwifi, slave op de telefoonhotspot), dan zie je dat hier meteen.
    if (g == 3 || (g == 2 && strstr(t, "bereikbaar"))) {
        size_t l = strlen(t);
        if (l < sizeof(t) - 30) snprintf(t + l, sizeof(t) - l, " (zelfde wifi? hier kanaal %d)", (int)WiFi.channel());
    }
    if (tekst && n) { strncpy(tekst, t, n - 1); tekst[n - 1] = 0; }
    return g;
}

// Verandert er iets dat de statusbalk moet laten zien? (hardware.ino hertekent dan)
uint32_t io_deel_status_som() {
    uint32_t som = 2166136261UL;
    char t[80]; int g = net_gezondheid(t, sizeof(t));
    som = (som ^ (uint32_t)g) * 16777619UL;
    for (const char* q = t; *q; q++) som = (som ^ (uint8_t)*q) * 16777619UL;
    for (int c = 0; c < IO_DEEL_MAX_COMP; c++) {
        if (!_meld[c].geldig) continue;
        som = (som ^ (uint32_t)(c * 7 + _meld[c].alert * 3 + _meld[c].post_n)) * 16777619UL;
        for (const char* q = _meld[c].alert_tekst; *q; q++) som = (som ^ (uint8_t)*q) * 16777619UL;
        for (const char* q = _meld[c].naam; *q; q++) som = (som ^ (uint8_t)*q) * 16777619UL;
    }
    return som;
}

// ─── Ontvangen ────────────────────────────────────────────────────────────────
// ─── Alle computers updaten ───────────────────────────────────────────────────
static uint16_t      _upd_laatste_id = 0;
static uint8_t       _upd_buf[5];
static uint8_t       _upd_herhaal = 0;      // master: nog zo vaak naar alle slaves herhalen
static unsigned long _upd_volgende = 0;

bool io_deel_netwerk_met_anderen() {
    if (net_modus == NET_MASTER) { for (int i = 0; i < net_peers_cnt; i++) if (net_peers[i].bevestigd) return true; return false; }
    return net_gepaard && net_master_bekend();
}

void io_deel_update_alle(bool beta) {
    uint16_t id = (uint16_t)(esp_random() | 1);
    _upd_laatste_id = id;
    _upd_buf[0] = io_eigen_comp; _upd_buf[1] = beta ? 1 : 0; _upd_buf[2] = 0;
    _upd_buf[3] = (uint8_t)(id & 0xFF); _upd_buf[4] = (uint8_t)(id >> 8);
    logboek_log("update-opdracht naar alle computers (%s)", beta ? "beta" : "stabiel");
    if (net_modus == NET_MASTER) {
        net_deel_naar_alle(NET_MSG_DEEL_UPDATE, _upd_buf, 5, -1);
        _upd_herhaal = 3; _upd_volgende = millis() + 400;
    } else {
        net_deel_naar_master(NET_MSG_DEEL_UPDATE, _upd_buf, 5, true);   // master geeft door
    }
    ota_web_start_kanaal(beta ? 1 : 0, 4000);   // zelf als laatste: de opdracht moet eerst de deur uit
}

// Crash van een slave doorsturen (.17): een slave op de hotspot van de master heeft geen internet.
static char          _crash_door[260] = "";   // master: nog te versturen
static unsigned long _crash_door_ms = 0;

void io_deel_ontvang(const uint8_t* mac, int peer_idx, uint8_t type, const uint8_t* data, int len) {
    // Afzendercontrole: master accepteert alleen bevestigde slaves, slave alleen de eigen master
    bool van_master = net_master_bekend() && memcmp(mac, net_master_mac, 6) == 0;
    if (net_modus == NET_MASTER) { if (peer_idx < 0 || !net_peers[peer_idx].bevestigd) return; }
    else if (!van_master) return;

    switch (type) {
    case NET_MSG_DEEL_BOOTVRAAG: {
        // Een computer start op en vraagt zijn laatste IO-stand (0.2.261230.7, io_herstart.h). Wij hebben die
        // als kopie (IoDeelComp). Master: van een bevestigde slave (nummer via de koppeling); slave: van de master.
        if (len < 5 || data[0] != NET_BOOTSTAND_MAGIC) break;
        uint8_t c = (net_modus == NET_MASTER) ? net_peer_comp(peer_idx) : 0;
        if (c >= IO_DEEL_MAX_COMP || c == io_eigen_comp) break;
        IoDeelComp* d = _comp[c];
        uint32_t leeftijd = d ? (millis() - d->gezien_ms) : 0xFFFFFFFFUL;
        if (!d || !d->cnt || leeftijd > 600000UL) break;   // ouder dan 10 min: niet meer betrouwbaar
        uint8_t b[220];
        memset(b, 0, sizeof(b));
        memcpy(b, data, 5);   // magic + nonce terug
        b[5] = c; b[6] = d->cnt;
        b[7] = (uint8_t)vaar_modus; b[8] = (uint8_t)licht_instelling; b[9] = licht_cfg_idx; b[10] = (uint8_t)interieur_modus;
        b[11] = io_donker_vlaggen();
        uint32_t s = leeftijd / 1000UL; if (s > 65535UL) s = 65535UL;
        b[12] = (uint8_t)(s & 0xFF); b[13] = (uint8_t)(s >> 8);
        for (int n = 1; n <= LAMP_MAX && n < 104; n++) if (lamp_aan[n]) b[14 + n / 8] |= (uint8_t)(1 << (n % 8));
        for (int k = 0; k < d->cnt; k++) b[27 + (k >> 1)] |= (uint8_t)((d->out[k] & 0x0F) << ((k & 1) * 4));
        net_deel_naar_mac(mac, NET_MSG_DEEL_BOOTSTAND, b, 27 + (d->cnt + 1) / 2);
        logboek_log("IO-deel: computer %u start op, laatste stand teruggestuurd (%u kanalen, %lu s oud)",
                    (unsigned)c, (unsigned)d->cnt, (unsigned long)(leeftijd / 1000UL));
        break;
    }
    case NET_MSG_DEEL_NR:
        if (net_modus != NET_MASTER && len >= 1 && data[0] != io_eigen_comp) {
            io_eigen_comp = data[0];
            logboek_log("IO-deel: computernummer %u", (unsigned)io_eigen_comp);
            io_deel_wis();
        }
        break;

    case NET_MSG_DEEL_STATE: {
        if (len < 5) break;
        uint8_t c = data[0], cnt = data[1], off = data[2], ch = data[3], mn = data[4];
        if (c >= IO_DEEL_MAX_COMP || c == io_eigen_comp || mn > 30) break;
        if (net_modus == NET_MASTER && c != net_peer_comp(peer_idx)) break;   // slave mag alleen zichzelf melden
        if (len < 5 + mn + 3 * ch || off + ch > MAX_IO_KANALEN) break;
        if (!_comp_maak(c)) break;
        IoDeelComp* d = _comp[c];
        bool indeling = !d->geldig || d->cnt != cnt;
        d->cnt = cnt; d->mods_n = mn; memcpy(d->mods, &data[5], mn);
        const uint8_t* q = &data[5 + mn];
        for (int i = 0; i < ch; i++) d->out[off + i]      = q[i];
        for (int i = 0; i < ch; i++) d->in[off + i]       = q[ch + i];
        for (int i = 0; i < ch; i++) d->richting[off + i] = q[2 * ch + i];
        {   // handmatig-bitmap (ontbreekt bij een oudere afzender: dan niets handmatig)
            bool met = len >= 5 + mn + 3 * ch + (ch + 7) / 8;
            const uint8_t* hb = &q[3 * ch];
            for (int i = 0; i < ch; i++) {
                int k = off + i;
                bool h = met && ((hb[i >> 3] >> (i & 7)) & 1);
                if (h) d->hand[k >> 3] |= (uint8_t)(1 << (k & 7)); else d->hand[k >> 3] &= (uint8_t)~(1 << (k & 7));
            }
        }
        if (indeling) for (int i = 0; i < cnt; i++) if (!d->namen[i][0]) snprintf(d->namen[i], IO_NAAM_LEN, "...");
        d->geldig = true; d->gezien_ms = millis();
        _dz_st_in++;
        if (indeling || _ext_aantal_van(c) != cnt) _herbouw_nodig = true;
        else _ext_waarden_bijwerken(c);
        if (net_modus == NET_MASTER) net_deel_naar_alle(NET_MSG_DEEL_STATE, data, len, peer_idx);   // doorgeven aan de andere slaves
        break;
    }

    case NET_MSG_DEEL_NAMEN: {
        if (len < 3) break;
        uint8_t c = data[0], off = data[1], ch = data[2];
        if (c >= IO_DEEL_MAX_COMP || c == io_eigen_comp) break;
        if (net_modus == NET_MASTER && c != net_peer_comp(peer_idx)) break;
        if (len < 3 + ch * IO_NAAM_LEN || off + ch > MAX_IO_KANALEN) break;
        if (!_comp_maak(c)) break;
        IoDeelComp* d = _comp[c];
        bool gewijzigd = false;
        for (int i = 0; i < ch; i++) {
            char nm[IO_NAAM_LEN]; memcpy(nm, &data[3 + i * IO_NAAM_LEN], IO_NAAM_LEN); nm[IO_NAAM_LEN - 1] = 0;
            if (strncmp(d->namen[off + i], nm, IO_NAAM_LEN)) { memcpy(d->namen[off + i], nm, IO_NAAM_LEN); gewijzigd = true; }
        }
        if (gewijzigd && d->geldig) {
            int L = io_ext_basis;
            for (int j = 0; j < io_ext_cnt; j++) {
                if (_ext_comp[j] != c) continue;
                memcpy(io_namen[L + j], d->namen[_ext_idx[j]], IO_NAAM_LEN);
            }
            scherm_bouwen = true;
        }
        if (net_modus == NET_MASTER) net_deel_naar_alle(NET_MSG_DEEL_NAMEN, data, len, peer_idx);
        break;
    }

    case NET_MSG_DEEL_ZET: {
        if (len < 4) break;
        uint8_t c = data[0], idx = data[1], staat = data[3];
        if (c == io_eigen_comp) { _lokaal_zet(idx, staat); break; }
        if (net_modus == NET_MASTER) {   // doorsturen naar de computer waar het kanaal zit
            int p = net_peer_van_comp(c);
            if (p >= 0) net_deel_naar_peer(p, NET_MSG_DEEL_ZET, data, 4);
        }
        break;
    }

    case NET_MSG_DEEL_PANEEL: {   // slave: lijst van de master tonen
        if (net_modus == NET_MASTER || len < 4) break;
        uint8_t sr = data[0], off = data[1], ch = data[2];
        if (sr > 1 || !_pn_klaar(sr) || off + ch > _pn_max(sr) || len < 4 + ch * IO_NAAM_LEN) break;
        size_t n = (size_t)_pn_max(sr) * IO_NAAM_LEN;
        memcpy(&_pn_master[sr][off * IO_NAAM_LEN], &data[4], (size_t)ch * IO_NAAM_LEN);
        for (int i = 0; i < _pn_max(sr); i++) _pn_master[sr][i * IO_NAAM_LEN + IO_NAAM_LEN - 1] = 0;
        char* a = _pn_arr(sr);
        if (!_pn_actief[sr]) { memcpy(_pn_eigen[sr], a, n); _pn_actief[sr] = true; }
        if (memcmp(a, _pn_master[sr], n) != 0) { memcpy(a, _pn_master[sr], n); scherm_bouwen = true; }
        break;
    }

    case NET_MSG_DEEL_WENS: {   // master: een slave wil een knop erbij/eraf
        if (net_modus != NET_MASTER || len < 3 + 1) break;
        uint8_t sr = data[0], aan = data[1];
        if (sr > 1) break;
        char nm[IO_NAAM_LEN]; memset(nm, 0, sizeof(nm));
        memcpy(nm, &data[3], min((int)IO_NAAM_LEN - 1, len - 3));
        bool gewijzigd = aan ? _pn_toevoegen(_pn_arr(sr), _pn_max(sr), nm) : _pn_verwijderen(_pn_arr(sr), _pn_max(sr), nm);
        if (gewijzigd) {
            _pn_opslaan_echt(sr);
            logboek_log("IO-deel: %s %s %s (wens van computer %u)", sr == PN_VAAR ? "vaarpaneel" : "huispaneel", aan ? "+" : "-", nm, (unsigned)net_peer_comp(peer_idx));
            scherm_bouwen = true;
        }
        _pn_forceer = true;   // ook bij geen wijziging: slave krijgt de echte lijst terug
        break;
    }

    case NET_MSG_DEEL_MELD:
        if (net_modus == NET_MASTER && (len < 1 || data[0] != net_peer_comp(peer_idx))) break;   // alleen zichzelf
        _meld_ontvang(data, len);
        if (net_modus == NET_MASTER) net_deel_naar_alle(NET_MSG_DEEL_MELD, data, len, peer_idx);
        break;

    case NET_MSG_DEEL_CRASH: {   // master: crash van een slave zonder internet → meldingen-server
        if (net_modus != NET_MASTER || len < 4) break;
        char t[200]; int n = len - 3; if (n > (int)sizeof(t) - 1) n = sizeof(t) - 1;
        memcpy(t, data + 3, n); t[n] = 0;
        static char laatst[200] = "";
        if (strcmp(laatst, t) == 0) break;   // herhaling van dezelfde melding
        strlcpy(laatst, t, sizeof(laatst));
        char lbl[40]; io_deel_comp_label(data[0], lbl, sizeof(lbl));
        snprintf(_crash_door, sizeof(_crash_door), "DOORGESTUURD VAN %s | %s", lbl, t);
        logboek_log("crash gemeld door %s: %s", lbl, t);
        _crash_door_ms = 0;
        break;
    }

    case NET_MSG_DEEL_WIFI: {   // slave: onthoud op welk netwerk de master zit
        if (net_modus == NET_MASTER || len < 1) break;
        char buf[70]; int n = len < (int)sizeof(buf) - 1 ? len : (int)sizeof(buf) - 1;   // "<netwerk>\n<hotspot>"
        memcpy(buf, data, n); buf[n] = 0;
        char* ap = strchr(buf, '\n');
        if (ap) *ap++ = 0;
        wifi_master_ssid_zet(buf, ap);
        break;
    }

    case NET_MSG_DEEL_UPDATE: {
        if (len < 5) break;
        uint16_t id = (uint16_t)(data[3] | (data[4] << 8));
        if (id == _upd_laatste_id) break;   // herhaling van dezelfde opdracht
        _upd_laatste_id = id;
        logboek_log("update-opdracht van computer %u (%s)", (unsigned)data[0], data[1] ? "beta" : "stabiel");
        if (net_modus == NET_MASTER) {   // doorgeven aan de rest, zelf als laatste
            memcpy(_upd_buf, data, 5);
            net_deel_naar_alle(NET_MSG_DEEL_UPDATE, _upd_buf, 5, peer_idx);
            _upd_herhaal = 3; _upd_volgende = millis() + 400;
            ota_web_start_kanaal(data[1] ? 1 : 0, 4000);
        } else {
            ota_web_start_kanaal(data[1] ? 1 : 0, 0);
        }
        break;
    }

    case NET_MSG_DEEL_SLOT:   // sloten: de master beslist (slot.cpp)
        slot_deel_ontvang(peer_idx, data, len);
        break;

    case NET_MSG_DEEL_KAMER:  // kamerpanelen (kamerpaneel.cpp)
        kamer_deel_ontvang(peer_idx, data, len);
        break;

    case NET_MSG_DEEL_LAMP: {
        if (len < DEEL_LAMP_LEN_OUD) break;
        uint16_t ver = (uint16_t)(data[18] | (data[19] << 8));
        uint8_t  aut = data[0];
        bool overnemen = (net_modus != NET_MASTER && !_lamp_van_master)   // slave: eerst de stand van de master
                         || _lamp_nieuwer(ver, aut);
        if (overnemen) {
            _lamp_toepassen(data, len);
            if (net_modus == NET_MASTER) {   // doorgeven + kort na elkaar herhalen
                uint8_t lb[DEEL_LAMP_LEN]; _lamp_bouw(lb);
                net_deel_naar_alle(NET_MSG_DEEL_LAMP, lb, DEEL_LAMP_LEN, peer_idx);
                _lamp_herhaal[0] = millis() + 150; _lamp_herhaal[1] = millis() + 600;
            }
        } else if ((int16_t)(ver - _lamp_ver) < 0) {
            uint8_t lb[DEEL_LAMP_LEN]; _lamp_bouw(lb);
            if (net_modus == NET_MASTER) net_deel_naar_peer(peer_idx, NET_MSG_DEEL_LAMP, lb, DEEL_LAMP_LEN);   // slave loopt achter
            else net_deel_naar_master(NET_MSG_DEEL_LAMP, lb, DEEL_LAMP_LEN, false);   // master herstart (versie 0): krijgt de huidige stand
        }
        break;
    }
    }
}

// ─── Netwerkdiagnose (0.2.261129.9): elke minuut een regel, elke 5 minuten de laatste 5 versturen ──
#define DIAG_REGELS 5
#define DIAG_REGEL_LEN 640
static char*    _diag_buf = nullptr;   // [DIAG_REGELS][DIAG_REGEL_LEN] (PSRAM)
static int      _diag_n = 0;
static uint32_t _diag_volgnr = 0;

static void _diag_regel(char* r, size_t n, unsigned long nu) {
    char gt[80]; int g = net_gezondheid(gt, sizeof(gt));
    uint8_t ch = 0; wifi_second_chan_t sec; esp_wifi_get_channel(&ch, &sec);
    String ss = WiFi.status() == WL_CONNECTED ? WiFi.SSID() : String("-");
    int o = snprintf(r, n, "%lus %s c%u g%d \"%s\" | kan %u wifi %d '%.20s' rssi %d hs %d md %d ap-sta %d | ",
        nu / 1000UL, net_modus == NET_MASTER ? "M" : "S", (unsigned)io_eigen_comp, g, gt,
        (unsigned)ch, (int)wifi_verbonden, ss.c_str(), wifi_verbonden ? (int)WiFi.RSSI() : 0, (int)wifi_hotspot_actief(),
        (int)WiFi.getMode(), (WiFi.getMode() & WIFI_MODE_AP) ? (int)WiFi.softAPgetStationNum() : -1);
    o += snprintf(r + o, n - o, "rx %lu vol %lu q%u [hb%lu st%lu nm%lu zet%lu lp%lu pn%lu me%lu ov%lu] tx %lu fout %lu lev %lu/%lu | lus max %lums verw %lums | ",
        (unsigned long)netd.rx, (unsigned long)netd.rx_vol, (unsigned)netd.q_max,
        (unsigned long)netd.rx_type[0], (unsigned long)netd.rx_type[1], (unsigned long)netd.rx_type[2], (unsigned long)netd.rx_type[3],
        (unsigned long)netd.rx_type[4], (unsigned long)netd.rx_type[5], (unsigned long)netd.rx_type[6], (unsigned long)netd.rx_type[7],
        (unsigned long)netd.tx, (unsigned long)netd.tx_fout, (unsigned long)netd.lev_ok, (unsigned long)netd.lev_fout,
        (unsigned long)netd.lus_max_ms, (unsigned long)netd.verwerk_max_ms);
    o += snprintf(r + o, n - o, "zet %lu ok %lu herh %lu opg %lu lat %lu/%lums | ontv %lu eig %lu/%lums | st uit %lu in %lu herbouw %lu ext %d | ",
        (unsigned long)_dz_n, (unsigned long)_dz_ok, (unsigned long)_dz_herh, (unsigned long)_dz_opg,
        (unsigned long)(_dz_ok ? _dz_lat_som / _dz_ok : 0), (unsigned long)_dz_lat_max,
        (unsigned long)_dz_ontv, (unsigned long)(_dz_ontv ? _dz_eig_som / _dz_ontv : 0), (unsigned long)_dz_eig_max,
        (unsigned long)_dz_st_uit, (unsigned long)_dz_st_in, (unsigned long)_dz_herbouw, (int)io_ext_cnt);
    if (net_modus == NET_MASTER) {
        for (int i = 0; i < net_peers_cnt && o < (int)n - 40; i++) {
            if (!net_peers[i].bevestigd) continue;
            o += snprintf(r + o, n - o, "p%u %s %lus; ", (unsigned)net_peers[i].comp_nr, net_peers[i].actief ? "act" : "WEG",
                          (unsigned long)((nu - net_peers[i].laast_gezien) / 1000UL));
        }
    } else {
        uint32_t st = net_master_stil_ms();
        o += snprintf(r + o, n - o, "gepaard %d master_hb %lds; ", (int)net_gepaard, st == 0xFFFFFFFFUL ? -1L : (long)(st / 1000UL));
    }
    for (int c = 0; c < IO_DEEL_MAX_COMP && o < (int)n - 30; c++) {
        if (!_comp[c] || !_comp[c]->geldig) continue;
        o += snprintf(r + o, n - o, "k%d %uch %lus; ", c, (unsigned)_comp[c]->cnt, (unsigned long)((nu - _comp[c]->gezien_ms) / 1000UL));
    }
    o += snprintf(r + o, n - o, "RAM %u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    // tellers per minuut opnieuw
    netd.rx = netd.rx_vol = netd.tx = netd.tx_fout = netd.lev_ok = netd.lev_fout = 0;
    for (int k = 0; k < 8; k++) netd.rx_type[k] = 0;
    netd.q_max = 0; netd.lus_max_ms = 0; netd.verwerk_max_ms = 0;
    _dz_n = _dz_ok = _dz_herh = _dz_opg = _dz_lat_som = _dz_lat_max = 0;
    _dz_ontv = _dz_eig_som = _dz_eig_max = 0; _dz_herbouw = _dz_st_uit = _dz_st_in = 0;
}

static void _diag_loop(unsigned long nu) {
    static unsigned long minuut_ms = 0, stuur_ms = 0;
    static bool wacht_versturen = false;
    if (!_diag_buf) { _diag_buf = (char*)_deel_alloc(DIAG_REGELS * DIAG_REGEL_LEN); if (!_diag_buf) return; }
    if (!minuut_ms) { minuut_ms = nu; stuur_ms = nu; }
    if (nu - minuut_ms >= 60000UL) {
        minuut_ms = nu;
        if (_diag_n >= DIAG_REGELS) {   // oudste eruit
            memmove(_diag_buf, _diag_buf + DIAG_REGEL_LEN, (DIAG_REGELS - 1) * DIAG_REGEL_LEN);
            _diag_n = DIAG_REGELS - 1;
        }
        _diag_regel(_diag_buf + _diag_n * DIAG_REGEL_LEN, DIAG_REGEL_LEN, nu);
        _diag_n++;
    }
    // Elke 5 minuten (pas na 3 min uptime, zodat een crashrapport voorgaat) de verzamelde regels
    if (!wacht_versturen && _diag_n >= DIAG_REGELS && nu - stuur_ms >= 5UL * 60000UL && nu > 180000UL) wacht_versturen = true;
    if (wacht_versturen && !fout_log_tls_bezig() && fout_log_cooldown_rest_s() == 0) {
        static char* tekst = nullptr;   // PSRAM, niet in het krappe interne geheugen
        const size_t TLEN = DIAG_REGELS * (DIAG_REGEL_LEN + 2) + 64;
        if (!tekst) tekst = (char*)_deel_alloc(TLEN);
        if (!tekst) return;
        int o = snprintf(tekst, TLEN, "NETDIAG #%lu | %s | %s\n", (unsigned long)++_diag_volgnr, BKOS_NUI_VERSIE,
                         net_eigen_naam[0] ? net_eigen_naam : "(geen naam)");
        for (int i = 0; i < _diag_n && o < (int)TLEN - 2; i++)
            o += snprintf(tekst + o, TLEN - o, "%s\n", _diag_buf + i * DIAG_REGEL_LEN);
        if (fout_log_stuur(FOUT_ALGEMEEN, tekst, "netwerkdiagnose", "schakellog")) {
            wacht_versturen = false; stuur_ms = nu; _diag_n = 0;
        }
    }
}

// ─── Periodiek ────────────────────────────────────────────────────────────────
void io_deel_loop() {
    unsigned long nu = millis();
    _diag_loop(nu);   // ook (juist) als de koppeling weg is
    bool master = (net_modus == NET_MASTER);
    static uint8_t _modus_vorig = 0xFF;
    if (net_modus != _modus_vorig) {   // rol gewijzigd: nummer en kopieën opnieuw
        _modus_vorig = net_modus;
        io_eigen_comp = master ? 0 : IO_DEEL_ONBEKEND;
        io_deel_wis();
        _pn_herstel();
        _lamp_van_master = false; _lamp_laatst_geldig = false;
    }
    bool slave_ok = !master && net_modus != NET_STANDALONE && net_gepaard && io_eigen_comp != IO_DEEL_ONBEKEND;
    {   // .14: master al 2 min niet gehoord → zijn netwerk of hotspot opzoeken (hoogstens elke 5 min). Staat bewust
        // NIET alleen in de "niet gekoppeld"-tak: een slave die zijn master kent blijft net_gepaard (oranje).
        static unsigned long volg_ms = 0;
        if (net_modus == NET_SLAVE && (net_master_bekend() || wifi_master_ap()[0]) && net_master_stil_ms() > 120000UL &&
            !(WiFi.status() == WL_CONNECTED && WiFi.SSID() == wifi_master_ap()) &&   // .2: ook zonder verbinding
            // 0.2.261227.1: niet meer overslaan als de slave al op het onthouden netwerk van de master zit —
            // de master kan inmiddels op een ander netwerk/kanaal zitten (zie wifi.ino, _wv_naar_master)
            (!volg_ms || nu - volg_ms > 300000UL)) {
            volg_ms = nu;
            if (net_master_stil_ms() == 0xFFFFFFFFUL) logboek_log("IO-deel: master sinds de start niet gehoord, netwerk van de master zoeken");
            else logboek_log("IO-deel: master %lu s niet gehoord, netwerk van de master zoeken", (unsigned long)(net_master_stil_ms() / 1000));
            wifi_naar_master_netwerk();
        }
    }

    if (!master && !slave_ok) {   // geen netwerk: alle kopieën weg
        if (io_ext_cnt > 0 || io_ext_begrensd) io_deel_wis();
        _pn_herstel();
        _lamp_van_master = false;
        for (int c = 0; c < IO_DEEL_MAX_COMP; c++) _meld[c].geldig = false;
        kamer_deel_wis();
        return;
    }

    slot_deel_loop(master, slave_ok);   // sloten: stand van de master naar de slaves
    kamer_deel_loop(master);            // kamerpanelen rondsturen (webapp: kamer kiezen)

    // Eigen kanaaltelling veranderd (herscan, cfg) → indeling opnieuw
    if (io_ext_begrensd && _lokaal_ruw() != io_ext_basis) _herbouw_nodig = true;

    // Verouderde computers opruimen (30 s niets gehoord)
    for (int c = 0; c < IO_DEEL_MAX_COMP; c++) {
        IoDeelComp* d = _comp[c];
        if (d && d->geldig && nu - d->gezien_ms > 30000UL) { d->geldig = false; _herbouw_nodig = true; }
    }
    _zet_wacht_loop();
    if (_herbouw_nodig) _herbouw();
    if (master) _pn_loop_master(nu);
    _meld_loop(nu, master);
    // Netwerk delen (0.2.261130.11): master meldt elke 20 s zijn wifi-netwerk; een slave die de master
    // 2 min niet hoort, kijkt (hoogstens elke 5 min) of hij naar dat netwerk kan overstappen.
    {
        static unsigned long wifi_ms = 0;
        if (master && nu - wifi_ms >= 20000UL) {
            wifi_ms = nu;
            String ss = WiFi.status() == WL_CONNECTED ? WiFi.SSID() : String("");
            ss += '\n'; ss += wifi_hotspot_naam();
            if (ss.length() > 1 && ss.length() <= 66) net_deel_naar_alle(NET_MSG_DEEL_WIFI, (const uint8_t*)ss.c_str(), ss.length(), -1);
        }
        // Slave op de hotspot van de master (geen internet): elke 10 min kijken of zijn netwerk binnen bereik is
        static unsigned long terug_ms = 0;
        if (!master && slave_ok && wifi_master_ap()[0] && WiFi.status() == WL_CONNECTED &&
            WiFi.SSID() == wifi_master_ap() && wifi_master_ssid()[0] && nu - terug_ms > 600000UL) {
            terug_ms = nu;
            wifi_naar_master_netwerk();
        }
    }
    // Crashsamenvatting (.17): slave → master (5x, elke 30 s, betrouwbaar); master → meldingen-server.
    {
        static unsigned long cr_ms = 0; static uint8_t cr_keer = 0;
        if (!master && slave_ok && recovery_crash_kort[0] && cr_keer < 5 && nu > 60000UL && nu - cr_ms > 30000UL) {
            cr_ms = nu; cr_keer++;
            uint8_t b[3 + 197]; b[0] = io_eigen_comp; b[1] = 0; b[2] = 0;
            int n = strnlen(recovery_crash_kort, 197);
            memcpy(b + 3, recovery_crash_kort, n);
            net_deel_naar_master(NET_MSG_DEEL_CRASH, b, 3 + n, true);
            if (cr_keer >= 5) recovery_crash_kort[0] = 0;
        }
        if (master && _crash_door[0] && WiFi.status() == WL_CONNECTED && nu > 120000UL &&
            (!_crash_door_ms || nu - _crash_door_ms > 60000UL)) {
            _crash_door_ms = nu;
            if (fout_log_stuur(FOUT_APP_CRASH, _crash_door, "", "suggestie")) _crash_door[0] = 0;
        }
    }
    if (master && _upd_herhaal && (int32_t)(nu - _upd_volgende) >= 0) {
        _upd_herhaal--; _upd_volgende = nu + 500;
        net_deel_naar_alle(NET_MSG_DEEL_UPDATE, _upd_buf, 5, -1);
    }

    // Eigen toestand: bij wijziging (max 4x/s) of elke 5 s
    static uint8_t _snap_out[MAX_IO_KANALEN], _snap_in[MAX_IO_KANALEN];
    static int _snap_cnt = -1;
    static unsigned long _state_ms = 0, _namen_ms = 0, _lamp_ms = 0;
    int L = io_zichtbaar();
    bool wijz = (_snap_cnt != L);
    for (int i = 0; i < L && !wijz; i++)
        if (_snap_out[i] != io_output[i] || _snap_in[i] != (io_kanaal_input_effectief(i) ? 1 : 0)) wijz = true;
    bool cnt_wijz = (_snap_cnt != L);
    if ((wijz && nu - _state_ms >= 80UL) || nu - _state_ms >= 5000UL) {
        _state_ms = nu; _snap_cnt = L;
        for (int i = 0; i < L; i++) { _snap_out[i] = io_output[i]; _snap_in[i] = io_kanaal_input_effectief(i) ? 1 : 0; }
        _stuur_state(io_eigen_comp, true, master ? -1 : -2, -1);
        _dz_st_uit++;
        if (_eigen_zet_ms) {   // eigenaar: van opdracht ontvangen tot nieuwe stand verstuurd
            uint32_t l = nu - _eigen_zet_ms; _dz_eig_som += l; if (l > _dz_eig_max) _dz_eig_max = l; _eigen_zet_ms = 0;
        }
    }
    // Namen: elke 15 s, meteen bij een andere kanaaltelling, en binnen 1 s na een hernoeming
    static uint32_t _namen_som = 0; static unsigned long _som_ms = 0;
    bool namen_wijz = false;
    if (nu - _som_ms >= 1000UL) {
        _som_ms = nu;
        uint32_t som = 2166136261UL;
        for (int i = 0; i < L; i++) for (int j = 0; j < IO_NAAM_LEN && io_namen[i][j]; j++) som = (som ^ (uint8_t)io_namen[i][j]) * 16777619UL;
        if (som != _namen_som) { _namen_som = som; namen_wijz = true; }
    }
    if (nu - _namen_ms >= 30000UL || cnt_wijz || namen_wijz) {
        _namen_ms = nu;
        _stuur_namen(io_eigen_comp, true, master ? -1 : -2, -1);
    }

    // Lampgroepen/interieur. Een slave neemt eerst de stand van de master over (die stuurt hem
    // elke 3 s); pas daarna gaan eigen wijzigingen naar de master — anders zou een net opgestarte
    // slave met zijn opstartstand de lampen op de hele boot omzetten.
    uint8_t lb[DEEL_LAMP_LEN]; _lamp_bouw(lb);
    bool lamp_wijz = !_lamp_laatst_geldig || !_lamp_inhoud_gelijk(lb, _lamp_laatst);
    if (lamp_wijz && (master || _lamp_van_master)) {
        _lamp_ver++; _lamp_aut = io_eigen_comp;   // eigen wijziging: nieuwe versie
        _lamp_bouw(lb);
        memcpy(_lamp_laatst, lb, DEEL_LAMP_LEN); _lamp_laatst_geldig = true;
        if (master) {
            net_deel_naar_alle(NET_MSG_DEEL_LAMP, lb, DEEL_LAMP_LEN, -1);
            _lamp_herhaal[0] = nu + 150; _lamp_herhaal[1] = nu + 600;
        } else {
            net_deel_naar_master(NET_MSG_DEEL_LAMP, lb, DEEL_LAMP_LEN, true);   // met ack + herhaling
        }
        _lamp_ms = nu;
    } else if (master) {
        bool herhaal = false;
        for (int i = 0; i < 2; i++) if (_lamp_herhaal[i] && (int32_t)(nu - _lamp_herhaal[i]) >= 0) { _lamp_herhaal[i] = 0; herhaal = true; }
        if (herhaal || nu - _lamp_ms >= 3000UL) {
            _lamp_ms = nu;
            net_deel_naar_alle(NET_MSG_DEEL_LAMP, lb, DEEL_LAMP_LEN, -1);
        }
    }
}

// ─── Opslag ───────────────────────────────────────────────────────────────────
static bool _in_ext(int i) { return io_ext_cnt > 0 && i >= io_ext_basis && i < io_ext_basis + io_ext_cnt && _bk_naam; }
const char* io_deel_opslag_naam(int i) { return _in_ext(i) ? &_bk_naam[i * IO_NAAM_LEN] : io_namen[i]; }
uint8_t io_deel_opslag_richting(int i) { return _in_ext(i) ? _bk_richting[i] : io_richting[i]; }

bool io_deel_lamp_volgt_master() { return net_modus != NET_MASTER && _lamp_van_master; }

#else   // Pico: geen ESP-NOW, dus nooit gedeelde IO

bool io_deel_lamp_volgt_master() { return false; }

bool io_is_lokaal(int k) { return k >= 0 && k < io_zichtbaar(); }
bool io_handmatig(int k) { return io_handmatig_lokaal(k); }
int  io_comp_van(int k) { return 0; }
int  io_deel_idx_van(int k) { return io_is_lokaal(k) ? k : -1; }
bool io_deel_comp_bekend(int c) { return c == 0; }
bool io_deel_actief() { return false; }
int  io_weergave_kanaal(int p) { return p; }
void io_deel_label(int k, char* buf, size_t n) { if (n) buf[0] = 0; }
void io_deel_zet(int k, uint8_t staat) {}
void io_deel_loop() {}
void io_deel_ontvang(const uint8_t* mac, int peer_idx, uint8_t type, const uint8_t* data, int len) {}
void io_deel_wis() {}
const char* io_deel_opslag_naam(int i) { return io_namen[i]; }
uint8_t io_deel_opslag_richting(int i) { return io_richting[i]; }
int io_deel_paneel_opslaan(int soort) { return -1; }
void io_deel_comp_label(int c, char* buf, size_t n) { if (n) snprintf(buf, n, "Master"); }
int  io_deel_meld_aantal() { return 0; }
int  io_deel_meld_comp(int i) { return -1; }
bool io_deel_meld_alert(int c, char* tekst, size_t n) { return false; }
int  io_deel_meld_post(int c, char* titel, size_t n) { return 0; }
bool io_deel_ergens_alert() { return false; }
bool io_deel_ergens_post() { return false; }
int  net_gezondheid(char* tekst, size_t n) { if (tekst && n) tekst[0] = 0; return 0; }
uint32_t io_deel_status_som() { return 0; }
void io_deel_update_alle(bool beta) { ota_web_start_kanaal(beta ? 1 : 0, 0); }
bool io_deel_netwerk_met_anderen() { return false; }

#endif
