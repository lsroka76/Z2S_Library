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

// seconds without data before an upload connection is given up
#ifndef Z2S_UPLOAD_RX_TIMEOUT_S
#define Z2S_UPLOAD_RX_TIMEOUT_S 30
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

            // the body of another upload is being written: this one was
            // ignored (both would share one Update session)
            if (_uploadRequest != nullptr && _uploadRequest != request) {
                AsyncWebServerResponse *response = request->beginResponse(
                    409, "text/html",
                    F("Update error: another update upload is running"));
                response->addHeader("Connection", "close");
                request->send(response);
                return;
            }

            if (_uploadRequest == nullptr && _updateResult == UpdateResult::UPDATE_OK) {
                // no file part reached the upload handler
                AsyncWebServerResponse *response = request->beginResponse(
                    400, "text/html", F("Update error: no file received"));
                response->addHeader("Connection", "close");
                request->send(response);
                return;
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

            if (!index) {
                if (_uploadRequest != nullptr && _uploadRequest != request) {
                    log_w("HTTP update: second upload ignored while one is running");
                    return;
                }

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

                _updaterError.clear();

                _authenticated = (_username.length() == 0 || _password.length() == 0 ||
                                  request->authenticate(_username.c_str(), _password.c_str()));
                if (!_authenticated) {
                    Log("Unauthenticated Update\n");
                    return;
                }

                // ESPAsyncWebServer drops a connection that receives nothing
                // for 3 s until the response is sent. Flash erases (64 KB
                // blocks) and Wi-Fi retransmits stall a big upload longer
                // than that, which cut the upload half way.
                request->client()->setRxTimeout(Z2S_UPLOAD_RX_TIMEOUT_S);

                _uploadRequest = request;
                _uploadActive = true;
                _uploadStartMs = millis();
                _uploadBytes = 0;
                _uploadChunks = 0;
                _uploadMaxWriteMs = 0;
                _uploadWriteMs = 0;
                _uploadMinHeap = ESP.getFreeHeap();

                request->onDisconnect([this, request]() {
                    if (_uploadRequest != request) return;
                    if (_uploadActive) {
                        log_e("HTTP update: connection closed after %u bytes - "
                              "update aborted", (unsigned)_uploadBytes);
                        _abortUpload("connection closed before the end of the file");
                    }
                    _uploadRequest = nullptr;
                });

                _updateResult = UpdateResult::UPDATE_OK;
                if (onUpdateBegin) {
                    onUpdateBegin(_updateType, _updateResult);
                    if (_updateResult != UpdateResult::UPDATE_OK) {
                        Log("Update aborted by server: %d\n", _updateResult);
                        _uploadActive = false;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                        return;
                    }
                }

                log_i("HTTP update: %s (type %d), free heap %u, max block %u",
                      filename.c_str(), (int)_updateType,
                      (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());

                if (_updateType == UpdateType::NCP_FIRMWARE) {
                    if (!z2s_ncp_ota_begin || !z2s_ncp_ota_begin()) {
                        _updaterError = F("C6 NCP OTA begin failed");
                        _updateResult = UpdateResult::UPDATE_ERROR;
                        _uploadActive = false;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    }
                } else if (_updateType == UpdateType::ZB_STORAGE) {
                    if (!z2s_zb_storage_begin || !z2s_zb_storage_begin()) {
                        _updaterError = F("C6 zb_storage stage begin failed");
                        _updateResult = UpdateResult::UPDATE_ERROR;
                        _uploadActive = false;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    }
                } else {
                    // a session left by an upload that never finished
                    // (onUpdateBegin already refused if a GitHub update runs)
                    if (Update.isRunning()) {
                        log_w("HTTP update: stale update session (%u of %u bytes) "
                              "- aborting it", (unsigned)Update.progress(),
                              (unsigned)Update.size());
                        Update.abort();
                    }
                    bool began;
                    if (_updateType == UpdateType::FILE_SYSTEM) {
                        size_t fsSize = UPDATE_SIZE_UNKNOWN;
                        const esp_partition_t *part = esp_partition_find_first(
                            ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr);
                        if (part) fsSize = part->size;
                        began = Update.begin(fsSize, U_SPIFFS);
                    } else {
                        uint32_t maxSketchSpace = (ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000;
                        began = Update.begin(maxSketchSpace, U_FLASH);
                    }
                    if (!began) {
                        _setUpdaterError();
                    }
                }
            }

            if (request != _uploadRequest) return;

            if (_authenticated && len && _updateResult == UpdateResult::UPDATE_OK) {
                const uint32_t t0 = millis();
                if (_updateType == UpdateType::NCP_FIRMWARE) {
                    if (!z2s_ncp_ota_write || !z2s_ncp_ota_write(data, len)) {
                        if (z2s_ncp_ota_abort) z2s_ncp_ota_abort();
                        _updaterError = F("C6 NCP OTA write failed");
                        _updateResult = UpdateResult::UPDATE_ERROR;
                        _uploadActive = false;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    }
                } else if (_updateType == UpdateType::ZB_STORAGE) {
                    if (!z2s_zb_storage_write || !z2s_zb_storage_write(data, len)) {
                        _updaterError = F("C6 zb_storage write failed");
                        _updateResult = UpdateResult::UPDATE_ERROR;
                        _uploadActive = false;
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    }
                } else if (Update.write(data, len) != len) {
                    _setUpdaterError();
                }
                const uint32_t dt = millis() - t0;
                _uploadWriteMs += dt;
                if (dt > _uploadMaxWriteMs) _uploadMaxWriteMs = dt;
                _uploadBytes += len;
                _uploadChunks++;
                const uint32_t heap = ESP.getFreeHeap();
                if (heap < _uploadMinHeap) _uploadMinHeap = heap;
            }

            if (_authenticated && final && _updateResult == UpdateResult::UPDATE_OK) {
                if (_updateType == UpdateType::NCP_FIRMWARE) {
                    if (z2s_ncp_ota_end && z2s_ncp_ota_end()) {
                        _updateResult = UpdateResult::UPDATE_OK;
                        _finishStats(true);
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    } else {
                        _updaterError =
                          (z2s_ncp_ota_last_error && (z2s_ncp_ota_last_error() == 0xF1))  // GEMINI_OTA_ERR_LINK_PINS
                            ? F("the file is for other C6 link pins - not installed")
                            : F("C6 NCP OTA end failed");
                        _updateResult = UpdateResult::UPDATE_ERROR;
                        _finishStats(false);
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    }
                } else if (_updateType == UpdateType::ZB_STORAGE) {
                    if (z2s_zb_storage_end && z2s_zb_storage_end()) {
                        _updateResult = UpdateResult::UPDATE_OK;
                        _finishStats(true);
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    } else {
                        _updaterError = F("C6 zb_storage restore failed (check 16KB/64KB size)");
                        _updateResult = UpdateResult::UPDATE_ERROR;
                        _finishStats(false);
                        if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                    }
                } else if (Update.end(true)) {
                    Log("Update Success.\n");
                    _updateResult = UpdateResult::UPDATE_OK;
                    _finishStats(true);
                    if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
                } else {
                    _setUpdaterError();
                }
            }
        });
}

