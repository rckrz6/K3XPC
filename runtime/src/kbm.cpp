#include "pad_map.h"
#include "steam_pad.h"
#include "kbm_state.h"
#include "manual_notice.h"
#include "gcm.h"
#include "hands.h"
#include "hle.h"
#include "net.h"
#include "pad.h"
#include "port_settings.h"
#include "trophy.h"
#include "port_text.h"
#include "services.h"
#include "sysutil.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <mutex>
#include <thread>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

// ---- what can be bound. `fn` are the engine's own actions (its EDeviceFunction), which its code asks for one by one.
// K2XPC's actions and keys. Killzone 3 has no grenade to switch, no knife and no explosives in a slot; a tap of SWITCH WEAPON is the next weapon, holding it opens the weapon display (kz3_input.cpp).
const ActInfo kbm_actions[A_COUNT] = {
    { "forward", "MOVE FORWARD", 0x11 }, { "back", "MOVE BACKWARD", 0x1F }, { "left", "MOVE LEFT", 0x1E }, { "right", "MOVE RIGHT", 0x20 },
    { "fire", "FIRE", KEY_MOUSE1 }, { "aim", "AIM / ZOOM", KEY_MOUSE2 }, { "altfire", "SECONDARY FIRE / DETONATE", KEY_MOUSE3 }, { "reload", "RELOAD / PICK UP WEAPON", 0x13 }, { "use", "USE / INTERACT", 0x12 }, { "switch", "SWITCH WEAPON", 0x10 },
    { "crouch", "CROUCH / COVER", 0x2E }, { "sprint", "SPRINT", 0x2A }, { "jump", "JUMP", 0x39 }, { "jetpack", "JETPACK", 0x21, WITH_JETPACK }, { "melee", "MELEE", 0x2F }, { "grenade", "THROW GRENADE", 0x22 },
    { "primary", "PRIMARY WEAPON", 0x02 }, { "sidearm", "SIDEARM", 0x03 }, { "heavy", "HEAVY WEAPON", 0x04 }, { "light", "FLASHLIGHT", 0x21 }, { "zoomin", "SNIPER ZOOM IN", KEY_WHEEL_UP }, { "zoomout", "SNIPER ZOOM OUT", KEY_WHEEL_DOWN },
    { "direction", "SHOW DIRECTION", 0x2D }, { "objectives", "SHOW OBJECTIVES", 0x0F }, { "pause", "PAUSE", 0x01 },
    { "v_fire", "VEHICLE FIRE", KEY_MOUSE1, IN_VEHICLE }, { "v_fire2", "VEHICLE SECONDARY FIRE", KEY_MOUSE2, IN_VEHICLE }, { "v_zoom", "VEHICLE ZOOM", KEY_MOUSE3, IN_VEHICLE }, { "v_brake", "HANDBRAKE / EXO JUMP", 0x39, IN_VEHICLE }, { "v_boost", "EXO SPRINT", 0x2A, IN_VEHICLE },
    { "v_view", "VEHICLE CAMERA", 0x2F, IN_VEHICLE }, { "v_turretl", "TURRET LEFT", 0x10, IN_VEHICLE }, { "v_turretr", "TURRET RIGHT", 0x12, IN_VEHICLE }, { "v_exit", "LEAVE VEHICLE", 0x21, IN_VEHICLE }
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
    , { "quick_save", "QUICK SAVE", 0x3F }, { "quick_load", "QUICK LOAD", 0x42 },
#endif
};

int kbm_binding(int act) { return bound[act]; }

// ---- names. The table gives what files and scripts use; what the player sees follows the keyboard layout.
static const struct { int key; const char* id, * shown; } key_names[] = {
    { 0x01, "escape", "ESC" }, { 0x0E, "backspace", "BACKSPACE" }, { 0x0F, "tab", "TAB" }, { 0x1C, "enter", "ENTER" }, { 0x1D, "lctrl", "L CTRL" }, { 0x2A, "lshift", "L SHIFT" }, { 0x36, "rshift", "R SHIFT" }, { 0x37, "num*", "NUM *" }, { 0x38, "lalt", "L ALT" }, { 0x39, "space", "SPACE" }, { 0x3A, "capslock", "CAPS LOCK" },
    { 0x3B, "f1", "F1" }, { 0x3C, "f2", "F2" }, { 0x3D, "f3", "F3" }, { 0x3E, "f4", "F4" }, { 0x3F, "f5", "F5" }, { 0x40, "f6", "F6" }, { 0x41, "f7", "F7" }, { 0x42, "f8", "F8" }, { 0x44, "f10", "F10" }, { 0x58, "f12", "F12" },
    { 0x47, "num7", "NUM 7" }, { 0x48, "num8", "NUM 8" }, { 0x49, "num9", "NUM 9" }, { 0x4A, "num-", "NUM -" }, { 0x4B, "num4", "NUM 4" }, { 0x4C, "num5", "NUM 5" }, { 0x4D, "num6", "NUM 6" }, { 0x4E, "num+", "NUM +" }, { 0x4F, "num1", "NUM 1" }, { 0x50, "num2", "NUM 2" }, { 0x51, "num3", "NUM 3" }, { 0x52, "num0", "NUM 0" }, { 0x53, "num.", "NUM ." },
    { 0x11C, "numenter", "NUM ENTER" }, { 0x11D, "rctrl", "R CTRL" }, { 0x135, "num/", "NUM /" }, { 0x138, "ralt", "R ALT" }, { 0x147, "home", "HOME" }, { 0x148, "up", "UP" }, { 0x149, "pageup", "PAGE UP" }, { 0x14B, "left", "LEFT" }, { 0x14D, "right", "RIGHT" }, { 0x14F, "end", "END" }, { 0x150, "down", "DOWN" }, { 0x151, "pagedown", "PAGE DOWN" }, { 0x152, "insert", "INSERT" }, { 0x153, "delete", "DELETE" },
    { KEY_MOUSE1, "mouse1", "MOUSE 1" }, { KEY_MOUSE2, "mouse2", "MOUSE 2" }, { KEY_MOUSE3, "mouse3", "MOUSE 3" }, { KEY_MOUSE4, "mouse4", "MOUSE 4" }, { KEY_MOUSE5, "mouse5", "MOUSE 5" }, { KEY_WHEEL_UP, "wheelup", "WHEEL UP" }, { KEY_WHEEL_DOWN, "wheeldown", "WHEEL DOWN" } };
