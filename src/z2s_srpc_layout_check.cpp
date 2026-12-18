// C++ side of the TsrpcParams C/C++ layout guard, see z2s_srpc_layout_check.h
#include "z2s_srpc_layout_check.h"

#ifdef Z2S_SRPC_LAYOUT_CHECK

static_assert(sizeof(TsrpcParams) == Z2S_SRPC_PARAMS_EXPECTED_SIZE,
              "TsrpcParams layout changed in supla-common/srpc.h (C++ view): "
              "update z2s_srpc_layout_check.h");

// Defined in z2s_srpc_layout_check.c only under the name of the layout C
// sees. "undefined reference to z2s_srpc_layout_with(out)_log_fields" here
// means C and C++ were built with different SUPLA_DISABLE_LOGS /
// SUPLA_SRPC_PACKET_LOG_ENABLED: pass the same defines to
// compiler.c.extra_flags and compiler.cpp.extra_flags.
extern "C" const unsigned char Z2S_SRPC_LAYOUT_SYMBOL;

// A constructor is kept by the linker (.init_array), so the reference
// survives --gc-sections and the mismatch cannot be optimised away.
__attribute__((constructor)) static void z2s_srpc_layout_check_ref() {
  (void)*(const volatile unsigned char *)&Z2S_SRPC_LAYOUT_SYMBOL;
}

#endif  // Z2S_SRPC_LAYOUT_CHECK
