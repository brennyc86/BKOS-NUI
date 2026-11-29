// io_deel.ino — gedeelde IO tussen master en slaves. Zie io_deel.h voor het ontwerp.
#include "io_deel.h"
#include "io.h"
#include "bkos_net.h"
#include "lamp.h"
#include "paneel.h"
#include "huispaneel.h"
#include "logboek.h"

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
    char     namen[MAX_IO_KANALEN][IO_NAAM_LEN];
};
static IoDeelComp* _comp[IO_DEEL_MAX_COMP] = {nullptr};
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

int io_comp_van(int k) {
    if (io_is_lokaal(k)) return io_eigen_comp;
    int j = k - io_ext_basis;
    if (j >= 0 && j < io_ext_cnt) return _ext_comp[j];
    return -1;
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
}

// Openstaande schakelopdrachten: herhalen tot de eigenaar de nieuwe stand meldt (0.2.261129.4).
// Altijd een ABSOLUTE stand (geen toggle) zodat een herhaling nooit terugschakelt.
#define ZET_WACHT_N   8
#define ZET_HERHAAL_MS 250UL
#define ZET_MAX_POG   8        // ~2 s
struct ZetWacht { bool actief; uint8_t c, idx, staat, pog; uint32_t volgende; };
static ZetWacht _zw[ZET_WACHT_N];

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
    _zw[vrij] = { true, c, idx, staat, 0, (uint32_t)(millis() + ZET_HERHAAL_MS) };
    _zet_versturen(c, idx, staat);
}

