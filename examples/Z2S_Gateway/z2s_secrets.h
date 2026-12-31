#pragma once

// Keys and tokens for z2s.http, kept outside the script: the script writes
// {{name}} in a header or in the URL (S3: also in the body), the HTTP task puts
// the value in.
//
// - Lua can't read a value, and neither the GUI nor the log shows one.
// - A key belongs to one host and is only sent there, always with the
//   certificate check (verify).
// - The file is not encrypted: a partition backup contains the keys.
//
// S3: a request can also store new values for keys that exist already, from its
// answer (z2s.http save, for OAuth tokens). The script does not get them.
//
// Nothing is kept in RAM: the file is read for a request that uses a key. Only
// new tokens that the flash did not take stay there until a later write works.

#include <Z2S_Lua_Config.h>

#if Z2S_ENABLE_LUA

#include <stddef.h>
#include <stdint.h>

// The file's text (z2s_secrets_core.h). wipeFree() it. nullptr with *error
// nullptr: there are no keys.
char *Z2S_secretsLoad(size_t &len, const char **error);

// Overwrites and frees a buffer that held a key
void Z2S_wipeFree(char *p, size_t n);

// Adds or replaces a key. Returns nullptr or the reason it was not saved.
const char *Z2S_secretSave(const char *name, const char *host, const char *value);
const char *Z2S_secretDelete(const char *name);   // nullptr: all keys

#if CONFIG_SPIRAM
namespace z2s_secrets { struct NewValue; }

// Gives keys of this host new values, all of them or none: one new file that
// replaces the old one in a single step, read back afterwards. Returns nullptr
// when they are in flash, otherwise why not.
// base: the file's text from before the request, used when it can't be read any
// more. work: FILE_MAX bytes. Both from the caller, so that nothing has to be
// allocated once the server has made the old tokens invalid.
// If only the write fails, the new values are used from RAM and written later.
const char *Z2S_secretsUpdate(const char *host, const z2s_secrets::NewValue *items, size_t n,
                              const char *base, size_t base_len, char *work);
// Before a planned restart: writes values that are only in RAM
void Z2S_secretsFlush();
#endif

#endif  // Z2S_ENABLE_LUA
