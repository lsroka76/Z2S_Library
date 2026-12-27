#pragma once

// Keys and tokens for z2s.http, kept outside the script: the script writes
// {{name}} in a header or in the URL, the HTTP task puts the value in.
//
// - Lua can't read a value, and neither the GUI nor the log shows one.
// - A key belongs to one host and is only sent there, always with the
//   certificate check (verify).
// - The file is not encrypted: a partition backup contains the keys.
//
// Nothing is kept in RAM: the file is read for a request that uses a key.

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

#endif  // Z2S_ENABLE_LUA
