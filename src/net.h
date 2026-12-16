#pragma once
#include <stdint.h>

#include "protocol.h"
#include "render_state.h"

// Master side: opens the Wi-Fi access point, sends frames, collects the
// slave's button presses.
namespace master_net {
void begin();
void poll();
bool linkUp();
// Number of new slave button presses since the last call.
uint32_t takeSlavePresses();
void sendFrame(const FrameMsg& msg);
}  // namespace master_net

// Slave side: joins the access point, receives frames, reports presses.
namespace slave_net {
void begin();
void poll();
bool linkUp();
void countPress();
void sendStatusIfDue();
// Render state from the latest frame (linkUp = false if it is too old).
RenderState state();
}  // namespace slave_net
