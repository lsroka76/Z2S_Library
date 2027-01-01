#include "z2s_lua_scripts.h"

#if Z2S_ENABLE_LUA

namespace Z2S_LuaScripts {

using Z2S_LuaLib::Res;

__attribute__((noinline)) Z2S_LuaState engineState() {
  Z2S_LuaStatus st{};
  Z2S_LuaEngine::instance().getStatus(st);
  return st.state;
}

Res run(uint8_t slot) {
  const Res r = Z2S_LuaLib::setRunning(slot);
  return r == Res::OK && !Z2S_LuaEngine::instance().reloadSavedScript() ? Res::BUSY : r;
}

Res merge(uint8_t slot) {
  Z2S_LuaLib::Running now;
  if (!Z2S_LuaLib::running(now)) return Res::BUSY;
  if (!now.exists) return run(slot);         // nothing to merge with
  const Res r = Z2S_LuaLib::merge(slot);
  if (r != Res::OK || Z2S_LuaEngine::instance().startMerged(slot)) return r;
  Z2S_LuaLib::unmerge(slot);
  return Res::BUSY;
}

Res unmerge(uint8_t slot) {
  Z2S_LuaEngine& engine = Z2S_LuaEngine::instance();
  Z2S_LuaLib::Running now;
  if (!Z2S_LuaLib::running(now)) return Res::BUSY;
  uint32_t len, fnv;
  const bool started = now.slot == slot || engine.startedText(slot, len, fnv);
  const Z2S_LuaState state = engineState();
  const Res r = Z2S_LuaLib::unmerge(slot);
  if (r != Res::OK) return r;
  if (!started) engine.clearSetNote();       // it did not run, the others did
  else if (state == Z2S_LuaState::RUNNING || state == Z2S_LuaState::ERROR)
    return engine.reloadSavedScript() ? Res::OK : Res::BUSY;
  return Res::OK;
}

}  // namespace Z2S_LuaScripts

#endif  // Z2S_ENABLE_LUA