void ESPAsyncHTTPUpdateServer::_finishStats(bool ok)
{
    _uploadActive = false;
    const uint32_t ms = millis() - _uploadStartMs;
    log_i("HTTP update %s: %u bytes in %u ms (%u KB/s), %u chunks, "
          "flash writes %u ms (longest %u ms), min free heap %u",
          ok ? "done" : "failed", (unsigned)_uploadBytes, (unsigned)ms,
          (unsigned)(ms ? (_uploadBytes / ms) : 0), (unsigned)_uploadChunks,
          (unsigned)_uploadWriteMs, (unsigned)_uploadMaxWriteMs,
          (unsigned)_uploadMinHeap);
}

// The upload stopped before its last chunk: give the Update session back.
void ESPAsyncHTTPUpdateServer::_abortUpload(const char *reason)
{
    _finishStats(false);
    if (_updateResult != UpdateResult::UPDATE_OK) return;  // already reported

    if (_updateType == UpdateType::NCP_FIRMWARE) {
        if (z2s_ncp_ota_abort) z2s_ncp_ota_abort();
    } else if (_updateType == UpdateType::FIRMWARE ||
               _updateType == UpdateType::FILE_SYSTEM) {
        if (Update.isRunning()) Update.abort();
    }
    _updaterError = reason;
    _updateResult = UpdateResult::UPDATE_ERROR;
    if (onUpdateEnd) onUpdateEnd(_updateType, _updateResult);
}

void ESPAsyncHTTPUpdateServer::_setUpdaterError()
{
#ifdef ESPASYNCHTTPUPDATESERVER_DEBUG
    Update.printError(ESPASYNCHTTPUPDATESERVER_SerialOutput);
#endif
    if (Update.getError() != UPDATE_ERROR_OK) {
        StreamString str;
        Update.printError(str);
        _updaterError = str.c_str();
        _updaterError.trim();
    } else {
        // Update gave no reason (begin/write/end refused while no session
        // or another session ran) - say where it stopped instead of "No Error"
        char buf[96];
        snprintf(buf, sizeof(buf),
                 "flash update refused at %u of %u bytes (update session %s)",
                 (unsigned)_uploadBytes, (unsigned)Update.size(),
                 Update.isRunning() ? "busy" : "not open");
        _updaterError = buf;
    }
    log_e("HTTP update failed: %s", _updaterError.c_str());

    // give a half-written session back, so the next try can begin
    if (Update.isRunning()) Update.abort();

    _updateResult = UpdateResult::UPDATE_ERROR;
    _finishStats(false);
    if (onUpdateEnd) {
        onUpdateEnd(_updateType, _updateResult);
    }
}
