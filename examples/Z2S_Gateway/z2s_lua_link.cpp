#include "z2s_lua_link.h"

#if Z2S_ENABLE_LUA

#include <cstdlib>
#include <cstring>
#include <Arduino.h>
#include <freertos/FreeRTOS.h>

#include <Z2S_custom_actions_events.h>
#include <Z2S_control/Z2S_local_action_handlers.h>

#include "z2s_link.h"
#include "z2s_lua_engine.h"

using namespace z2s_link;

struct Z2S_LuaLinkItem {
  bool     is_result;
  uint16_t id;          // result: id of the callback
  Result   result;
  uint32_t ip;          // message
  Message  msg;
  char     text[1];     // STRING value (allocated to fit)
};

namespace {

constexpr uint8_t SLOTS      = 8;      // messages waiting for the script
constexpr uint8_t RESULT_BIT = 0x80;   // Z2S_LuaEvent.watch_slot: send result
constexpr uint8_t FAST_SLOTS = 4;      // z2s.send_fast() messages, one per name
constexpr uint8_t FAST_BIT   = 0x40;   // watch_slot: one of these

portMUX_TYPE     s_mux = portMUX_INITIALIZER_UNLOCKED;
Z2S_LuaLinkItem* s_items[SLOTS] = {};
Z2S_LuaLinkItem* s_fast[FAST_SLOTS] = {};
volatile bool    s_listening = false;
uint8_t          s_gen = 0;            // number of the VM

// z2s.send() calls that wait for their result
struct Waiting {
  uint16_t id;          // 0 = free; VM number << 8 | slot + 1
  Result   result;
  bool     done;
  bool     queued;      // event given to the Lua queue
};
Waiting s_wait[MAX_PENDING] = {};

// registry keys: handlers (name -> fn, true -> fn), callbacks (id -> fn)
char s_handlers_key;
char s_callbacks_key;

void pushTable(lua_State* L, const char* key) {
  if (lua_rawgetp(L, LUA_REGISTRYINDEX, key) != LUA_TTABLE) {
    lua_pop(L, 1);
    lua_newtable(L);
    lua_pushvalue(L, -1);
    lua_rawsetp(L, LUA_REGISTRYINDEX, key);
  }
}

bool postEvent(uint8_t slot) {
  Z2S_LuaEvent ev{};
  ev.channel    = GATEWAY_EVENTS_CHANNEL_NUMBER;
  ev.watch_slot = slot;
  ev.event_id   = Z2S_SUPLA_EVENT_ON_LINK;
  return Z2S_LuaEngine::instance().enqueueEvent(ev);
}

Z2S_LuaLinkItem* newItem(uint32_t ip, const Message& m) {
  const size_t slen = (m.value.type == ValType::STRING) ? m.value.slen : 0;
  auto* it = static_cast<Z2S_LuaLinkItem*>(malloc(sizeof(Z2S_LuaLinkItem) + slen));
  if (!it) return nullptr;
  it->is_result = false;
  it->id = 0;
  it->result = Result::OK;
  it->ip  = ip;
  it->msg = m;
  if (slen) memcpy(it->text, m.value.s, slen);
  it->msg.value.s = it->text;
  return it;
}

// loop(): a message from another gateway
Status onReceived(uint32_t ip, const Message& m) {
  if (!s_listening) return Status::NOBODY;
  Z2S_LuaLinkItem* it = newItem(ip, m);
  if (!it) return Status::BUSY;

  int slot = -1;
  taskENTER_CRITICAL(&s_mux);
  for (uint8_t k = 0; k < SLOTS && s_listening; k++) {
    if (!s_items[k]) { s_items[k] = it; slot = k; break; }
  }
  taskEXIT_CRITICAL(&s_mux);
  if (slot < 0) { free(it); return Status::BUSY; }

  if (!postEvent(static_cast<uint8_t>(slot))) {
    Z2S_luaLinkFree(Z2S_luaLinkTake(static_cast<uint8_t>(slot)));
    return Status::BUSY;
  }
  return Status::OK;
}

// loop(): a z2s.send_fast() message. It replaces the previous one of this
// gateway and name when the script didn't take that yet.
void onFast(uint32_t ip, const Message& m) {
  if (!s_listening) return;
  Z2S_LuaLinkItem* it = newItem(ip, m);
  if (!it) return;
  Z2S_LuaLinkItem* old = nullptr;
  int slot = -1;
  taskENTER_CRITICAL(&s_mux);
  for (uint8_t k = 0; k < FAST_SLOTS && s_listening; k++) {
    const Z2S_LuaLinkItem* x = s_fast[k];
    if (!x) { if (slot < 0) slot = k; continue; }
    if (x->ip == ip && strcmp(x->msg.name, m.name) == 0) { slot = k; break; }
  }
  if (slot >= 0) { old = s_fast[slot]; s_fast[slot] = it; }
  taskEXIT_CRITICAL(&s_mux);
  if (slot < 0) { free(it); return; }
  if (old) { free(old); return; }              // its event is still in the queue
  if (!postEvent(static_cast<uint8_t>(FAST_BIT | slot)))
    Z2S_luaLinkFree(Z2S_luaLinkTake(static_cast<uint8_t>(FAST_BIT | slot)));
}

// loop(): result of a z2s.send()
void onFinished(uint16_t id, Result r) {
  if (!id) return;                      // sent without a callback
  taskENTER_CRITICAL(&s_mux);
  Waiting& w = s_wait[((id & 0xFF) - 1) % MAX_PENDING];
  if (w.id == id) {
    w.result = r;
    w.done   = true;
  }
  taskEXIT_CRITICAL(&s_mux);
}

uint16_t reserveCallback() {
  uint16_t id = 0;
  taskENTER_CRITICAL(&s_mux);
  for (uint8_t k = 0; k < MAX_PENDING; k++) {
    if (!s_wait[k].id) {
      id = static_cast<uint16_t>((s_gen << 8) | (k + 1));
      s_wait[k] = Waiting{};
      s_wait[k].id = id;
      break;
    }
  }
  taskEXIT_CRITICAL(&s_mux);
  return id;
}

void releaseCallback(uint16_t id) {
  taskENTER_CRITICAL(&s_mux);
  Waiting& w = s_wait[((id & 0xFF) - 1) % MAX_PENDING];
  if (w.id == id) w = Waiting{};
  taskEXIT_CRITICAL(&s_mux);
}

// Text argument without zero bytes, 1..max characters
const char* checkText(lua_State* L, int arg, size_t max, const char* what) {
  size_t n;
  const char* s = luaL_checklstring(L, arg, &n);
  if (n == 0 || n > max || strlen(s) != n)
    luaL_error(L, "%s must be 1..%d characters", what, static_cast<int>(max));
  return s;
}

Value checkValue(lua_State* L, int arg, const char* fn) {
  Value v;
  switch (lua_type(L, arg)) {
    case LUA_TNIL:
      break;
    case LUA_TBOOLEAN:
      v.type = ValType::BOOL;
      v.b = lua_toboolean(L, arg);
      break;
    case LUA_TNUMBER:
      if (lua_isinteger(L, arg)) {
        v.type = ValType::INT;
        v.i = static_cast<int32_t>(lua_tointeger(L, arg));
      } else {
        v.type = ValType::FLOAT;
        v.f = static_cast<float>(lua_tonumber(L, arg));
      }
      break;
    case LUA_TSTRING: {
      size_t n;
      v.s = lua_tolstring(L, arg, &n);
      if (n > STR_MAX)
        luaL_error(L, "%s: text longer than %d B", fn, static_cast<int>(STR_MAX));
      v.type = ValType::STRING;
      v.slen = static_cast<uint8_t>(n);
    } break;
    default:
      luaL_error(L, "%s: value must be a number, string, boolean or nil", fn);
  }
  return v;
}

}  // namespace