static const char us_keys[] = "\0\0" "1234567890-=\0\0qwertyuiop[]\0\0asdfghjkl;'`\0\\zxcvbnm,./"; // scan codes 0..0x35
static std::string key_id(int k) {
    if (!k) return "none"; for (auto& n : key_names) if (n.key == k) return n.id; if (k < (int)sizeof us_keys - 1 && us_keys[k]) return std::string(1, us_keys[k]); char b[16]; snprintf(b, 16, "key%03x", k); return b;
}
static int key_from(const std::string& s) {
    if (s == "none") return 0; for (auto& n : key_names) if (s == n.id) return n.key; if (s.size() == 1) for (int i = 2; i < (int)sizeof us_keys - 1; i++) if (us_keys[i] == s[0]) return i;
    if (s.size() == 6 && !s.compare(0, 3, "key")) { int k = (int)strtol(s.c_str() + 3, nullptr, 16); if (k > 0 && k < KEY_COUNT) return k; } return -1;
}
#ifndef _WIN32
static char letter_of(int k); // kbm_window.inc: what the player's layout has there
#endif
std::string kbm_key_name(int k) {
    if (!k) return "-"; for (auto& n : key_names) if (n.key == k) { // those a keyboard shows as a word or a sign are named in the game's language
        if (k >= KEY_MOUSE1 && k <= KEY_MOUSE5) return std::string(tr("MOUSE")) + " " + std::to_string(k - KEY_MOUSE1 + 1);
        return k == 0x39 || k == 0x148 || k == 0x14B || k == 0x14D || k == 0x150 || k == KEY_WHEEL_UP || k == KEY_WHEEL_DOWN ? tr(n.shown) : n.shown; }
#ifdef _WIN32
    if (k < 0x100) { UINT c = MapVirtualKeyW(MapVirtualKeyW(k, MAPVK_VSC_TO_VK), MAPVK_VK_TO_CHAR) & 0x7FFF; if (c > 32 && c < 127) return std::string(1, (char)c); if (c >= 0xA1 && c < 0x250) { char b[3] = { (char)(0xC0 | c >> 6), (char)(0x80 | (c & 63)) }; return b; } /* the umlauts and accents of other layouts */ if (k < (int)sizeof us_keys - 1 && us_keys[k]) return std::string(1, (char)toupper(us_keys[k])); }
#else
    if (k < 0x100) if (const char c = letter_of(k)) return std::string(1, c); if (k < (int)sizeof us_keys - 1 && us_keys[k]) return std::string(1, (char)toupper(us_keys[k]));
#endif
    char b[16]; snprintf(b, 16, "KEY %02X", k); return b;
}

