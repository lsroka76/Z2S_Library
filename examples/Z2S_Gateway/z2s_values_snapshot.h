#ifndef Z2S_VALUES_SNAPSHOT_H_
#define Z2S_VALUES_SNAPSHOT_H_

#include <stdint.h>

/*****************************************************************************/
/*
 * Last T/H/GPM values, and the heating state / valve opening of Zigbee
 * thermostats (at most 10 minutes), kept over a planned restart.
 *
 * Save: once, just before a planned restart. Every SuplaDevice soft restart
 * (GUI restart, /restart, web OTA, Supla Cloud restart, config mode timeout,
 * restart on connection failure) reports STATUS_SOFTWARE_RESET, and the
 * gateway's status handler (Z2S_Gateway.ino) saves the snapshot there,
 * before it closes LittleFS. Also saved when Supla config mode is entered
 * at runtime. Z2S_saveValuesSnapshot() can be called directly as well
 * (e.g. before a planned power-off).
 * Not covered: power loss, crashes/WDT, filesystem OTA (LittleFS unmounted
 * at its start), POST /restart?force=1 and direct ESP.restart() calls.
 *
 * Restore: Z2S_loadValuesSnapshot() between Z2S_initSuplaChannels() and
 * Z2S_initSuplaActions(), so no ON_CHANGE listener sees the restored value.
 * The file is deleted right after reading - it is used once.
 */
/*****************************************************************************/

#define Z2S_VALUES_SNAPSHOT_REASON_RESTART    1
#define Z2S_VALUES_SNAPSHOT_REASON_SHUTDOWN   2
#define Z2S_VALUES_SNAPSHOT_REASON_OTHER      3

bool Z2S_saveValuesSnapshot(uint8_t reason);

void Z2S_loadValuesSnapshot();

// Number of channels restored at the last boot (GUI / telnet info)
uint16_t Z2S_getRestoredValuesCount();

// Restart without a snapshot ("start clean", e.g. telnet state storage reset):
// blocks the save for this boot and deletes an existing snapshot file.
void Z2S_skipValuesSnapshot();

#endif  // Z2S_VALUES_SNAPSHOT_H_
