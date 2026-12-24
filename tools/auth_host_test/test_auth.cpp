#include "../../examples/Z2S_Gateway/z2s_auth_core.h"

#include <string>

using namespace Z2S_Auth;

static int failed = 0;

static void check(bool ok, const char *what) {
  if (!ok) {
    printf("FAILED: %s\n", what);
    failed++;
  }
}

// Stands in for HMAC-SHA256: depends on the key and on every byte
struct Mac {
  uint32_t key;
  void operator()(const void *data, size_t len, uint8_t out[32]) const {
    uint32_t h = key * 2654435761u + 1;
    auto p = static_cast<const uint8_t *>(data);
    for (size_t i = 0; i < len; i++) h = (h ^ p[i]) * 16777619u;
    for (int i = 0; i < 32; i++) {
      h = h * 1664525u + 1013904223u;
      out[i] = (uint8_t)(h >> 24);
    }
  }
};

static const uint8_t NONCE[NONCE_BYTES] = {1, 2, 3, 4, 5, 6, 7, 0xFF};
static const uint32_t NOW = 1798070400;

static std::string token(uint32_t now, uint32_t key = 7) {
  char t[TOKEN_LEN + 1];
  makeToken(now, NONCE, Mac{key}, t);
  return t;
}

static void testToken() {
  const std::string t = token(NOW);
  check(t.size() == TOKEN_LEN, "token length");
  check(checkToken(t.c_str(), NOW, Mac{7}), "own token");
  check(checkToken(t.c_str(), NOW + LOGIN_SECONDS, Mac{7}), "last second");
  check(!checkToken(t.c_str(), NOW + LOGIN_SECONDS + 1, Mac{7}), "too old");
  check(!checkToken(t.c_str(), NOW, Mac{8}), "key changed with the password");
  check(checkToken(t.c_str(), 100, Mac{7}), "clock not set after a restart");
  check(checkToken(t.c_str(), NOW - 7200, Mac{7}), "clock set back");

  // a login made before the clock was set
  const std::string early = token(100);
  check(early.substr(0, 8) == "00000000", "no time in the token");
  check(checkToken(early.c_str(), NOW, Mac{7}), "token without a time");

  for (size_t i = 0; i < t.size(); i++) {
    std::string bad = t;
    bad[i] = bad[i] == '0' ? '1' : '0';
    if (checkToken(bad.c_str(), NOW, Mac{7})) {
      printf("FAILED: changed character %u accepted\n", (unsigned)i);
      failed++;
    }
  }
  check(!checkToken("", NOW, Mac{7}), "empty");
  check(!checkToken(nullptr, NOW, Mac{7}), "none");
  check(!checkToken(t.substr(1).c_str(), NOW, Mac{7}), "short");
  check(!checkToken((t + "0").c_str(), NOW, Mac{7}), "long");
}

static bool cookie(const std::string &header) {
  return anyCookie(header.c_str(), COOKIE_NAME, [](const char *v) {
    return checkToken(v, NOW, Mac{7});
  });
}

static void testCookie() {
  const std::string good = "z2s_login=" + token(NOW);
  const std::string old  = "z2s_login=" + token(NOW, 6);
  check(cookie(good), "only cookie");
  check(cookie("a=b; " + good), "second cookie");
  check(cookie(good + "; a=b"), "first cookie");
  check(cookie(old + "; " + good), "old and new login");
  check(cookie(good + " ;x"), "space after the value");
  check(!cookie(old), "old login");
  check(!cookie("xz2s_login=" + token(NOW)), "name with a prefix");
  check(!cookie("z2s_loginx=" + token(NOW)), "name with a suffix");
  check(!cookie("a=z2s_login=" + token(NOW)), "name inside a value");
  check(!cookie("z2s_login"), "no value");
  check(!cookie("z2s_login="), "empty value");
  check(!cookie("z2s_login=" + std::string(5000, 'a')), "huge value");
  check(!cookie(""), "empty header");
  check(!cookie(";;; ;"), "separators only");
  check(!anyCookie(nullptr, COOKIE_NAME, [](const char *) { return true; }),
        "no header");
}

static void testLockout() {
  Lockout l;
  uint32_t t = 0xFFFFF000u;   // millis() wraps during the test
  for (int i = 0; i < Lockout::MAX_WRONG - 1; i++) l.wrong(t);
  check(l.secondsLeft(t) == 0, "4 wrong passwords");
  l.wrong(t);
  check(l.secondsLeft(t) == 30, "5 wrong passwords");
  check(l.secondsLeft(t + 29500) == 1, "nearly over");
  check(l.secondsLeft(t + 30000) == 0, "over");
  // stays over, also when millis() comes round to the same value
  check(l.secondsLeft(t) == 0, "over for good");

  t += 40000;
  const uint32_t want[] = {60, 120, 240, 480, 480, 480};
  for (uint32_t s : want) {
    for (int i = 0; i < Lockout::MAX_WRONG; i++) l.wrong(t);
    check(l.secondsLeft(t) == s, "doubles up to 8 min");
    t += s * 1000;
    check(l.secondsLeft(t) == 0, "over again");
  }
  l.right();
  for (int i = 0; i < Lockout::MAX_WRONG; i++) l.wrong(t);
  check(l.secondsLeft(t) == 30, "starts over after the right password");
}

static void testPassword() {
  check(!validPassword(nullptr), "null");
  check(!validPassword(""), "empty");
  check(!validPassword("12345"), "5");
  check(!validPassword("clear"), "the word that removes it");
  check(validPassword("123456"), "6");
  check(validPassword(std::string(32, 'x').c_str()), "32");
  check(!validPassword(std::string(33, 'x').c_str()), "33");
  check(validPassword("a:b & c=%\"'"), "special characters");
  check(validPassword("zażółć"), "UTF-8");
  check(!validPassword("abc\ndef"), "control character");
}

int main() {
  testToken();
  testCookie();
  testLockout();
  testPassword();
  if (failed) {
    printf("%d checks failed\n", failed);
    return 1;
  }
  printf("auth: all checks passed\n");
  return 0;
}
