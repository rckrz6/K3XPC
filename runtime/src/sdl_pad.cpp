#include "sdl_pad.h"

#ifdef KZ_SDL3_PADS
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <SDL3/SDL.h>
#include "sdl_pad_map.h"
#include "port_settings.h"
#include <algorithm>
#include <mutex>
#include <iterator>
#include <cstdlib>
#include <cstdio>
#include <string>
#include <vector>

namespace {
// Use the SDK declarations for ABI/calling conventions, but never link to an SDL import library.
#define SDL_API_LIST(X) \
    X(SDL_Init) X(SDL_Quit) X(SDL_SetHintWithPriority) X(SDL_SetGamepadEventsEnabled) X(SDL_SetJoystickEventsEnabled) \
    X(SDL_UpdateGamepads) X(SDL_GetGamepads) X(SDL_GetRealGamepadTypeForID) \
    X(SDL_OpenGamepad) X(SDL_CloseGamepad) X(SDL_GamepadConnected) \
    X(SDL_GetGamepadButton) X(SDL_GetGamepadAxis) X(SDL_RumbleGamepad) X(SDL_free) \
    X(SDL_GetGamepadButtonLabel) X(SDL_GamepadHasSensor) X(SDL_SetGamepadSensorEnabled) X(SDL_GetGamepadSensorData)
struct Api {
#define DECLARE(name) decltype(&::name) name = nullptr;
    SDL_API_LIST(DECLARE)
#undef DECLARE
    bool bind(HMODULE dll) {
#define LOAD(name) name = reinterpret_cast<decltype(name)>(GetProcAddress(dll, #name)); if (!name) return false;
        SDL_API_LIST(LOAD)
#undef LOAD
        return true;
    }
};
#undef SDL_API_LIST

struct Device {
    SDL_JoystickID id;
    SDL_Gamepad* pad;
    bool switch_layout;
    bool sensors_enabled = false;
    uint8_t small_motor = 0, large_motor = 0;
    ULONGLONG next_rumble = 0;
    PadTriggerGate triggers{};
};
std::mutex mutex;
Api api;
HMODULE module = nullptr;
std::vector<Device> devices;
int native_ports = -1;
ULONGLONG next_scan = 0;

// A bounded rumble effect is renewed while the game is polling. On disconnect or shutdown
// no motor can remain on indefinitely even if a stop command is lost.
bool send_rumble(Device& d, ULONGLONG now) {
    const bool ok = api.SDL_RumbleGamepad(d.pad, Uint16(d.large_motor * 257), Uint16(d.small_motor ? 65535 : 0),
                         (d.large_motor || d.small_motor) ? 1000 : 0);
    d.next_rumble = now + 500;
    if (!ok) d.small_motor = d.large_motor = 0;
    return ok;
}

void stop_rumble(Device& d) {
    if (!d.small_motor && !d.large_motor) return;
    d.small_motor = d.large_motor = 0;
    api.SDL_RumbleGamepad(d.pad, 0, 0, 0);
}

void update_locked() {
    if (!module) return;
    api.SDL_UpdateGamepads();
    const auto now = GetTickCount64();
    bool shifted = false;
    for (auto i = devices.begin(); i != devices.end();) {
        if (!api.SDL_GamepadConnected(i->pad)) {
            api.SDL_CloseGamepad(i->pad);
            i = devices.erase(i);
            shifted = true;
        } else {
            // A lower SDL slot disappeared. Its successors now own different ports.
            if (shifted) stop_rumble(*i);
            else if ((i->small_motor || i->large_motor) && now >= i->next_rumble) send_rumble(*i, now);
            ++i;
        }
    }
    if (now < next_scan) return;
    next_scan = now + 250;
    int count = 0;
    SDL_JoystickID* ids = api.SDL_GetGamepads(&count);
    for (int i = 0; ids && i < count; ++i) {
        // SDL enumerates mapped gamepads using the loaded DLL, including future mappings.
        // Preserve native XInput and DS4/DS5, regardless of the SDL controller database version.
        const auto type = api.SDL_GetRealGamepadTypeForID(ids[i]);
        if (sdl_native_owned(type)) continue;
        if (std::any_of(devices.begin(), devices.end(), [&](const Device& d) { return d.id == ids[i]; })) continue;
        if (auto* pad = api.SDL_OpenGamepad(ids[i])) {
            // SDL itself knows the face labels, including future device mappings (Switch Pro 1/2).
            const bool nintendo = sdl_switch_layout(type) ||
                (api.SDL_GetGamepadButtonLabel(pad, SDL_GAMEPAD_BUTTON_SOUTH) == SDL_GAMEPAD_BUTTON_LABEL_B &&
                 api.SDL_GetGamepadButtonLabel(pad, SDL_GAMEPAD_BUTTON_EAST) == SDL_GAMEPAD_BUTTON_LABEL_A &&
                 api.SDL_GetGamepadButtonLabel(pad, SDL_GAMEPAD_BUTTON_WEST) == SDL_GAMEPAD_BUTTON_LABEL_Y &&
                 api.SDL_GetGamepadButtonLabel(pad, SDL_GAMEPAD_BUTTON_NORTH) == SDL_GAMEPAD_BUTTON_LABEL_X);
            const bool motion = api.SDL_GamepadHasSensor(pad, SDL_SENSOR_ACCEL) && api.SDL_GamepadHasSensor(pad, SDL_SENSOR_GYRO) &&
                api.SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_ACCEL, true) && api.SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_GYRO, true);
            devices.push_back({ids[i], pad, nintendo, motion});
            std::fprintf(stderr, "SDL3 gamepad connected (type %d, id %u, Nintendo labels %s, motion %s).\n", int(type), unsigned(ids[i]), nintendo ? "yes" : "no", motion ? "yes" : "no");
        }
    }
    if (ids) api.SDL_free(ids);
}
}

