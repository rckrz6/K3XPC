// Killzone 3 1.14: prompts for keyboard and mouse and for Xbox controllers (docs/INPUT_KZ3.md). The same idea as K2XPC's (INPUT.md, Prompts), at Killzone 3's addresses:
// - hints: the words of a hint with pictures are exchanged while 0x5B0DF4 lays them out (the ones that speak of turning the wireless controller);
// - menus: `<icon name=..>` becomes [A], [B], [LB] .. while 0x12F468 lays it out;
// - the sheet of button pictures is learnt where the game looks a button (0x82B424) or a stick (0x82B644) up on it.
// PS4 and PS5 controllers keep the game's own pictures and words. KZ_PROMPTS=xbox or =ps forces one (input.cpp); =pad=ps takes any controller for a PS4 one. KZ_HINT_LOG=1 logs hints, KZ_PROMPT_LOG=1 the sheet.
#include "hle.h"
#include "kbm_state.h"
#include "pad_map.h"
#include "pad.h"
#include "pad_prompts.h"
#include "port_settings.h"
#include "port_text.h"
#include "services.h"
#include "gpu/icons.h"
#include <atomic>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#if KZ_GAME == 3
bool pad_xbox_prompts(); // input.cpp: a non-PlayStation controller was used last
int pad_prompt_mode(); // 0 PS, 2 Xbox-style, 3 Nintendo, 5 Steam Deck
static bool non_ps_mode(int m) { return m == 2 || m == 3 || m == 5; }
// Steam Deck's shoulder/stick names and uncoloured face buttons, independent of Nintendo.
static const char* pad_name(const char* t, int mode) { if (mode != 5) return t; static const char* const other[][2] = { { "LB", "L1" }, { "RB", "R1" }, { "LT", "L2" }, { "RT", "R2" }, { "LS", "L3" }, { "RS", "R3" } }; for (auto& o : other) if (!strcmp(t, o[0])) return o[1]; return t; }
static u32 pad_color(u32 c, int mode) { return mode == 5 ? 0xDCDCDC : c; }
#define HOOK(a) PPU_FUNC(orig_##a); PPU_FUNC(sub_##a)
static bool mem_ok(u32 a) { return a >= 0x10000 && a < 0xE0000000 && !(a & 3); }
template <class... A> static u32 guest(PPUContext& ctx, u8* base, PPUFunc* f, A... a) { PPUContext c = ctx; c.r[1] -= 0x200; int i = 3; ((c.r[i++] = a), ...); f(c, base); return (u32)c.r[3]; } // a call out of the engine's own flow

