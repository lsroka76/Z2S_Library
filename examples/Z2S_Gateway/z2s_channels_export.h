#pragma once

// GET /channels.csv - list of all Supla channels of the gateway (number,
// name, type, function, current value, source device), for writing Lua
// scripts with an AI assistant. Streamed row by row: no buffer for the whole
// file, so the RAM cost does not depend on the number of channels.

class AsyncWebServer;

void Z2S_registerChannelsExportRoute(AsyncWebServer *server);
