#pragma once
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_ERR_INVALID_STATE 0x103
inline esp_err_t esp_register_shutdown_handler(void (*)()) { return ESP_OK; }
