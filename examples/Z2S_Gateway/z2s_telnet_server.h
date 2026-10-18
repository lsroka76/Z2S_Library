#ifndef Z2S_TELNET_SERVER_H_
#define Z2S_TELNET_SERVER_H_

#include "ESPTelnet.h"

#define MAX_TELNET_CMD_PARAM_NUMBER 12

// ESPTelnetBase::flush() waits for availableForWrite(), which NetworkClient
// doesn't have: every flush ends with a timeout counted as a failed write
// and 3 of them disconnect the client (e.g. a reconnect from the same IP).
// Writes are sent at once, so there is nothing to flush.
class Z2S_Telnet : public ESPTelnet {
 public:
  void flush() override {}

  // Input is read one character per loop and kept after a disconnect: the
  // rest of the last line (e.g. "q" of "quit") would start the next command.
  void clearInput() { input = ""; }
};

extern Z2S_Telnet telnet;
extern bool is_Telnet_server;

// Command callback: cmd is upper-cased, params keep the case typed by the
// user ("quoted strings" may contain spaces, quotes are removed).
void onTelnetCmd(void (*_callback)(char *cmd, uint8_t params_number, char **params));

void log_i_telnet(char *log_line, bool toTelnet = false);

void setupTelnet();

/*****************************************************************************/
// Password protection
//
// The password is stored as salted, iterated SHA-256 in the Supla config
// (key Z2S_TELNET_PASSWORD_KEY), never in plain text. Without a password the
// console stays open (as before) but warns on every login.
//
// Recovery: in Supla config mode (physical access to the gateway) the
// "NEW TELNET PASSWORD" field writes Z2S_TELNET_NEW_PASSWORD_KEY; on the next
// boot Z2S_telnetApplyPendingPassword() hashes it (or "clear" removes the
// password) and erases the plain-text value.

inline constexpr const char Z2S_TELNET_PASSWORD_KEY[]     = "Z2S_tn_pass";
inline constexpr const char Z2S_TELNET_NEW_PASSWORD_KEY[] = "Z2S_tn_newpw";

static constexpr size_t Z2S_TELNET_PASSWORD_MIN_LEN = 6;
static constexpr size_t Z2S_TELNET_PASSWORD_MAX_LEN = 32;

bool Z2S_telnetHasPassword();
// Empty or nullptr removes the password. Returns false on invalid length or
// storage error.
bool Z2S_telnetSetPassword(const char *password);
// Call once in setup() after Supla::Storage::Init().
void Z2S_telnetApplyPendingPassword();

#endif //Z2S_TELNET_SERVER_H_
