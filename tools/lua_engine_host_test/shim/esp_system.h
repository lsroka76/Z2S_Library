#pragma once
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_ERR_INVALID_STATE 0x103
inline esp_err_t esp_register_shutdown_handler(void (*)()) { return ESP_OK; }
enum esp_reset_reason_t { ESP_RST_POWERON, ESP_RST_PANIC, ESP_RST_INT_WDT, ESP_RST_TASK_WDT, ESP_RST_WDT, ESP_RST_BROWNOUT };
inline esp_reset_reason_t esp_reset_reason() { return ESP_RST_POWERON; }
