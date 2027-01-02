#include "z2s_channels_export.h"

#include <cctype>
#include <cstring>
#include <memory>

#include <ESPAsyncWebServer.h>

#include <ZigbeeGateway.h>
#include <SuplaDevice.h>
#include <supla/auto_lock.h>
#include <supla/sensor/general_purpose_channel_base.h>

#include <Z2S_common.h>
#include <Z2S_control/Z2S_local_action_handlers.h>

#include "z2s_devices_table.h"
#include "z2s_device_local_action_handler.h"
#include "z2s_channel_value.h"
#include "z2s_version_info.h"
#include "z2s_lua_bindings.h"

// z2s_web_gui.cpp
const char *getSuplaChannelTypeName(int32_t channelType);
const char *getSuplaChannelFuncName(int32_t channelType, int32_t channelFunc);

/*****************************************************************************/

namespace {

// One CSV row is built here and copied out in as many pieces as the TCP
// window allows. Longest row: 2 x 32 B names (quotes doubled worst case
// ~130 B) + type/function names + numbers - well under 512 B.
constexpr size_t kRowSize = 512;

// How long the network task may wait for the Zigbee lock per row. On a
// timeout the chunk is retried (RESPONSE_TRY_AGAIN) - async_tcp is never
// blocked for long.
constexpr uint32_t kZbLockWaitMs = 20;

enum ExportStage : uint8_t {
  STAGE_HEADER = 0,
  STAGE_CHANNELS,
  STAGE_GATEWAY_EVENTS,
  STAGE_DONE
};

struct ExportState {
  uint8_t  stage        = STAGE_HEADER;
  uint8_t  header_line  = 0;
  uint16_t core_pos     = 0;    // next position in Z2S_Cores
  uint16_t row_len      = 0;
  uint16_t row_sent     = 0;
  char     row[kRowSize];
};

/*****************************************************************************/

struct RowWriter {
  char  *buf;
  size_t size;
  size_t len = 0;

  RowWriter(char *b, size_t s) : buf(b), size(s) { buf[0] = 0; }

  void raw(const char *s) {
    while (s && *s && (len + 1 < size)) buf[len++] = *s++;
    buf[len] = 0;
  }

  void printf(const char *fmt, ...) __attribute__((format(printf, 2, 3))) {
    if (len + 1 >= size) return;
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(buf + len, size - len, fmt, args);
    va_end(args);
    if (n > 0) len += ((size_t)n < size - len) ? n : (size - len - 1);
  }

  // CSV text field: always quoted, quotes doubled, line breaks dropped
  void quoted(const char *s) {
    raw("\"");
    while (s && *s && (len + 3 < size)) {
      char c = *s++;
      if (c == '"') buf[len++] = '"';
      if (c == '\r' || c == '\n') c = ' ';
      buf[len++] = c;
    }
    buf[len] = 0;
    raw("\"");
  }

