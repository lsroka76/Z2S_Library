#include "z2s_auth.h"

#include <Arduino.h>
#include <Preferences.h>
#include <Z2S_log.h>
#include <bootloader_random.h>
#include <esp_random.h>
#include <mbedtls/md.h>
#include <mbedtls/sha256.h>
#include <supla/storage/config.h>
#include <supla/storage/storage.h>
#include <time.h>

#include "z2s_telnet_server.h"

namespace {

constexpr const char *NVS_NS       = "z2s_auth";
constexpr const char *NVS_PASSWORD = "pass";
constexpr const char *NVS_TELNET   = "telnet";

constexpr uint32_t HASH_ROUNDS = 2000;
constexpr uint8_t  RECORD_V1   = 1;

// One NVS blob, so the password and the login key always belong together
struct Record {
  uint8_t version;   // 0 = no password
  uint8_t salt[Z2S_AUTH_SALT_BYTES];
  uint8_t hash[32];
  uint8_t login_key[32];
};

// loopTask writes, async_tcp reads
Record        s_record = {};
portMUX_TYPE  s_mux    = portMUX_INITIALIZER_UNLOCKED;
volatile bool s_telnet = true;

Z2S_Auth::Lockout s_lockout;   // async_tcp only

Record recordCopy() {
  portENTER_CRITICAL(&s_mux);
  Record r = s_record;
  portEXIT_CRITICAL(&s_mux);
  return r;
}

void sign(const Record &r, const void *data, size_t len, uint8_t out[32]) {
  mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), r.login_key,
                  sizeof(r.login_key), (const uint8_t *)data, len, out);
}

bool checkPassword(const Record &r, const char *password) {
  if (r.version != RECORD_V1 || !password) return false;
  uint8_t hash[32];
  Z2S_authHash(password, r.salt, hash);
  return Z2S_Auth::sameBytes(hash, r.hash, sizeof(hash));
}

}  // namespace

/*****************************************************************************/

void Z2S_authHash(const char *password, const uint8_t salt[Z2S_AUTH_SALT_BYTES],
                  uint8_t out[32]) {
  mbedtls_sha256_context ctx;

  mbedtls_sha256_init(&ctx);
  mbedtls_sha256_starts(&ctx, 0);
  mbedtls_sha256_update(&ctx, salt, Z2S_AUTH_SALT_BYTES);
  mbedtls_sha256_update(&ctx, (const uint8_t *)password, strlen(password));
  mbedtls_sha256_finish(&ctx, out);

  for (uint32_t i = 1; i < HASH_ROUNDS; i++) {
    mbedtls_sha256_starts(&ctx, 0);
    mbedtls_sha256_update(&ctx, out, 32);
    mbedtls_sha256_update(&ctx, salt, Z2S_AUTH_SALT_BYTES);
    mbedtls_sha256_finish(&ctx, out);
  }
  mbedtls_sha256_free(&ctx);
}

void Z2S_authBegin() {
  Preferences prefs;
  if (!prefs.begin(NVS_NS, /*readOnly=*/true)) return;   // never set
  Record r = {};
  if (prefs.isKey(NVS_PASSWORD) &&
      (prefs.getBytes(NVS_PASSWORD, &r, sizeof(r)) != sizeof(r) ||
       r.version != RECORD_V1)) {
    log_e("Gateway password: the saved entry can't be read");
    r = {};
  }
  s_telnet = prefs.getBool(NVS_TELNET, true);
  prefs.end();
  portENTER_CRITICAL(&s_mux);
  s_record = r;
  portEXIT_CRITICAL(&s_mux);
}

bool Z2S_authHasPassword() { return s_record.version == RECORD_V1; }

bool Z2S_authCheckPassword(const char *password) {
  return checkPassword(recordCopy(), password);
}

