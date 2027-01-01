// cellPad on PlayStation, XInput and additional SDL3 pads, in that order.
// Keyboard and mouse do not pass through here, except that menus take keys as buttons (kbm.cpp). Port 0 always exists, so the game never asks for a controller.
#include "stick_zone.h"
#include "gyro.h"
#include "hle.h"
#include "port_settings.h"
#include "kbm.h"
#include "kbm_state.h"
#include "net.h"
#include "pad.h"
#include "sdl_pad.h"
#include "pad_prompts.h"
#include "pad_map.h"
#include "sysutil.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <cstring>
#include <mutex>
#include <windows.h>
#ifdef _WIN32
#include <xinput.h>
#else
#include "pads.h"
#endif
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>
#pragma comment(lib, "xinput9_1_0.lib")

static std::atomic<bool> pad_on{ false };
static std::atomic<u32> pad_setting[7];
static constexpr u32 PAD_UNINIT = 0x80121103, PAD_PARAM = 0x80121104, PAD_NODEV = 0x80121107;

#ifdef _WIN32
// XInput exposes a user index, not a controller ID. Forget a user's held
// triggers on disconnect, whether spotted by enumeration or by a data read.
static struct XInputSlot {
    std::mutex lock;
    PadTriggerGate triggers;
    u64 next = 0;
    bool poll(int user, XINPUT_STATE& state, u64 now) {
        if (now < next) return false;
        if (XInputGetState(user, &state) == ERROR_SUCCESS) return true;
        triggers = {};
        next = now + 1000;
        return false;
    }
} xinput_slots[4];
// port -> XInput user index, or -1. Absent users are re-checked once a second, because asking about them is slow.
static int xinput_at(int n) {
    const u64 now = GetTickCount64();
    for (int i = 0; i < 4; i++) {
        auto& slot = xinput_slots[i]; std::lock_guard guard(slot.lock);
        XINPUT_STATE s; if (!slot.poll(i, s, now)) continue;
        if (!n--) return i;
    }
    return -1;
}
static bool xinput_read(int user, PadState& p, int threshold) {
    auto& slot = xinput_slots[user]; std::lock_guard guard(slot.lock);
    XINPUT_STATE s; if (!slot.poll(user, s, GetTickCount64())) return false;
    p = {}; // cellPadGetInfo2 reuses one PadState across ports, including motion data.
    auto& g = s.Gamepad; auto on = [&](u32 m) { return (g.wButtons & m) != 0; };
    p.d1 = (u8)(on(XINPUT_GAMEPAD_BACK) | on(XINPUT_GAMEPAD_LEFT_THUMB) << 1 | on(XINPUT_GAMEPAD_RIGHT_THUMB) << 2 | on(XINPUT_GAMEPAD_START) << 3 |
        on(XINPUT_GAMEPAD_DPAD_UP) << 4 | on(XINPUT_GAMEPAD_DPAD_RIGHT) << 5 | on(XINPUT_GAMEPAD_DPAD_DOWN) << 6 | on(XINPUT_GAMEPAD_DPAD_LEFT) << 7);
    p.d2 = (u8)((g.bLeftTrigger > 30) | (g.bRightTrigger > 30) << 1 | on(XINPUT_GAMEPAD_LEFT_SHOULDER) << 2 | on(XINPUT_GAMEPAD_RIGHT_SHOULDER) << 3 |
        on(XINPUT_GAMEPAD_Y) << 4 | on(XINPUT_GAMEPAD_B) << 5 | on(XINPUT_GAMEPAD_A) << 6 | on(XINPUT_GAMEPAD_X) << 7);
    auto ax = [](SHORT v) { return (u8)((v + 32768) >> 8); };
    p.lx = ax(g.sThumbLX); p.ly = 255 - ax(g.sThumbLY); p.rx = ax(g.sThumbRX); p.ry = 255 - ax(g.sThumbRY);
    p.l2 = g.bLeftTrigger; p.r2 = g.bRightTrigger;
    slot.triggers.apply(p, threshold);
    // No motion sensors: while both shoulder buttons are held (the grip the game asks for at valves) the left stick turns the pad.
    if ((p.d2 & 12) == 12) pad_tilt(p, g.sThumbLX / 32768.0f);
    return true;
}
bool steam_hid_live(); bool xinput_there() { return xinput_at(0) >= 0; } // steam_hid.cpp
static bool xinput_shake(int u, u8 small_, u8 large) { XINPUT_VIBRATION v{ (WORD)(large * 257), (WORD)(small_ ? 65535 : 0) }; return XInputSetState(u, &v) == ERROR_SUCCESS; }
#else
static bool xinput_shake(int i, u8 small_, u8 large) { if (i >= xpad_count()) return false; xpad_rumble(i, small_, large); return true; }
static int xinput_at(int n) { return n >= 0 && n < xpad_count() ? n : -1; } static bool xinput_read(int i, PadState& p, int threshold) { return xpad_get(i, p, threshold); }
#endif
static int dualshocks() { return ds4_count(); }
static int xbox_count() { int n = 0; while (n < 4 && xinput_at(n) >= 0) ++n; return n; }
// KZ_PAD="12:cross,15.5:down*3": presses on port 0 at the given seconds after start, for unattended runs; "60:quit" asks the game to quit. Real pads are then left alone, unless KZ_PAD_REAL is set too.
// "70:walk~8" holds for 8 s. Sticks: walk, back, left step "stepl", "stepr", "lookl", "lookr", "looku", "lookd".
static bool script_read(PadState& p) {
    struct Press { double at; u8 d1, d2; double hold = 0.15; int stick = -1; }; static double quit_at = 1e9; static const std::vector<Press> v = [] {
        std::vector<Press> r; const char* s = getenv("KZ_PAD"); if (!s) return r; kz_log("controller: scripted presses: %s", s);
        static const struct { const char* n; u8 d1, d2; } k[] = { {"select", 1, 0}, {"l3", 2, 0}, {"r3", 4, 0}, {"start", 8, 0}, {"up", 16, 0}, {"right", 32, 0}, {"down", 64, 0}, {"left", 128, 0}, {"l2", 0, 1}, {"r2", 0, 2}, {"l1", 0, 4}, {"r1", 0, 8}, {"triangle", 0, 16}, {"circle", 0, 32}, {"cross", 0, 64}, {"square", 0, 128} };
        for (std::string t = s; !t.empty();) { size_t c = t.find(','); std::string e = t.substr(0, c); t = c == t.npos ? "" : t.substr(c + 1); if (size_t z = e.find(":quit"); z != e.npos) { quit_at = atof(e.c_str()); r.push_back({ 1e9, 0, 0 }); continue; } size_t q = e.find(':'), m = e.find('*'); bool ok = false; double hold = 0.15; if (size_t h = e.find('~'); h != e.npos) { hold = atof(e.c_str() + h + 1); e.resize(h); }
            static const char* const sticks[] = { "walk", "back", "stepl", "stepr", "lookl", "lookr", "looku", "lookd" }; if (q != e.npos) for (int i = 0; i < 8; i++) if (e.substr(q + 1) == sticks[i]) { r.push_back({ atof(e.c_str()), 0, 0, hold, i }); ok = true; }
            if (q != e.npos) for (auto& b : k) if (e.substr(q + 1, m == e.npos ? m : m - q - 1) == b.n) { for (int i = 0, n = m == e.npos ? 1 : atoi(e.c_str() + m + 1); i < n; i++) r.push_back({ atof(e.c_str()) + i * 0.4, b.d1, b.d2, hold }); ok = true; }
            if (!ok) kz_fatal(nullptr, "KZ_PAD: cannot read \"%s\"", e.c_str()); }
        return r; }();
    if (v.empty()) return false; static const u64 t0 = GetTickCount64(); double t = (GetTickCount64() - t0) / 1000.0; if (t >= quit_at) sysutil_request_exit();
    for (auto& k : v) if (t >= k.at && t < k.at + k.hold) { p.d1 |= k.d1; p.d2 |= k.d2;
        switch (k.stick) { case 0: p.ly = 0; break; case 1: p.ly = 255; break; case 2: p.lx = 0; break; case 3: p.lx = 255; break; case 4: p.rx = 64; break; case 5: { static const int v = getenv("KZ_TEST_RX") ? atoi(getenv("KZ_TEST_RX")) : 192; p.rx = (u8)v; break; } case 6: p.ry = 64; break; case 7: p.ry = 192; break; } } return true;
}
// KZ_PAD_LIVE=file: the words in this file are held for as long as they stand there ("walk lookr", "start"), so a running game can be steered step by step.
template <int N> static bool live_read(PadState& p) { // 0 KZ_PAD_LIVE, 1 KZ_PAD_LIVE2: a second controller
    static const char* path = getenv(N ? "KZ_PAD_LIVE2" : "KZ_PAD_LIVE"); if (!path) return false; static std::mutex m; static u64 next; static PadState now; static float turn, spin[2], lean; static u8 pulled[2]; static PadTriggerGate gate; std::lock_guard g(m);
    if (u64 t = GetTickCount64(); t >= next) {
        next = t + 15; char w[256] = ""; if (FILE* f = fopen(path, "rb")) { size_t n = fread(w, 1, 255, f); w[n] = 0; fclose(f); } now = {}; pulled[0] = pulled[1] = 0; turn = spin[0] = spin[1] = lean = 0; if (static const bool tell = getenv("KZ_PAD_CHECK") != nullptr; tell) if (static std::string was; was != w) { was = w; kz_log("pad words: %s", w); }
        static const struct { const char* n; u8 d1, d2, lx, ly, rx, ry; } k[] = { {"select", 1}, {"l3", 2}, {"r3", 4}, {"start", 8}, {"up", 16}, {"right", 32}, {"down", 64}, {"left", 128}, {"l2", 0, 1}, {"r2", 0, 2}, {"l1", 0, 4}, {"r1", 0, 8}, {"triangle", 0, 16}, {"circle", 0, 32}, {"cross", 0, 64}, {"square", 0, 128}, {"l3", 2}, {"r3", 4},
            {"walk", 0, 0, 128, 1}, {"back", 0, 0, 128, 255}, {"stepl", 0, 0, 1, 128}, {"stepr", 0, 0, 255, 128}, {"lookl", 0, 0, 0, 0, 48, 128}, {"lookr", 0, 0, 0, 0, 208, 128}, {"looku", 0, 0, 0, 0, 128, 64}, {"lookd", 0, 0, 0, 0, 128, 192} };
        for (char* s = strtok(w, " \r\n"); s; s = strtok(nullptr, " \r\n")) { if (!strcmp(s, "quit")) sysutil_request_exit(); if (!strncmp(s, "tl/", 3)) pulled[0] = (u8)atoi(s + 3); if (!strncmp(s, "tr/", 3)) pulled[1] = (u8)atoi(s + 3); /* tests: a trigger pulled so far, 0 to 255, through TRIGGER THRESHOLD as a real one */ if (!strncmp(s, "rx/", 3)) now.rx = (u8)atoi(s + 3); /* tests: the right stick at this value */ if (!strncmp(s, "ry/", 3)) now.ry = (u8)atoi(s + 3); if (!strncmp(s, "lx/", 3)) now.lx = (u8)atoi(s + 3); if (!strncmp(s, "ly/", 3)) now.ly = (u8)atoi(s + 3); if (!strncmp(s, "gx/", 3)) spin[0] = (float)atof(s + 3); if (!strncmp(s, "gy/", 3)) spin[1] = (float)atof(s + 3); /* the controller itself turned right and up about its own axes, degrees a second */ if (!strncmp(s, "lean/", 5)) lean = (float)atof(s + 5) / 57.29578f; /* held with its right side so many degrees down */ if (!strcmp(s, "tiltr")) turn = .5f; if (!strcmp(s, "tiltl")) turn = -.5f; for (auto& b : k) if (!strcmp(s, b.n)) { now.d1 |= b.d1; now.d2 |= b.d2; if (b.lx && b.lx != 128) now.lx = b.lx == 1 ? 0 : b.lx; if (b.ly && b.ly != 128) now.ly = b.ly == 1 ? 0 : b.ly; if (b.rx && b.rx != 128) now.rx = b.rx; if (b.ry && b.ry != 128) now.ry = b.ry; } }
    }
    static std::atomic<float> gyro_test[3]; gyro_test[0] = spin[0]; gyro_test[1] = spin[1]; gyro_test[2] = lean; // at the pace of a real one, 250 times a second, not of the game's questions
    if (gfx_get(GFX_GYRO)) { static const bool runs = [] { std::thread([] { GyroSense* const s = gyro_new(); for (;; Sleep(4)) { LARGE_INTEGER t, hz; QueryPerformanceCounter(&t); QueryPerformanceFrequency(&hz); const float l = gyro_test[2], w[3] = { gyro_test[1], -gyro_test[0], 0 }, a[3] = { -sinf(l), cosf(l), 0 }; gyro_add(s, w, a, (double)t.QuadPart / hz.QuadPart); } }).detach(); return true; }(); (void)runs; }
    if (turn) pad_tilt(p, turn); p.d1 |= now.d1; p.d2 |= now.d2; if (now.lx != 128) p.lx = now.lx; if (now.ly != 128) p.ly = now.ly; if (now.rx != 128) p.rx = now.rx; if (now.ry != 128) p.ry = now.ry; if (now.d2 & 1) p.l2 = 255; if (now.d2 & 2) p.r2 = 255; if (static bool held; pulled[0] || pulled[1] || held) { PadState q; q.l2 = pulled[0]; q.r2 = pulled[1]; gate.apply(q, gfx_get(GFX_TRIGGER_THRESHOLD)); held = q.d2 & 3; p.d2 |= q.d2; p.l2 = std::max(p.l2, q.l2); p.r2 = std::max(p.r2, q.r2); } return true;
}
// Track the actual sample for each physical port, even when no button changed.
// Low bits are prompt mode + 1 (zero means absent), bit 3 marks usable motion.
static std::atomic<int> prompt_sample[7]{};
static std::atomic<int> last_port{0};
static int port_mode(int port) { return (prompt_sample[port].load() & 7) - 1; }
static int active_prompt_port() {
    const int port = last_port.load();
    return port_mode(port) >= 0 ? port : 0;
}
bool pad_motion_prompts(int port) {
    if (!gfx_get(GFX_PUZZLE_MOTION)) return false;
    if (port < 0) port = active_prompt_port();
    return port < 7 && (prompt_sample[port].load() & 8) != 0;
}
// Used is a button that goes down or a stick that moves, not one that is held: a controller lying on its trigger or with a worn stick would take the prompts back from the keyboard again and again.
static bool doing(int slot, const PadState& p) {
    static struct { u8 d1 = 0, d2 = 0, ax[4] = { 128, 128, 128, 128 }; } was[5]; static std::mutex m; std::lock_guard g(m); auto& w = was[slot < 0 || slot > 4 ? 4 : slot]; bool r = (p.d1 & ~w.d1) || (p.d2 & ~w.d2); w.d1 = p.d1; w.d2 = p.d2; const u8 ax[4] = { p.lx, p.ly, p.rx, p.ry };
    for (int i = 0; i < 4; i++) if (ax[i] >= 80 && ax[i] <= 176) w.ax[i] = 128; else if (std::abs(ax[i] - w.ax[i]) > 24) { w.ax[i] = ax[i]; r = true; } return r;
}
#ifdef _WIN32
static int xinput_kind(int) { return steam_hid_live() ? 5 : 2; } // a Steam Controller, which Steam passes on as an Xbox one, has the Deck's buttons
#else
static int xinput_kind(int i) { const int kind = xpad_kind(i); return kind == 3 ? 5 : kind == 4 ? 3 : 2; }
#endif
// 0: PlayStation, 2: Xbox-style, 3: Nintendo, 5: Steam Deck. Gameplay input remains positional.
int pad_other_prompt_mode() {
    if (static const char* e = getenv("KZ_PROMPTS"); e) return !strcmp(e, "switch") ? 3 : !strcmp(e, "deck") ? 5 : 2;
    const int i = xinput_at(0); return i >= 0 ? xinput_kind(i) : sdl_pad_switch_layout(0) ? 3 : 2;
}
int pad_prompt_override() {
    // Retain the established debug environment override when supplied.
    if (static const char* e = getenv("KZ_PROMPTS"); e) return -1;
    return pad_icon_override(gfx_get(GFX_BUTTON_ICONS));
}
int pad_prompt_mode() {
    if (static const char* e = getenv("KZ_PROMPTS"); e) return !strcmp(e, "xbox") ? 2 : !strcmp(e, "switch") ? 3 : !strcmp(e, "deck") ? 5 : 0;
    if (const int forced = pad_prompt_override(); forced >= 0) return forced;
    if (const int mode = port_mode(active_prompt_port()); mode >= 0) return mode;
    static std::atomic<u64> next; static std::atomic<int> m;
    if (u64 t = GetTickCount64(); t >= next) { next = t + 1000; m = dualshocks() == 0 && (xinput_at(0) >= 0 || sdl_pad_count() > 0) ? pad_other_prompt_mode() : 0; } return m;
}
bool pad_xbox_prompts() { return pad_prompt_mode() != 0; }
bool pad_deck_prompts() { return pad_prompt_mode() == 5; }
static void zones(PadState& p) { stick_zone(p.lx, p.ly, gfx_get(GFX_ZONE_LEFT)); stick_zone(p.rx, p.ry, gfx_get(GFX_ZONE_RIGHT)); } // LEFT and RIGHT STICK DEADZONE, for every kind of controller: all are read through here
#if KZ_GAME == 3
static_assert(!PadTriggerGate::down(38, 15, false) && PadTriggerGate::down(39, 15, false));
static_assert(PadTriggerGate::down(29, 15, true) && !PadTriggerGate::down(28, 15, true));
static_assert(!PadTriggerGate::down(29, 15, false) && !PadTriggerGate::down(0, 8, true));
static_assert(PadTriggerGate::down(21, 8, false) && PadTriggerGate::down(16, 8, true) && !PadTriggerGate::down(15, 8, true));
static_assert(PadTriggerGate::down(153, 60, false) && !PadTriggerGate::down(140, 60, true));
static_assert([] {
    PadTriggerGate first{}, second{};
    PadState p{};
    p.l2 = 39; p.d2 = 0x80; first.apply(p, 15);
    p.l2 = p.r2 = 32; second.apply(p, 15);
    if (p.d2 != 0x80 || p.l2 || p.r2) return false; // no inherited presses
    p.l2 = p.r2 = 32; first.apply(p, 15);
    if (p.d2 != 0x81 || p.l2 != 32 || p.r2) return false; // only left still held
    first = {}; first.apply(p, 15);
    return p.d2 == 0x80 && !p.l2; // new connection in the same slot
}());
#endif
static bool port_read2(int port, PadState& p, bool* used = nullptr) {
    const int n = dualshocks(); const bool ps = port < n;
    const int u = ps ? port : xinput_at(port - n);
#if KZ_GAME == 3
    const int threshold = std::clamp(gfx_get(GFX_TRIGGER_THRESHOLD), 8, 60);
#else
    constexpr int threshold = 0;
#endif
    bool nintendo = false;
    const bool r = ps ? ds4_get(u, p, threshold) : u >= 0 ? xinput_read(u, p, threshold)
        : sdl_pad_read(port - n - xbox_count(), p, &nintendo, threshold);
    if (!r) { prompt_sample[port] = 0; return false; }
    const int mode = ps ? 0 : u >= 0 ? xinput_kind(u) : nintendo ? 3 : 2;
    prompt_sample[port] = (mode + 1) | (p.motion ? 8 : 0);
    zones(p);
    if (doing(port, p)) { last_port = port; if (used) *used = true; }
    return true;
}
bool pad_host_state(PadState& p) { // every controller now, for a menu of the port while the game stands still
    p = {}; if (getenv("KZ_PAD") || getenv("KZ_PAD_LIVE")) { script_read(p); live_read<0>(p); zones(p); if (!getenv("KZ_PAD_REAL")) return true; }
    // Buttons of all controllers together; of each stick axis, the one pushed furthest from the middle (the direct controller turning in kbm.cpp reads the right stick here)
    auto outer = [](u8 a, u8 b) { return std::abs(b - 128) > std::abs(a - 128) ? b : a; };
    bool used = false; for (int i = 0; i < 4; i++) { PadState q; if (port_read2(i, q, &used)) { p.d1 |= q.d1; p.d2 |= q.d2; p.lx = outer(p.lx, q.lx); p.ly = outer(p.ly, q.ly); p.rx = outer(p.rx, q.rx); p.ry = outer(p.ry, q.ry); p.l2 = std::max(p.l2, q.l2); p.r2 = std::max(p.r2, q.r2); } } if (used) kbm_pad_used(); return true;
}
void movie_filter_pad(PadState& p); // movie_pause.cpp
static bool scripted() { static const bool s = (getenv("KZ_PAD") || getenv("KZ_PAD_LIVE")) && !getenv("KZ_PAD_REAL"); return s; }
static bool scripted_two() { static const bool s = getenv("KZ_PAD_LIVE2") != nullptr; return s; }
#if KZ_GAME == 3
static bool one_pad() { // exactly one controller is connected. Looked up a few times a second
    if (scripted()) return !scripted_two();
    static std::atomic<u64> next; static std::atomic<bool> one;
    if (const u64 t = GetTickCount64(); t >= next) {
        next = t + 250;
        const int native = dualshocks() + xbox_count();
        const int connected = native + sdl_pad_count(native);
        // With one pad the game can skip the second physical read entirely.
        // Drop samples for departed pads even if their ports are never polled.
        for (int i = connected; i < 7; ++i) prompt_sample[i] = 0;
        one = connected == 1;
    }
    return one;
}
bool pad_seated() { return kz3_split() && one_pad(); }
SplitPadPrompts pad_prompt_pair() {
    if (!kz3_split() || pad_prompt_override() >= 0) return {};
    if (static const char* const e = getenv("KZ_PAD_KINDS"); e) {
        const int player = atoi(e);
        return player == 1 || player == 2 ? SplitPadPrompts{0, pad_other_prompt_mode(), player - 1} : SplitPadPrompts{};
    }
    if (scripted() || one_pad() || getenv("KZ_PROMPTS")) return {};
    return split_pad_prompts(port_mode(0), port_mode(1));
}
// Which port has the one controller now: the second while the two play. A pause menu listens only to the player who opened it, so if that was START or SELECT on the second port, controller and keyboard both stay there (menu_port)
// until the game goes on. What is held while the port changes is not a press for the other one.
static std::atomic<int> menu_port{ 0 };
static int pad_port(PadState& p) {
    static std::mutex m; std::lock_guard g(m); static int at; static u8 d1, d2; static bool played; static u64 start_at; const bool split = kz3_split(), play = split && kz3_in_game(); const u64 t = GetTickCount64();
    if (play) { if (p.d1 & 9) start_at = t; menu_port = 0; } else if (!split) menu_port = 0; else if (played) { menu_port = t - start_at < 700 && kz3_paused_by() == 1 ? 1 : 0; if (menu_port) kbm_pad_used(); } played = play; // his menu shows his buttons
    const int now = play ? 1 : (int)menu_port; if (now != at) { at = now; d1 = p.d1; d2 = p.d2; } d1 &= p.d1; d2 &= p.d2; p.d1 &= ~d1; p.d2 &= ~d2; if (d2 & 1) p.l2 = 0; if (d2 & 2) p.r2 = 0; return at;
}
#else
static std::atomic<int> menu_port{ 0 }; static bool one_pad() { return false; } bool pad_seated() { return false; } static int pad_port(PadState&) { return 0; }
#endif
static int pad_of(int port) { return !one_pad() ? port : port == (pad_seated() ? 1 : 0) ? 0 : -1; } // whose motors a port has: -1 nobody's
static bool pad_read(int i, PadState& p, bool* used) { // the i-th controller there is, or the script in its place
    if (!scripted()) return port_read2(i, p, used); if (i > (scripted_two() ? 1 : 0)) return false; if (i) live_read<1>(p); else { script_read(p); live_read<0>(p); } zones(p); if (doing(4 - i, p)) *used = true; return true;
}
static bool port_read(int port, PadState& p) {
    bool used = false; if (port > 1 || !one_pad()) { const bool r = pad_read(port, p, &used); if (port) return r; } else { if (port && !kz3_split()) return true; PadState q; if (!pad_read(0, q, &used)) return port == 0 && (kbm_menu_pad(p), movie_filter_pad(p), true); const int at = pad_port(q), menu = menu_port; if (at == port) p = q; if (at && !menu) used = false; if (port != menu) { if (used) kbm_pad_used(); return true; } }
    if (!scripted() && script_read(p)) used |= doing(4, p);
    if (used) kbm_pad_used(); pad_capture(p); kbm_menu_pad(p); movie_filter_pad(p); // the port that menus listen to: the first, but for the pause menu of a second player
    if (static const bool lat = getenv("KZ_LATENCY") != nullptr; lat && !port) { static bool was; const bool on = p.rx > 140 || p.rx < 116; if (on && !was) { LARGE_INTEGER q; QueryPerformanceCounter(&q); kz_log("lat input %lld", q.QuadPart); } was = on; }
    return true;
}

