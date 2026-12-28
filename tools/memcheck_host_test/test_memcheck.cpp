// Host test of the element list check (z2s_memcheck_core.h)
#include <cstdio>
#include <set>

#include "../../examples/Z2S_Gateway/z2s_memcheck_core.h"

using namespace Z2S_MemCheck;

struct Node { uintptr_t vtable; Node *next; };

struct FakeMemory {
  std::set<uintptr_t> objects, vtables;
  bool isObject(uintptr_t p) const { return objects.count(p); }
  bool isVtable(uintptr_t v) const { return vtables.count(v); }
  uintptr_t vtableOf(uintptr_t p) const { return ((Node *)p)->vtable; }
  uintptr_t nextOf(uintptr_t p) const { return (uintptr_t)((Node *)p)->next; }
};

static int failed = 0;
#define CHECK(x) do { if (!(x)) { failed++; printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

struct Setup {
  Node n[4] = {{100, &n[1]}, {200, &n[2]}, {300, nullptr}, {400, nullptr}};
  FakeMemory memory;
  ElementList<FakeMemory, 8> list;
  Finding f;
  Setup() {
    for (auto &x : n) memory.objects.insert((uintptr_t)&x);
    memory.vtables = {100, 200, 300, 400};
  }
  bool check() { return list.check(memory, (uintptr_t)&n[0], f); }
};

int main() {
  { Setup s;                                    // healthy, stable
    CHECK(s.check()); CHECK(s.list.count() == 3); CHECK(s.list.changes() == 3);
    CHECK(s.check()); CHECK(s.list.changes() == 3); }
  { Setup s; s.check(); s.list.setChannel(1, 12); // crash 1: garbage vtable
    s.n[1].vtable = 0xbaaaa8aa;
    CHECK(!s.check()); CHECK(s.f.damage == DAMAGE_VTABLE); CHECK(s.f.index == 1);
    CHECK(s.f.channel == 12); CHECK(s.f.expected.vtable == 200);
    CHECK(s.f.vtable == 0xbaaaa8aa); CHECK(s.f.previous == (uintptr_t)&s.n[0]); }
  { Setup s; s.check(); s.n[1].next = (Node *)0x3c281ff0;  // bad pointer
    CHECK(!s.check()); CHECK(s.f.damage == DAMAGE_POINTER); CHECK(s.f.index == 2);
    CHECK(s.f.element == 0x3c281ff0);
    CHECK(s.f.expected.element == (uintptr_t)&s.n[2]); }
  { Setup s; s.check(); s.n[2].next = &s.n[3];  // added
    CHECK(s.check()); CHECK(s.list.count() == 4);
    s.n[0].next = &s.n[2];                      // deleted
    CHECK(s.check()); CHECK(s.list.count() == 3);
    CHECK(s.list.at(1).vtable == 300); CHECK(s.list.at(1).channel == NO_CHANNEL); }
  { Setup s; s.check(); s.list.setChannel(2, 5); s.n[2].vtable = 400;  // constructed
    CHECK(s.check()); CHECK(s.list.at(2).vtable == 400); CHECK(s.list.at(2).channel == 5); }
  { Setup s; s.n[2].next = &s.n[0];             // loop in the list: must end
    CHECK(s.check()); CHECK(s.list.count() == 8); }
  { Setup s; CHECK(s.list.check(s.memory, 0, s.f)); CHECK(s.list.count() == 0); }
  printf(failed ? "%d FAILED\n" : "all passed\n", failed);
  return failed ? 1 : 0;
}
