#include "z2s_telnet_server.h"
#include "z2s_diag.h"
#include <Z2S_log.h>

#include <esp_random.h>
#include <mbedtls/sha256.h>
#include <supla/storage/config.h>
#include <supla/storage/storage.h>

Z2S_Telnet telnet;
static const uint16_t TELNET_PORT = 23;
bool is_Telnet_server = false;

static void (*_on_Telnet_cmd)(char *cmd, uint8_t params_number, char **params) =
  nullptr;

static const char separator_line[] =
  "--------------------------------------------------------------------------------";

/*****************************************************************************/
// Session / login state

enum class TelnetAuthState : uint8_t { WAIT_PASSWORD, AUTHENTICATED };

static TelnetAuthState s_auth_state     = TelnetAuthState::WAIT_PASSWORD;
static uint8_t         s_failed_logins  = 0;     // across connections
static uint32_t        s_lockout_start  = 0;
static uint32_t        s_lockout_ms     = 0;

static constexpr uint8_t  MAX_FAILED_LOGINS = 3;
static constexpr uint32_t LOCKOUT_BASE_MS   = 60UL * 1000UL;
static constexpr uint32_t LOCKOUT_MAX_MS    = 15UL * 60UL * 1000UL;

// Telnet option negotiation: server echoes -> client stops local echo, so the
// password is not shown. Z2S_Telnet skips the client's IAC replies.
static const uint8_t IAC_WILL_ECHO[] = { 0xFF, 0xFB, 0x01 };
static const uint8_t IAC_WONT_ECHO[] = { 0xFF, 0xFC, 0x01 };

/*****************************************************************************/
// Password hashing: "v1$<salt 16 hex>$<sha256 64 hex>", 2000 iterations

static constexpr size_t   SALT_BYTES      = 8;
static constexpr uint32_t HASH_ITERATIONS = 2000;
static constexpr size_t   STORED_HASH_LEN = 3 + SALT_BYTES * 2 + 1 + 64;  // 84

static void toHex(const uint8_t *in, size_t len, char *out) {
  static const char digits[] = "0123456789abcdef";
  for (size_t i = 0; i < len; i++) {
    out[i * 2]     = digits[in[i] >> 4];
    out[i * 2 + 1] = digits[in[i] & 0x0F];
  }
  out[len * 2] = '\0';
}

static bool fromHex(const char *in, uint8_t *out, size_t len) {
  for (size_t i = 0; i < len; i++) {
    char b[3] = { in[i * 2], in[i * 2 + 1], '\0' };
    if (!isxdigit((unsigned char)b[0]) || !isxdigit((unsigned char)b[1]))
      return false;
    out[i] = (uint8_t)strtoul(b, nullptr, 16);
  }
  return true;
}

static void hashPassword(const char *password, const uint8_t *salt,
                         uint8_t out[32]) {
  mbedtls_sha256_context ctx;

  mbedtls_sha256_init(&ctx);
  mbedtls_sha256_starts(&ctx, 0);
  mbedtls_sha256_update(&ctx, salt, SALT_BYTES);
  mbedtls_sha256_update(&ctx, (const uint8_t *)password, strlen(password));
  mbedtls_sha256_finish(&ctx, out);

  for (uint32_t i = 1; i < HASH_ITERATIONS; i++) {
    mbedtls_sha256_starts(&ctx, 0);
    mbedtls_sha256_update(&ctx, out, 32);
    mbedtls_sha256_update(&ctx, salt, SALT_BYTES);
    mbedtls_sha256_finish(&ctx, out);
  }
  mbedtls_sha256_free(&ctx);
}

static bool loadStoredHash(char *buf, size_t buf_size) {
  auto cfg = Supla::Storage::ConfigInstance();
  if (!cfg) return false;
  if (!cfg->getString(Z2S_TELNET_PASSWORD_KEY, buf, buf_size)) return false;
  return (strncmp(buf, "v1$", 3) == 0) && (strlen(buf) == STORED_HASH_LEN);
}

bool Z2S_telnetHasPassword() {
  char stored[STORED_HASH_LEN + 1];
  return loadStoredHash(stored, sizeof(stored));
}

static bool verifyPassword(const char *password) {
  char stored[STORED_HASH_LEN + 1];
  if (!loadStoredHash(stored, sizeof(stored))) return false;

  uint8_t salt[SALT_BYTES];
  uint8_t expected[32];
  if (!fromHex(stored + 3, salt, SALT_BYTES) ||
      (stored[3 + SALT_BYTES * 2] != '$') ||
      !fromHex(stored + 3 + SALT_BYTES * 2 + 1, expected, 32))
    return false;

  uint8_t actual[32];
  hashPassword(password, salt, actual);

  uint8_t diff = 0;                       // constant-time compare
  for (size_t i = 0; i < 32; i++) diff |= actual[i] ^ expected[i];
  return diff == 0;
}