// ---- events, written by the window thread (or a test script), read by the game at its own pace. Counters never go back, so nothing is lost or seen twice.
u32 kbm_presses(int key) { return key > 0 && key < KEY_COUNT ? presses[key].load() : 0; } static std::atomic<u64> kbm_time, pad_time;
static u64 now_ms() { return GetTickCount64(); } unsigned long long kbm_now() { return GetTickCount64(); }
static std::atomic<int> swallow{ 0 }; static void key_chosen(int k); // an options row waits for a key; the one it gets does nothing else
static void key_event(int k, bool down) {
    if (static const bool log = getenv("KZ_RAW_TEST") != nullptr; log) kz_log("raw: key %03X %s", k, down ? "down" : "up");
    if (k > 0 && k < KEY_COUNT && swallow == k) { if (!down) swallow = 0; return; } if (pad_waiting() && down && k > 0 && k < KEY_COUNT && !held[k]) { if (k < KEY_WHEEL_UP) swallow = k; pad_wait_cancel(); return; } // CUSTOM CONTROLS: a key keeps the button that was
    if (waiting >= 0 && down && k > 0 && k < KEY_COUNT && !held[k]) { if (k < KEY_WHEEL_UP) swallow = k; key_chosen(k); return; }
    if (k <= 0 || k >= KEY_COUNT) return;
    if (down) {
        if (!held[k].exchange(true) || k >= KEY_WHEEL_UP) {
            if (k == bound[A_FIRE]) { shot_x = moved_x.load(); shot_y = moved_y.load(); }
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
            if (manual_probe_installed && manual_gameplay_allowed.load()) {
                extern bool kz3_mouse_for_view();
                const int op = k == bound[A_QUICK_SAVE] ? 1 : k == bound[A_QUICK_LOAD] ? 2 : 0;
                if (op && kz3_mouse_for_view()) quick_edge.store((now_ms() << 2) | op);
            }
#endif
            presses[k]++;
        }
        kbm_time = now_ms();
    } else held[k] = false;
    if (k >= KEY_WHEEL_UP) held[k] = false;
}
static void release_all() { for (auto& h : held) h = false; swallow = 0; }
// Where the mouse was a moment ago: its last 1024 reports. Between two of them it moved evenly, so that a mouse that reports 125 or 1000 times a second does not give a frame one report more than the next; after a pause (25 ms) it stood still until the new one. Asked is for the time one report earlier (1 ms with most mice, never more than 2.5): the next one has to be there.
static std::mutex trail_lock; static struct { u64 t; s64 x, y; } trail[1024]; static u32 trail_n; static double trail_step = 1000000; // how far apart its reports are of late, ns
void mouse_at(u64 ns, double& x, double& y) {
    std::lock_guard g(trail_lock); x = (double)moved_x; y = (double)moved_y; ns -= (u64)std::min(trail_step * 1.2, 2500000.); if (!trail_n || trail[(trail_n - 1) & 1023].t <= ns) return;
    for (u32 k = 1; k <= 1023 && k <= trail_n; k++) { const auto& p = trail[(trail_n - k) & 1023]; if (p.t > ns) { x = (double)p.x; y = (double)p.y; if (k == trail_n) return; continue; }
        const auto& q = trail[(trail_n - k + 1) & 1023]; const double part = q.t - p.t < 25000000 ? (double)(ns - p.t) / (double)(q.t - p.t) : 0; x = p.x + (q.x - p.x) * part; y = p.y + (q.y - p.y) * part; return; }
}
bool kz3_mouse_for_view(); // kz3_input.cpp: does the game have the controller, and no menu
static void mouse_event(int dx, int dy) { if (!dx && !dy) return; if (static const bool lat = getenv("KZ_LATENCY") != nullptr; lat) { static u64 last; LARGE_INTEGER q; QueryPerformanceCounter(&q); if ((u64)q.QuadPart - last > 3000000) kz_log("lat input %lld", q.QuadPart); last = q.QuadPart; } /* the first movement after 0.3 s still */ if (static const bool log = getenv("KZ_RAW_TEST") != nullptr; log) kz_log("raw: mouse %d %d", dx, dy); const bool view = KZ_GAME != 3 || kz3_mouse_for_view(); if (view) { std::lock_guard g(trail_lock); moved_x += dx; moved_y += dy; const u64 t = gcm_time_ns(); if (trail_n) if (const double d = (double)(t - trail[(trail_n - 1) & 1023].t); d < 12000000) trail_step += (d - trail_step) / 64; trail[trail_n++ & 1023] = { t, moved_x, moved_y }; } const u64 t_now = now_ms();
    if (kbm_time >= pad_time) kbm_time = t_now; else { static u64 began; static int far_; if (t_now - began > 300) { began = t_now; far_ = 0; } if ((far_ += abs(dx) + abs(dy)) > 40) kbm_time = t_now; } // while a controller is in use, a table that shakes is not a hand on the mouse
    if (!view) return; // the hand is on a menu's pointer: the view must not make up for it afterwards (issue 43). No tick runs while the game is paused, so the first one after it got all of it at once
    static Turning t; const auto [round, straight] = t.add(dx, dy, t_now); circled += (s64)std::lround(round * 1000); sided += (s64)straight; }
bool kbm_active() { return kbm_time >= pad_time; } unsigned long long kbm_idle() { return now_ms() - kbm_time; }
void kbm_pad_used() { pad_time = now_ms(); }

// Real-time cut scenes: kz3_cutscene.cpp knows when one plays.
bool kz3_cut_scene(), kz3_death_camera(); bool kbm_cut_scene() { return kz3_cut_scene(); }
// ---- menus know a controller's buttons only
void kbm_menu_pad(PadState& p) {
    if (const u16 b = kz3_menu_push()) { p.d1 |= b >> 8; p.d2 |= b & 255; }
    if (waiting >= 0) return; static bool old[KEY_COUNT]; static std::mutex m; std::lock_guard g(m);
    // A film after a stretch of play: play goes on listening for a moment after the film's page has come up. The film is on all the same as long as the engine plays one. Only a page that went without a
    // word is forgotten: no film, and play for 2 s since the last menu and since that page came up (until 23 December 2026 only since the last menu, which forgot such a film at once: Esc and Enter were dead).
    static u64 menu_at; const u64 now = now_ms(), opened = film_opened; const bool play = kz3_in_game(), on = film_state != FILM_NONE && kz3_film_on(); if (!play) menu_at = now;
    if (play && film_state != FILM_NONE && !on && now - menu_at > 2000 && now - opened > 2000) { film_state = FILM_NONE; film_opened = 0; kz_log("film: its page went without a word"); }
    // A tap can be over before the game reads the keys again (a slow frame while a level loads): it counts as held for 70 ms from the read that finds it.
    static constexpr int film_keys[5] = { 0x1C, 0x11C, 0x39, 0x01, 0x0E }; static u32 seen[5]; static u64 tap_yes, tap_no; for (int i = 0; i < 5; i++) if (const u32 n = presses[film_keys[i]]; n != seen[i]) { seen[i] = n; (i < 3 ? tap_yes : tap_no) = now + 70; }
    if (play && !(on && now - opened > 300)) { // what was down when the menu opened does nothing in it. While the camera looks at the dead player Enter is X, held as long as Enter is: X skips that, as on a controller (cut scenes: kz3_input.cpp). In play Enter is not bound (X would jump)
        if (const int jump = bound[A_JUMP]; kz3_death_camera() && (held[0x1C] || held[0x11C] || (jump && held[jump]))) { // "PRESS .. TO RESPAWN" names the key for jumping
            p.d2 |= 0x40; if (static u64 said; now_ms() - said > 2000) { said = now_ms(); kz_log("kbm: the key goes on from the death camera"); } }
        for (int k = 0; k < KEY_COUNT; k++) old[k] = held[k]; return; }
    auto h = [](int k) { if (!held[k]) old[k] = false; return held[k] && !old[k]; };
    if (const int film = film_state; film != FILM_NONE) { // a film: Enter, Space or Esc stops it, then Enter skips it and Esc goes on
        if (play) menu_at = now; const bool yes = h(0x1C) || h(0x11C) || h(0x39) || now < tap_yes, no = h(0x01) || h(0x0E) || now < tap_no; static int began = FILM_NONE; static bool down; if (!yes && !no) { began = film; down = false; return; } if (!down) { down = true; began = film; } // one press does one thing, whatever it changes
        if (began == FILM_PLAYS) p.d1 |= 8; else if (no) p.d2 |= 0x20; else if (began == FILM_SKIP) p.d2 |= 0x80; return; }
    // Enter is X alone. It was START too, and START closes the pause menu: Yes to QUIT started the game's quarter-second fade, the menu closed under it, and the sound stayed faded. O is START, for the pages with OPTIONS on it.
    p.d1 |= (u8)((h(0x148) || h(0x11)) << 4 | (h(0x14D) || h(0x20)) << 5 | (h(0x150) || h(0x1F)) << 6 | (h(0x14B) || h(0x1E)) << 7 | h(0x18) << 3 | h(bound[A_OBJECTIVES])); p.d2 |= (u8)((h(0x1C) || h(0x39) || h(0x11C)) << 6 | (h(0x01) || h(0x0E)) << 5 | h(0x10) << 2 | h(0x12) << 3 | h(0x2D) << 7 | h(0x2C) << 4);
}
float kbm_slider_width(int s) { return 190.f + s; }

