#include "z2s_lua_scripts.h"
#include "z2s_lua_settings.h"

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

#if !Z2S_LUA_LEAN
Applied settingsSaved(uint8_t slot) {
  Z2S_LuaEngine& engine = Z2S_LuaEngine::instance();
  Z2S_LuaLib::Running now;
  Z2S_LuaLib::Entry   e;
  if (!Z2S_LuaLib::running(now) || !Z2S_LuaLib::entry(slot, e)) return Applied::FAILED;
  if (!(now.exists && now.slot == slot) && !Z2S_LuaLib::isMerged(slot)) return Applied::NOT_RUNNING;
  const Z2S_LuaState state = engineState();
  // stopped by the user, or in safe mode: it stays so
  if (state != Z2S_LuaState::RUNNING && state != Z2S_LuaState::ERROR) return Applied::NOT_RUNNING;
  // the form is made from the saved text: an older version that still runs may
  // not have these fields
  uint32_t len, fnv;
  if (state == Z2S_LuaState::RUNNING && Z2S_LuaSettings::live(slot) &&
      engine.startedText(slot, len, fnv) && len == e.len && fnv == e.fnv)
    return engine.settingsChanged(slot) ? Applied::LIVE : Applied::FAILED;
  return run(slot) == Res::OK ? Applied::RESTARTED : Applied::FAILED;
}
#endif

}  // namespace Z2S_LuaScripts

#endif  // Z2S_ENABLE_LUA
