#pragma once
// scherm_rgb.h — het 7-inch RGB-paneel (ESP32-S3, core 2.x / GFX 1.3.7) met een gerepareerde
// cache-wegschrijving bij een 180 graden gedraaid scherm.
//
// Fout in GFX 1.3.7 (Arduino_RGB_Display::draw16bitRGBBitmap, rotatie 2): na het tekenen schrijft hij
// de cache weg vanaf rij (479 - y) met lengte 480 * h * 2 bytes — dus NA de rijen die hij net tekende,
// en bij y = 0 tot ver voorbij het einde van de framebuffer. Bij een volledige flush van de canvas
// (800x480) gaat dat om ±450 KB PSRAM die niet bij het scherm hoort. Precies achter de framebuffer
// liggen de beheergegevens van de GDMA-kanalen (ook gebruikt door de SHA/AES-hardware van TLS en
// WPA2). Twee crashes op 7 dec (taken wifi en online) faalden op het slot in die gegevens
// (assert spinlock_release core_id == lock->owner, slot op 0x3d8c0194 = 84 B na de framebuffer),
// telkens terwijl het scherm een HAVEN-foto tekende. Waarschijnlijke oorzaak; zie CLAUDE.md taak 424.
//
// Hier: bij rotatie 2 zelf tekenen (zelfde GFX-functie) en daarna alleen de werkelijk geraakte rijen
// wegschrijven. Andere rotaties en het uitzetten van auto_flush gaan ongewijzigd naar GFX.
#include <Arduino.h>
#include "platform.h"
#include <Arduino_GFX_Library.h>

#if PLATFORM_ESP32 && !PLATFORM_WROOM && !PLATFORM_CYD && ESP_ARDUINO_VERSION_MAJOR < 3
// Cache_WriteBack_Addr: gedeclareerd in GFX (databus/Arduino_ESP32RGBPanel.h)

class BkosRGBDisplay : public Arduino_RGB_Display {
public:
    BkosRGBDisplay(int16_t w, int16_t h, Arduino_ESP32RGBPanel* paneel, uint8_t r, bool auto_flush)
        : Arduino_RGB_Display(w, h, paneel, r, auto_flush) {}

    void draw16bitRGBBitmap(int16_t x, int16_t y, uint16_t* bitmap, int16_t w, int16_t h) override {
        if (_rotation != 2) { Arduino_RGB_Display::draw16bitRGBBitmap(x, y, bitmap, w, h); return; }
        if (!gfx_draw_bitmap_to_framebuffer_rotate_2(bitmap, w, h, _framebuffer, x, y, _width, _height)) return;
        if (!_auto_flush) return;
        // Geraakte logische rijen [y0, y1] (zelfde begrenzing als de tekenfunctie) -> fysieke rijen
        // [MAX_Y - y1, MAX_Y - y0]. Hele rijen wegschrijven: eenvoudig en blijft binnen de framebuffer.
        int32_t y0 = y, y1 = (int32_t)y + h - 1;
        if (y0 < 0) y0 = 0;
        if (y1 > (int32_t)MAX_Y) y1 = MAX_Y;
        if (y1 < y0) return;
        int32_t rij0 = (int32_t)MAX_Y - y1;
        uint32_t rijen = (uint32_t)(y1 - y0 + 1);
        Cache_WriteBack_Addr((uint32_t)(_framebuffer + rij0 * (int32_t)WIDTH), rijen * (uint32_t)WIDTH * 2u);
    }
};
#elif PLATFORM_ESP32 && !PLATFORM_WROOM && !PLATFORM_CYD
typedef Arduino_RGB_Display BkosRGBDisplay;
#endif
