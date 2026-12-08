// dns_veilig.cpp — DNS-opvragen veilig maken (alleen ESP32-S3-build, zie BKOS_DNS_WRAP in build.yml)
//
// Waarom (0.2.261208.1): core 2.0.17 roept in WiFiGenericClass::hostByName() de lwIP-functie
// dns_gethostbyname() rechtstreeks aan vanuit de aanroepende taak (online, post, OTA, weer, ...).
// lwIP is in deze build niet beveiligd met een slot (geen LWIP_TCPIP_CORE_LOCKING); de DNS-tabel
// wordt tegelijk door de lwIP-taak (tiT) elke seconde bijgewerkt (dns_tmr). Crash 7 dec 20:08 (GLORY):
// taak 'post' zat in dns_enqueue -> dns_alloc_pcb terwijl tiT dezelfde, half ingevulde regel al
// verstuurde: udp_sendto(pcb=0x1) -> LoadProhibited in tiT.
//
// Oplossing: de linker stuurt elke aanroep van dns_gethostbyname (-Wl,--wrap) naar
// __wrap_dns_gethostbyname hieronder. Die voert de echte functie uit IN de lwIP-taak zelf
// (tcpip_api_call, wacht tot hij klaar is), net zoals lwIP's eigen netconn_gethostbyname doet.
//
// Tweede gat in dezelfde code: hostByName wacht hoogstens 15 s op het antwoord en geeft daarna op;
// het adres waar het antwoord in moet (aResult) staat op de stack van de aanroeper. Kwam het antwoord
// later alsnog, dan schreef lwIP in een stack die al voor iets anders werd gebruikt. De terugroep gaat
// daarom via een eigen tussenstap die een te laat antwoord (na 14 s) weggooit.
#include <Arduino.h>
#include "dns_veilig.h"

#if defined(BKOS_DNS_WRAP) && defined(ESP32)
#include <string.h>
#include "lwip/dns.h"
#include "lwip/priv/tcpip_priv.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

extern "C" err_t __real_dns_gethostbyname(const char* hostname, ip_addr_t* addr,
                                          dns_found_callback found, void* callback_arg);

#define DNS_VEILIG_PLEKKEN 8
#define DNS_VEILIG_MAX_MS  14000UL   // hostByName geeft na 15 s op; daarna nooit meer terugschrijven

struct DnsVeiligPlek {
    dns_found_callback cb;
    void* arg;
    uint32_t start_ms;
    bool bezet;
};
static DnsVeiligPlek _plek[DNS_VEILIG_PLEKKEN];   // alleen gebruikt in de lwIP-taak (tiT): geen slot nodig
static uint8_t _plek_volgende = 0;
static volatile uint32_t _dns_te_laat = 0;        // weggegooide late antwoorden (voor diagnose)
static volatile uint32_t _dns_vragen = 0;

// Draait in tiT (lwIP roept de terugroep altijd vanuit zijn eigen taak aan).
static void _dns_tussenstap(const char* naam, const ip_addr_t* ip, void* arg) {
    DnsVeiligPlek* p = (DnsVeiligPlek*)arg;
    if (!p || !p->bezet) return;
    dns_found_callback cb = p->cb;
    void* cb_arg = p->arg;
    bool op_tijd = (millis() - p->start_ms) < DNS_VEILIG_MAX_MS;
    p->bezet = false;
    if (op_tijd && cb) cb(naam, ip, cb_arg);
    else _dns_te_laat = _dns_te_laat + 1;
}

struct DnsVeiligVraag {
    struct tcpip_api_call_data call;   // moet vooraan staan (lwIP geeft deze pointer terug)
    const char* naam;
    ip_addr_t* addr;
    dns_found_callback cb;
    void* arg;
    err_t err;
};

// Draait in tiT.
static err_t _dns_in_tit(struct tcpip_api_call_data* c) {
    DnsVeiligVraag* v = (DnsVeiligVraag*)c;
    // Vrije plek zoeken voor de tussenstap; een plek die al >20 s bezet is (antwoord nooit gekomen) mag weer.
    DnsVeiligPlek* p = nullptr;
    for (int i = 0; i < DNS_VEILIG_PLEKKEN && !p; i++) {
        DnsVeiligPlek* k = &_plek[(_plek_volgende + i) % DNS_VEILIG_PLEKKEN];
        if (!k->bezet || millis() - k->start_ms > 20000UL) p = k;
    }
    _plek_volgende = (uint8_t)((_plek_volgende + 1) % DNS_VEILIG_PLEKKEN);
    if (!p) {   // (kan praktisch niet: hostByName vraagt er één tegelijk) — dan zonder tussenstap
        v->err = __real_dns_gethostbyname(v->naam, v->addr, v->cb, v->arg);
        return v->err;
    }
    p->cb = v->cb; p->arg = v->arg; p->start_ms = millis(); p->bezet = true;
    v->err = __real_dns_gethostbyname(v->naam, v->addr, v->cb ? _dns_tussenstap : nullptr, p);
    if (v->err != ERR_INPROGRESS) p->bezet = false;   // direct klaar of fout: er komt geen terugroep
    return v->err;
}

extern "C" err_t __wrap_dns_gethostbyname(const char* hostname, ip_addr_t* addr,
                                          dns_found_callback found, void* callback_arg) {
    _dns_vragen = _dns_vragen + 1;
    // Al in de lwIP-taak (komt niet voor, maar dan zou tcpip_api_call op zichzelf wachten): direct.
    const char* t = pcTaskGetName(nullptr);
    if (t && strcmp(t, "tiT") == 0) return __real_dns_gethostbyname(hostname, addr, found, callback_arg);
    DnsVeiligVraag v;
    memset(&v, 0, sizeof(v));
    v.naam = hostname; v.addr = addr; v.cb = found; v.arg = callback_arg; v.err = ERR_VAL;
    err_t e = tcpip_api_call(_dns_in_tit, &v.call);
    if (e != ERR_OK && e != ERR_INPROGRESS && v.err == ERR_VAL) return e;   // bericht kwam niet aan
    return v.err;
}

uint32_t dns_veilig_te_laat() { return _dns_te_laat; }
uint32_t dns_veilig_vragen()  { return _dns_vragen; }

#else
uint32_t dns_veilig_te_laat() { return 0; }
uint32_t dns_veilig_vragen()  { return 0; }
#endif