// ---- the options page (port_menu.cpp) and the file
static std::mutex controls_lock;
static std::filesystem::path controls_file() { return fs_user_root() / "controls.txt"; }
static void controls_save() {
    std::lock_guard g(controls_lock); auto f = controls_file(), t = f; t += ".tmp"; { std::ofstream o(t, std::ios::trunc); o << "sensitivity " << mouse_speed << "\naim_scaled_sensitivity " << aim_speed << "\nvehicle_sensitivity " << vehicle_speed << "\nvehicle_vertical " << vehicle_up << "\ninvert_x " << invert_x << "\ninvert " << invert_y << "\naim_assist " << aim_assist << "\naim_toggle " << toggle_aim << "\nsprint_toggle " << toggle_sprint << "\ncrouch_toggle " << toggle_crouch << "\n"; for (int a = 0; a < A_COUNT; a++) o << kbm_actions[a].id << " " << key_id(bound[a]) << "\n"; if (!o.flush()) { kz_log("controls: cannot write %s", t.string().c_str()); return; } }
    std::error_code ec; std::filesystem::rename(t, f, ec); if (ec) kz_log("controls: cannot replace %s", f.string().c_str());
}
static const struct Slide { const char* label; std::atomic<float>& value; float least, most, step; } slides[SLIDE_COUNT] = { { "MOUSE SENSITIVITY", mouse_speed, .1f, 41, .1f }, { "AIM SENSITIVITY", aim_speed, 10, 200, 1 }, { "VEHICLE SENSITIVITY", vehicle_speed, .1f, 41, .1f }, { "VEHICLE VERTICAL", vehicle_up, 10, 200, 1 } };
static bool slide_set(int s, float v) { auto& d = slides[s]; if (!(v > 0)) return false; v = std::min(std::max(std::round(v / d.step) * d.step, d.least), d.most); if (std::fabs(v - d.value) < d.step / 2) return false; d.value = v; return true; }
static int editable_actions() {
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
    if (manual_probe_installed && !manual_keys_visible) return A_QUICK_SAVE;
#endif
    return A_COUNT;
}
static bool hidden_key(int key, int count) {
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
    for (int a = count; key && a < A_COUNT; ++a) if (bound[a] == key) {
        rsx::show_manual_notice(rsx::QuickKeyConflict);
        return true;
    }
#endif
    return false;
}
static void controls_default(int count = A_COUNT) {
    sliders_moved = now_ms(); mouse_speed = 10; aim_speed = 100; vehicle_speed = 10; vehicle_up = 70; invert_x = invert_y = aim_assist = toggle_aim = false; toggle_sprint = toggle_crouch = true;
    for (int a = 0; a < count; a++) bound[a] = kbm_actions[a].key;
    bindings_version++;
}
static void controls_load() {
    controls_default(); std::ifstream f(controls_file()); std::string k, v; while (f >> k >> v) {
        if (k == "sensitivity") slide_set(SLIDE_MOUSE, (float)atof(v.c_str())); else if (k == "vehicle_sensitivity") slide_set(SLIDE_VEHICLE, (float)atof(v.c_str())); else if (k == "vehicle_vertical") slide_set(SLIDE_VEHICLE_UP, (float)atof(v.c_str())); else if (k == "invert") invert_y = v == "1"; else if (k == "invert_x") invert_x = v == "1"; else if (k == "aim_scaled_sensitivity") slide_set(SLIDE_AIM, (float)atof(v.c_str())); else if (k == "aim_sensitivity" || k == "aim_scaled") {} /* up to 1.2.1 aiming did not go with the zoom, or only when asked to: a number chosen then means something else now */ else if (k == "aim_assist") aim_assist = v == "1"; else if (k == "aim_toggle") toggle_aim = v == "1"; else if (k == "sprint_toggle") toggle_sprint = v == "1"; else if (k == "crouch_toggle") toggle_crouch = v == "1";
        else { int a = 0; while (a < A_COUNT && k != kbm_actions[a].id) a++; int key = key_from(v); if (a < A_COUNT && key >= 0) bound[a] = key; else kz_log("controls: \"%s %s\" is ignored", k.c_str(), v.c_str()); } }
    if (!bound[A_PAUSE]) bound[A_PAUSE] = kbm_actions[A_PAUSE].key;
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
    // Existing custom controls take priority over newly introduced defaults.
    for (int a=A_QUICK_SAVE; a<A_COUNT; ++a)
        for (int b=0; b<a; ++b)
            if (bound[a] && bound[b].load()==bound[a].load()) bound[a]=0;
#endif
}
const char* kbm_row_label(int r) { return r == ROW_INVERT_X ? "INVERT MOUSE X" : r == ROW_INVERT ? "INVERT MOUSE Y" : r == ROW_ASSIST ? "AIM ASSIST" : r == ROW_AIM ? "AIM" : r == ROW_SPRINT ? "SPRINT" : r == ROW_CROUCH ? "CROUCH" : r == ROW_RESET ? "SET TO DEFAULT" : kbm_actions[r - ROW_ACTIONS].label; }
bool aim_assist_now() { return aim_assist && !net_online(); }
std::string kbm_row_value(int r) { if (r == ROW_INVERT_X) return tr(invert_x ? "ON" : "OFF"); if (r == ROW_INVERT) return tr(invert_y ? "ON" : "OFF"); if (r == ROW_ASSIST) return tr(aim_assist_now() ? "ON" : "OFF"); if (r == ROW_AIM) return tr(toggle_aim ? "TOGGLE" : "HOLD"); if (r == ROW_SPRINT) return tr(toggle_sprint ? "TOGGLE" : "HOLD"); if (r == ROW_CROUCH) return tr(toggle_crouch ? "TOGGLE" : "HOLD"); if (r == ROW_RESET) return " "; return waiting == r ? std::string(tr("PRESS A KEY")) : kbm_key_name(bound[r - ROW_ACTIONS]); }
int kbm_row_on(int r) { const bool on[ROW_ACTIONS] = { invert_x, invert_y, aim_assist_now(), toggle_aim, toggle_sprint, toggle_crouch }; return r >= 0 && r < ROW_ACTIONS && on[r]; }
void kbm_row_press(int r) {
    if (r < 0 || r >= ROW_COUNT) return; if (r == ROW_INVERT_X) invert_x = !invert_x; else if (r == ROW_INVERT) invert_y = !invert_y; else if (r == ROW_ASSIST) { if (net_online()) return; aim_assist = !aim_assist; } else if (r == ROW_AIM) toggle_aim = !toggle_aim; else if (r == ROW_SPRINT) toggle_sprint = !toggle_sprint; else if (r == ROW_CROUCH) toggle_crouch = !toggle_crouch; else if (r == ROW_RESET) {
        // Check every default before changing anything. A hidden quick key
        // may now use a default movement key, for example.
        const int count = editable_actions();
        for (int a = 0; a < count; ++a) if (hidden_key(kbm_actions[a].key, count)) return;
        const bool kept = net_online() && aim_assist;
        controls_default(count);
        if (kept) aim_assist = true;
    } else {
        if (r - ROW_ACTIONS >= editable_actions()) return;
        waiting = r; rows_changed = true; return;
    }
    rows_changed = true; controls_save();
}
static void key_chosen(int k) { // Esc keeps what it was, Delete leaves the action without a key. A key does one thing on foot, one in vehicles and one with the jetpack, so another action there loses it.
    const int a = waiting.exchange(-1) - ROW_ACTIONS; rows_changed = true; if (a < 0 || (k == 0x01 && a != A_PAUSE) || k == 0x43 || k == 0x57 || k == 0x15B || k == 0x15C) return; // F9, F11 and the Windows keys are taken
    if (k == 0x153 && a != A_PAUSE) k = 0;
    const int count = editable_actions();
    if (a >= count || hidden_key(k, count)) return;
    if (k) for (int b = 0; b < count; b++)
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
        if (b != a && bound[b] == k && (a >= A_QUICK_SAVE || b >= A_QUICK_SAVE || kbm_actions[b].where == kbm_actions[a].where))
#else
        if (b != a && bound[b] == k && kbm_actions[b].where == kbm_actions[a].where)
#endif
            bound[b] = b == A_PAUSE ? 0x01 : 0;
    bound[a] = k; bindings_version++; kz_log("controls: %s is now %s", kbm_actions[a].id, key_id(k).c_str()); controls_save();
}
bool kbm_rows_changed() { return rows_changed.exchange(false); }
const char* kbm_slider_label(int s) { return slides[s].label; } float kbm_slider_step(int s) { auto& d = slides[s]; return d.step / (d.most - d.least); }
float kbm_slider(int s) { auto& d = slides[s]; return (d.value - d.least) / (d.most - d.least); }
void kbm_slider(int s, float v) { auto& d = slides[s]; sliders_moved = now_ms(); if (slide_set(s, d.least + std::min(std::max(v, 0.f), 1.f) * (d.most - d.least))) controls_save(); }
void kbm_slider_move(int s, int way) { static int last, run; static u64 at; const u64 t = now_ms(); run = last == s * 2 + (way > 0) && t - at < 250 ? run + 1 : 0; last = s * 2 + (way > 0); at = t; kbm_slider(s, kbm_slider(s) + way * kbm_slider_step(s) * (run > 25 ? 10 : run > 8 ? 5 : 1)); }
std::string kbm_slider_value(int s) { char b[16]; snprintf(b, 16, slides[s].step < 1 ? "%.1f" : "%.0f%%", (float)slides[s].value); return b; }

