#pragma once
#include <cstddef>
// Host stand-in: only the free space of the file system
inline size_t g_fs_free = 1 << 20;
namespace Z2S_LuaLib { inline size_t fsFree() { return g_fs_free; } }
