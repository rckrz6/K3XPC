// SDL3's gamepad API reports physical button positions and signed, down-positive stick axes.
#pragma once
#include "pad.h"
#include "sdl_motion.h"
#include <SDL3/SDL_gamepad.h>
#include <algorithm>
#include <cmath>

// SDL reports the type at runtime; no VID/PID or supported-device list is embedded here.
inline constexpr bool sdl_native_owned(SDL_GamepadType type) {
    return type == SDL_GAMEPAD_TYPE_XBOX360 || type == SDL_GAMEPAD_TYPE_XBOXONE ||
           type == SDL_GAMEPAD_TYPE_PS4 || type == SDL_GAMEPAD_TYPE_PS5 ||
           type == SDL_GAMEPAD_TYPE_STEAM;
}
inline constexpr bool sdl_switch_layout(SDL_GamepadType type) {
    return type == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO || type == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR;
}

template <class Button, class Axis>
PadState sdl_map_pad(Button b, Axis a) {
    PadState p;
    const auto stick = [&](SDL_GamepadAxis axis) { return uint8_t((int(a(axis)) + 32768) >> 8); };
    const auto trigger = [&](SDL_GamepadAxis axis) { return uint8_t(std::clamp(int(a(axis)), 0, 32767) * 255 / 32767); };
    p.lx = stick(SDL_GAMEPAD_AXIS_LEFTX); p.ly = stick(SDL_GAMEPAD_AXIS_LEFTY);
    p.rx = stick(SDL_GAMEPAD_AXIS_RIGHTX); p.ry = stick(SDL_GAMEPAD_AXIS_RIGHTY);
    p.l2 = trigger(SDL_GAMEPAD_AXIS_LEFT_TRIGGER); p.r2 = trigger(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
    // SDL maps the Ultimate 2's additional shoulders and rear buttons to four paddle slots.
    p.extra_button = b(SDL_GAMEPAD_BUTTON_LEFT_PADDLE1) || b(SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1) ||
                     b(SDL_GAMEPAD_BUTTON_LEFT_PADDLE2) || b(SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2) ||
                     b(SDL_GAMEPAD_BUTTON_MISC2) || b(SDL_GAMEPAD_BUTTON_MISC3);
    p.d1 = uint8_t(b(SDL_GAMEPAD_BUTTON_BACK) | b(SDL_GAMEPAD_BUTTON_LEFT_STICK) << 1 |
                   b(SDL_GAMEPAD_BUTTON_RIGHT_STICK) << 2 | b(SDL_GAMEPAD_BUTTON_START) << 3 |
                   b(SDL_GAMEPAD_BUTTON_DPAD_UP) << 4 | b(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) << 5 |
                   b(SDL_GAMEPAD_BUTTON_DPAD_DOWN) << 6 | b(SDL_GAMEPAD_BUTTON_DPAD_LEFT) << 7);
    p.d2 = uint8_t((p.l2 > 30) | (p.r2 > 30) << 1 |
                   b(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) << 2 | b(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) << 3 |
                   b(SDL_GAMEPAD_BUTTON_NORTH) << 4 | b(SDL_GAMEPAD_BUTTON_EAST) << 5 |
                   b(SDL_GAMEPAD_BUTTON_SOUTH) << 6 | b(SDL_GAMEPAD_BUTTON_WEST) << 7);
    return p;
}

// SDL uses m/s^2 and rad/s; PS3 uses 113 units per g and 123 per 90 deg/s.
inline bool sdl_map_motion(PadState& p, const float acc[3], const float gyro[3]) {
    if (!sdl_motion_valid(acc, gyro)) return false;
    const auto axis = [](float v) { return uint16_t(std::lround(std::clamp(512.0f + v, 0.0f, 1023.0f))); };
    p.sx = axis(-113.0f * acc[0] / 9.80665f); p.sy = axis(-113.0f * acc[1] / 9.80665f); p.sz = axis(-113.0f * acc[2] / 9.80665f);
    p.sg = axis(-123.0f * gyro[1] / 1.57079632679f); p.motion = true; return true;
}
