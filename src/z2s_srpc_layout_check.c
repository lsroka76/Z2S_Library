// C side of the TsrpcParams C/C++ layout guard, see z2s_srpc_layout_check.h
#include "z2s_srpc_layout_check.h"

#ifdef Z2S_SRPC_LAYOUT_CHECK

_Static_assert(sizeof(TsrpcParams) == Z2S_SRPC_PARAMS_EXPECTED_SIZE,
               "TsrpcParams layout changed in supla-common/srpc.h (C view): "
               "update z2s_srpc_layout_check.h");

// Named after the layout C sees. The C++ side links against the name of the
// layout it sees; if they differ the link fails.
const unsigned char Z2S_SRPC_LAYOUT_SYMBOL = 1;

#endif  // Z2S_SRPC_LAYOUT_CHECK
