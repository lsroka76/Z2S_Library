#pragma once
// mDNS stub: names from g_hosts, an answer takes 100 ms, a miss 'timeout'
#include <Arduino.h>
#include <map>
#include <string>
enum { MDNS_TYPE_A = 1, ESP_IPADDR_TYPE_V4 = 0 };
struct mdns_ip_addr_t { struct { struct { struct { uint32_t addr; } ip4; } u_addr; uint8_t type; } addr; mdns_ip_addr_t *next; };
struct mdns_result_t { mdns_ip_addr_t *addr; };
struct mdns_search_once_t { uint32_t ip, ready; };
extern std::map<std::string, uint32_t> g_hosts;
inline mdns_search_once_t *mdns_query_async_new(const char *n, const char *, const char *, uint16_t, uint32_t timeout, size_t, void *) {
  auto it = g_hosts.find(n); bool f = it != g_hosts.end();
  return new mdns_search_once_t{f ? it->second : 0, (uint32_t)millis() + (f ? 100 : timeout)};
}
inline bool mdns_query_async_get_results(mdns_search_once_t *s, uint32_t, mdns_result_t **r, uint8_t *) {
  if ((int32_t)(millis() - s->ready) < 0) return false;
  *r = nullptr;
  if (s->ip) { auto *a = new mdns_ip_addr_t(); a->addr.u_addr.ip4.addr = s->ip; a->addr.type = ESP_IPADDR_TYPE_V4; *r = new mdns_result_t{a}; }
  return true;
}
inline void mdns_query_results_free(mdns_result_t *r) { if (r) { delete r->addr; delete r; } }
inline int mdns_query_async_delete(mdns_search_once_t *s) { delete s; return 0; }
