#pragma once
#define ESP_ERR_NOT_FOUND 0x105
#include <esp_system.h>
inline esp_err_t esp_task_wdt_status(void*) { return ESP_OK; }
inline long g_wdt_resets = 0;
inline esp_err_t esp_task_wdt_reset() { ++g_wdt_resets; return ESP_OK; }
