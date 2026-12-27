#pragma once

#include <stddef.h>
#include <stdint.h>

#include <Z2S_sdk_features.h>

// SupLAN: direct links between Supla devices in the local network. The SDK does
// the work; Supla Cloud decides who may read or control what. This file keeps
// the switch, starts it and collects the status.
//
// Off (default): SuplaDevice starts with protocol 28 and the SDK allocates
// nothing for SupLAN. The switch is read once at boot.

#ifndef Z2S_ENABLE_SUPLAN
#define Z2S_ENABLE_SUPLAN Z2S_SDK_HAS_SUPLAN
#endif

#if Z2S_ENABLE_SUPLAN

// Saved switch. *failed: SupLAN was switched off because it could not start,
// or the gateway kept crashing with it.
bool Z2S_suplanEnabled(bool *failed = nullptr);

// Used from the next restart. false = not saved.
bool Z2S_suplanSetEnabled(bool enabled);

// True when this start uses SupLAN.
bool Z2S_suplanRunning();

// One line of plain text for the GUI and telnet; any task.
void Z2S_suplanStatusText(char *buf, size_t size);

// State of a remote SUPLA channel (local channel type) with its value, one
// line of plain text; any task. False = not such a channel.
bool Z2S_suplanRemoteText(uint8_t channel, char *buf, size_t size);

#endif

// Instead of SuplaDevice.begin(): with SupLAN when it is switched on. If it
// can't start, saves the switch as off and restarts.
void Z2S_suplaBegin();

// Loop task: refreshes the status.
void Z2S_suplanLoop();
