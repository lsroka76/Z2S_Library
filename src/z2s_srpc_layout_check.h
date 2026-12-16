// Build-time guard: C and C++ must agree on supla-common's TsrpcParams.
//
// TsrpcParams (supla-common/srpc.h) has two extra fields (on_packet_sent,
// on_packet_received) when SRPC_WITH_PACKET_LOG_HOOKS is defined, and that
// depends on SUPLA_DISABLE_LOGS. srpc.c is C, SuplaSrpc is C++. If a define
// reaches only one language (1.8.36/1.8.37: -DSUPLA_DISABLE_LOGS only in
// compiler.cpp.extra_flags), the two sides see different struct layouts,
// srpc_init() reads user_params from the wrong offset and the Supla
// connection silently fails at run time.
//
// Two checks, used by z2s_srpc_layout_check.c (C) and .cpp (C++):
//  1. compile time, per language: sizeof(TsrpcParams) is the pointer count
//     this file expects (fails if supla-device changes the struct, so the
//     check gets updated instead of going blind);
//  2. link time, C vs C++: the C file defines a symbol named after its own
//     view of the hooks, the C++ file references the symbol named after its
//     view. A mismatch is an "undefined reference" link error.
#ifndef Z2S_SRPC_LAYOUT_CHECK_H_
#define Z2S_SRPC_LAYOUT_CHECK_H_

#if defined(__has_include)
#if __has_include(<supla-common/srpc.h>)
#define Z2S_SRPC_LAYOUT_CHECK 1
#endif
#endif

#ifdef Z2S_SRPC_LAYOUT_CHECK
#include <supla-common/srpc.h>

// data_read, data_write, on_remote_call_received, on_version_error,
// before_async_call, on_min_version_required, user_params
#define Z2S_SRPC_PARAMS_BASE_PTRS 7

#ifdef SRPC_WITH_PACKET_LOG_HOOKS
#define Z2S_SRPC_PARAMS_PTRS (Z2S_SRPC_PARAMS_BASE_PTRS + 2)
#define Z2S_SRPC_LAYOUT_SYMBOL z2s_srpc_layout_with_log_hooks
#else
#define Z2S_SRPC_PARAMS_PTRS Z2S_SRPC_PARAMS_BASE_PTRS
#define Z2S_SRPC_LAYOUT_SYMBOL z2s_srpc_layout_without_log_hooks
#endif

#define Z2S_SRPC_PARAMS_EXPECTED_SIZE (Z2S_SRPC_PARAMS_PTRS * sizeof(void *))

#endif  // Z2S_SRPC_LAYOUT_CHECK
#endif  // Z2S_SRPC_LAYOUT_CHECK_H_