  void sep() { raw(","); }
  void end() { raw("\r\n"); }
};

/*****************************************************************************/

// Fixed point, no float printf: async_tcp has a small stack on the C6
void writeNumber(RowWriter &w, float value, uint8_t decimals) {

  static const int32_t kScale[] = {1, 10, 100, 1000};
  if (decimals > 3) decimals = 3;

  int64_t scaled = llroundf(value * kScale[decimals]);
  bool neg = scaled < 0;
  if (neg) scaled = -scaled;

  int64_t whole = scaled / kScale[decimals];
  int32_t frac  = static_cast<int32_t>(scaled % kScale[decimals]);

  if (decimals == 0)
    w.printf("%s%lld", neg ? "-" : "", (long long)whole);
  else
    w.printf("%s%lld.%0*ld", neg ? "-" : "", (long long)whole,
             (int)decimals, (long)frac);
}

void writeValue(RowWriter &w, const Z2S_ValSnapshot &v, uint8_t decimals) {

  switch (v.kind) {
    case Z2S_ValKind::BOOL:   w.raw(v.u.b ? "true" : "false"); break;
    case Z2S_ValKind::INT:    w.printf("%ld", (long)v.u.i); break;
    case Z2S_ValKind::NUMBER: writeNumber(w, v.u.f, decimals); break;
    default: break;  // nil -> empty field
  }
}

/*****************************************************************************/

// Static part of a row, copied while the channel list is locked
struct ChannelInfo {
  uint8_t  channel;
  int16_t  index;
  int32_t  type;
  uint32_t func;
  uint8_t  local_type;
  uint16_t short_addr;
  uint8_t  endpoint;
  int8_t   sub_id;
  char     name[SUPLA_CHANNEL_NAME_MAX_SIZE];
  char     source[64];
};

void copyChannelInfo(Z2S_Core *core, ChannelInfo &ci) {

  z2s_device_params_t *p = core->getZ2SChannel();

  ci.channel    = p->Supla_channel;
  ci.index      = core->getZ2SChannelIndex();
  ci.type       = p->Supla_channel_type;
  ci.func       = p->Supla_channel_func;
  ci.local_type = p->local_channel_type;
  ci.short_addr = p->short_addr;
  ci.endpoint   = p->endpoint;
  ci.sub_id     = p->sub_id;

  strncpy(ci.name, p->Supla_channel_name, sizeof(ci.name) - 1);
  ci.name[sizeof(ci.name) - 1] = 0;

  if (p->local_channel_type)
    snprintf(ci.source, sizeof(ci.source), "local: %s",
             getZ2SDeviceLocalActionHandlerTypeName(p));
  else if (p->Zb_device_id < Z2S_DEVICES_MAX_NUMBER)
    snprintf(ci.source, sizeof(ci.source), "zigbee: %s %s",
             core->getZbDeviceManufacturerName(),
             core->getZbDeviceModelName());
  else
    snprintf(ci.source, sizeof(ci.source), "virtual");
}

/*****************************************************************************/

// Unit of the default z2s.get() value, and the second value worth showing
struct ValueHint {
  const char *unit      = "";
  const char *field2    = nullptr;  // z2s.get(ch, field2)
  const char *unit2     = "";
  uint8_t     decimals  = 2;
};

ValueHint valueHint(int32_t type) {

  ValueHint h;

  switch (type) {
    case SUPLA_CHANNELTYPE_THERMOMETER:
      h.unit = "C"; break;
    case SUPLA_CHANNELTYPE_HUMIDITYANDTEMPSENSOR:
      h.unit = "C"; h.field2 = "humidity"; h.unit2 = "%"; break;
    case SUPLA_CHANNELTYPE_PRESSURESENSOR:
      h.unit = "hPa"; break;
    case SUPLA_CHANNELTYPE_HVAC:
      h.unit = "C (heat setpoint)"; h.field2 = "mode"; break;
    case SUPLA_CHANNELTYPE_ELECTRICITY_METER:
      h.unit = "W"; h.field2 = "energy"; h.unit2 = "kWh"; h.decimals = 1; break;
    case SUPLA_CHANNELTYPE_DIMMER:
    case SUPLA_CHANNELTYPE_RGBLEDCONTROLLER:
    case SUPLA_CHANNELTYPE_DIMMERANDRGBLED:
      h.unit = "%"; break;
    default:
      break;
  }
  return h;
}

// GPM unit as configured in Cloud (before + after value)
void writeGpmUnit(RowWriter &w, uint8_t channel) {

  char before[SUPLA_GENERAL_PURPOSE_UNIT_SIZE] = {};
  char after[SUPLA_GENERAL_PURPOSE_UNIT_SIZE]  = {};
  {
    Supla::AutoLock lock(SuplaDevice.getTimerAccessMutex());
    auto *el = Z2S_Core::getSuplaElementByChannelNumber(channel);
    auto *ch = el ? el->getChannel() : nullptr;
    if (ch && ((ch->getChannelType() == SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT) ||
               (ch->getChannelType() == SUPLA_CHANNELTYPE_GENERAL_PURPOSE_METER))) {
      auto *gpm = static_cast<Supla::Sensor::GeneralPurposeChannelBase *>(el);
      gpm->getUnitBeforeValue(before);
      gpm->getUnitAfterValue(after);
    }
  }
  before[sizeof(before) - 1] = 0;
  after[sizeof(after) - 1]   = 0;

  char unit[2 * SUPLA_GENERAL_PURPOSE_UNIT_SIZE + 2];
  snprintf(unit, sizeof(unit), "%s%s%s", before, (*before && *after) ? " " : "", after);
  w.quoted(unit);
}

/*****************************************************************************/

void buildChannelRow(RowWriter &w, const ChannelInfo &ci) {

  bool has_channel = (ci.type > 0);

  w.printf("%u", ci.channel);                 w.sep();
  w.quoted(ci.name);                           w.sep();
  w.quoted(has_channel ? getSuplaChannelTypeName(ci.type) : "no Supla channel");
  w.sep();
  w.quoted(has_channel ? getSuplaChannelFuncName(ci.type, ci.func) : "");
  w.sep();
  w.printf("%lu", (unsigned long)ci.func);     w.sep();

  // values at download time (each read takes the SDK timer mutex itself)
  ValueHint h = valueHint(ci.type);

  writeValue(w, Z2S_readChannelValue(ci.channel, nullptr, 0), h.decimals);
  w.sep();
  if ((ci.type == SUPLA_CHANNELTYPE_GENERAL_PURPOSE_MEASUREMENT) ||
      (ci.type == SUPLA_CHANNELTYPE_GENERAL_PURPOSE_METER))
    writeGpmUnit(w, ci.channel);
  else
    w.quoted(h.unit);
  w.sep();

  if (h.field2) {
    w.quoted(h.field2);                        w.sep();
    writeValue(w, Z2S_readChannelValue(ci.channel, h.field2, 0), h.decimals);
    w.sep();
    w.quoted(h.unit2);                         w.sep();
  } else {
    w.raw(",,,");
  }

  writeValue(w, Z2S_readChannelValue(ci.channel, "online", 0), 0);  w.sep();
  writeValue(w, Z2S_readChannelValue(ci.channel, "battery", 0), 0); w.sep();

  w.quoted(ci.source);                         w.sep();
  if (ci.local_type)
    w.raw(",,,");
  else
    w.printf("0x%04X,%u,%d,", ci.short_addr, ci.endpoint, ci.sub_id);
  w.printf("%d", ci.index);
  w.end();
}

/*****************************************************************************/

void buildHeaderLine(RowWriter &w, uint8_t line, bool &more) {

  more = true;

  switch (line) {
    case 0:
      w.raw("\xEF\xBB\xBF");  // UTF-8 BOM: Polish names show right in Excel
      w.raw("# Z2S gateway channel list, gateway \"");
      w.raw(GatewayMDNSLocalName);
      w.raw("\", firmware " Z2S_VERSION);
#if defined(USE_GEMINI_PROTOCOL_HOST)
      w.raw(" (ESP32-S3 host)");
#elif defined(CONFIG_IDF_TARGET_ESP32C6)
      w.raw(" (ESP32-C6 standalone)");
#endif
      w.printf(", uptime %lu s", (unsigned long)(millis() / 1000));
      w.end();
      return;

    case 1:
#if Z2S_ENABLE_LUA
      w.raw("# Lua: z2s.* functions in this firmware:");
      for (size_t i = 0; ; i++) {
        const char *name = Z2S_LuaBridge::functionName(i);
        if (!name) break;
        w.raw(i ? ", " : " ");
        w.raw(name);
      }
#if !Z2S_LUA_LEAN
      w.raw(", settings, on_setting, storage.get, storage.set, storage.save, json.decode, json.encode, json.array");
#endif
      w.raw("; from the prelude: on, window, at; constant z2s.GATEWAY");
#else
      w.raw("# Lua: not included in this firmware");
#endif
      w.end();
      return;

    case 2:
      w.raw("# Use the 'channel' column in z2s.get(channel [, field]) and z2s.on(channel, ...)."
            " Fields per channel type: Lua API reference, section 'Reading channels'.");
      w.end();
      return;

    case 3:
      w.raw("# 'value' = z2s.get(channel), 'field2'/'value2' = z2s.get(channel, field2),"
            " read when this file was made. Empty = no reading yet.");
      w.end();
      return;

    case 4:
      w.raw("channel,name,type,function,function_id,value,unit,field2,value2,"
            "unit2,online,battery,source,short_addr,endpoint,sub_id,index");
      w.end();
      more = false;
      return;
  }
  more = false;
}

/*****************************************************************************/

// Builds the next row into state.row. Returns false when the Zigbee lock was
// busy (try again later); sets STAGE_DONE when there is nothing left.
bool buildNextRow(ExportState &st) {

  RowWriter w(st.row, sizeof(st.row));

  switch (st.stage) {

    case STAGE_HEADER: {
      bool more;
      buildHeaderLine(w, st.header_line++, more);
      if (!more) st.stage = STAGE_CHANNELS;
      break;
    }

    case STAGE_CHANNELS: {
      // Z2S_Cores is changed in the loop task under the Zigbee lock
      // (Z2S_addZ2SDevice): hold it only while the static part is copied.
      bool zb_locked = Zigbee.started();
      if (zb_locked && !esp_zb_lock_acquire(pdMS_TO_TICKS(kZbLockWaitMs)))
        return false;

      ChannelInfo ci;
      bool have_row = false;

      if (st.core_pos < Z2S_Cores.size()) {
        copyChannelInfo(Z2S_Cores[st.core_pos], ci);
        st.core_pos++;
        have_row = true;
      }

      if (zb_locked)
        esp_zb_lock_release();

      if (have_row)
        buildChannelRow(w, ci);
      else
        st.stage = STAGE_GATEWAY_EVENTS;
      break;
    }

    case STAGE_GATEWAY_EVENTS:
      w.printf("%u", GATEWAY_EVENTS_CHANNEL_NUMBER);
      w.raw(",\"Gateway events\",\"z2s.GATEWAY - gateway events, not a Supla channel\""
            ",,,,,,,,true,,\"gateway\",,,,");
      w.end();
      st.stage = STAGE_DONE;
      break;

    default:
      st.stage = STAGE_DONE;
      break;
  }

  st.row_len  = w.len;
  st.row_sent = 0;
  return true;
}

}  // namespace