void Z2S_luaLinkBegin() {
  Z2S_linkSetHandlers({onReceived, onFinished, onFast});
}

void Z2S_luaLinkLoop() {
  for (uint8_t k = 0; k < MAX_PENDING; k++) {
    Waiting& w = s_wait[k];
    taskENTER_CRITICAL(&s_mux);
    const uint16_t id = w.id;
    const bool post = id && w.done && !w.queued;
    if (post) w.queued = true;
    taskEXIT_CRITICAL(&s_mux);
    if (post && !postEvent(RESULT_BIT | k)) {
      taskENTER_CRITICAL(&s_mux);
      if (w.id == id) w.queued = false;    // queue full: next loop
      taskEXIT_CRITICAL(&s_mux);
      return;
    }
  }
}

Z2S_LuaLinkItem* Z2S_luaLinkTake(uint8_t slot) {
  if (slot & RESULT_BIT) {
    slot &= static_cast<uint8_t>(~RESULT_BIT);
    if (slot >= MAX_PENDING) return nullptr;
    auto* it = static_cast<Z2S_LuaLinkItem*>(calloc(1, sizeof(Z2S_LuaLinkItem)));
    taskENTER_CRITICAL(&s_mux);
    Waiting& w = s_wait[slot];
    const bool ready = w.id && w.done;
    if (ready && it) {
      it->is_result = true;
      it->id        = w.id;
      it->result    = w.result;
      w = Waiting{};
    } else if (ready) {
      w.queued = false;                    // no memory now: event comes again
    }
    taskEXIT_CRITICAL(&s_mux);
    if (it && !it->is_result) { free(it); it = nullptr; }
    return it;
  }
  const bool fast = slot & FAST_BIT;
  slot &= static_cast<uint8_t>(~FAST_BIT);
  if (slot >= (fast ? FAST_SLOTS : SLOTS)) return nullptr;
  taskENTER_CRITICAL(&s_mux);
  Z2S_LuaLinkItem*& place = fast ? s_fast[slot] : s_items[slot];
  Z2S_LuaLinkItem* it = place;
  place = nullptr;
  taskEXIT_CRITICAL(&s_mux);
  return it;
}