// ---- the sheet of button pictures: {+0xC count, +0x10 records of 0x30 bytes {+0 button, +4 stick axis, .. +0x20 width, +0x24 height}, +0x20 corners (32 bytes each), +0x28 texture}
static std::mutex sheet_lock; static std::set<u32> sheets_seen;
static void sheet_seen(u32 sheet) {
    if (!mem_ok(sheet)) return; { std::lock_guard g(sheet_lock); if (!sheets_seen.insert(sheet).second) return; }
    static const bool log = getenv("KZ_PROMPT_LOG") != nullptr; if (!log) return;
    auto words = [](u32 a, int n) { std::string s; char b[16]; for (int i = 0; i < n; i++) { snprintf(b, 16, "%08X ", ld32(P(a + i * 4))); s += b; } return s; };
    const u32 n = ld32(P(sheet + 0xC)), rec = ld32(P(sheet + 0x10)), uv = ld32(P(sheet + 0x20));
    kz_log("prompts: sheet %08X: %s", sheet, words(sheet, 16).c_str()); kz_log("prompts: texture at +28: %s", words(sheet + 0x28, 24).c_str());
    if (n < 256 && mem_ok(rec) && mem_ok(uv)) for (u32 i = 0; i < n; i++) {
        float c[8]; for (int k = 0; k < 8; k++) { u32 v = ld32(P(uv + i * 32 + k * 4)); memcpy(&c[k], &v, 4); }
        kz_log("prompts:  %2u button %3d axis %3d size %d x %d  corners %.4f %.4f  %.4f %.4f  %.4f %.4f  %.4f %.4f  | %s", i, (s32)ld32(P(rec + i * 0x30)), (s32)ld32(P(rec + i * 0x30 + 4)), ld32(P(rec + i * 0x30 + 0x20)), ld32(P(rec + i * 0x30 + 0x24)), c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], words(rec + i * 0x30, 12).c_str());
    }
}
// The sheet is the same picture as Killzone 2's, with the buttons at the same places (its records and the picture, 20 December 2026): K2XPC's Xbox buttons go over them.
// The texture: {+8 width, +0xA height (16 bits each), +0x20 address, +0x24 size}; 1024x512 DXT5.
static u32 sheet_texture(u32 sheet) {
    const u32 t = mem_ok(sheet) ? ld32(P(sheet + 0x28)) : 0; if (!mem_ok(t)) return 0; const u32 wh = ld32(P(t + 8)), ea = ld32(P(t + 0x20)), size = ld32(P(t + 0x24));
    return wh == (1024u << 16 | 512u) && size == 0x80000 && ea >= 0xC0000000 ? ea : 0;
}
static std::atomic<u32> the_sheet{ 0 };
// What the copy of the sheet carries: 1 key caps (keyboard and mouse in use), 2 Xbox buttons drawn over the game's PlayStation buttons, at their places, so that the game's own lookups find them;
// 0 none, the game's own buttons (a PS4 or PS5 controller). The caps stand below the sheet and stay there with any controller, so that a hint laid out for the keyboard keeps its picture until it is
// laid out again (until 23 December 2026 not with a PS4 or PS5 one: such a hint showed a piece of another button).
static int prompt_mode() { static const char* e = getenv("KZ_PROMPTS"); if (e && !strcmp(e, "keys")) return 1; if (e && !strcmp(e, "pad=ps")) return kbm_active() ? 1 : 0; if (e && *e) return pad_prompt_mode(); return kbm_active() ? 1 : pad_prompt_mode(); }
// CO-OP in split screen with keyboard, mouse and one controller: hints show each player what he has in his hands. The sheet carries the controller's buttons all the while; the key caps are beside them. A menu follows the device used last.
static thread_local u32 asks_for;                                      // the player whose hint or HUD asks for a picture: 0 or 1
static int prompt_mode_of(u32 player) {
    if (!kz3_split()) return prompt_mode();
    const auto pair = pad_prompt_pair();
    if (pair.mixed()) return player == 0 && kbm_active() ? 1 : pair.mode((int)player);
    return player == 1 ? pad_prompt_mode() : pad_seated() ? 1 : prompt_mode();
}
static bool prompt_has_motion(u32 player) {
    return pad_motion_prompts(kz3_split() && !pad_seated() && player < 2 ? (int)player : -1);
}
static int sheet_mode(const SplitPadPrompts& pair) {
    const int m = pair.mixed() ? pair.base : pad_seated() ? pad_prompt_mode() : prompt_mode();
    return m || !pad_custom() ? m : 4;
}
u32 kz3_player_of(PPUContext& ctx, u8* base, u32 thing); u32 kz3_player_at(u32 joystick); int kz3_fn_key(int f); int kz3_fn_button(int f); // kz3_input.cpp: the key and the button of an engine action
enum : int { CAP_MOVE = -1, CAP_LOOK = -2, CAP_WHEEL = -3, CAP_CW = -4, CAP_CCW = -5, CAP_PAD = -100 }; // the movement keys, moving the mouse, its wheel either way, the mouse going round
static void stf(u32 a, float f) { u32 v; memcpy(&v, &f, 4); st32(P(a), v); }
struct PadPicture { int pad; const char* t; u32 color; };
static const PadPicture xbox_picture[PB_COUNT] = { { 1, "Y", 0xF0CB5A }, { 1, "B", 0xF77F7F }, { 1, "A", 0x7CCB6A }, { 1, "X", 0x86A9EE }, { 3, "LT", 0xFFFFFF }, { 3, "RT", 0xFFFFFF }, { 2, "LB", 0xFFFFFF }, { 2, "RB", 0xFFFFFF }, { 5, "MENU", 0xFFFFFF }, { 5, "VIEW", 0xFFFFFF }, { 2, "LS", 0xFFFFFF }, { 2, "RS", 0xFFFFFF }, { 14, "", 0xFFFFFF }, { 15, "", 0xFFFFFF }, { 16, "", 0xFFFFFF }, { 17, "", 0xFFFFFF } };
static const PadPicture switch_picture[PB_COUNT] = { { 1, "X", 0xFFFFFF }, { 1, "A", 0xFFFFFF }, { 1, "B", 0xFFFFFF }, { 1, "Y", 0xFFFFFF }, { 3, "ZL", 0xFFFFFF }, { 3, "ZR", 0xFFFFFF }, { 2, "L", 0xFFFFFF }, { 2, "R", 0xFFFFFF }, { 5, "+", 0xFFFFFF }, { 5, "-", 0xFFFFFF }, { 2, "LS", 0xFFFFFF }, { 2, "RS", 0xFFFFFF }, { 14, "", 0xFFFFFF }, { 15, "", 0xFFFFFF }, { 16, "", 0xFFFFFF }, { 17, "", 0xFFFFFF } };
static void grenade_tab(std::vector<rsx::KeyCap>& caps, int mode) { // CUSTOM CONTROLS: the tab on the grenades in the HUD shows one of the four shoulder buttons, in two sizes; all of them get the button that throws now
    const int b = pad_button(9); const bool x = non_ps_mode(mode); using T = PadPicture; const T* const xbox = mode == 3 ? switch_picture : xbox_picture;
    static const T ps[12] = { { 10, "", 0x58C9A8 }, { 11, "", 0xE8626C }, { 12, "", 0x86AEEA }, { 13, "", 0xDC92C6 }, { 3, "L2", 0xFFFFFF }, { 3, "R2", 0xFFFFFF }, { 2, "L1", 0xFFFFFF }, { 2, "R1", 0xFFFFFF }, { 5, "START", 0xFFFFFF }, { 5, "SELECT", 0xFFFFFF }, { 2, "L3", 0xFFFFFF }, { 2, "R3", 0xFFFFFF } }; T t = b < 0 ? T{ 2, "-", 0xFFFFFF } : x || b >= 12 ? xbox[b] : ps[b]; if (x) t.t = pad_name(t.t, mode), t.color = pad_color(t.color, mode);
    for (auto [y, w] : { std::pair{ 259, 53 }, { 286, 53 }, { 313, 63 }, { 340, 63 }, { 367, 53 }, { 394, 53 }, { 421, 63 }, { 448, 63 } }) { rsx::KeyCap c; c.over = true; c.x = 949; c.y = y; c.w = w; c.h = 26; c.pad = t.pad; c.text = t.t; c.color = t.color; caps.push_back(c); }
}
static void xbox_caps(std::vector<rsx::KeyCap>& caps, int mode, bool motion) { // K2XPC's (kbm.cpp): the places of the game's pictures on its 1024x512 sheet
    auto add = [&](int x, int y, int w, int h, int pad, const char* text, u32 color = 0xFFFFFF, bool dim = false) { rsx::KeyCap c; c.over = true; c.x = x; c.y = y; c.w = w; c.h = h; c.pad = pad; c.text = pad_name(text, mode); c.color = pad == 1 ? pad_color(color, mode) : color; c.dim = dim; caps.push_back(c); };
    const auto* p = mode == 3 ? switch_picture : xbox_picture;
    add(76, 248, 38, 38, 1, p[0].t, p[0].color); add(114, 248, 38, 38, 1, p[1].t, p[1].color); add(38, 248, 38, 38, 1, p[2].t, p[2].color); add(0, 248, 38, 38, 1, p[3].t, p[3].color); // triangle, circle, cross, square
    add(513, 211, 50, 24, 2, p[6].t); add(513, 239, 50, 24, 2, p[6].t, 0xFFFFFF, true); add(513, 269, 50, 24, 2, p[7].t); add(513, 297, 50, 24, 2, p[7].t, 0xFFFFFF, true); add(515, 323, 58, 30, 2, p[7].t); // L1, R1 and greyed, a large R1
    add(513, 353, 51, 28, 3, p[4].t); add(513, 382, 51, 28, 3, p[5].t);                                                      // L2, R2
    add(513, 411, 51, 28, 5, p[9].t); add(513, 440, 51, 29, 5, p[8].t);                                                  // SELECT, START
    add(566, 276, 31, 38, 14, ""); add(606, 243, 39, 32, 15, ""); add(598, 276, 31, 38, 16, ""); add(566, 243, 39, 32, 17, ""); // the d-pad: up, right, down, left
    add(646, 243, 41, 27, 4, "L"); add(688, 243, 41, 27, 4, "R"); add(646, 271, 41, 40, 4, "LS"); add(688, 271, 41, 40, 4, "RS"); // the sticks, and pressing them
    static const struct { int y, w, b; } tab[] = { { 259, 53, 4 }, { 286, 53, 5 }, { 313, 63, 5 }, { 340, 63, 4 }, { 367, 53, 6 }, { 394, 53, 7 }, { 421, 63, 7 }, { 448, 63, 6 } };
    if (pad_custom()) grenade_tab(caps, mode); else for (auto& t : tab) add(949, t.y, t.w, 26, t.w > 53 ? 3 : 2, p[t.b].t);                                                   // the tab on the grenades in the HUD
    if (!motion) { add(731, 168, 78, 54, 7, "L"); add(813, 168, 78, 54, 6, "L"); }                                                      // "turn the controller": the left stick with both shoulder buttons held (input.cpp)
}
static std::mutex caps_lock; static u32 cap_table, caps_version, caps_sheet; static std::map<int, int> cap_of; static int caps_mode = -1, caps_lang = -1; static u32 caps_made; static bool caps_ok; // key -> index in the table: per cap, 48 bytes of guest memory {four corners u v, width, height}
static void sheet_caps(u32 ea) { // caps_lock held
    const auto pair = pad_prompt_pair();
    int mode = sheet_mode(pair);
    const bool both = pair.mixed();
    const int other_mode = pair.extra;
    const int extra = both ? (other_mode == 3 ? 48 : other_mode == 5 ? 32 : 16) : 0;
    const bool base_motion = pad_motion_prompts(both ? 1 - pair.extra_player : -1);
    const bool motion = non_ps_mode(mode) && base_motion;
    const bool ps_stick = (mode == 0 || mode == 4) && !base_motion;
    const int motion_key = motion ? 64 : ps_stick ? 128 : 0; mode += extra + motion_key;
    static u32 pad_version; static bool pad_was; if (pad_version != pad_map_version() || pad_was != pad_custom()) { pad_version = pad_map_version(); pad_was = pad_custom(); caps_mode = -1; }
    if ((caps_version == bindings_version && caps_sheet == ea && caps_mode == mode && caps_lang == text_lang())) return; caps_lang = text_lang(); caps_version = bindings_version; caps_sheet = ea; caps_mode = mode; caps_made++; cap_of.clear(); mode -= motion_key;
    std::vector<rsx::KeyCap> caps; auto add = [&](int k) { if (!k || cap_of.count(k)) return; cap_of[k] = (int)caps.size(); rsx::KeyCap c;
        if (k == CAP_LOOK) c.mouse = 6; else if (k == CAP_WHEEL) c.mouse = 9; else if (k == CAP_CCW) c.mouse = 7; else if (k == CAP_CW) c.mouse = 8; else if (k >= KEY_MOUSE1 && k <= KEY_MOUSE3) c.mouse = k - KEY_MOUSE1 + 1; else if (k == KEY_WHEEL_UP) c.mouse = 4; else if (k == KEY_WHEEL_DOWN) c.mouse = 5;
        else if (k == CAP_MOVE) { for (int a : { A_FORWARD, A_LEFT, A_BACK, A_RIGHT }) c.text += kbm_key_name(bound[a]) + (a == A_RIGHT ? "" : " "); } else c.text = kbm_key_name(k); caps.push_back(c); };
    auto add_pad = [&](int code, int pad, const char* t, u32 color, int w, int h) { cap_of[CAP_PAD - code] = (int)caps.size(); rsx::KeyCap c; c.pad = pad; c.text = pad_name(t, other_mode); c.color = pad == 1 ? pad_color(color, other_mode) : color; c.w = w; c.h = h; caps.push_back(c); };
    for (int k : { CAP_MOVE, CAP_LOOK, CAP_WHEEL, CAP_CW, CAP_CCW }) add(k); for (auto& b : bound) add(b); add(KEY_MOUSE1); add(0x1C);
    if (both) { for (int b = 0; b < PB_COUNT; b++) { const auto& p = (extra == 48 ? switch_picture : xbox_picture)[b]; if (b == PB_L3 || b == PB_R3) add_pad(b, 4, p.t, p.color, 41, 40); else if (p.pad == 1) add_pad(b, 1, p.t, p.color, 38, 38); else if (p.pad == 2) add_pad(b, 2, p.t, p.color, 50, 24); else if (p.pad >= 14) add_pad(b, p.pad, "", p.color, 32, 38); else add_pad(b, p.pad, p.t, p.color, 51, 28); } // the sizes of the game's own
        add_pad(PB_COUNT, 4, "L", 0xFFFFFF, 41, 27); add_pad(PB_COUNT + 1, 4, "R", 0xFFFFFF, 41, 27); mode -= extra; }
    const size_t own = caps.size();
    if (non_ps_mode(mode)) xbox_caps(caps, mode, motion); else if (mode == 4) grenade_tab(caps, 0);
    else if (mode == 1) { // the tab on the grenades in the HUD, and "turn the controller" both ways, in their places
        auto over = [&](int x, int y, int w, int h, int mouse, int key) { rsx::KeyCap c; c.over = true; c.x = x; c.y = y; c.w = w; c.h = h; c.mouse = mouse; if (key >= KEY_MOUSE1 && key <= KEY_MOUSE3) c.mouse = key - KEY_MOUSE1 + 1; else if (!mouse) c.text = kbm_key_name(key); caps.push_back(c); };
        static const int labels[][4] = { { 950, 260, 51, 24 }, { 950, 287, 51, 24 }, { 950, 313, 61, 27 }, { 950, 340, 61, 27 }, { 950, 367, 51, 24 }, { 950, 394, 51, 24 }, { 950, 421, 61, 26 }, { 950, 448, 61, 26 } }; for (auto& l : labels) over(l[0], l[1], l[2], l[3], 0, bound[A_GRENADE]);
        over(731, 168, 78, 54, 8, 0); over(813, 168, 78, 54, 7, 0);
    }
    if (ps_stick) for (auto [x, pad] : { std::pair{731, 7}, std::pair{813, 6} }) { rsx::KeyCap c; c.over = true; c.x = x; c.y = 168; c.w = 78; c.h = 54; c.pad = pad; c.text = "L"; caps.push_back(c); }
    if (!cap_table) cap_table = svc_alloc(48 * 96, 16); caps_ok = own <= 96 && rsx::icon_caps(ea, caps); if (!caps_ok) kz_log("prompts: %zu pictures do not fit on the sheet", caps.size());
    if (caps_ok) for (size_t i = 0; i < own; i++) { auto& c = caps[i]; const u32 at = cap_table + (u32)i * 48; const float u0 = c.x / 1024.f, v0 = c.y / 512.f, u1 = (c.x + c.w) / 1024.f, v1 = (c.y + c.h) / 512.f; const float uv[8] = { u0, v0, u1, v0, u1, v1, u0, v1 }; for (int n = 0; n < 8; n++) stf(at + n * 4, uv[n]); st32(P(at + 32), c.w); st32(P(at + 36), c.h); }
}
void kz3_prompts_poll() { // the window's timer, and every lookup
    const int m = prompt_mode(); if (const u32 ea = the_sheet; ea) { std::lock_guard g(caps_lock); sheet_caps(ea); }
    static std::atomic<int> shown{ -1 }; if (shown.exchange(m) != m) { rsx::icon_caps_show(true); kz_log("prompts: %s", m == 1 ? "keyboard and mouse" : m == 2 ? "Xbox buttons" : m == 3 ? "Nintendo buttons" : m == 5 ? "the Steam Deck's buttons" : "the game's PlayStation buttons"); }
}
static void sheet_known(u32 sheet) { sheet_seen(sheet); if (const u32 ea = sheet_texture(sheet); ea && the_sheet.exchange(ea) != ea) kz_log("prompts: the button sheet is at %08X", ea); kz3_prompts_poll(); }
static bool cap_answer(PPUContext& ctx, u32 sheet, int key, u32 pu, u32 ps) { // true: answered with a key cap
    if (prompt_mode_of(asks_for) != 1 || !key || !mem_ok(pu) || !mem_ok(ps) || !sheet_texture(sheet)) return false; int i; { std::lock_guard g(caps_lock); const auto it = cap_of.find(key); i = caps_ok && (caps_mode == 1 || kz3_split()) && it != cap_of.end() ? it->second : -1; } if (i < 0) return false;
    const u32 at = cap_table + i * 48; st32(P(pu), at); st32(P(ps), ld32(P(at + 32))); st32(P(ps + 4), ld32(P(at + 36))); ctx.r[3] = 0; return true;
}
// Only the second layout needs alternate coordinates. The shared sheet already
// shows the base layout, which can itself be Xbox, Nintendo or Steam Deck.
static int button_at(u32 sheet, const u32* corners) {
    const u32 n = ld32(P(sheet + 0xC)), rec = ld32(P(sheet + 0x10)), uv = ld32(P(sheet + 0x20)); if (n > 256 || !mem_ok(rec) || !mem_ok(uv)) return -1;
    for (u32 i = 0; i < n; i++) if (const u32 b = ld32(P(rec + i * 0x30)); b < PB_COUNT) { bool same = true; for (int k = 0; k < 8; k++) same &= ld32(P(uv + i * 32 + k * 4)) == corners[k]; if (same) return (int)b; } return -1;
}
static int pad_key(u32 sheet, int kind, int id, const u32* corners) { if (kind == 2) return CAP_PAD - PB_COUNT - (id >= 2); const int b = button_at(sheet, corners); return b < 0 ? 0 : CAP_PAD - b; }
static void pad_answer(PPUContext& ctx, u32 sheet, int kind, int id, u32 pu, u32 ps) { // after the engine's own answer
    if ((s32)ctx.r[3] == -1 || !pad_prompt_pair().redirect((int)asks_for, prompt_mode_of(asks_for)) || !mem_ok(pu) || !mem_ok(ps) || !sheet_texture(sheet)) return; u32 at4[8]; const u32 from = ld32(P(pu)); if (!mem_ok(from)) return; for (int i = 0; i < 8; i++) at4[i] = ld32(P(from + i * 4)); const int key = pad_key(sheet, kind, id, at4); if (!key) return;
    std::lock_guard g(caps_lock); const auto it = cap_of.find(key); if (!caps_ok || it == cap_of.end()) return; const u32 at = cap_table + it->second * 48; st32(P(pu), at); st32(P(ps), ld32(P(at + 32))); st32(P(ps + 4), ld32(P(at + 36)));
}
bool kz3_skip_asked(); // kz3_cutscene.cpp
static thread_local bool up_zooms; // the hint being laid out speaks of the zoom where it says SelectUp
// Hints name the d-pad (SelectUp 71, Down, Left, Right), the game never listens to those: what it does there is the sniper's zoom or the way to the objective, and the weapons. A key, or a button of CUSTOM CONTROLS, belongs to that.
static int meant(int action) { switch (action) { case 71: return up_zooms ? 3 : 24; case 72: return 79; case 73: return 78; case 74: return 80; default: return action; } }
static bool zoom_wheel() { return bound[A_ZOOMIN] == KEY_WHEEL_UP && bound[A_ZOOMOUT] == KEY_WHEEL_DOWN; } // the sniper's zoom is on the wheel, as it is at first
static const s8 button_act[16] = { A_SWITCH, A_USE, A_JUMP, A_RELOAD, A_CROUCH, A_GRENADE, A_MELEE, A_FIRE, A_PAUSE, A_OBJECTIVES, A_SPRINT, A_AIM, A_DIRECTION, A_HEAVY, A_SIDEARM, A_PRIMARY }; // texts that name a button itself: what it does on foot
static thread_local int look_picture = CAP_LOOK;                        // while a hint of ours is laid out whose "look" picture is the mouse going round
// A hint is laid out once and stands until it is over: each of its pictures is {.. +8 width, height, +10 text, none, .. +24 -> four corners}. So that it shows the buttons of whatever is used now, a
// hint's picture gets an entry of its own here, one per question the engine asks: it is filled again when the device, a key or the language changes, and the size goes into the hint as it is drawn.
enum : int { ASK_BUTTON, ASK_ACTION, ASK_STICK };
struct HintIcon { int kind, id, extra; u32 player, at, native[10]; bool has_native; int mode; u32 version, sheet; }; // native: the game's own corners and size
static std::mutex hint_lock; static std::map<u32, HintIcon> hint_icons; static thread_local bool in_hint, native_only;
static int icon_key(int kind, int id, int extra) {
    switch (kind) { case ASK_BUTTON: return id == 2 && extra ? 0x1C : id < 16 ? bound[button_act[id]].load() : 0; case ASK_ACTION: return id == 3 && zoom_wheel() ? CAP_WHEEL : kz3_fn_key(id); default: return id < 2 ? CAP_MOVE : id < 4 ? extra : 0; }
}
static void icon_button(HintIcon& h) { // the picture of the button that an action is on now, straight from the sheet: a hint that stands on the screen while the player changes his controls
    const int b = h.kind == ASK_ACTION ? kz3_fn_button(h.id) : -1; if (b < 0 || !mem_ok(h.sheet)) return; const u32 n = ld32(P(h.sheet + 0xC)), rec = ld32(P(h.sheet + 0x10)), uv = ld32(P(h.sheet + 0x20)); if (n > 256 || !mem_ok(rec) || !mem_ok(uv)) return;
    for (u32 i = 0; i < n; i++) if ((s32)ld32(P(rec + i * 0x30)) == b) { for (int k = 0; k < 8; k++) h.native[k] = ld32(P(uv + i * 32 + k * 4)); h.native[8] = ld32(P(rec + i * 0x30 + 0x20)); h.native[9] = ld32(P(rec + i * 0x30 + 0x24)); h.has_native = true; return; }
}
static void icon_fill(HintIcon& h) { // caps_lock held
    const int mode = prompt_mode_of(h.player); if (h.mode == mode && h.version == caps_made) return; if (h.version && h.version != caps_made && h.player == (pad_seated() ? 1u : 0u)) icon_button(h); h.mode = mode; h.version = caps_made; int key = mode == 1 ? icon_key(h.kind, h.id, h.extra) : 0; if (pad_prompt_pair().redirect((int)h.player, mode) && h.has_native) key = pad_key(h.sheet, h.kind, h.id, h.native);
    if (static const bool plog = getenv("KZ_PROMPT_LOG") != nullptr; plog) kz_log("prompts: picture of %d %d for player %u: mode %d differ %d native %d key %d there %d ok %d", h.kind, h.id, h.player, mode, (int)pad_prompt_pair().mixed(), h.has_native, key, (int)cap_of.count(key), caps_ok);
    const auto it = key ? cap_of.find(key) : cap_of.end();
    if (key && caps_ok && it != cap_of.end()) for (int i = 0; i < 10; i++) st32(P(h.at + i * 4), ld32(P(cap_table + it->second * 48 + i * 4))); else if (h.has_native) for (int i = 0; i < 10; i++) st32(P(h.at + i * 4), h.native[i]);
}
template <class F> static void icon_ask(PPUContext& ctx, u32 sheet, int kind, int id, int extra, u32 pu, u32 ps, F engine) {
    sheet_known(sheet); if (native_only) { engine(); return; } const int key = icon_key(kind, id, extra);
    if (!in_hint || !mem_ok(pu) || !mem_ok(ps) || !sheet_texture(sheet)) { if (!cap_answer(ctx, sheet, key, pu, ps)) { engine(); pad_answer(ctx, sheet, kind, id, pu, ps); } return; }
    native_only = true; engine(); native_only = false; const bool has = (s32)ctx.r[3] != -1 && mem_ok(ld32(P(pu))); if (!has && !cap_answer(ctx, sheet, key, pu, ps)) { ctx.r[3] = (u64)(s64)-1; return; }
    std::lock_guard g(hint_lock); HintIcon* h = nullptr; for (auto& e : hint_icons) if (e.second.kind == kind && e.second.id == id && e.second.extra == extra && e.second.player == asks_for) h = &e.second;
    if (!h) { const u32 at = svc_alloc(48, 16); h = &(hint_icons[at] = { kind, id, extra, asks_for, at, {}, false, -1, 0, sheet }); }
    if (has) { const u32 c = ld32(P(pu)); for (int i = 0; i < 8; i++) h->native[i] = ld32(P(c + i * 4)); h->native[8] = ld32(P(ps)); h->native[9] = ld32(P(ps + 4)); h->has_native = true; }
    h->sheet = sheet; { std::lock_guard c(caps_lock); h->mode = -1; h->version = 0; icon_fill(*h); } st32(P(pu), h->at); st32(P(ps), ld32(P(h->at + 32))); st32(P(ps + 4), ld32(P(h->at + 36))); if (!has) ctx.r[3] = 0;
}
struct AsksFor { u32 was = asks_for; AsksFor(u32 player) { if (!kz3_split()) asks_for = 0; else if (player < 2) asks_for = player; } ~AsksFor() { asks_for = was; } };
static u32 named_player(u32 p) { return p != ~0u && mem_ok(p) && kz3_split() ? kz3_player_at(ld32(P(p + 0xBC))) : ~0u; } // {+BC his controller}; ~0: nobody named, it stays with whose HUD it is
// Each player of a split screen game has his own HUD. Its elements {+C whose} lay out their texts in these functions; the texts themselves do not say for whom they are.
#define ELEMENT(a) HOOK(a) { AsksFor w(kz3_split() ? kz3_player_of(ctx, base, ld32(P((u32)ctx.r[3] + 0xC))) : 0); orig_##a(ctx, base); }
ELEMENT(00838F94) ELEMENT(0085A18C) ELEMENT(0085AA10) ELEMENT(0085D61C) ELEMENT(0085F248) ELEMENT(00861C78) ELEMENT(00862194) ELEMENT(00863C4C) ELEMENT(0086488C) ELEMENT(00830668) ELEMENT(00858788)
HOOK(0081FD20) { // (.., list {count, items of 48 bytes} in r7, ..): a hint is drawn, once a frame; the places follow from the sizes here
    const u32 list = (u32)ctx.r[7]; if (mem_ok(list)) if (const u32 n = ld32(P(list)), items = ld32(P(list + 4)); n && n < 64 && mem_ok(items)) {
        kz3_prompts_poll(); std::lock_guard g(hint_lock); for (u32 i = 0; i < n; i++) if (const u32 at = items + i * 48; true) if (const auto h = hint_icons.find(ld32(P(at + 36))); h != hint_icons.end()) { { std::lock_guard c(caps_lock); icon_fill(h->second); } st32(P(at + 8), ld32(P(h->first + 32))); st32(P(at + 12), ld32(P(h->first + 36))); } }
    orig_0081FD20(ctx, base);
}
HOOK(0082B424) { icon_ask(ctx, (u32)ctx.r[3], ASK_BUTTON, (int)ctx.r[4], (u32)ctx.r[4] == 2 && kz3_skip_asked(), (u32)ctx.r[5], (u32)ctx.r[6], [&] { orig_0082B424(ctx, base); }); } // (sheet, button, corners**, size*): index or -1
HOOK(0082B4D8) { const u32 whose = (u32)ctx.r[5]; AsksFor a(named_player(whose)); /* the player himself, or 0 or -1 for nobody named */ const int act = meant((int)ctx.r[4]); if (pad_custom()) ctx.r[4] = (u32)act; icon_ask(ctx, (u32)ctx.r[3], ASK_ACTION, act, 0, (u32)ctx.r[6], (u32)ctx.r[7], [&] { orig_0082B4D8(ctx, base); }); } // (sheet, action, player, corners**, size*). Action 3, ZoomModeSwitch: the sniper's zoom
HOOK(0082B644) { icon_ask(ctx, (u32)ctx.r[3], ASK_STICK, (int)ctx.r[4], look_picture, (u32)ctx.r[5], (u32)ctx.r[6], [&] { orig_0082B644(ctx, base); }); } // (sheet, stick axis, corners**, size*)