bool Z2S_telnetSetPassword(const char *password) {
  auto cfg = Supla::Storage::ConfigInstance();
  if (!cfg) return false;

  if (!password || !*password) {
    cfg->eraseKey(Z2S_TELNET_PASSWORD_KEY);
    cfg->commit();
    log_i("Telnet password removed");
    return true;
  }

  size_t len = strlen(password);
  if ((len < Z2S_TELNET_PASSWORD_MIN_LEN) || (len > Z2S_TELNET_PASSWORD_MAX_LEN))
    return false;

  uint8_t salt[SALT_BYTES];
  esp_fill_random(salt, sizeof(salt));
  uint8_t digest[32];
  hashPassword(password, salt, digest);

  char stored[STORED_HASH_LEN + 1];
  memcpy(stored, "v1$", 3);
  toHex(salt, SALT_BYTES, stored + 3);
  stored[3 + SALT_BYTES * 2] = '$';
  toHex(digest, 32, stored + 3 + SALT_BYTES * 2 + 1);

  if (!cfg->setString(Z2S_TELNET_PASSWORD_KEY, stored)) return false;
  cfg->commit();
  log_i("Telnet password updated");
  return true;
}

void Z2S_telnetApplyPendingPassword() {
  auto cfg = Supla::Storage::ConfigInstance();
  if (!cfg) return;

  char pending[Z2S_TELNET_PASSWORD_MAX_LEN + 2] = {};
  if (!cfg->getString(Z2S_TELNET_NEW_PASSWORD_KEY, pending, sizeof(pending)))
    return;

  if (pending[0] != '\0') {
    if (strcasecmp(pending, "clear") == 0) {
      Z2S_telnetSetPassword(nullptr);
    } else if (!Z2S_telnetSetPassword(pending)) {
      log_e("Telnet password from config mode rejected (length %u..%u)",
            (unsigned)Z2S_TELNET_PASSWORD_MIN_LEN,
            (unsigned)Z2S_TELNET_PASSWORD_MAX_LEN);
    }
  }
  // never keep the plain-text value
  memset(pending, 0, sizeof(pending));
  cfg->eraseKey(Z2S_TELNET_NEW_PASSWORD_KEY);
  cfg->commit();
}

/*****************************************************************************/
// Login handling

static bool isLockedOut() {
  return s_lockout_ms && ((millis() - s_lockout_start) < s_lockout_ms);
}

static void startSession() {
  if (Z2S_telnetHasPassword()) {
    s_auth_state = TelnetAuthState::WAIT_PASSWORD;
    telnet.printf("%s", "\n\rPassword: ");
    telnet.write(IAC_WILL_ECHO, sizeof(IAC_WILL_ECHO));
  } else {
    s_auth_state = TelnetAuthState::AUTHENTICATED;
    telnet.println("\n\r>Welcome " + telnet.getIP());
    telnet.println(
      ">WARNING: no telnet password set - anyone on your network can use "
      "this console.\n\r>Set one with: SET-TELNET-PASSWORD \"your password\"");
    telnet.println(">Type HELP for commands, QUIT to disconnect.");
    telnet.printf("%s", ">");
  }
}

static void handleLogin(const char *password) {
  telnet.write(IAC_WONT_ECHO, sizeof(IAC_WONT_ECHO));

  if (verifyPassword(password)) {
    s_auth_state    = TelnetAuthState::AUTHENTICATED;
    s_failed_logins = 0;
    s_lockout_ms    = 0;
    log_i("Telnet: login OK from %s", telnet.getIP().c_str());
    telnet.println("\n\r>Welcome " + telnet.getIP());
    telnet.println(">Type HELP for commands, QUIT to disconnect.");
    telnet.printf("%s", ">");
    return;
  }

  s_failed_logins++;
  log_w("Telnet: failed login #%u from %s", s_failed_logins,
        telnet.getIP().c_str());

  if (s_failed_logins >= MAX_FAILED_LOGINS) {
    // exponential back-off: 1, 2, 4 ... 15 min
    s_lockout_ms = s_lockout_ms ? (s_lockout_ms * 2) : LOCKOUT_BASE_MS;
    if (s_lockout_ms > LOCKOUT_MAX_MS) s_lockout_ms = LOCKOUT_MAX_MS;
    s_lockout_start = millis();
    s_failed_logins = 0;
    telnet.printf("\n\r>Too many failed logins - locked for %lu s\n\r",
                  (unsigned long)(s_lockout_ms / 1000));
    telnet.disconnectClient();
    return;
  }

  delay(500);   // slow down guessing (blocks loop() briefly, login only)
  telnet.printf("%s", "\n\r>Wrong password\n\rPassword: ");
  telnet.write(IAC_WILL_ECHO, sizeof(IAC_WILL_ECHO));
}

/*****************************************************************************/
// Events