void Z2S_luaLinkFree(Z2S_LuaLinkItem* item) { free(item); }

void Z2S_luaLinkVmClosed() {
  Z2S_LuaLinkItem* old[SLOTS];
  Z2S_LuaLinkItem* old_fast[FAST_SLOTS];
  taskENTER_CRITICAL(&s_mux);
  s_listening = false;
  s_gen++;
  memcpy(old, s_items, sizeof(old));
  memset(s_items, 0, sizeof(s_items));
  memcpy(old_fast, s_fast, sizeof(old_fast));
  memset(s_fast, 0, sizeof(s_fast));
  for (auto& w : s_wait) w = Waiting{};
  taskEXIT_CRITICAL(&s_mux);
  for (auto* it : old) free(it);
  for (auto* it : old_fast) free(it);
}

// z2s.send("192.168.1.51" | "gateway-name", "name", value [, function(ok, err)])
int Z2S_luaSend(lua_State* L) {
  const char* to   = checkText(L, 1, TO_MAX, "z2s.send: gateway");
  const char* name = checkText(L, 2, NAME_MAX_LEN, "z2s.send: name");

  const Value v = checkValue(L, 3, "z2s.send");

  const char* err = nullptr;
  uint16_t id = 0;
  if (!lua_isnoneornil(L, 4)) {
    luaL_checktype(L, 4, LUA_TFUNCTION);
    pushTable(L, &s_callbacks_key);
    id = reserveCallback();
    if (!id) {
      luaL_pushfail(L);
      lua_pushstring(L, "busy");
      return 2;
    }
  }
  if (!Z2S_linkSend(to, name, v, id, &err)) {
    if (id) releaseCallback(id);
    luaL_pushfail(L);
    lua_pushstring(L, err ? err : "failed");
    return 2;
  }
  if (id) {
    // (out of memory here: the message still goes, only the callback is lost)
    lua_pushvalue(L, 4);
    lua_rawseti(L, -2, id);
  }
  lua_pushboolean(L, 1);
  return 1;
}

