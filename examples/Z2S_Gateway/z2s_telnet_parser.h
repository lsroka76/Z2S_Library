#ifndef Z2S_TELNET_PARSER_H_
#define Z2S_TELNET_PARSER_H_

#include <SuplaDevice.h>
#include <supla/storage/eeprom.h>
#include <supla/storage/littlefs_config.h>
#include <supla/channels/channel.h>
#include <Z2S_custom_actions_events.h>
//#include <supla/events.h>

#include "z2s_devices_table.h"
#include "z2s_version_info.h"
#include "z2s_web_gui.h"
#include "z2s_little_fs.h"
#include "task_info.h"

void Z2S_onTelnetCmd(
  char *cmd, uint8_t params_number, char **param);

#endif // Z2S_TELNET_PARSER_H_