void sdl_pad_start() {
    std::lock_guard lock(mutex);
    if (module) return;
    wchar_t exe[32768];
    DWORD n = GetModuleFileNameW(nullptr, exe, DWORD(std::size(exe)));
    if (!n || n >= std::size(exe)) return;
    std::wstring path(exe, n);
    const size_t slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return;
    path.resize(slash + 1);
    path += L"SDL3.dll";
    HMODULE dll = LoadLibraryExW(path.c_str(), nullptr,
                                  LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!dll) { std::fprintf(stderr, "SDL3 controller backend unavailable; using native controllers only.\n"); return; }
    Api candidate;
    if (!candidate.bind(dll)) { std::fprintf(stderr, "SDL3.dll lacks required controller APIs; using native controllers only.\n"); FreeLibrary(dll); return; }
    // SDL must not claim the Sony controllers handled directly by the existing HID backend.
    // Disable SDL's Xbox HIDAPI driver too; this does not affect the native XInput backend.
    candidate.SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_HIDAPI_PS4, "0", SDL_HINT_OVERRIDE);
    candidate.SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_HIDAPI_PS5, "0", SDL_HINT_OVERRIDE);
    candidate.SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_HIDAPI_XBOX, "0", SDL_HINT_OVERRIDE);
    if (!candidate.SDL_Init(SDL_INIT_GAMEPAD)) {
        std::fprintf(stderr, "SDL3 gamepad initialization failed; using native controllers only.\n"); candidate.SDL_Quit(); FreeLibrary(dll); return;
    }
    candidate.SDL_SetGamepadEventsEnabled(false);
    candidate.SDL_SetJoystickEventsEnabled(false);
    api = candidate;
    module = dll;
    next_scan = 0;
    std::fprintf(stderr, "SDL3 generic gamepad backend enabled.\n");
}

void sdl_pad_shutdown() {
    std::lock_guard lock(mutex);
    if (!module) return;
    for (auto& d : devices) {
        api.SDL_RumbleGamepad(d.pad, 0, 0, 0);
        api.SDL_CloseGamepad(d.pad);
    }
    devices.clear();
    native_ports = -1;
    api.SDL_Quit();
    FreeLibrary(module);
    module = nullptr;
    api = {};
}

int sdl_pad_count(int native_count) {
    std::lock_guard lock(mutex);
    // Native pads precede SDL. If that offset changes, the game's next
    // stop command goes to a different controller, so drop stale renewals now.
    if (native_count >= 0 && native_count != native_ports) {
        for (auto& d : devices) stop_rumble(d);
        native_ports = native_count;
    }
    if (GetTickCount64() >= next_scan) update_locked();
    return int(devices.size());
}

bool sdl_pad_switch_layout(int index) {
    if (index < 0) return false;
    std::lock_guard lock(mutex);
    return size_t(index) < devices.size() && devices[index].switch_layout;
}

bool sdl_pad_read(int index, PadState& p, bool* switch_layout, int threshold) {
    if (switch_layout) *switch_layout = false;
    if (index < 0) return false;
    std::lock_guard lock(mutex);
    if (size_t(index) >= devices.size() && GetTickCount64() < next_scan) return false;
    update_locked();
    if (size_t(index) >= devices.size()) return false;
    auto& d = devices[index];
    if (switch_layout) *switch_layout = d.switch_layout;
    auto* pad = d.pad;
    const auto b = [&](SDL_GamepadButton button) { return api.SDL_GetGamepadButton(pad, button); };
    const auto a = [&](SDL_GamepadAxis axis) { return int(api.SDL_GetGamepadAxis(pad, axis)); };
    p = sdl_map_pad(b, a);
    d.triggers.apply(p, threshold);
    float acc[3]{}, gyro[3]{};
    const bool real_motion = gfx_get(GFX_GYRO) != 0 && d.sensors_enabled && api.SDL_GetGamepadSensorData(pad, SDL_SENSOR_ACCEL, acc, 3) &&
        api.SDL_GetGamepadSensorData(pad, SDL_SENSOR_GYRO, gyro, 3) && sdl_map_motion(p, acc, gyro);
    if (!real_motion && (p.d2 & 12) == 12) pad_tilt(p, a(SDL_GAMEPAD_AXIS_LEFTX) / 32768.0f);
    return true;
}

bool sdl_pad_rumble(int index, uint8_t small_motor, uint8_t large_motor) {
    std::lock_guard lock(mutex);
    update_locked();
    if (index < 0 || size_t(index) >= devices.size()) return false;
    auto& d = devices[index];
    d.small_motor = small_motor; d.large_motor = large_motor;
    return send_rumble(d, GetTickCount64());
}

void sdl_pad_stop_rumble() {
    std::lock_guard lock(mutex);
    for (auto& d : devices) stop_rumble(d);
}

#else
// The existing build needs no SDL SDK or runtime DLL unless explicitly enabled.
void sdl_pad_start() {}
void sdl_pad_shutdown() {}
int sdl_pad_count(int) { return 0; }
bool sdl_pad_switch_layout(int) { return false; }
bool sdl_pad_read(int, PadState&, bool* switch_layout, int) {
    if (switch_layout) *switch_layout = false;
    return false;
}
bool sdl_pad_rumble(int, uint8_t, uint8_t) { return false; }
void sdl_pad_stop_rumble() {}
#endif
