#include "z2s_dns_clear.h"

#include <string.h>
#include <WiFi.h>
#include <lwip/dns.h>
#include <lwip/err.h>
#include <lwip/ip_addr.h>
#include <lwip/priv/tcpip_priv.h>

// Not a real host, never asked for in DNS
static const char CLEAR_NAME[] = "z2s-dns-clear.invalid";

// ESP-IDF calls this hook at the start of every getaddrinfo(), its own default
// (weak) version answers 0 = go on with the lookup. It is called before the
// lookup takes the lwIP lock, so Z2S_dnsClear() may hold that lock, which can't
// be taken twice. It has to answer for CLEAR_NAME: a lookup that goes on while
// the lock is held would stand still forever.
extern "C" int lwip_hook_netconn_external_resolve(
  const char *name, ip_addr_t *addr, u8_t addrtype, err_t *err) {

  if (strcmp(name, CLEAR_NAME) != 0) return 0;
  ip_addr_set_loopback(addrtype == LWIP_DNS_ADDRTYPE_IPV6, addr);
  *err = ERR_OK;
  return 1;
}

void Z2S_dnsClear() {

#ifdef CONFIG_LWIP_TCPIP_CORE_LOCKING
  const bool lock = !sys_thread_tcpip(LWIP_CORE_LOCK_QUERY_HOLDER);
  if (lock) LOCK_TCPIP_CORE();
#endif
  IPAddress ip;
  WiFi.hostByName(CLEAR_NAME, ip);
#ifdef CONFIG_LWIP_TCPIP_CORE_LOCKING
  if (lock) UNLOCK_TCPIP_CORE();
#endif
}
