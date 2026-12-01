#include "chip_temp.h"
#include <Arduino.h>
#include <stdio.h>
#if defined(CONFIG_IDF_TARGET_ESP32S3) || defined(CONFIG_IDF_TARGET_ESP32S2)
  #include "driver/temp_sensor.h"
  #define CT_HW 1
#else
  #define CT_HW 0
#endif

static volatile float _nu = NAN, _min = NAN, _max = NAN;

void chip_temp_meten() {
#if CT_HW
    static unsigned long ms = 0;
    static bool gestart = false, mislukt = false;
    if (mislukt) return;
    unsigned long nu = millis();
    if (ms && nu - ms < 5000UL) return;
    ms = nu ? nu : 1;
    if (!gestart) {
        temp_sensor_config_t c = TSENS_CONFIG_DEFAULT();   // bereik -10..80 °C (nauwkeurigst)
        if (temp_sensor_set_config(c) != ESP_OK || temp_sensor_start() != ESP_OK) { mislukt = true; return; }
        gestart = true;
        return;   // eerste meting pas bij de volgende ronde (sensor even laten inlopen)
    }
    float t = NAN;
    if (temp_sensor_read_celsius(&t) != ESP_OK || isnan(t) || t < -40 || t > 150) return;
    _nu = t;
    if (isnan(_min) || t < _min) _min = t;
    if (isnan(_max) || t > _max) _max = t;
#endif
}

float chip_temp_nu()  { return _nu; }
float chip_temp_min() { return _min; }
float chip_temp_max() { return _max; }

void chip_temp_tekst(char* buf, unsigned n, const char* graad) {
    if (!n) return;
    float t = _nu;
    if (isnan(t)) { snprintf(buf, n, CT_HW ? "meten..." : "niet beschikbaar"); return; }
    snprintf(buf, n, "%.1f%sC  (min %.0f / max %.0f)", t, graad, (float)_min, (float)_max);
}