// ---- hints. Text: {-, -, length, room, UTF-16BE characters}; ours is only looked at during the call.
struct InHint { bool was = in_hint; InHint() { in_hint = true; } ~InHint() { in_hint = was; } };
HOOK(005B0DF4) { // (context {+0x28 count, +0x2C the "default" pictures, +0x40 the sheet}, {+0x10 text, +0x14 the player}, ..)
    InHint in; AsksFor who(mem_ok((u32)ctx.r[4]) ? named_player(ld32(P((u32)ctx.r[4] + 0x14))) : ~0u); const u32 cx = (u32)ctx.r[3], at = (u32)ctx.r[4] + 0x10, old = mem_ok(at) ? ld32(P(at)) : 0; static const bool log = getenv("KZ_HINT_LOG") != nullptr, plog = getenv("KZ_PROMPT_LOG") != nullptr;
    if (mem_ok(cx)) sheet_known(ld32(P(cx + 0x40)));
    if (mem_ok(old)) if (const u32 n = ld32(P(old + 8)); n > 7 && n < 2000) {
        std::wstring t; for (u32 i = 0; i < n; i++) { const u8* c = P(old + 0x10 + i * 2); t += (wchar_t)(c[0] << 8 | c[1]); }
        static const char* const said_test = getenv("KZ_HINT_TEST"); const bool whole = said_test && *said_test == '='; if (whole && t.find(L"[ICON ") != t.npos) t = text_wide(said_test + 1); // tests: every hint with a picture is this one, as if it were the game's
        if (t.find(L"[ICON ") != t.npos) {
            const int mode = prompt_mode_of(asks_for); struct Up { bool was = up_zooms; ~Up() { up_zooms = was; } } up; up_zooms = hint_zooms(t); const std::wstring plain = (mode == 1 && hint_no_dpad(t)) || whole ? t : std::wstring(); const bool stick = mode != 1 && !prompt_has_motion(asks_for); const char* now = (mode == 1 || stick) ? hint_for_kz3(t, mode == 1) : nullptr;
            if (static const char* const test = getenv("KZ_HINT_TEST"); test && *test != '=') now = test; // tests: every hint with a picture says this text of port_text.cpp
            if (log) if (static std::set<std::wstring> said; said.insert(t).second) kz_log("hint: %s%s%s  [text %08X %08X %08X %08X]", text_utf8(t).c_str(), now ? " -> " : "", now ? tr(now) : "", ld32(P(old)), ld32(P(old + 4)), ld32(P(old + 8)), ld32(P(old + 12)));
            if (plog && mem_ok(cx)) if (static bool once; !once) { once = true; const u32 dn = ld32(P(cx + 0x28)), dl = ld32(P(cx + 0x2C)); for (u32 i = 0; i < dn && i < 16 && mem_ok(dl); i++) kz_log("prompts: default %u: %08X %08X %08X %08X", i, ld32(P(dl + i * 16)), ld32(P(dl + i * 16 + 4)), ld32(P(dl + i * 16 + 8)), ld32(P(dl + i * 16 + 12))); }
            if (now || !plain.empty()) {
                static std::mutex m; static std::map<std::wstring, u32> made; std::wstring w = now ? hint_text(now) : plain; if (mode == 1 && now) if (const std::wstring turn = L"[ICON group=default id=2]"; w.find(turn) != w.npos) { w.replace(w.find(turn), turn.size(), L"[ICON group=axisfunction id=LookX]"); look_picture = CAP_CCW; } u32 ours;
                { std::lock_guard g(m); u32& o = made[w]; if (!o) { const u32 len = (u32)w.size(), a = svc_alloc(0x12 + len * 2, 16); st32(P(a), ld32(P(old))); st32(P(a + 4), ld32(P(old + 4))); st32(P(a + 8), len); st32(P(a + 12), len); for (u32 i = 0; i < len; i++) { P(a + 0x10 + i * 2)[0] = (u8)(w[i] >> 8); P(a + 0x10 + i * 2)[1] = (u8)w[i]; } o = a; } ours = o; }
                st32(P(at), ours); orig_005B0DF4(ctx, base); look_picture = CAP_LOOK; if (ld32(P(at)) == ours) st32(P(at), old); return;
            }
        }
    }
    orig_005B0DF4(ctx, base);
}

