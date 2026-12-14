#ifndef SRC_Z2S_SDK_FEATURES_H_
#define SRC_Z2S_SDK_FEATURES_H_

/*****************************************************************************/
/*
 * supla-device feature detection. supla/version.h has only a string
 * (SUPLA_SHORT_VERSION), which the preprocessor can't compare, so features
 * are detected by macros that appeared together with them.
 *
 * Z2S_SDK_HAS_SUPLAN - SDK >= 26.12:
 *   Channel::setSupLanValidityTimeSec() / getSupLanValidityTimeSec(),
 *   ActionHandler::baselineState(), Condition::stateSource / baseline()
 */
/*****************************************************************************/

#include <supla-common/proto.h>

#if defined(SUPLA_SUPLAN_MIN_PROTO_VERSION)
  #define Z2S_SDK_HAS_SUPLAN 1
#else
  #define Z2S_SDK_HAS_SUPLAN 0
#endif

#endif  // SRC_Z2S_SDK_FEATURES_H_