/*****************************************************************************/

void Z2S_addDownloadName(AsyncWebServerResponse *response, const char *prefix,
                         const char *extension) {

  // filename= is ASCII only (other bytes -> '_'); filename* (RFC 5987) keeps
  // Polish letters.
  char ascii_name[sizeof(GatewayMDNSLocalName)];
  char utf8_pct[3 * sizeof(GatewayMDNSLocalName)];
  size_t a = 0, u = 0;
  for (const char *p = GatewayMDNSLocalName;
       *p && (a + 1 < sizeof(ascii_name)); p++) {
    uint8_t c = (uint8_t)*p;
    bool safe = isalnum(c) || (c == '-') || (c == '_');
    ascii_name[a++] = safe ? (char)c : '_';
    if (safe)
      utf8_pct[u++] = (char)c;
    else
      u += snprintf(utf8_pct + u, sizeof(utf8_pct) - u, "%%%02X", c);
  }
  ascii_name[a] = 0;
  utf8_pct[u]   = 0;

  char disp_hdr[128];
  snprintf(disp_hdr, sizeof(disp_hdr),
           "attachment; filename=\"%s%s%s\"; filename*=UTF-8''%s%s%s",
           prefix, ascii_name, extension, prefix, utf8_pct, extension);
  response->addHeader("Content-Disposition", disp_hdr);
  response->addHeader("Cache-Control", "no-store");
}

/*****************************************************************************/

void Z2S_registerChannelsExportRoute(AsyncWebServer *server) {

  server->on("/channels.csv", HTTP_GET, [](AsyncWebServerRequest *request) {

    // ~560 B per running download, freed with the response
    auto st = std::make_shared<ExportState>();

    AsyncWebServerResponse *response = request->beginChunkedResponse(
      "text/csv; charset=utf-8",
      [st](uint8_t *buffer, size_t maxLen, size_t index) -> size_t {

        (void)index;
        size_t out = 0;

        while (out < maxLen) {

          if (st->row_sent >= st->row_len) {

            if (st->stage == STAGE_DONE) break;

            if (!buildNextRow(*st)) {
              // Zigbee lock busy: send what we have, or ask to be called again
              return out ? out : RESPONSE_TRY_AGAIN;
            }
            continue;
          }

          size_t n = st->row_len - st->row_sent;
          if (n > maxLen - out) n = maxLen - out;
          memcpy(buffer + out, st->row + st->row_sent, n);
          st->row_sent += n;
          out += n;
        }
        return out;  // 0 = end of file
      });

    Z2S_addDownloadName(response, "z2s_channels_", ".csv");
    request->send(response);
  });
}
