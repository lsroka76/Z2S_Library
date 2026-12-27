#ifndef Z2S_SUPLAN_REMOTE_H_
#define Z2S_SUPLAN_REMOTE_H_

#include <Z2S_sdk_features.h>

#if Z2S_SDK_HAS_SUPLAN

#include <supla/channels/remote_channel.h>

#include "Z2S_local_action_handlers.h"
#include "Z2S_remote_action.h"

namespace Supla {

// Local element for a channel of another SUPLA device, by its Cloud ID.
// Not a channel in Supla, like a logic gate: usable in actions, Lua,
// notifications and on the display. The source says what it may do: read,
// control over the LAN, or receive the events of a button.
//
// Everything here runs in the loop task, except snapshot(), accessStatus(),
// checking() and handleAction(): the SDK's view of a remote channel must not
// be read from another task, so each loop pass copies it.
class Z2S_SupLanRemote : public LocalActionHandler, public Z2S_Core {

 public:

  // saved as the local channel function
  enum Source : uint8_t { SOURCE_LAN = 1, SOURCE_SERVER = 2,
                          SOURCE_LAN_CONTROL = 3, SOURCE_LAN_BUTTON = 4 };

  Z2S_SupLanRemote();
  ~Z2S_SupLanRemote();

  uint32_t getCloudId() { return getZ2SChannel()->user_data_1; }
  bool isServerSource() { return getZ2SLocalChannelFunc() == SOURCE_SERVER; }

  bool canControl() { return getZ2SLocalChannelFunc() == SOURCE_LAN_CONTROL; }
  bool isButton() { return getZ2SLocalChannelFunc() == SOURCE_LAN_BUTTON; }

  // Saves and uses it. false = not a possible ID (0 = none).
  bool setCloudId(uint32_t cloud_id);

  // After the ID or the source changed. Actions stay.
  void applySettings();

  // Sends the events; conditions are added to it too.
  ChannelHandle *getHandle();

  // Caller holds SuplaDevice's TimerAccessMutex, or is the loop task.
  const Z2S_Remote::Snapshot &snapshot() const { return _snapshot; }

  ChannelAccessStatus accessStatus() const { return _status; }

  // New ID or source: the status and the value are still of the old one
  bool checking() const { return _status_ms == 0; }

  void iterateAlways() override;
  // From any task: the command is sent in the next loop pass. a, b: see Op.
  // false = not with this source, or too many commands.
  bool send(Z2S_Remote::Op op, int32_t a = 0, int16_t b = 0);
  void handleAction(int event, int action) override;

 private:
  void replaceHandle(ChannelHandle *handle);

  struct Request {
    Z2S_Remote::Op op;
    int16_t        b;
    int32_t        a;
  };
  void sendCommand(const Request &request);

  static constexpr uint8_t QUEUE_SIZE = 8;
  Request _queue[QUEUE_SIZE] = {};
  volatile uint8_t _queued = 0;

  ChannelHandle *_handle = nullptr;
  Z2S_Remote::Snapshot _snapshot;
  // the value after the last command, for the next relative one
  static constexpr uint32_t EXPECTED_MS = 1500;
  Z2S_Remote::Snapshot _expected;
  uint32_t _expected_ms = 0;
  volatile ChannelAccessStatus _status = ChannelAccessStatus::INVALID;
  volatile uint32_t _status_ms = 0;
};

}  // namespace Supla

#endif  // Z2S_SDK_HAS_SUPLAN
#endif  // Z2S_SUPLAN_REMOTE_H_