HLE(cellPadInit) { if (pad_on.exchange(true)) RET(0x80121101); if (!scripted()) ds4_start(); RET(OK); } // error: already initialised
HLE(cellPadEnd) { for (int i = 0; i < 4; i++) ds4_rumble(i, 0, 0); sdl_pad_stop_rumble(); pad_on = false; RET(OK); }
HLE(cellPadGetInfo2) { // {max, now, system info, status[7], setting[7], capability[7], type[7]}
    if (!pad_on) RET(PAD_UNINIT);
    u32 o = A32(0), now = 0; memset(P(o), 0, 124); st32(P(o), 7); PadState s;
    for (u32 i = 0; i < 7; i++) if (port_read((int)i, s)) { now++; st32(P(o + 12 + i * 4), 1); st32(P(o + 40 + i * 4), pad_setting[i]); st32(P(o + 68 + i * 4), 0x1F); } // PS3 conforming, pressure, sensor, HP analog, rumble
    static std::atomic<u32> last{ ~0u }; if (last.exchange(now) != now) kz_log("controllers: %u (%d PS4 or PS5)", now, dualshocks());
    st32(P(o + 4), now); RET(OK);
}
HLE(cellPadPeriphGetInfo) { // the same, then peripheral class type[7] and profile[7]: every pad is a standard controller (class 0), no guitar or drum
    if (!pad_on) RET(PAD_UNINIT); const u32 o = A32(0); memset(P(o + 124), 0, 56); cellPadGetInfo2(ctx, base);
}
HLE(cellPadSetPortSetting) { if (!pad_on) RET(PAD_UNINIT); if (A32(0) > 6) RET(PAD_PARAM); pad_setting[A32(0)] = A32(1); RET(OK); }
#if KZ_GAME == 3
// Online the game removes a player whose controller is still for 200 seconds ("due to inactivity"), and keyboard and mouse do not pass through a controller: whoever plays with them was out after three minutes. So while they
// are in use the left stick is seen pushed for a moment now and then. Nobody walks by it: walking keys replace the stick, and without them kz3_input.cpp takes it away again (4DD428).
static std::atomic<u64> life_at{ 0 };
bool pad_life_shown() { const u64 a = life_at; return a && GetTickCount64() - a < 300; }
static void show_life(PadState& p) {
    if (!net_online() || !kbm_active() || kbm_idle() > 10000 || !kz3_in_game() || kz3_split()) return; const u64 t = GetTickCount64(); u64 a = life_at; if (!a || t - a > 10000) life_at = a = t; if (t - a < 130) p.ly = 0;
}
#endif
bool osk_shown(); // sysutil.cpp
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
bool manual_restore_cover();
#endif
HLE(cellPadGetData) { // (port, {s32 length, u16 button[64]}*)
    if (!pad_on) RET(PAD_UNINIT); u32 port = A32(0), o = A32(1); if (port > 6 || !o) RET(PAD_PARAM);
    PadState s; if (!port_read((int)port, s)) { st32(P(o), 0); RET(PAD_NODEV); }
    if (s.motion && !gfx_get(GFX_PUZZLE_MOTION)) {
        s.sx = 512; s.sy = 399; s.sz = s.sg = 512; s.motion = false;
        if ((s.d2 & 12) == 12) pad_tilt(s, (int(s.lx) - 128) / 128.0f);
    }
    if (osk_shown()) s = {};
#if KZ_GAME == 3
    if (!port) show_life(s);
#endif
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
    // Keep START available for pause/cancel while the checkpoint is hidden.
    if (manual_restore_cover()) {
        const auto start=s.d1 & 8;
        s=PadState{};
        s.d1=(u8)start;
    }
#endif
    u16 b[24] = { 0, 0, s.d1, s.d2, s.rx, s.ry, s.lx, s.ly }; auto full = [](int v) { return (u16)(v ? 255 : 0); };
    b[8] = full(s.d1 & 0x20); b[9] = full(s.d1 & 0x80); b[10] = full(s.d1 & 0x10); b[11] = full(s.d1 & 0x40);                  // right, left, up, down
    b[12] = full(s.d2 & 0x10); b[13] = full(s.d2 & 0x20); b[14] = full(s.d2 & 0x40); b[15] = full(s.d2 & 0x80);                // triangle, circle, cross, square
    b[16] = full(s.d2 & 4); b[17] = full(s.d2 & 8); b[18] = s.d2 & 1 ? s.l2 : 0; b[19] = s.d2 & 2 ? s.r2 : 0;                  // L1, R1, L2, R2
    b[20] = s.sx; b[21] = s.sy; b[22] = s.sz; b[23] = s.sg;
    st32(P(o), 24); for (int i = 0; i < 24; i++) st16(P(o + 4 + i * 2), b[i]); RET(OK);
}
// VIBRATION OFF (PC SETTINGS > CONTROLLER): the motors stay still; the game is told it worked.
void pad_rumble_stop() { for (int i = 0; i < 4; i++) { ds4_rumble(i, 0, 0); xinput_shake(i, 0, 0); } sdl_pad_stop_rumble(); }
HLE(cellPadSetActDirect) { // (port, {u8 small motor on/off, u8 large motor 0..255}*)
    if (!pad_on) RET(PAD_UNINIT); u32 port = A32(0); if (port > 6) RET(PAD_PARAM); u8* p = P(A(1)); int n = dualshocks(); u8 off[2] = { 0, 0 };
    if (static const bool log = getenv("KZ_PAD_LOG"); log) { static std::atomic<u32> last{ 0 }; const u32 now = port << 16 | p[0] << 8 | p[1]; if (last.exchange(now) != now) kz_log("controller %u: the game sets the small motor to %u, the large one to %u%s", port, p[0], p[1], port_settings().vibration ? "" : " (VIBRATION is off: not passed on)"); }
    if (!port_settings().vibration) p = off;
    // A stop for a port reassigned to a native controller must also
    // end any outstanding SDL effect on its previous owner.
    const int native = n + xbox_count();
    const int sdl_count = sdl_pad_count(native);
    { const int i = port < 2 ? pad_of((int)port) : (int)port; if (i < 0) RET(OK); port = (u32)i; } if ((int)port < n) { ds4_rumble((int)port, p[0], p[1]); RET(OK); }
    int u = xinput_at((int)port - n); if (u < 0) RET(sdl_count > 0 && sdl_pad_rumble((int)port - native, p[0], p[1]) ? OK : PAD_NODEV);
    RET(xinput_shake(u, p[0], p[1]) ? OK : PAD_NODEV);
}
HLE(cellKbInit) { RET(OK); }
HLE(cellKbEnd) { RET(OK); }
HLE(cellKbGetInfo) { u32 o = A32(0); memset(P(o), 0, 12 + 127); st32(P(o), 127); RET(OK); }
HLE(cellMouseInit) { RET(OK); }
HLE(cellMouseEnd) { RET(OK); }
HLE(cellMouseGetInfo) { u32 o = A32(0); memset(P(o), 0, 12 + 127 * 5); st32(P(o), 127); RET(OK); }
