#include <LittleFS.h>
#include <esp_task_wdt.h>
#include <functional>
#include "z2s_lua_storage.h"
#include "z2s_lua_library.cpp"   // the test resets its state for a "restart"

extern "C" void z2s_lua_write(const char*, size_t) {}   // the Lua console

SemaphoreHandle_t saveMutex = nullptr;
static StaticSemaphore_t s_fs_mtx;
bool _restart_scheduled = false;

using namespace Z2S_LuaLib;
typedef std::string Str;
typedef std::map<std::string, Bytes> Files;

static int g_checks = 0;
#define CHECK(c) do { ++g_checks; if (!(c)) { \
  printf("FAILED line %d: %s\n", __LINE__, #c); exit(1); } } while (0)

static const Str DIR = "/z2s_gateway/";
static const size_t MAX = Z2S_LUA_LEAN ? 12 * 1024 : 256 * 1024;

static void restart() {
  g_cut = -1;
  g_dead = false;
  free(s);
  s = nullptr;
  s_ready = false;
  s_mtx = nullptr;
  s_mtx_buf = {};
  s_fs_mtx = {};
  saveMutex = &s_fs_mtx;
  begin(MAX);
  CHECK(s_ready);
}
static void wipe() { g_files.clear(); g_total = 4 * 1024 * 1024; restart(); }

static Str readCrc(const Str& f) {
  size_t n = Z2S_getFileSizeWithCRC(f.c_str());
  Str t(n, '\0');
  return n && Z2S_loadFileWithCRC(f.c_str(), (uint8_t*)&t[0], n) ? t : "";
}
// what the engine would start: the file, else its .bak
static Str runs() {
  Str t = readCrc(RUNNING_FILE);
  return t.empty() ? readCrc(RUNNING_BAK) : t;
}
static Str text(uint8_t slot) {
  Text t;
  return load(slot, t) == Res::OK ? Str(t.c_str(), t.size()) : Str("<none>");
}
static uint8_t byName(const Str& n) {
  Entry e;
  for (uint8_t i = 1; i <= SLOTS; ++i) if (entry(i, e) && e.used && n == e.name) return i;
  return 0;
}
static uint8_t put(const Str& n, const Str& t) {
  uint8_t id = 0;
  CHECK(add(n.c_str(), t.data(), t.size(), id) == Res::OK);
  return id;
}
static Running now() { Running r; CHECK(running(r)); return r; }
// what firmware before 1.9.64 does on Save
static void oldFirmwareSave(const Str& t) {
  Z2S_saveFileWithCRCAndBackup(RUNNING_FILE, (const uint8_t*)t.data(), t.size(), RUNNING_BAK);
}
static bool noTmp() {
  for (auto& f : g_files) if (f.first.find("lua_") != Str::npos &&
                              f.first.find(".tmp") != Str::npos &&
                              f.first.find("active") == Str::npos) return false;
  return true;
}

// Runs op with a power cut at its 1st, 2nd, ... change; after() checks what a
// restart finds. Ends when op gets through.
static int cuts(const char* what, const std::function<void()>& op,
                const std::function<void()>& after) {
  const Files start = g_files;
  int n = 0;
  for (long k = 1;; ++k) {
    g_files = start;
    restart();
    g_cut = k;
    bool cut = false;
    try { op(); } catch (PowerCut&) { cut = true; }
    restart();
    CHECK(noTmp());
    after();
    if (!cut) break;
    ++n;
  }
  printf("  %-34s %d power cuts\n", what, n);
  CHECK(n > 0);
  return n;
}

static void normalUse() {
  wipe();
  CHECK(!now().exists);
  CHECK(byName("My script") == 0);

  // first start after the update: the script joins the library
  oldFirmwareSave("print('old')");
  restart();
  uint8_t mine = byName("My script");
  CHECK(mine && now().slot == mine && text(mine) == "print('old')" && runs() == "print('old')");
  long c = g_changes;
  restart();
  CHECK(g_changes == c);                       // and a restart writes nothing

  uint8_t w = put("Pogoda \xC5\x82\xC3\xB3\xC5\xBC\xC5\xBC", "weather()");
  CHECK(runs() == "print('old')");
  CHECK(setRunning(w) == Res::OK);
  CHECK(runs() == "weather()" && now().slot == w);
  CHECK(readCrc(RUNNING_BAK).empty());         // no way back to the other script
  c = g_changes;
  CHECK(setRunning(w) == Res::OK && g_changes == c);   // restart: no flash write

  // Save without Run, then Run
  CHECK(save(w, "weather(2)", 10) == Res::OK);
  CHECK(runs() == "weather()" && now().slot == w && now().len != 10);
  restart();
  CHECK(now().slot == w && runs() == "weather()");
  CHECK(setRunning(w) == Res::OK && runs() == "weather(2)");
  CHECK(readCrc(RUNNING_BAK) == "weather()");  // the same script, one version back

  // the address without an id: running script + its entry
  CHECK(saveRunning("weather(3)", 10) == Res::OK);
  CHECK(text(w) == "weather(3)" && runs() == "weather(3)" && now().slot == w);

  CHECK(rename(w, "Pogoda") == Res::OK && byName("Pogoda") == w && text(w) == "weather(3)");
  CHECK(rename(w, "My script") == Res::NAME_TAKEN);
  uint8_t cp = 0;
  CHECK(copy(w, "Pogoda", cp) == Res::NAME_TAKEN);
  CHECK(copy(w, "Pogoda 2", cp) == Res::OK && text(cp) == "weather(3)");
  restart();
  CHECK(byName("Pogoda") == w && byName("Pogoda 2") == cp && now().slot == w);

  CHECK(remove(w) == Res::IS_RUNNING);
  CHECK(deleteRunning() && runs().empty() && !now().exists);
  CHECK(remove(w) == Res::OK && !byName("Pogoda"));
  restart();
  CHECK(!now().exists && runs().empty() && byName("My script") && byName("Pogoda 2"));
  CHECK(remove(w) == Res::NOT_FOUND && load(w, *std::make_unique<Text>()) == Res::NOT_FOUND);
}

static void namesAndLimits() {
  wipe();
  uint8_t id = 0;
  for (const char* bad : {"", " a", "a ", "a\nb", "\x7F", "\xC5", "\xC5z", "\xFF",
                          "12345678901234567890123456789012"}) {
    CHECK(add(bad, "x=1", 3, id) == Res::BAD_NAME);
  }
  CHECK(add("1234567890123456789012345678901", "x=1", 3, id) == Res::OK);
  CHECK(add("a \"quoted\" \\ name", "x=1", 3, id) == Res::OK);
  CHECK(add("e", "", 0, id) == Res::BAD_SIZE);
  Str big(MAX, 'x');
  CHECK(add("big", big.data(), MAX, id) == Res::OK && text(id) == big);
  CHECK(add("bigger", (big + "x").data(), MAX + 1, id) == Res::BAD_SIZE);
  CHECK(setRunning(id) == Res::OK && runs() == big);
  for (int i = 3; i < SLOTS; ++i) put("s" + std::to_string(i), "x=" + std::to_string(i));
  CHECK(add("one more", "x=1", 3, id) == Res::FULL);
  CHECK(setRunning(0) == Res::NOT_FOUND && setRunning(SLOTS + 1) == Res::NOT_FOUND);

  // little space: a save keeps the reserve, a script that doesn't grow is fine
  wipe();
  Str t(8000, 'y');
  uint8_t a = put("a", t);
  g_total = fsUsed() + fsReserve() + 4096;
  CHECK(add("b", t.data(), t.size(), id) == Res::NO_SPACE);
  CHECK(add("c", "x=1", 3, id) == Res::OK);
  CHECK(save(a, t.data(), 7990) == Res::OK);
  Str longer(12000, 'z');
  CHECK(save(a, longer.data(), longer.size()) == Res::NO_SPACE && text(a).size() == 7990);
  CHECK(setRunning(a) == Res::OK);             // the reserve may be used to run
  // no space at all: nothing is lost
  g_total = fsUsed() + 4096;
  CHECK(setRunning(id) == Res::NO_SPACE && runs() == text(a));
  CHECK(rename(a, "new name") == Res::NO_SPACE && byName("a") == a);
}

static void otherFirmwareAndDamage() {
  // edited by older firmware: kept apart, and not lost on a switch
  wipe();
  uint8_t a = put("A", "a()"), b = put("B", "b()");
  CHECK(setRunning(a) == Res::OK);
  oldFirmwareSave("a(new)");
  restart();
  CHECK(now().exists && now().slot == 0 && text(0) == "a(new)" && text(a) == "a()");
  CHECK(setRunning(b) == Res::OK && runs() == "b()");
  CHECK(text(byName("My script")) == "a(new)");
  // "Add to library"
  oldFirmwareSave("c()");
  restart();
  uint8_t c = 0;
  CHECK(copy(0, "C", c) == Res::OK && now().slot == c);
  // no place for it: the switch is refused
  oldFirmwareSave("d()");
  restart();
  uint8_t id;
  for (int i = 0; ; ++i) if (add(("n" + std::to_string(i)).c_str(), "x", 1, id) != Res::OK) break;
  CHECK(setRunning(a) == Res::KEEP_FAILED && runs() == "d()" && now().slot == 0);
  CHECK(remove(c) == Res::OK && setRunning(a) == Res::OK && text(byName("My script 2")) == "d()");

  // damaged running file: back from the library, although a .bak exists
  CHECK(save(a, "a(2)", 4) == Res::OK && setRunning(a) == Res::OK);
  CHECK(readCrc(RUNNING_BAK) == "a()");
  g_files[DIR + RUNNING_FILE][18] ^= 1;
  restart();
  CHECK(readCrc(RUNNING_FILE) == "a(2)" && now().slot == a);
  g_files.erase(DIR + RUNNING_FILE);
  restart();
  CHECK(readCrc(RUNNING_FILE) == "a(2)" && now().slot == a);
  // damaged library file: shown, deletable, nothing else affected
  g_files[DIR + SlotFile(b).name][70 % g_files[DIR + SlotFile(b).name].size()] ^= 1;
  restart();
  CHECK(text(b) == "<none>" && setRunning(b) == Res::DAMAGED && runs() == "a(2)");
  g_files[DIR + SlotFile(b).name].resize(20);
  restart();
  Entry e;
  CHECK(entry(b, e) && e.used && e.damaged);
  CHECK(remove(b) == Res::OK && entry(b, e) && !e.used);
  // both damaged: the .bak is still there for the engine
  g_files[DIR + SlotFile(a).name][64] ^= 1;
  g_files[DIR + RUNNING_FILE][16] ^= 1;
  Z2S_saveFileWithCRC(RUNNING_BAK, (const uint8_t*)"a()", 3);
  restart();
  CHECK(runs() == "a()");
}

#if !Z2S_LUA_LEAN
// Files over 64 KB are written in steps, with the file system free in between.
static int  g_pauses = 0;
static bool g_stop   = false;                  // a restart begins in the first pause
static void otherTask() {
  ++g_pauses;
  CHECK(!s_fs_mtx.taken);
  const uint8_t n = static_cast<uint8_t>(g_pauses);
  CHECK(Z2S_saveFileWithCRC("other.z2s", &n, 1));
  if (g_stop) g_files.erase(DIR + SlotFile(1).name + ".tmp");
}

static void bigScripts() {
  wipe();
  Str A(MAX, 'a'), B(MAX - 5000, 'b');
  for (size_t i = 0; i < MAX; i += 7) A[i] = static_cast<char>('0' + i % 10);
  g_other_task = otherTask;
  g_pauses     = 0;
  const long fed = g_wdt_resets;
  uint8_t a = put("A", A);
  CHECK(a == 1 && text(a) == A && g_pauses == 8 && g_wdt_resets - fed == 9);
  CHECK(setRunning(a) == Res::OK && runs() == A);
  CHECK(readCrc("other.z2s") == Str(1, static_cast<char>(g_pauses)));
  const int before = g_pauses;
  CHECK(put("limit", Str(64 * 1024 - 48, 'x')) && g_pauses == before);   // not a big file

  // the .tmp is gone after the pause: the save fails, the old file stays
  g_stop = true;
  CHECK(save(a, B.data(), B.size()) == Res::IO_ERROR && text(a) == A && runs() == A);
  g_stop = false;
  g_other_task = nullptr;

  cuts("Save & Run, big script", [&] {
    CHECK(save(a, B.data(), B.size()) == Res::OK && setRunning(a) == Res::OK);
  }, [&] {
    CHECK(text(a) == A || text(a) == B);
    CHECK((runs() == A || (runs() == B && text(a) == B)) && now().slot == a);
  });

  // 1.5 MB of LittleFS (8 MB flash) with 200 KB of other files: one script of
  // the full size can be added, run and saved again, with its .bak and bytecode
  wipe();
  g_total = 0x180000;
  g_files[DIR + "devices"] = Bytes(200 * 1024);
  uint8_t id = 0;
  CHECK(add("A", A.data(), A.size(), a) == Res::OK && setRunning(a) == Res::OK);
  g_files[DIR + "lua_script_v1.bc"] = Bytes(200 * 1024);
  for (int i = 0; i < 3; ++i) {
    A[0] ^= 1;
    CHECK(save(a, A.data(), A.size()) == Res::OK && setRunning(a) == Res::OK && runs() == A);
  }
  CHECK(add("second", A.data(), A.size(), id) == Res::NO_SPACE);
}
#endif

static void powerCuts() {
  wipe();
  const Str A(5000, 'a'), B(6000, 'b'), A2(5500, 'A');
  uint8_t a = put("A", A), b = put("B", B);
  CHECK(setRunning(a) == Res::OK);
  const Files base = g_files;
  auto others = [&] { CHECK(text(b) == B && byName("B") == b); };

  cuts("switch A -> B", [&] { CHECK(setRunning(b) == Res::OK); }, [&] {
    others();
    CHECK(text(a) == A);
    CHECK((runs() == A && now().slot == a) || (runs() == B && now().slot == b));
    CHECK(setRunning(b) == Res::OK && runs() == B && now().slot == b);
  });

  g_files = base; restart();
  cuts("Save", [&] { CHECK(save(a, A2.data(), A2.size()) == Res::OK); }, [&] {
    others();
    CHECK(text(a) == A || text(a) == A2);
    CHECK(runs() == A && now().slot == a);
  });

  g_files = base; restart();
  cuts("Save & Run", [&] {
    CHECK(save(a, A2.data(), A2.size()) == Res::OK && setRunning(a) == Res::OK);
  }, [&] {
    others();
    CHECK(text(a) == A || text(a) == A2);
    CHECK((runs() == A || (runs() == A2 && text(a) == A2)) && now().slot == a);
  });

  g_files = base; restart();
  cuts("save without an id", [&] {
    CHECK(saveRunning(A2.data(), A2.size()) == Res::OK);
  }, [&] {
    others();
    CHECK((runs() == A || runs() == A2) && now().slot == a);
  });

  g_files = base; restart();
  cuts("rename", [&] { CHECK(rename(a, "New") == Res::OK); }, [&] {
    others();
    CHECK(text(a) == A && (byName("A") == a || byName("New") == a) && now().slot == a);
  });

  g_files = base; restart();
  cuts("copy", [&] { uint8_t c; CHECK(copy(b, "B 2", c) == Res::OK); }, [&] {
    others();
    CHECK(text(a) == A && runs() == A && now().slot == a);
    CHECK(!byName("B 2") || text(byName("B 2")) == B);
  });

  g_files = base; restart();
  cuts("delete the running script", [&] {
    CHECK(deleteRunning() && remove(a) == Res::OK);
  }, [&] {
    others();
    CHECK(byName("A") ? text(a) == A : runs().empty());
    CHECK(runs() == A || (runs().empty() && !now().exists));
  });

#if !Z2S_LUA_LEAN
  // what the running script stored goes into the library with it, whole or not at all
  const Str V = "stored values";
  auto stored = [](uint8_t slot) { return readCrc(Str("lua_st_0") + char('0' + slot) + ".z2s"); };
  auto store  = [&](uint8_t slot) {
    CHECK(Z2S_saveFileWithCRC((Str("lua_st_0") + char('0' + slot) + ".z2s").c_str(),
                              (const uint8_t*)V.data(), V.size()));
  };
  g_files = base;
  oldFirmwareSave(A2);
  restart();
  store(0);
  store(a);
  cuts("switch, with stored values", [&] { CHECK(setRunning(b) == Res::OK); }, [&] {
    const uint8_t mine = byName("My script");
    CHECK(stored(a) == V && stored(mine) == V);           // mine = 0: not in the library yet
    CHECK(!mine || stored(0).empty());
  });
  g_files = base; restart();
  store(a); store(b);
  cuts("delete, with stored values", [&] { CHECK(remove(b) == Res::OK); }, [&] {
    CHECK(stored(a) == V && stored(b) == (byName("B") ? V : ""));
  });
#endif

  g_files = base;
  oldFirmwareSave(A2);
  restart();
  cuts("switch, running one not in library", [&] { CHECK(setRunning(b) == Res::OK); }, [&] {
    others();
    CHECK(text(a) == A);
    CHECK(runs() == A2 || (runs() == B && now().slot == b && text(byName("My script")) == A2));
  });

  g_files.clear();
  oldFirmwareSave(A);
  oldFirmwareSave(A2);
  {
    const Files start = g_files;
    int n = 0;
    for (long k = 1;; ++k, ++n) {                 // the first start itself
      g_files = start;
      free(s); s = nullptr; s_ready = false; s_mtx = nullptr; s_mtx_buf = {}; s_fs_mtx = {};
      g_cut = k; g_dead = false;
      bool cut = false;
      try { begin(MAX); } catch (PowerCut&) { cut = true; }
      restart();
      CHECK(runs() == A2 && now().slot && text(now().slot) == A2);
      CHECK(!byName("My script 2"));
      if (!cut) break;
    }
    printf("  %-34s %d power cuts\n", "first start with a library", n);
  }
}

// Merge & Run: the scripts that run together
static std::vector<uint8_t> set() {             // the running one first
  uint8_t m[SLOTS];
  std::vector<uint8_t> v;
  if (now().exists) v.push_back(now().slot);
  const uint8_t n = merged(m);
  v.insert(v.end(), m, m + n);
  return v;
}
typedef std::vector<uint8_t> Set;

static void mergedScripts() {
  wipe();
  const Str A(5000, 'a'), B(6000, 'b'), C(3000, 'c');
  uint8_t a = put("A", A), b = put("B", B), c = put("C", C), d = put("D", "d()");
  CHECK(merge(b) == Res::NOT_FOUND);            // nothing runs
  CHECK(setRunning(a) == Res::OK && !isMerged(a) && unmerge(a) == Res::NOT_MERGED);
  CHECK(merge(a) == Res::IS_RUNNING && merge(0) == Res::NOT_FOUND);
  CHECK(merge(b) == Res::OK && merge(c) == Res::OK && merge(c) == Res::OK);
  CHECK(set() == Set({a, b, c}) && isMerged(a) && isMerged(c) && !isMerged(d));
  restart();
  CHECK(set() == Set({a, b, c}) && runs() == A);
  CHECK(remove(b) == Res::IS_RUNNING && remove(a) == Res::IS_RUNNING);

  // Restart of one of them, also with new text: the set stays
  long w = g_changes;
  CHECK(setRunning(b) == Res::OK && set() == Set({a, b, c}) && g_changes == w);
  CHECK(save(a, "a(2)", 4) == Res::OK && runs() == A);
  CHECK(setRunning(c) == Res::OK && runs() == "a(2)" && set() == Set({a, b, c}));
  CHECK(save(a, A.data(), A.size()) == Res::OK && setRunning(a) == Res::OK);

  // taking out: a middle one, then the first
  g_files[DIR + CacheFile(b).name] = Bytes(100);
  g_files[DIR + CacheFile(c).name] = Bytes(100);
  CHECK(unmerge(b) == Res::OK && set() == Set({a, c}) && !g_files.count(DIR + CacheFile(b).name));
  CHECK(unmerge(b) == Res::NOT_MERGED);
  CHECK(merge(b) == Res::OK && set() == Set({a, c, b}));
  CHECK(unmerge(a) == Res::OK && set() == Set({c, b}) && runs() == C);
  CHECK(!g_files.count(DIR + CacheFile(c).name));
  CHECK(remove(a) == Res::OK);
  restart();
  CHECK(set() == Set({c, b}) && runs() == C);
  CHECK(unmerge(c) == Res::OK && set() == Set({b}) && !isMerged(b) && runs() == B);
  CHECK(!g_files.count(DIR + MERGED_FILE));

  // Run another one: it runs alone. Delete the running one: nothing is left
  CHECK(merge(c) == Res::OK && setRunning(d) == Res::OK && set() == Set({d}));
  CHECK(merge(c) == Res::OK && deleteRunning() && set().empty());
  restart();
  CHECK(set().empty() && !g_files.count(DIR + MERGED_FILE));

  // a running script that is not in the library is added to it
  CHECK(setRunning(c) == Res::OK);
  oldFirmwareSave("old()");
  restart();
  CHECK(now().slot == 0 && merge(c) == Res::OK);
  CHECK(text(now().slot) == "old()" && set() == Set({byName("My script"), c}));
  // ... and older firmware that starts another script ends the set
  oldFirmwareSave("older()");
  restart();
  CHECK(now().slot == 0 && set() == Set({0}));

  // all slots, damaged files
  wipe();
  for (int i = 0; i < SLOTS; ++i) put("s" + std::to_string(i), "x=" + std::to_string(i));
  CHECK(setRunning(3) == Res::OK);
  for (uint8_t i = 1; i <= SLOTS; ++i) CHECK(merge(i) == (i == 3 ? Res::IS_RUNNING : Res::OK));
  restart();
  CHECK(set().size() == SLOTS);
  CHECK(unmerge(3) == Res::OK && set().size() == SLOTS - 1 && now().slot == 1);
  g_files[DIR + SlotFile(2).name][64] ^= 1;
  CHECK(unmerge(4) == Res::OK);
  restart();
  CHECK(set().size() == SLOTS - 2u);
  g_files[DIR + MERGED_FILE][20] ^= 1;
  restart();
  CHECK(set() == Set({1}) && runs() == "x=0");

  // power cuts
  wipe();
  a = put("A", A); b = put("B", B); c = put("C", C);
  CHECK(setRunning(a) == Res::OK);
  cuts("merge", [&] { CHECK(merge(b) == Res::OK); }, [&] {
    CHECK(runs() == A && (set() == Set({a}) || set() == Set({a, b})));
  });
  CHECK(merge(c) == Res::OK);
  Files base = g_files;
  cuts("unmerge", [&] { CHECK(unmerge(c) == Res::OK); }, [&] {
    CHECK(runs() == A && (set() == Set({a, b, c}) || set() == Set({a, b})));
  });
  g_files = base; restart();
  cuts("unmerge the first", [&] { CHECK(unmerge(a) == Res::OK); }, [&] {
    CHECK((runs() == A && now().slot == a && set().size() == 3) || (runs() == B && set() == Set({b, c})));
    CHECK(text(a) == A && text(b) == B && text(c) == C);
  });
  g_files = base; restart();
  put("D", "d()");
  cuts("run another one alone", [&] { CHECK(setRunning(byName("D")) == Res::OK); }, [&] {
    CHECK(runs() == A ? set() == Set({a, b, c}) || set() == Set({a}) : runs() == "d()" && set().size() == 1);
  });
}

int main() {
  normalUse();
  mergedScripts();
  namesAndLimits();
  otherFirmwareAndDamage();
  powerCuts();
#if !Z2S_LUA_LEAN
  bigScripts();
#endif
  free(s);
  printf("OK, %d checks\n", g_checks);
  return 0;
}