// z2s.send_fast("192.168.1.51" | "gateway-name", "name", value)
int Z2S_luaSendFast(lua_State* L) {
  const char* to   = checkText(L, 1, TO_MAX, "z2s.send_fast: gateway");
  const char* name = checkText(L, 2, NAME_MAX_LEN, "z2s.send_fast: name");
  const Value v = checkValue(L, 3, "z2s.send_fast");
  const char* err = nullptr;
  if (!Z2S_linkSendFast(to, name, v, &err)) {
    luaL_pushfail(L);
    lua_pushstring(L, err ? err : "failed");
    return 2;
  }
  lua_pushboolean(L, 1);
  return 1;
}

// z2s.on_message([name,] function(from, name, value, ip)); nil removes it
int Z2S_luaOnMessage(lua_State* L) {
  const bool named = lua_type(L, 1) == LUA_TSTRING;
  if (named) checkText(L, 1, NAME_MAX_LEN, "z2s.on_message: name");
  const int fn = named ? 2 : 1;
  if (!lua_isnil(L, fn)) luaL_checktype(L, fn, LUA_TFUNCTION);

  pushTable(L, &s_handlers_key);
  if (named) lua_pushvalue(L, 1); else lua_pushboolean(L, 1);
  lua_pushvalue(L, fn);
  lua_rawset(L, -3);
  // still listening without any handler? then the sender is told "nobody"
  lua_pushnil(L);
  s_listening = lua_next(L, -2) != 0;

  if (!Z2S_linkHasKey()) {
    lua_pushboolean(L, 0);
    lua_pushstring(L, "no link key");
    return 2;
  }
  lua_pushboolean(L, 1);
  return 1;
}

bool Z2S_luaLinkDispatch(lua_State* L, const Z2S_LuaLinkItem* it) {
  if (!it) return false;

  if (it->is_result) {
    pushTable(L, &s_callbacks_key);
    lua_rawgeti(L, -1, it->id);
    lua_pushnil(L);
    lua_rawseti(L, -3, it->id);
    if (!lua_isfunction(L, -1)) { lua_pop(L, 2); return false; }
    const bool ok = it->result == Result::OK;
    lua_pushboolean(L, ok);
    if (ok) lua_pushnil(L); else lua_pushstring(L, resultText(it->result));
    lua_call(L, 2, 0);
    lua_pop(L, 1);
    return true;
  }

  // the handler of this name, otherwise the one for all names
  pushTable(L, &s_handlers_key);
  lua_pushstring(L, it->msg.name);
  if (lua_rawget(L, -2) != LUA_TFUNCTION) {
    lua_pop(L, 1);
    lua_pushboolean(L, 1);
    if (lua_rawget(L, -2) != LUA_TFUNCTION) { lua_pop(L, 2); return false; }
  }
  lua_pushstring(L, it->msg.from);
  lua_pushstring(L, it->msg.name);
  const Value& v = it->msg.value;
  switch (v.type) {
    case ValType::BOOL:   lua_pushboolean(L, v.b); break;
    case ValType::INT:    lua_pushinteger(L, v.i); break;
    case ValType::FLOAT:  lua_pushnumber(L, static_cast<lua_Number>(v.f)); break;
    case ValType::STRING: lua_pushlstring(L, v.s, v.slen); break;
    default:              lua_pushnil(L); break;
  }
  const uint8_t* a = reinterpret_cast<const uint8_t*>(&it->ip);   // network order
  lua_pushfstring(L, "%d.%d.%d.%d", a[0], a[1], a[2], a[3]);
  lua_call(L, 4, 0);
  lua_pop(L, 1);
  return true;
}

#endif  // Z2S_ENABLE_LUA