static void _zet_wacht_loop() {
    uint32_t nu = millis();
    for (int i = 0; i < ZET_WACHT_N; i++) {
        ZetWacht& w = _zw[i];
        if (!w.actief) continue;
        IoDeelComp* d = _comp[w.c];
        if (d && d->geldig && w.idx < d->cnt && _is_aan(d->out[w.idx]) == _is_aan(w.staat)) { w.actief = false; continue; }
        if ((int32_t)(nu - w.volgende) < 0) continue;
        if (++w.pog > ZET_MAX_POG) { w.actief = false; _herbouw_nodig = true; continue; }   // opgegeven: echte stand tonen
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

// Lampgroepen + interieurstand: samen één klein pakket
#define DEEL_LAMP_LEN 18
static void _lamp_bouw(uint8_t* b) {   // [comp, interieur, req, bitmap 13 B, kleurkeuze+1, vaarmodus]
    memset(b, 0, DEEL_LAMP_LEN);
    b[0] = io_eigen_comp;
    b[1] = (uint8_t)interieur_modus;
    b[16] = (uint8_t)(interieur_overrule_kleur() + 1);   // 0 = geen, 1 = wit, 2 = rood (HAVEN/huispaneel)
    b[17] = interieur_overrule_vaarmodus();
    for (int n = 1; n <= LAMP_MAX && n < 104; n++) if (lamp_aan[n]) b[3 + n / 8] |= (uint8_t)(1 << (n % 8));
}
static bool          _lamp_van_master = false;   // slave: lampstand van de master al overgenomen
static uint8_t       _lamp_laatst[DEEL_LAMP_LEN];
static bool          _lamp_laatst_geldig = false;
static unsigned long _lamp_rust_tot = 0;

static void _lamp_toepassen(const uint8_t* b) {
    bool gewijzigd = false;
    for (int n = 1; n <= LAMP_MAX && n < 104; n++) {
        bool aan = (b[3 + n / 8] >> (n % 8)) & 1;
        if (lamp_aan[n] != aan) { lamp_aan[n] = aan; gewijzigd = true; }
    }
    if ((uint8_t)interieur_modus != b[1]) { interieur_modus = (decltype(interieur_modus))b[1]; gewijzigd = true; }
    int kleur = (int)b[16] - 1;
    if (kleur != interieur_overrule_kleur() || (kleur >= 0 && b[17] != interieur_overrule_vaarmodus())) {
        interieur_overrule_zet(kleur, b[17]);
        gewijzigd = true;
    }
    _lamp_bouw(_lamp_laatst); _lamp_laatst_geldig = true;   // geen echo terugsturen
    _lamp_van_master = true;
    if (gewijzigd) { io_verlichting_update(); scherm_bouwen = true; }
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

// ─── Ontvangen ────────────────────────────────────────────────────────────────
void io_deel_ontvang(const uint8_t* mac, int peer_idx, uint8_t type, const uint8_t* data, int len) {
    // Afzendercontrole: master accepteert alleen bevestigde slaves, slave alleen de eigen master
    bool van_master = net_master_bekend() && memcmp(mac, net_master_mac, 6) == 0;
    if (net_modus == NET_MASTER) { if (peer_idx < 0 || !net_peers[peer_idx].bevestigd) return; }
    else if (!van_master) return;

    switch (type) {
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
        if (indeling) for (int i = 0; i < cnt; i++) if (!d->namen[i][0]) snprintf(d->namen[i], IO_NAAM_LEN, "...");
        d->geldig = true; d->gezien_ms = millis();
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

    case NET_MSG_DEEL_LAMP:
        if (len < DEEL_LAMP_LEN) break;
        if (net_modus != NET_MASTER && millis() < _lamp_rust_tot) break;   // eigen wijziging nog onderweg
        _lamp_toepassen(data);
        if (net_modus == NET_MASTER) net_deel_naar_alle(NET_MSG_DEEL_LAMP, data, len, peer_idx);
        break;
    }
}

// ─── Periodiek ────────────────────────────────────────────────────────────────
void io_deel_loop() {
    unsigned long nu = millis();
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

    if (!master && !slave_ok) {   // geen netwerk: alle kopieën weg
        if (io_ext_cnt > 0 || io_ext_begrensd) io_deel_wis();
        _pn_herstel();
        _lamp_van_master = false;
        return;
    }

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

    // Lampgroepen/interieur
    // Slave neemt eerst de stand van de master over (die stuurt hem elke 10 s); pas daarna
    // gaan eigen wijzigingen naar de master — anders zou een net opgestarte slave met zijn
    // opstartstand de lampen op de hele boot omzetten.
    uint8_t lb[DEEL_LAMP_LEN]; _lamp_bouw(lb);
    bool lamp_wijz = !_lamp_laatst_geldig || memcmp(lb, _lamp_laatst, DEEL_LAMP_LEN) != 0;
    if (lamp_wijz && (master || _lamp_van_master)) {
        memcpy(_lamp_laatst, lb, DEEL_LAMP_LEN); _lamp_laatst_geldig = true;
        if (!master) _lamp_rust_tot = nu + 2000UL;
        if (master) net_deel_naar_alle(NET_MSG_DEEL_LAMP, lb, DEEL_LAMP_LEN, -1);
        else        net_deel_naar_master(NET_MSG_DEEL_LAMP, lb, DEEL_LAMP_LEN, true);
        _lamp_ms = nu;
    } else if (master && nu - _lamp_ms >= 10000UL) {
        _lamp_ms = nu;
        net_deel_naar_alle(NET_MSG_DEEL_LAMP, lb, DEEL_LAMP_LEN, -1);
    }
}

// ─── Opslag ───────────────────────────────────────────────────────────────────
static bool _in_ext(int i) { return io_ext_cnt > 0 && i >= io_ext_basis && i < io_ext_basis + io_ext_cnt && _bk_naam; }
const char* io_deel_opslag_naam(int i) { return _in_ext(i) ? &_bk_naam[i * IO_NAAM_LEN] : io_namen[i]; }
uint8_t io_deel_opslag_richting(int i) { return _in_ext(i) ? _bk_richting[i] : io_richting[i]; }

#else   // Pico: geen ESP-NOW, dus nooit gedeelde IO

bool io_is_lokaal(int k) { return k >= 0 && k < io_zichtbaar(); }
int  io_comp_van(int k) { return 0; }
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

#endif
