#include "z2s_link_web_gui.h"

#include <Arduino.h>
#include <cstdio>
#include <cstring>

#include "Z2S_ESPUI.h"
#include "z2s_link.h"
#include "z2s_remote_link.h"
#include "z2s_share.h"

namespace {

constexpr uint32_t REFRESH_MS = 1000;

// setElementStyle() keeps the pointer
constexpr const char* STYLE_STATUS =
    "text-align:left;font-family:monospace;font-size:12px;white-space:pre-wrap;"
    "border-left:3px solid #3b82f6;background:transparent;";

uint16_t    s_panel    = Control::noParent;
uint16_t    s_key_text = Control::noParent;
uint16_t    s_old_tcp  = Control::noParent;
uint16_t    s_control  = Control::noParent;
uint32_t    s_refresh_ms = 0;
const char* s_note     = nullptr;    // answer to the last button

// The text control only keeps the typed key; the Save button takes it over.
void onKeyText(BasicControl* /*sender*/, int /*type*/, void* /*param*/) {}

void onSaveKey(BasicControl* /*sender*/, int type, void* /*param*/) {
  if (type != B_UP) return;
  BasicControl* c = ESPUI.getControl(s_key_text);
  const char* key = c ? c->getValueCstr() : "";
  const size_t n = strlen(key);
  if (n < Z2S_LINK_KEY_MIN || n > Z2S_LINK_KEY_MAX) {
    s_note = "NOT SAVED: the key needs 12-63 characters";
  } else {
    s_note = Z2S_linkSetKey(key) ? "Key saved" : "NOT SAVED: flash write failed";
  }
  ESPUI.updateText(s_key_text, "");       // never shown again
  Z2S_loopLinkWebGUI(true);
}

void onRemoveKey(BasicControl* /*sender*/, int type, void* /*param*/) {
  if (type != B_UP) return;
  s_note = Z2S_linkSetKey(nullptr) ? "Key removed" : "NOT REMOVED: flash write failed";
  ESPUI.updateText(s_key_text, "");
  Z2S_loopLinkWebGUI(true);
}

void onOldTcp(BasicControl* /*sender*/, int type, void* /*param*/) {
  if (type != S_ACTIVE && type != S_INACTIVE) return;
  const bool on = (type == S_ACTIVE);
  if (!Z2S_setOldCommandsAllowed(on)) {
    s_note = "NOT SAVED: flash write failed";
    ESPUI.updateSwitcher(s_old_tcp, Z2S_oldCommandsAllowed());
  }
  Z2S_loopLinkWebGUI(true);
}

void onControl(BasicControl* /*sender*/, int type, void* /*param*/) {
  if (type != S_ACTIVE && type != S_INACTIVE) return;
  if (!Z2S_setShareControlAllowed(type == S_ACTIVE)) {
    s_note = "NOT SAVED: flash write failed";
    ESPUI.updateSwitcher(s_control, Z2S_shareControlAllowed());
  }
  Z2S_loopLinkWebGUI(true);
}

}  // namespace

void Z2S_buildLinkWebGUI(uint16_t tab) {
  s_panel = ESPUI.addControl(
      Control::Type::Label, "Gateway Link", "", Control::Color::Dark, tab);
  ESPUI.setPanelWide(s_panel, true);
  ESPUI.setElementStyle(s_panel, STYLE_STATUS);
  s_key_text = ESPUI.addControl(
      Control::Type::Text, "Link key (12-63 characters, the same on every gateway)", "",
      Control::Color::Dark, s_panel, onKeyText);
  ESPUI.addControl(
      Control::Type::Button, "Link key", "Save key", Control::Color::Dark,
      s_panel, onSaveKey);
  ESPUI.addControl(
      Control::Type::Button, "Link key", "Remove key", Control::Color::Dark,
      s_panel, onRemoveKey);
  s_old_tcp = ESPUI.addControl(
      Control::Type::Switcher, "Accept old TCP commands",
      static_cast<long int>(Z2S_oldCommandsAllowed() ? 1 : 0),
      Control::Color::Dark, s_panel, onOldTcp);
  s_control = ESPUI.addControl(
      Control::Type::Switcher, "Allow control from the display of other gateways",
      static_cast<long int>(Z2S_shareControlAllowed() ? 1 : 0),
      Control::Color::Dark, s_panel, onControl);
  Z2S_loopLinkWebGUI(true);
}

void Z2S_loopLinkWebGUI(bool force) {
  if (s_panel == Control::noParent) return;
  const uint32_t now = millis();
  if (!force && now - s_refresh_ms < REFRESH_MS) return;
  s_refresh_ms = now;

  Z2S_LinkStatus ls{};
  Z2S_linkGetStatus(ls);
  char buf[400];
  snprintf(buf, sizeof(buf),
           "Remote relays, temperature/humidity and Lua messages between gateways\n"
           "Key:      %s\n"
           "Link:     %s\n"
           "Old TCP:  %s\n"
           "Control:  %s\n"
           "Sent:     %lu ok | %lu failed | %u waiting\n"
           "Received: %lu | %lu with a wrong key%s%s",
           ls.has_key ? "set" : "not set (only the old TCP commands are sent)",
           ls.open ? "listening on UDP port 1235" : "off",
           Z2S_oldCommandsAllowed() ? "commands accepted on port 1234" : "off",
           Z2S_shareControlAllowed() ? "other gateways' displays may switch channels here"
                                     : "not allowed from other gateways' displays",
           static_cast<unsigned long>(ls.stats.sent),
           static_cast<unsigned long>(ls.stats.failed),
           static_cast<unsigned>(ls.pending),
           static_cast<unsigned long>(ls.stats.received),
           static_cast<unsigned long>(ls.stats.bad),
           s_note ? "\n" : "", s_note ? s_note : "");
  ESPUI.updateControlValue(s_panel, buf);   // skips an unchanged text
}