// ---- menus: a button picture is a character of a symbol font, written <icon name=ok>. With an Xbox controller the button's letters stand there instead, [A];
// the d-pad, the sticks and the logos keep the game's pictures.
PPU_FUNC(sub_001C6064); PPU_FUNC(sub_001C56F8); PPU_FUNC(sub_0008E0D4);
// The legend at the bottom, for the pointer: each entry, "<icon name=cancel> BACK", is laid out by itself, one after the other. The reader has the whole of it, UTF-16BE from +8 to +10, and is measured with
// the engine's own function and the style of the moment, as 0x1C56F8 does it.
struct LegendText { std::string name; float width; }; static std::mutex legend_lock; static std::vector<LegendText> legend; static u64 legend_time;
static void legend_mark(PPUContext& ctx, u8* base, u32 text, const std::string& name, const std::wstring& key) {
    const u32 from = ld32(P(text + 8)), to = ld32(P(text + 0x10)); if (from & 1 || from < 0x10000 || to < from || to - from > 400) return; std::wstring w; bool tag = false; int tags = 0;
    for (u32 a = from; a < to; a += 2) { const wchar_t c = (wchar_t)(P(a)[0] << 8 | P(a)[1]); if (c == L'<') { tag = true; if (++tags == 1 && a != from) return; continue; } if (c == L'>') { if (tag && tags == 1) w += key; tag = false; continue; } if (!tag) w += c; } if (!tags || w.size() > 120) return;
    auto f = [](u32 a) { u32 v = ld32(P(a)); float r; memcpy(&r, &v, 4); return r; }; auto code = [](u32 a) { return kz_func_table[(a - kz_text_begin) / 4]; }; static const u32 buf = svc_alloc(256, 16); for (size_t i = 0; i <= w.size(); i++) { const wchar_t c = i < w.size() ? w[i] : 0; P(buf + (u32)i * 2)[0] = (u8)(c >> 8); P(buf + (u32)i * 2)[1] = (u8)c; }
    PPUContext c = ctx; c.r[1] -= 0x200; c.r[3] = text; code(0x1C5040)(c, base); const u32 style = (u32)c.r[3], font = mem_ok(style) ? ld32(P(style + 4)) : 0; if (!mem_ok(font)) return;
    PPUContext m = ctx; m.r[1] -= 0x200; m.r[3] = m.r[4] = font; m.r[5] = m.r[6] = buf; m.r[7] = 1; m.r[8] = (u64)-1; m.r[9] = style; m.f[1].d = f(style + 0x28); m.f[2].d = f(style + 0x34); code(0xB2F4B8)(m, base); const float wide = (float)m.f[1].d;
    std::lock_guard g(legend_lock); if (kbm_now() - legend_time > 300) legend.clear(); legend_time = kbm_now(); if (!legend.empty() && legend.back().name == name) legend.pop_back(); for (auto& l : legend) if (l.name == name) { legend.clear(); break; } legend.push_back({ name, wide });
    if (static const bool log = getenv("KZ_PROMPT_LOG") != nullptr; log) kz_log("prompts: legend %s \"%s\" is %.1f wide", name.c_str(), text_utf8(w).c_str(), wide);
}
std::string kz3_legend_at(float x) { std::lock_guard g(legend_lock); float at = 0; for (auto& l : legend) { if (x >= at - 4 && x < at + l.width + 6) return l.name; at += l.width + 17; } return {}; }
// A text is laid out once and then kept, so its buttons would stay those of whatever was used when the page came up. Which device each text with buttons was laid out for is kept here, and when another
// is used that text is read and laid out again as its turn comes in the frame; its string stays, so the menu's decoding effect does not run again. A text layout: {class table, .. +15C the string,
// +110 the layout it is in, +160 -> its "arrange me again" byte, .. +1B0 "a second pass", which gives the page its new width, as for a new text, +1B4 what makes the lines: {.. +4 "read the string again", ..}}.
struct IconText { u32 table; int mode; }; static std::mutex icon_lock; static std::map<u32, IconText> icon_texts; static std::set<u32> legends_old; static thread_local u32 laying; // legends whose entries have a new width; the layout whose text is being laid out
HOOK(00128858) { const u32 outer = laying; laying = (u32)ctx.r[3]; orig_00128858(ctx, base); laying = outer; } // (text layout): its string becomes lines
HOOK(0012FBD0) { // (text layout, seconds): once a frame, for every text of the page
    const u32 l = (u32)ctx.r[3]; const int mode = prompt_mode(); bool again = false;
    { std::lock_guard g(icon_lock); if (const auto t = icon_texts.find(l); t != icon_texts.end()) { if (ld32(P(l)) != t->second.table) icon_texts.erase(t); else if (t->second.mode != mode) { t->second.mode = mode; again = true; } } }
    if (again) {
        P(l + 0x1B4 + 4)[0] = 1; PPUContext c = ctx; c.r[1] -= 0x200; c.r[3] = l; sub_00128858(c, base); P(l + 0x1B0)[0] = 1; if (const u32 a = ld32(P(l + 0x160)); a >= 0x10000 && a < 0xE0000000) P(a)[0] = 1;
        { std::lock_guard g(icon_lock); legends_old.insert(ld32(P(l + 0x110))); }
        if (static const bool log = getenv("KZ_PROMPT_LOG") != nullptr; log) kz_log("prompts: text %08X is laid out again (%d)", l, mode);
    }
    orig_0012FBD0(ctx, base);
}
HOOK(00129900) { // (legend, its element {.. +178 "changed": the entries are placed one after the other, by their widths}): once a frame
    const u32 l = (u32)ctx.r[3], el = (u32)ctx.r[4]; bool again; { std::lock_guard g(icon_lock); again = legends_old.erase(l) != 0; } if (again && mem_ok(el)) P(el + 0x178)[0] = 1; orig_00129900(ctx, base);
}
HOOK(0012F468) { // (text being laid out, attributes): 1 when it was taken
    const int mode = prompt_mode(); if (laying) { std::lock_guard g(icon_lock); icon_texts[laying] = { ld32(P(laying)), mode }; } if (!mode) { orig_0012F468(ctx, base); return; }
    constexpr u32 CANCEL_FIRST = 0xE84B5C, OK_FIRST = 0xE84C44; // "name=cancel|triangle|..", "name=ok|triangle|..": the n-th name is the n-th picture of the font
    const u32 text = (u32)ctx.r[3], attr = (u32)ctx.r[4], at = (u32)ctx.r[1] - 0x40; st32(P(at), ~0u); const bool cross = guest(ctx, base, sub_0008E0D4) & 0xFF;
    guest(ctx, base, sub_001C6064, text, attr, cross ? CANCEL_FIRST : OK_FIRST, at, 0u); const u32 n = ld32(P(at));
    static const std::vector<std::string> names[2] = { [] { std::vector<std::string> v; std::string s = (const char*)P(0xE84B5C) + 5; for (size_t p = 0;;) { size_t q = s.find('|', p); v.push_back(s.substr(p, q - p)); if (q == s.npos) break; p = q + 1; } return v; }(),
                                                       [] { std::vector<std::string> v; std::string s = (const char*)P(0xE84C44) + 5; for (size_t p = 0;;) { size_t q = s.find('|', p); v.push_back(s.substr(p, q - p)); if (q == s.npos) break; p = q + 1; } return v; }() };
    const auto& list = names[cross ? 0 : 1]; std::string name = n < list.size() ? list[n] : "";
    static const std::map<std::string, const char*> keys = { { "ok", "ENTER" }, { "cancel", "ESC" }, { "triangle", "Z" }, { "square", "X" }, { "circle", "ESC" }, { "cross", "ENTER" }, { "left", "LEFT" }, { "right", "RIGHT" }, { "up", "UP" }, { "down", "DOWN" }, { "L1", "Q" }, { "R1", "E" }, { "updown", "UP/DOWN" }, { "leftright", "LEFT/RIGHT" }, { "leftrightupdown", "ARROWS" }, { "start", "O" }, { "select", "TAB" } };
    if (mode == 1) if (auto k = keys.find(name); k != keys.end()) {
        std::string t = k->second; if (name == "square" && film_state != FILM_NONE) t = "ENTER"; if (t == "UP/DOWN") t = std::string(tr("UP")) + "/" + tr("DOWN"); else if (t == "LEFT/RIGHT") t = std::string(tr("LEFT")) + "/" + tr("RIGHT"); else if (t == "UP" || t == "DOWN" || t == "LEFT" || t == "RIGHT" || t == "ARROWS") t = tr(t.c_str());
        legend_mark(ctx, base, text, name, L"[" + text_wide(t.c_str()) + L"]");
        for (wchar_t c : L"[" + text_wide(t.c_str()) + L"]") guest(ctx, base, sub_001C56F8, text, (u32)c); ctx.r[3] = 1; return; }
    if (non_ps_mode(mode)) { // the d-pad in words: its pictures in the font are the PlayStation's
        static const std::map<std::string, std::vector<const char*>> ways = { { "up", { "UP" } }, { "down", { "DOWN" } }, { "left", { "LEFT" } }, { "right", { "RIGHT" } }, { "updown", { "UP", "DOWN" } }, { "leftright", { "LEFT", "RIGHT" } }, { "leftrightupdown", {} } };
        if (const auto d = ways.find(name); d != ways.end()) { std::string t; for (const char* w : d->second) t += (t.empty() ? "" : "/") + std::string(tr(w)); if (t.empty()) t = "D-PAD"; for (wchar_t c : L"[" + text_wide(t.c_str()) + L"]") guest(ctx, base, sub_001C56F8, text, (u32)c); ctx.r[3] = 1; return; } }
    // `cross` is set where circle confirms; the XInput pad is read by position (A where cross is), so ok and cancel follow the positions
    if (name == "ok") name = cross ? "circle" : "cross"; else if (name == "cancel") name = cross ? "cross" : "circle";
    static const std::map<std::string, const char*> xbox = { { "triangle", "Y" }, { "circle", "B" }, { "cross", "A" }, { "square", "X" }, { "L1", "LB" }, { "R1", "RB" }, { "L2", "LT" }, { "R2", "RT" }, { "L3", "LS" }, { "R3", "RS" }, { "start", "MENU" }, { "select", "VIEW" } };
    static const std::map<std::string, const char*> nintendo = { { "triangle", "X" }, { "circle", "A" }, { "cross", "B" }, { "square", "Y" }, { "L1", "L" }, { "R1", "R" }, { "L2", "ZL" }, { "R2", "ZR" }, { "L3", "LS" }, { "R3", "RS" }, { "start", "+" }, { "select", "-" } };
    const auto& labels = mode == 3 ? nintendo : xbox;
    const auto k = (non_ps_mode(mode)) ? labels.find(name) : labels.end(); if (k == labels.end()) { if (!name.empty()) if (static std::set<std::string> said; said.insert(name).second) kz_log("prompts: menu button \"%s\" keeps the game's picture", name.c_str()); orig_0012F468(ctx, base); return; }
    for (wchar_t c : L"[" + text_wide(pad_name(k->second, mode)) + L"]") guest(ctx, base, sub_001C56F8, text, (u32)c); ctx.r[3] = 1;
}
#endif