void kz3_prompts_poll(); static void prompts_poll() { kz3_prompts_poll(); } // kz3_prompts.cpp
// ---- window
namespace rsx { void pointer_picture(const u32* px, u32 size, float hot); } // gpu/trophies.cpp
static void cursor_pixels(int size, u32* px) { // a blade in the light grey of the menus, with the red mark that stands at the selected entry; premultiplied
    static const float blade[][2] = { { 2, 2 }, { 2, 23.5f }, { 8.2f, 17.6f }, { 18.5f, 17.6f } }, mark[][2] = { { 9.5f, 20.2f }, { 20.5f, 20.2f }, { 19.2f, 23.4f }, { 8.2f, 23.4f } };
    auto dist = [](const float (*q)[2], float x, float y) { float d = 1e9f; bool in = false; for (int i = 0, j = 3; i < 4; j = i++) { float ex = q[j][0] - q[i][0], ey = q[j][1] - q[i][1], wx = x - q[i][0], wy = y - q[i][1], t = std::min(std::max((wx * ex + wy * ey) / (ex * ex + ey * ey), 0.f), 1.f); d = std::min(d, std::hypot(wx - ex * t, wy - ey * t)); if ((q[i][1] > y) != (q[j][1] > y) && x < ex * (y - q[i][1]) / ey + q[i][0]) in = !in; } return in ? -d : d; };
    const float k = 28.f / size; auto cover = [&](float d) { return std::min(std::max(.5f - d / k, 0.f), 1.f); };
    for (int y = 0; y < size; y++) for (int x = 0; x < size; x++) {
        float u = (x + .5f) * k, v = (y + .5f) * k, a = dist(blade, u, v), m = dist(mark, u, v), solid = std::max(cover(a - 1.2f), cover(m - 1.f)), light = cover(a), red = cover(m); float g = 236 - 3.2f * v; float r = (g * light + 178 * red), gr = (g * light + 8 * red), bl = ((g - 8) * light + 8 * red);
        auto c = [](float f) { return (u32)std::min(std::max(f, 0.f), 255.f); }; px[y * size + x] = (u32)(solid * 255 + .5f) << 24 | c(r * solid) << 16 | c(gr * solid) << 8 | c(bl * solid); }
    rsx::pointer_picture(px, (u32)size, 2 / k); if (const char* e = getenv("KZ_CURSOR_OUT")) if (FILE* f = fopen(e, "wb")) { fwrite(px, 4, (size_t)size * size, f); fclose(f); }
}
#ifdef _WIN32
namespace rsx { extern bool (*kz_window_message)(void* window, unsigned message, u64 w, s64 l, s64* result); } // gpu/vk.cpp
static bool captured; static HCURSOR own_cursor;
static HCURSOR make_cursor(int size) {
    BITMAPV5HEADER h{}; h.bV5Size = sizeof h; h.bV5Width = size; h.bV5Height = -size; h.bV5Planes = 1; h.bV5BitCount = 32; h.bV5Compression = BI_BITFIELDS; h.bV5RedMask = 0xFF0000; h.bV5GreenMask = 0xFF00; h.bV5BlueMask = 0xFF; h.bV5AlphaMask = 0xFF000000; void* bits = nullptr; HDC dc = GetDC(nullptr); HBITMAP b = CreateDIBSection(dc, (BITMAPINFO*)&h, DIB_RGB_COLORS, &bits, nullptr, 0); ReleaseDC(nullptr, dc); if (!b) return nullptr;
    cursor_pixels(size, (u32*)bits); const float k = 28.f / size;
    HBITMAP none = CreateBitmap(size, size, 1, 1, nullptr); ICONINFO ii{ FALSE, (DWORD)(2 / k), (DWORD)(2 / k), none, b }; HCURSOR r = (HCURSOR)CreateIconIndirect(&ii); DeleteObject(none); DeleteObject(b); return r;
}
static void capture(HWND h, bool on) { if (on) { RECT r; GetClientRect(h, &r); MapWindowPoints(h, nullptr, (POINT*)&r, 2); ClipCursor(&r); } else if (captured) ClipCursor(nullptr); captured = on; }
// Raw input. Each report is a WM_INPUT message; a fast mouse sends 1000 to 8000 a second, and handled one message at a time they can fall
// behind the hand: the view lags and then goes on turning after the mouse has stopped. So every WM_INPUT also takes all that waits
// (GetRawInputBuffer), and how long reports waited is noted: over 30 ms, the log says so every 10 seconds.
static void raw_event(const RAWINPUT& r) {
    if (r.header.dwType == RIM_TYPEMOUSE) {
        auto& q = r.data.mouse; if (!(q.usFlags & MOUSE_MOVE_ABSOLUTE)) mouse_event(q.lLastX, q.lLastY); else { static LONG x, y; static bool known; if (known) mouse_event((q.lLastX - x) / 16, (q.lLastY - y) / 16); x = q.lLastX; y = q.lLastY; known = true; } // absolute: remote desktops and tablets
        for (int i = 0; i < 5; i++) if (q.usButtonFlags & (3 << i * 2)) { const int b = KEY_MOUSE1 + (i < 2 && GetSystemMetrics(SM_SWAPBUTTON) ? i ^ 1 : i); /* raw input has the buttons as they lie on the mouse; a player who has them swapped in Windows means it here too */ if (q.usButtonFlags & (1 << i * 2)) key_event(b, true); if (q.usButtonFlags & (2 << i * 2)) key_event(b, false); }
        if (q.usButtonFlags & RI_MOUSE_WHEEL) { static int rest; rest += (SHORT)q.usButtonData; for (; rest >= WHEEL_DELTA; rest -= WHEEL_DELTA) key_event(KEY_WHEEL_UP, true); for (; rest <= -WHEEL_DELTA; rest += WHEEL_DELTA) key_event(KEY_WHEEL_DOWN, true); }
    } else if (r.header.dwType == RIM_TYPEKEYBOARD) {
        auto& q = r.data.keyboard; if (q.MakeCode == KEYBOARD_OVERRUN_MAKE_CODE || q.MakeCode > 0xFF || q.VKey == 0xFF || q.Flags & RI_KEY_E1) return; key_event(q.MakeCode | (q.Flags & RI_KEY_E0 ? 0x100 : 0), !(q.Flags & RI_KEY_BREAK)); // VKey FF: half of a longer sequence
    }
}
static void raw_waited(LONG posted) { // the message's time against now, both GetTickCount's
    static u64 since; static u32 reports, late; static LONG worst; const LONG wait = (LONG)GetTickCount() - posted; reports++; if (wait > 30) { late++; worst = std::max(worst, wait); }
    if (const u64 t = now_ms(); t - since >= 10000) { if (late) kz_log("input: %u of %u reports waited over 30 ms, up to %ld ms", late, reports, worst); since = t; reports = late = 0; worst = 0; }
}
static bool on_message(void* window, unsigned m, u64 w, s64 l, s64* result) {
    HWND h = (HWND)window;
    switch (m) {
    case WM_CREATE: {
        const DWORD sink = getenv("KZ_RAW_TEST") ? RIDEV_INPUTSINK : 0; RAWINPUTDEVICE d[2] = { { 1, 2, sink, h }, { 1, 6, sink, h } }; if (!RegisterRawInputDevices(d, 2, sizeof d[0])) kz_log("mouse and keyboard: cannot register (%lu)", GetLastError()); SetTimer(h, 1, 15, nullptr); return false; }
    case WM_INPUT: {
        raw_waited(GetMessageTime());
        RAWINPUT r; UINT n = sizeof r; if (GetRawInputData((HRAWINPUT)l, RID_INPUT, &r, &n, sizeof r.header) != (UINT)-1) raw_event(r); // a handle already read by GetRawInputBuffer gives -1
        alignas(8) static BYTE buf[32768]; // all the reports still waiting, oldest first
        for (int rounds = 0; rounds < 64; rounds++) { UINT size = sizeof buf; const UINT k = GetRawInputBuffer((PRAWINPUT)buf, &size, sizeof(RAWINPUTHEADER)); if (!k || k == (UINT)-1) break; PRAWINPUT q = (PRAWINPUT)buf; for (UINT i = 0; i < k; i++, q = (PRAWINPUT)(((ULONG_PTR)q + q->header.dwSize + 7) & ~(ULONG_PTR)7) /* NEXTRAWINPUTBLOCK */) raw_event(*q); }
        return false; }
    case WM_SIZE: { int size = std::min(std::max((int)HIWORD(l) * 34 / 1080, 28), 96); if (static int was; size != was && HIWORD(l)) { was = size; HCURSOR old = own_cursor; own_cursor = make_cursor(size); if (old) DestroyCursor(old); } return false; }
    case WM_KILLFOCUS: release_all(); capture(h, false); return false;
    case WM_TIMER: if (w == 1) { prompts_poll(); capture(h, GetForegroundWindow() == h && kz3_in_game()); *result = 0; return true; } return false;
    case WM_MOUSEMOVE: { // where in the picture, which keeps its shape inside the window
        RECT r; GetClientRect(h, &r); const float ww = (float)r.right, wh = (float)r.bottom, shape = picture_shape(), pw = std::min(ww, wh * shape), k = std::min(pw / 1280, pw / shape / 720); /* the menus stand on a 16:9 page in the middle of the picture (ASPECT RATIO) */ if (k <= 0) return false; float x = ((short)LOWORD(l) - (ww - 1280 * k) / 2) / k, y = ((short)HIWORD(l) - (wh - 720 * k) / 2) / k; if (x != cursor_x || y != cursor_y) { cursor_x = x; cursor_y = y; cursor_moves++; } return false; }
    case WM_SETCURSOR: if (LOWORD(l) == HTCLIENT) { const bool show = kz3_menu_visible() && !kz3_in_game(); SetCursor(show && !stereo_layout() /* gpu/trophies.cpp draws it for each eye */ ? own_cursor : nullptr); if (static const bool log = getenv("KZ_RAW_TEST") != nullptr; log) kz_log("cursor: %s", show ? own_cursor ? "own" : "missing" : "hidden"); *result = TRUE; return true; } return false;
    }
    return false;
}
#else
#include "kbm_window.inc"
#endif