static void onTelnetConnect(String ip) {
  log_i("Telnet: %s connected", ip.c_str());
  telnet.clearInput();

  if (isLockedOut()) {
    telnet.println("\n\r>Console locked after failed logins - try later.");
    telnet.disconnectClient();
    return;
  }
  startSession();
}

static void onTelnetDisconnect(String ip) {
  log_i("Telnet: %s disconnected", ip.c_str());
#if Z2S_DIAG_ENABLED
  Z2S_diagTelnetCancel();  // REPORT of the previous session
#endif
  s_auth_state = TelnetAuthState::WAIT_PASSWORD;
}

static void onTelnetReconnect(String ip) {
  log_i("Telnet: %s reconnected", ip.c_str());
#if Z2S_DIAG_ENABLED
  Z2S_diagTelnetCancel();  // REPORT of the previous session
#endif
  telnet.clearInput();
  // a reconnect is a new client socket: it must log in again
  if (isLockedOut()) {
    telnet.disconnectClient();
    return;
  }
  startSession();
}

static void onTelnetConnectionAttempt(String ip) {
  log_i("Telnet: %s tried to connect (console busy)", ip.c_str());
}

void onTelnetCmd(void (*_callback)(char *cmd, uint8_t params_number, char **params)) {
  _on_Telnet_cmd = _callback;
}

void log_i_telnet(char *log_line, bool toTelnet) {
  log_i("\n\r---------------------\n\r%s\n\r---------------------", log_line);
  if (toTelnet && (s_auth_state == TelnetAuthState::AUTHENTICATED)) {
    telnet.println(separator_line);
    telnet.println(log_line);
    telnet.println(separator_line);
  }
}

/*****************************************************************************/
// Tokenizer: splits on spaces/tabs, "double quoted" args may contain spaces.
// Works in place on `line`. Returns number of tokens (<= max_tokens).

static uint8_t tokenize(char *line, char **tokens, uint8_t max_tokens,
                        bool &overflow) {
  uint8_t count = 0;
  char *p = line;
  overflow = false;

  while (*p) {
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) break;

    if (count == max_tokens) { overflow = true; break; }

    if (*p == '"') {
      p++;
      tokens[count++] = p;
      while (*p && *p != '"') p++;
    } else {
      tokens[count++] = p;
      while (*p && *p != ' ' && *p != '\t') p++;
    }
    if (*p) *p++ = '\0';
  }
  return count;
}

static void onTelnetInput(String str) {

  if (s_auth_state != TelnetAuthState::AUTHENTICATED) {
    handleLogin(str.c_str());
    // wipe the copy we got (String is ours)
    for (size_t i = 0; i < str.length(); i++) str.setCharAt(i, '\0');
    return;
  }

  char *cmd_line = strdup(str.c_str());
  if (!cmd_line) return;

  char   *tokens[MAX_TELNET_CMD_PARAM_NUMBER + 1] = {};
  bool    overflow = false;
  uint8_t n = tokenize(cmd_line, tokens, MAX_TELNET_CMD_PARAM_NUMBER + 1,
                       overflow);

  if (n > 0) {
    char *cmd_name = tokens[0];
    for (char *c = cmd_name; *c; c++) *c = toupper((unsigned char)*c);

    if (overflow) {
      telnet.printf("\n\r>Too many parameters (max %u)\n\r>",
                    MAX_TELNET_CMD_PARAM_NUMBER);
    } else if ((strcmp(cmd_name, "QUIT") == 0) ||
               (strcmp(cmd_name, "EXIT") == 0) ||
               (strcmp(cmd_name, "LOGOUT") == 0)) {
      telnet.println(">disconnecting you...");
      telnet.disconnectClient();
    } else if (_on_Telnet_cmd) {
      char *params[MAX_TELNET_CMD_PARAM_NUMBER] = {};
      for (uint8_t i = 1; i < n; i++) params[i - 1] = tokens[i];
      _on_Telnet_cmd(cmd_name, n - 1, params);
    }
  } else {
    telnet.printf("%s", ">");
  }

  memset(cmd_line, 0, strlen(str.c_str()));   // may hold a new password
  free(cmd_line);
}

/*****************************************************************************/

void setupTelnet() {
  // called after every registration; a second begin() can't listen on the port
  if (is_Telnet_server) return;

  telnet.onConnect(onTelnetConnect);
  telnet.onConnectionAttempt(onTelnetConnectionAttempt);
  telnet.onReconnect(onTelnetReconnect);
  telnet.onDisconnect(onTelnetDisconnect);
  telnet.onInputReceived(onTelnetInput);

  if (telnet.begin(TELNET_PORT)) {
    is_Telnet_server = true;
    log_i("Telnet running on port %u (%s)", TELNET_PORT,
          Z2S_telnetHasPassword() ? "password protected" : "NO PASSWORD");
  } else {
    is_Telnet_server = false;
    log_e("Telnet start failed");
  }
}
