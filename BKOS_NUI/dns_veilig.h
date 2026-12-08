#pragma once
// dns_veilig.cpp: DNS-opvragen lopen via de lwIP-taak (alleen S3-build met BKOS_DNS_WRAP)
#include <stdint.h>
uint32_t dns_veilig_vragen();    // aantal opvragingen dat via de lwIP-taak liep
uint32_t dns_veilig_te_laat();   // antwoorden die na 14 s kwamen en zijn weggegooid
