#pragma once
enum PinBewStatus { PINSTAT_OK = 0, PINSTAT_WACHT = 1, PINSTAT_ZWART = 2 };
PinBewStatus pin_bewaking_status(const uint8_t id[6], uint32_t* s = nullptr);
void pin_bewaking_registreer(const uint8_t id[6], bool goed);
int pin_niveau_bewaakt(const uint8_t id[6], const char* pin, PinBewStatus* st = nullptr, uint32_t* s = nullptr);
void pin_bewaking_id_ble(uint8_t id[6]);
