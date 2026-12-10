#include <Arduino.h>
#include "StreamString.h"
#include "ESPAsyncHTTPUpdateServer.h"
#include "z2s_web_assets.h"
#include <Ticker.h>

#ifdef ESP32
    #include <Update.h>
    #include <esp_partition.h>

    // Weak hooks fulfilled by GeminiProtocol.cpp on ESP32-S3 Host builds
    extern "C" bool z2s_ncp_ota_begin() __attribute__((weak));
    extern "C" bool z2s_ncp_ota_write(const uint8_t *data, size_t len) __attribute__((weak));
    extern "C" bool z2s_ncp_ota_end() __attribute__((weak));
    extern "C" bool z2s_ncp_ota_abort() __attribute__((weak));
    extern "C" uint8_t z2s_ncp_ota_last_error() __attribute__((weak));
    extern "C" bool z2s_zb_storage_begin() __attribute__((weak));
    extern "C" bool z2s_zb_storage_write(const uint8_t *data, size_t len) __attribute__((weak));
    extern "C" bool z2s_zb_storage_end() __attribute__((weak));
#elif defined(ESP8266)
    #include <flash_hal.h>
    #include <FS.h>
#else
    #error "This library only supports boards with an ESP8266 or ESP32 processor."
#endif

#ifndef ESPASYNCHTTPUPDATESERVER_SerialOutput
    #define ESPASYNCHTTPUPDATESERVER_SerialOutput Serial
#endif

#ifdef ESPASYNCHTTPUPDATESERVER_DEBUG
    #define Log(...) ESPASYNCHTTPUPDATESERVER_SerialOutput.printf(__VA_ARGS__)
#else
    #define Log(...)
#endif

// Update Center page: web/update_center.html, gzip in z2s_web_assets.h

static const char successResponse[] PROGMEM =
    R"(<meta content="15;URL=/" http-equiv="refresh">Update Success! Rebooting...)";

Ticker restartTimer;

ESPAsyncHTTPUpdateServer::ESPAsyncHTTPUpdateServer()
{
    _server = NULL;
    _username = emptyString;
    _password = emptyString;
    _authenticated = false;
    _updateType = UpdateType::FIRMWARE;
    _updateResult = UpdateResult::UPDATE_OK;
}