// ---- scripts for tests without a window. KZ_KBM="12:w~2,14:mouse1,15:look/400/0~1": keys held from a time on, the mouse moving by so many counts per second.
// KZ_KBM_LIVE=file: the words in the file hold as long as they stand there ("w lshift look/100/0").
static void script_main() {
    struct Ev { double at, hold; int key; double dx, dy, round = 0, hz = 0; }; std::vector<Ev> ev; const char* s = getenv("KZ_KBM"), * live = getenv("KZ_KBM_LIVE"); if (s) kz_log("keyboard and mouse: script %s", s);
    static double to_x, to_y; static bool go, face; static std::string way; static size_t way_at; // "path/x/y/x/y..": one point after the other
    // "goto/x/y" walks there in a straight line, "face/x/y" only looks
    auto word = [](const std::string& w, Ev& e) { e.key = 0; e.dx = e.dy = 0; if (!w.compare(0, 7, "cursor/")) { char* p; float x = (float)strtod(w.c_str() + 7, &p), y = *p ? (float)strtod(p + 1, nullptr) : 0; if (x != cursor_x || y != cursor_y) { cursor_x = x; cursor_y = y; cursor_moves++; kbm_time = now_ms(); } return true; } if (!w.compare(0, 4, "gfx/")) { static std::string was; if (was != w) { was = w; char* p; int row = (int)strtol(w.c_str() + 4, &p, 10), n = *p ? atoi(p + 1) : 0; for (; n; n -= n > 0 ? 1 : -1) gfx_step(row, n); } return true; } if (!w.compare(0, 7, "trophy/")) { static std::string was; if (was != w) { was = w; trophy_test_unlock(atoi(w.c_str() + 7)); } return true; } if (!w.compare(0, 5, "path/")) { if (way != w) { way = w; way_at = 5; } for (;;) { char* p; const char* q = way.c_str() + way_at; to_x = strtod(q, &p); if (*p != '/') break; to_y = strtod(p + 1, &p); go = face = true; if (std::hypot(to_x - me_x, to_y - me_y) > .6 || *p != '/') break; way_at = p + 1 - way.c_str(); } return true; } if (!w.compare(0, 5, "goto/") || !w.compare(0, 5, "face/")) { char* p; to_x = strtod(w.c_str() + 5, &p); to_y = *p ? strtod(p + 1, nullptr) : 0; go = w[0] == 'g'; face = true; return true; } if (!w.compare(0, 7, "circle/")) { char* p; const double r = strtod(w.c_str() + 7, &p), hz = *p ? strtod(p + 1, nullptr) : 1; e.round = r; e.hz = hz; return true; } if (!w.compare(0, 5, "look/")) { char* p; e.dx = strtod(w.c_str() + 5, &p); e.dy = *p ? strtod(p + 1, nullptr) : 0; return true; } e.key = key_from(w); return e.key > 0; };
    for (std::string t = s ? s : ""; !t.empty();) { size_t c = t.find(','); std::string e = t.substr(0, c); t = c == t.npos ? "" : t.substr(c + 1); size_t q = e.find(':'), h = e.find('~'); Ev v{ atof(e.c_str()), h == e.npos ? .1 : atof(e.c_str() + h + 1) }; if (q == e.npos || !word(e.substr(q + 1, h == e.npos ? h : h - q - 1), v)) kz_fatal(nullptr, "KZ_KBM: cannot read \"%s\"", e.c_str()); ev.push_back(v); }
    const u64 t0 = gcm_time_ns(); bool was[KEY_COUNT]{}; double rx = 0, ry = 0, last = 0; std::vector<Ev> file;
    for (u64 n = 0;; n++) {
        Sleep(2); prompts_poll();
        if (live && n % 5 == 0) { file.clear(); go = face = false; std::ifstream f(live); std::string w; while (f >> w) { Ev e{}; if (w == "quit") sysutil_request_exit(); else if (word(w, e)) file.push_back(e); } }
        double t = (gcm_time_ns() - t0) / 1e9; /* not GetTickCount64: it goes in steps of 16 ms, and a scripted turn with it */ bool now[KEY_COUNT]{}; double dt = t - last; last = t; auto use = [&](const Ev& e) { if (e.key) now[e.key] = true; rx += e.dx * dt; ry += e.dy * dt; if (e.hz) { static double a; a += dt * e.hz * 6.2831853; const double v = e.round * e.hz * 6.2831853 * dt; rx -= sin(a) * v; ry += cos(a) * v; } }; // "circle/RADIUS/HZ": clockwise, so many times per second
        if (live && n % 250 == 0) kz_log("me %.2f %.2f %.2f looking %.0f at %llu", me_x.load(), me_y.load(), me_z.load(), me_dir.load(), (unsigned long long)gcm_time_ns());
        for (auto& e : ev) if (t >= e.at && t < e.at + e.hold) use(e); for (auto& e : file) use(e);
        if (face) { double x = to_x - me_x, y = to_y - me_y, d = atan2(x, y) * 57.29578 - me_dir; while (d > 180) d -= 360; while (d < -180) d += 360; rx += std::min(std::max(d * 4, -300.), 300.) * 10 / mouse_speed * dt * 20 / 2; if (go && fabs(d) < 20 && x * x + y * y > .3) now[bound[A_FORWARD]] = true; }
        for (int k = 1; k < KEY_COUNT; k++) if (now[k] != was[k]) key_event(k, was[k] = now[k]);
        int x = (int)rx, y = (int)ry; rx -= x; ry -= y; mouse_event(x, y);
    }
}

void kz3_physics_init(); // kz3_physics.cpp
void cheats_init(); // cheats.cpp
void kbm_init() {
    kz3_input_init(); steam_hid_start(); kz3_physics_init(); cheats_init(); kz3_cursor_init(); controls_load(); pad_map_load(); 
#ifdef _WIN32
    rsx::kz_window_message = on_message;
#else
    rsx::kz_window_event = on_window_event; rsx::kz_window_tick = on_window_tick;
#endif
    if (getenv("KZ_CURSOR_OUT")) make_cursor(128);
    if (getenv("KZ_KBM") || getenv("KZ_KBM_LIVE")) std::thread(script_main).detach();
}