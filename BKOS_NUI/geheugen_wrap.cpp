// geheugen_wrap.cpp — kleine driver-objecten met een slot (spinlock) in INTERN geheugen houden
// (alleen ESP32-S3-build, zie BKOS_HEAP_WRAP + -Wl,--wrap=heap_caps_calloc in build.yml)
//
// Waarom (0.2.261208.2): de GDMA-driver (gebruikt door het scherm én door de SHA/AES-hardware van TLS en WPA2)
// maakt zijn beheerobjecten met heap_caps_calloc(..., MALLOC_CAP_DEFAULT). Met PSRAM aan kan dat in PSRAM
// belanden; op GLORY stond het slot van de GDMA-groep op 0x3d8c0194, direct achter de framebuffer. Twee crashes
// op 7 dec (taken wifi en online, assert spinlock_release core_id == lock->owner in gdma_connect) faalden precies
// op dat slot. Een slot hoort in intern geheugen (zo doet IDF 5 het ook). Hier: elke heap_caps_calloc met
// uitsluitend MALLOC_CAP_DEFAULT en hooguit 512 bytes eerst intern proberen; lukt dat niet, dan zoals vroeger.
// Andere aanvragen (met INTERNAL, SPIRAM, DMA, ...) gaan ongewijzigd door.
#include <Arduino.h>

#if defined(BKOS_HEAP_WRAP) && defined(ESP32)
#include "esp_heap_caps.h"
#include "esp_attr.h"

extern "C" void* __real_heap_caps_calloc(size_t n, size_t size, uint32_t caps);

extern "C" IRAM_ATTR void* __wrap_heap_caps_calloc(size_t n, size_t size, uint32_t caps) {
    if (caps == MALLOC_CAP_DEFAULT && n != 0 && size != 0 && size <= 512 && n <= 512 / size) {
        void* p = __real_heap_caps_calloc(n, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (p) return p;
    }
    return __real_heap_caps_calloc(n, size, caps);
}
#endif
