#pragma once
// Linux sockets; every simulated gateway binds its own 127.0.0.x address
#include <arpa/inet.h>
#include <netinet/in.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>
extern uint32_t g_bind_ip;   // host order
#undef INADDR_ANY
#define INADDR_ANY g_bind_ip
