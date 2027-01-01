// Controller-free mapping tests; no SDL DLL or import library needed.
#include "../../runtime/src/sdl_pad_map.h"
#include "../../runtime/src/pad_prompts.h"
#include "../../runtime/src/port_settings.h"
#include <limits>
#include <array>
#include <cstdio>

int main() {
    std::array<bool, SDL_GAMEPAD_BUTTON_COUNT> buttons{};
    std::array<int, SDL_GAMEPAD_AXIS_COUNT> axes{};
    const auto read = [&] {
        return sdl_map_pad([&](SDL_GamepadButton b) { return buttons[b]; },
                           [&](SDL_GamepadAxis a) { return axes[a]; });
    };
    unsigned failed = 0;
    auto check = [&](bool condition, const char* what) {
        if (!condition) { std::fprintf(stderr, "FAIL: %s\n", what); ++failed; }
    };
    check(pad_icon_override(0) == -1 && pad_icon_override(1) == 2 &&
          pad_icon_override(2) == 0 && pad_icon_override(3) == 3 &&
          pad_icon_override(-1) == -1 && pad_icon_override(99) == -1, "button icon preference");
    auto p = read();
    for (int first : {0, 2, 3, 5}) {
        check(!split_pad_prompts(first, -1).mixed() && !split_pad_prompts(-1, first).mixed(), "one controller");
        for (int second : {0, 2, 3, 5}) {
            const auto pair = split_pad_prompts(first, second);
            check(pair.mixed() == (first != second), "split-screen layout detection");
            if (!pair.mixed()) continue;
            check(pair.mode(0) == first && pair.mode(1) == second, "per-player layout");
            check(pair.extra != 0 && pair.redirect(0, first) != pair.redirect(1, second), "only alternate player redirected");
            check(!pair.redirect(0, 1) && !pair.redirect(1, 1), "keep keyboard prompts");
        }
    }
    check(!p.d1 && !p.d2 && p.lx == 128 && p.ly == 128 && p.rx == 128 && p.ry == 128 &&
          !p.l2 && !p.r2 && !p.motion, "neutral axes, buttons, and sensors");
    for (auto extra : {SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1,
                       SDL_GAMEPAD_BUTTON_LEFT_PADDLE2, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2,
                       SDL_GAMEPAD_BUTTON_MISC2, SDL_GAMEPAD_BUTTON_MISC3}) {
        buttons[extra] = true;
        p = read();
        check(p.extra_button && !p.d1 && !p.d2, "extra input stays outside cellPad");
        buttons[extra] = false;
        check(!read().extra_button, "extra released");
    }
    const SDL_GamepadButton d1[] = {SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_LEFT_STICK,
        SDL_GAMEPAD_BUTTON_RIGHT_STICK, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_DPAD_UP,
        SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT};
    for (int i = 0; i < 8; ++i) {
        buttons[d1[i]] = true; p = read();
        check(p.d1 == (1 << i) && p.d2 == 0, "digital byte one bit");
        buttons[d1[i]] = false;
    }
    const SDL_GamepadButton d2[] = {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
        SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_WEST};
    for (int i = 0; i < 6; ++i) {
        buttons[d2[i]] = true; p = read();
        check(p.d2 == (1 << (i + 2)) && p.d1 == 0, "digital byte two button bit");
        buttons[d2[i]] = false;
    }
    check(sdl_native_owned(SDL_GAMEPAD_TYPE_XBOX360) && sdl_native_owned(SDL_GAMEPAD_TYPE_XBOXONE) &&
          sdl_native_owned(SDL_GAMEPAD_TYPE_PS4) && sdl_native_owned(SDL_GAMEPAD_TYPE_PS5) &&
          sdl_native_owned(SDL_GAMEPAD_TYPE_STEAM), "native routing");
    check(!sdl_native_owned(SDL_GAMEPAD_TYPE_STANDARD) && !sdl_native_owned(SDL_GAMEPAD_TYPE_UNKNOWN) &&
          !sdl_native_owned(SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO) && !sdl_native_owned(SDL_GAMEPAD_TYPE_PS3), "SDL fallback routing");
    check(sdl_switch_layout(SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO) &&
          sdl_switch_layout(SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR) &&
          !sdl_switch_layout(SDL_GAMEPAD_TYPE_STANDARD), "Nintendo layout selection");
    const float acc[] = {0.0f, 9.80665f, 0.0f}, gyro[] = {0.0f, 1.57079632679f, 0.0f};
    check(sdl_map_motion(p, acc, gyro) && p.motion && p.sx == 512 && p.sy == 399 && p.sz == 512 && p.sg == 389, "SDL sensor conversion");
    p = read();
    const float no_acc[] = {0, 0, 0}, bad_gyro[] = {0, std::numeric_limits<float>::quiet_NaN(), 0};
    check(!sdl_map_motion(p, no_acc, gyro) && !p.motion, "no accelerometer sample");
    check(!sdl_map_motion(p, acc, bad_gyro) && !p.motion, "invalid sensor sample");
    GyroSense* sense = nullptr;
    sdl_feed_gyro(sense, no_acc, gyro, 0);
    sdl_feed_gyro(sense, acc, bad_gyro, 0);
    check(!sense, "no aim source for uninitialized or invalid sensor data");
    for (int i = 0; i <= 250; ++i) sdl_feed_gyro(sense, acc, gyro, i / 250.0);
    double right = 0, up = 0;
    check(gyro_way(1, right, up) && std::abs(right + 90.) < .01 && std::abs(up) < .01,
          "one second of positive SDL yaw turns left 90 degrees");
    const float pitch[] = {1.57079632679f, 0, 0};
    gyro_world = true;
    GyroSense* reconnected = nullptr;
    sdl_feed_gyro(reconnected, acc, pitch, 2.);
    double start_right, start_up;
    gyro_way(2., start_right, start_up);
    for (int i = 1; i <= 10; ++i) sdl_feed_gyro(reconnected, acc, pitch, 2. + i / 250.);
    gyro_way(2.04, right, up);
    check(reconnected != sense && std::abs(right - start_right) < .01 && std::abs(up - start_up - 3.6) < .01,
          "world-space pitch after reconnect keeps the previous turn");
    gyro_world = false;
    PadTriggerGate gate;
    axes[SDL_GAMEPAD_AXIS_LEFT_TRIGGER] = 4500;
    axes[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] = 5100;
    p = read(); gate.apply(p, 15);
    check((p.d2 & 3) == 2 && p.l2 == 0 && p.r2 > 0, "use game threshold on both SDL triggers");
    axes[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] = 4500;
    p = read(); gate.apply(p, 15);
    check((p.d2 & 3) == 2, "only previously held SDL trigger remains pressed");
    p = read(); gate.apply(p, 60);
    check(!(p.d2 & 3) && !p.l2 && !p.r2, "changing threshold clears held triggers");
    axes[SDL_GAMEPAD_AXIS_LEFTX] = -32768;
    axes[SDL_GAMEPAD_AXIS_LEFTY] = -32768;
    axes[SDL_GAMEPAD_AXIS_RIGHTX] = 32767;
    axes[SDL_GAMEPAD_AXIS_RIGHTY] = 32767;
    axes[SDL_GAMEPAD_AXIS_LEFT_TRIGGER] = 32767;
    axes[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] = 32767;
    p = read();
    check(p.lx == 0 && p.ly == 0 && p.rx == 255 && p.ry == 255, "stick endpoints and Y direction");
    check(p.l2 == 255 && p.r2 == 255 && p.d2 == 3, "full triggers and digital bits");
    axes[SDL_GAMEPAD_AXIS_LEFT_TRIGGER] = -32768;
    axes[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] = 3800;
    p = read();
    check(p.l2 == 0 && p.r2 < 31 && p.d2 == 0, "trigger clamp and dead threshold");
    std::printf("%s\n", failed ? "SDL pad mapping failed" : "SDL pad mapping passed");
    return failed ? 1 : 0;
}
