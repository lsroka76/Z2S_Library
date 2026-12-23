#pragma once
#include <cstdint>
extern uint8_t g_mac[6];
inline int esp_efuse_mac_get_default(uint8_t *m) { for (int k = 0; k < 6; k++) m[k] = g_mac[k]; return 0; }
