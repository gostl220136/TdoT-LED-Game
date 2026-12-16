#pragma once
#include "render_state.h"

void ledsBegin();
// Draw this board's strip (0 = master, 1 = slave) and push it to the LEDs.
void ledsRender(uint8_t myStrip, const RenderState& rs, uint32_t nowMs);