void ESPAsyncHTTPUpdateServer::setup(AsyncWebServer *server, const String &path, const String &username, const String &password)
{
    _server = server;
    _username = username;
    _password = password;

    _server->on(path.c_str(), HTTP_GET, [&](AsyncWebServerRequest *request) {
        if (_username.length() > 0 && _password.length() > 0) {
            if (!request->authenticate(_username.c_str(), _password.c_str())) {
                return request->requestAuthentication();
            }
        }
        AsyncWebServerResponse *response = request->beginResponse(
          200, "text/html", Z2S_UPDATE_CENTER_HTML_GZ,
          Z2S_UPDATE_CENTER_HTML_GZ_LEN);
        response->addHeader("Content-Encoding", "gzip");
        request->send(response);
    });

    // No CORS headers: only pages served by the gateway itself may upload
    // (other sites are also stopped by the Z2S_ESPUI request guard).
    _server->on(path.c_str(), HTTP_OPTIONS, [&](AsyncWebServerRequest *request) {
        AsyncWebServerResponse *response = request->beginResponse(200, "text/plain", "y");
        request->send(response);

        _authenticated = (_username.length() == 0 || _password.length() == 0 ||
                          request->authenticate(_username.c_str(), _password.c_str()));
    });

    _server->on(
        path.c_str(), HTTP_POST,
        [&](AsyncWebServerRequest *request) {
            if (!_authenticated) {
                return request->requestAuthentication();
            }

            if (_updateResult != UpdateResult::UPDATE_OK) {
                String errMsg = (_updaterError.length() > 0)
                    ? (String(F("Update error: ")) + _updaterError)
                    : String(F("Update aborted by server."));
                AsyncWebServerResponse *response = request->beginResponse(200, "text/html", errMsg);
                response->addHeader("Connection", "close");
                request->send(response);
            } else {
                request->send_P(200, "text/html", successResponse);
                // When onUpdateEnd is registered, it handles clean soft restart on loopTask.
                if (onUpdateEnd == NULL) {
                    Log("Rebooting...\n");
                    restartTimer.once_ms(1000, []() { ESP.restart(); });
                }
            }
        },
        [&](AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final) {
            const AsyncWebParameter *pName = request->getParam("name");
            if (pName && strcmp(pName->value().c_str(), "filesystem") == 0) {
                _updateType = UpdateType::FILE_SYSTEM;
            } else if (pName && strcmp(pName->value().c_str(), "ncp") == 0) {
                _updateType = UpdateType::NCP_FIRMWARE;
            } else if (pName && strcmp(pName->value().c_str(), "zb_storage") == 0) {
                _updateType = UpdateType::ZB_STORAGE;
            } else {
                _updateType = UpdateType::FIRMWARE;
            }

            if (!index) {
                _updaterError.clear();

                _authenticated = (_username.length() == 0 || _password.length() == 0 ||
                                  request->authenticate(_username.c_str(), _password.c_str()));
                if (!_authenticated) {
                    Log("Unauthenticated Update\n");
                    return;
                }

                _updateResult = UpdateResult::UPDATE_OK;
                if (onUpdateBegin) {
                    onUpdateBegin(_updateType, _updateResult);
                    if (_updateResult != UpdateResult::UPDATE_OK) {
                        Log("Update aborted by server: %d\n", _updateResult);
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                        return;
                    }
                }

                Log("Update: %s (type=%d)\n", filename.c_str(), (int)_updateType);

                if (_updateType == UpdateType::NCP_FIRMWARE) {
                    if (!z2s_ncp_ota_begin || !z2s_ncp_ota_begin()) {
                        _updaterError = F("C6 NCP OTA begin failed");
                        _updateResult = UpdateResult::UPDATE_ERROR;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    }
                } else if (_updateType == UpdateType::ZB_STORAGE) {
                    if (!z2s_zb_storage_begin || !z2s_zb_storage_begin()) {
                        _updaterError = F("C6 zb_storage stage begin failed");
                        _updateResult = UpdateResult::UPDATE_ERROR;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    }
                } else if (_updateType == UpdateType::FILE_SYSTEM) {
                    size_t fsSize = UPDATE_SIZE_UNKNOWN;
                    const esp_partition_t *part = esp_partition_find_first(
                        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr);
                    if (part) fsSize = part->size;
                    if (!Update.begin(fsSize, U_SPIFFS)) {
                        _setUpdaterError();
                    }
                } else {
                    uint32_t maxSketchSpace = (ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000;
                    if (!Update.begin(maxSketchSpace, U_FLASH)) {
                        _setUpdaterError();
                    }
                }
            }

            if (_authenticated && len && _updateResult == UpdateResult::UPDATE_OK) {
                if (_updateType == UpdateType::NCP_FIRMWARE) {
                    if (!z2s_ncp_ota_write || !z2s_ncp_ota_write(data, len)) {
                        if (z2s_ncp_ota_abort) z2s_ncp_ota_abort();
                        _updaterError = F("C6 NCP OTA write failed");
                        _updateResult = UpdateResult::UPDATE_ERROR;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    }
                } else if (_updateType == UpdateType::ZB_STORAGE) {
                    if (!z2s_zb_storage_write || !z2s_zb_storage_write(data, len)) {
                        _updaterError = F("C6 zb_storage write failed");
                        _updateResult = UpdateResult::UPDATE_ERROR;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    }
                } else if (Update.write(data, len) != len) {
                    _setUpdaterError();
                }
            }

            if (_authenticated && final && _updateResult == UpdateResult::UPDATE_OK) {
                if (_updateType == UpdateType::NCP_FIRMWARE) {
                    if (z2s_ncp_ota_end && z2s_ncp_ota_end()) {
                        _updateResult = UpdateResult::UPDATE_OK;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    } else {
                        _updaterError =
                          (z2s_ncp_ota_last_error && (z2s_ncp_ota_last_error() == 0xF1))  // GEMINI_OTA_ERR_LINK_PINS
                            ? F("the file is for other C6 link pins - not installed")
                            : F("C6 NCP OTA end failed");
                        _updateResult = UpdateResult::UPDATE_ERROR;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    }
                } else if (_updateType == UpdateType::ZB_STORAGE) {
                    if (z2s_zb_storage_end && z2s_zb_storage_end()) {
                        _updateResult = UpdateResult::UPDATE_OK;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    } else {
                        _updaterError = F("C6 zb_storage restore failed (check 16KB/64KB size)");
                        _updateResult = UpdateResult::UPDATE_ERROR;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    }
                } else if (Update.end(true)) {
                    Log("Update Success.\n");
                    _updateResult = UpdateResult::UPDATE_OK;
                    if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                } else {
                    _setUpdaterError();
                }
            }
        });
}

void ESPAsyncHTTPUpdateServer::_setUpdaterError()
{
#ifdef ESPASYNCHTTPUPDATESERVER_DEBUG
    Update.printError(ESPASYNCHTTPUPDATESERVER_SerialOutput);
#endif
    StreamString str;
    Update.printError(str);
    _updaterError = str.c_str();

    _updateResult = UpdateResult::UPDATE_ERROR;
    if (onUpdateEnd) {
        onUpdateEnd(_updateType, _updateResult);
    }
}