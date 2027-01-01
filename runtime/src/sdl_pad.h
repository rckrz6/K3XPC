// Windows SDL3 gamepad backend. Xbox and PlayStation keep their native backends.
#pragma once
#include "pad.h"

void sdl_pad_start(); // call on the main thread before the launcher
void sdl_pad_shutdown();
// Pass the current number of native pads when assigning ports or routing rumble.
int sdl_pad_count(int native_count = -1);
bool sdl_pad_switch_layout(int index);
// The layout and out.motion describe the same sample, even during hotplug.
bool sdl_pad_read(int index, PadState& out, bool* switch_layout = nullptr, int threshold = 0);
bool sdl_pad_rumble(int index, uint8_t small_motor, uint8_t large_motor);
void sdl_pad_stop_rumble();

struct SdlPadSession {
    SdlPadSession() { sdl_pad_start(); }
    ~SdlPadSession() { sdl_pad_shutdown(); }
    SdlPadSession(const SdlPadSession&) = delete;
    SdlPadSession& operator=(const SdlPadSession&) = delete;
};