bool Z2S_authSetPassword(const char *password) {
  const bool remove = !password || !*password;
  if (!remove && !Z2S_Auth::validPassword(password)) return false;

  Record r = {};
  if (!remove) {
    r.version = RECORD_V1;
    esp_fill_random(r.salt, sizeof(r.salt));
    esp_fill_random(r.login_key, sizeof(r.login_key));
    Z2S_authHash(password, r.salt, r.hash);
  }

  Preferences prefs;
  if (!prefs.begin(NVS_NS, /*readOnly=*/false)) return false;
  const bool ok = remove
    ? (!prefs.isKey(NVS_PASSWORD) || prefs.remove(NVS_PASSWORD))
    : (prefs.putBytes(NVS_PASSWORD, &r, sizeof(r)) == sizeof(r));
  prefs.end();
  if (!ok) {
    log_e("Gateway password: NVS write failed");
    return false;
  }

  portENTER_CRITICAL(&s_mux);
  s_record = r;
  portEXIT_CRITICAL(&s_mux);

  // the console uses the gateway password from now on
  Z2S_telnetSetPassword(nullptr);
  log_i("Gateway password %s", remove ? "removed" : "set");
  return true;
}

void Z2S_authApplyPendingPassword() {
  auto cfg = Supla::Storage::ConfigInstance();
  if (!cfg) return;

  char pending[Z2S_Auth::PASSWORD_MAX + 2] = {};
  if (!cfg->getString(Z2S_NEW_PASSWORD_KEY, pending, sizeof(pending))) return;

  if (pending[0] != '\0') {
    // Wi-Fi is still off: without it the random numbers need this source
    bootloader_random_enable();
    const bool ok = Z2S_authSetPassword(
      strcasecmp(pending, "clear") == 0 ? nullptr : pending);
    bootloader_random_disable();
    if (!ok)
      log_e("Gateway password from the configuration page not set "
            "(%u..%u characters)", (unsigned)Z2S_Auth::PASSWORD_MIN,
            (unsigned)Z2S_Auth::PASSWORD_MAX);
  }
  // never keep the plain text
  memset(pending, 0, sizeof(pending));
  cfg->eraseKey(Z2S_NEW_PASSWORD_KEY);
  cfg->commit();
}

/*****************************************************************************/

bool Z2S_authCookieValid(const char *cookie_header) {
  const Record r = recordCopy();
  if (r.version != RECORD_V1) return true;
  if (!cookie_header) return false;
  const uint32_t now = (uint32_t)time(nullptr);
  return Z2S_Auth::anyCookie(
    cookie_header, Z2S_Auth::COOKIE_NAME, [&](const char *token) {
      return Z2S_Auth::checkToken(
        token, now, [&](const void *data, size_t len, uint8_t out[32]) {
          sign(r, data, len, out);
        });
    });
}

Z2S_LoginResult Z2S_authLogin(const char *password,
                              char token[Z2S_Auth::TOKEN_LEN + 1],
                              uint32_t *locked_seconds) {
  *locked_seconds = s_lockout.secondsLeft(millis());
  if (*locked_seconds) return Z2S_LoginResult::LOCKED;

  const Record r = recordCopy();
  if (!checkPassword(r, password)) {
    s_lockout.wrong(millis());
    *locked_seconds = s_lockout.secondsLeft(millis());
    return *locked_seconds ? Z2S_LoginResult::LOCKED : Z2S_LoginResult::WRONG;
  }
  s_lockout.right();

  uint8_t nonce[Z2S_Auth::NONCE_BYTES];
  esp_fill_random(nonce, sizeof(nonce));
  Z2S_Auth::makeToken(
    (uint32_t)time(nullptr), nonce,
    [&](const void *data, size_t len, uint8_t out[32]) {
      sign(r, data, len, out);
    }, token);
  return Z2S_LoginResult::OK;
}

/*****************************************************************************/

bool Z2S_telnetEnabled() { return s_telnet; }

bool Z2S_setTelnetEnabled(bool on) {
  Preferences prefs;
  if (!prefs.begin(NVS_NS, /*readOnly=*/false)) return false;
  const bool ok = prefs.putBool(NVS_TELNET, on) == 1;
  prefs.end();
  if (ok) s_telnet = on;
  return ok;
}
