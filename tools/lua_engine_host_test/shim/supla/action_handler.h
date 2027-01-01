#pragma once
namespace Supla { struct ActionHandlerClient {}; struct ActionHandler { virtual ~ActionHandler() {} virtual void handleAction(int, int) = 0; }; }
