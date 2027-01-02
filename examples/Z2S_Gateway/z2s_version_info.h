#ifndef Z2S_VERSION_INFO_H_
#define Z2S_VERSION_INFO_H_

/*****************************************************************************/

#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <HTTPUpdate.h>
#include <ArduinoJson.h>
#include <esp_ota_ops.h>
#include <supla/device/sw_update.h>

/*****************************************************************************/

#define Z2S_VERSION "Z2S-1.9.100-02/01/27"

/*****************************************************************************/

// Online (GitHub) firmware update - gateway and, on S3 hosts, the C6 NCP.
//
// All network work runs in one background worker task (one job at a time,
// one GitHub TLS session at a time). The request functions only queue work
// and return at once; the Update Center page polls Z2S_otaStatusJson().

enum class Z2SOtaTarget : uint8_t {
  NONE    = 0,
  GATEWAY = 1,
  NCP     = 2,  // S3 host only
  ALL     = 3   // S3 host: NCP first (if newer), then gateway
};

/*****************************************************************************/

bool isVersionNewer(const char* current, const char* latest);

/*****************************************************************************/

bool isHardwareCapableOfOta();

// SuplaDevice SW update factory (GitHub releases), see setSwUpdateFactory()
Supla::Device::SwUpdate *Z2S_createSwUpdate(
  SuplaDeviceClass *sdc, const char *newUrl, Supla::SwUpdateMode mode);

/*****************************************************************************/

// true when the C6 NCP can be updated from this build (S3 host)
bool Z2S_otaNcpSupported();

/*****************************************************************************/

// Must be called from loop() context (Arduino loopTask).
// check: starts a background version check (gateway + NCP)
// install: starts an update of the given target; returns false and fills
//          err when it can't start (no check yet, nothing newer, busy...)
bool Z2S_otaStartCheck();
bool Z2S_otaStartInstall(Z2SOtaTarget target, char *err, size_t err_size);

// S3 host: clears a stale C6 OTA session and restarts the C6 (the gateway
// restarts after it, like after an NCP update). Runs in the OTA worker.
bool Z2S_otaStartNcpReset();

/*****************************************************************************/

// loop() context - chains "update all" steps, restarts after NCP updates,
// drives the status LED
void Z2S_loopOta();

/*****************************************************************************/

// any context - JSON for GET /ota/status
size_t Z2S_otaStatusJson(char *buf, size_t buf_size);

bool Z2S_otaIsBusy();

/*****************************************************************************/

#endif
