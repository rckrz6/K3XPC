// Keyboard and mouse in Killzone 3 1.14, as in K2XPC (docs/INPUT_KZ3.md, "Keyboard and mouse"): nothing passes through a controller. The engine's joystick object is asked in a handful of
// functions "is this action down", "where does the player walk", "how far does the view turn", and those are answered from the keys and from the raw mouse counts (kbm.cpp).
#include "cheats.h"
#include "gyro.h"
#include "net.h"
#include "kbm_state.h"
#include "hands.h"
#include "hle.h"
#include "pad_map.h"
#include "pad.h"
#include "pad_share.h"
#include "port_settings.h"
#include "services.h"
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <vector>
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
bool manual_restore_cover();
void manual_soldier_tick(PPUContext&);
#endif
#if KZ_GAME == 3
#define HOOK(a) PPU_FUNC(orig_##a); PPU_FUNC(sub_##a)
constexpr u32 G = 0x15FCF80, GAME = 0x141C030;                         // the engine's input owner: {.. +770 +774 who has the controller, +77C player profile, +850}; the game
static bool mem_ok(u32 a) { return a >= 0x10000 && a < 0xE0000000 && !(a & 3); }
static float ldf(u32 a) { u32 v = ld32(P(a)); float f; memcpy(&f, &v, 4); return f; }
static void stf(u32 a, float f) { u32 v; memcpy(&v, &f, 4); st32(P(a), v); }
static u64 now_ms() { return kbm_now(); }
static bool logs() { static const bool on = getenv("KZ_KBM_LOG") != nullptr; return on; }
u64 gcm_time_ns(); u64 gcm_blank_ns(); /* gcm.cpp */ u64 pace_world(); // pacing.cpp
static bool cam_logs() { static const bool on = getenv("KZ_CAM_LOG") != nullptr; return on; }
static u32 profile() { const u32 p = ld32(P(G + 0x77C)); return mem_ok(p) ? p : 0; }
static bool game_listens() { const u32 a = ld32(P(G + 0x774)), game = ld32(P(GAME)); const u32 top = a && !ld32(P(G + 0x850)) ? a : ld32(P(G + 0x770)); return game && top == game; } // the joystick's own test (4DC190)
static std::atomic<bool> ticked; bool kz3_mouse_for_view() { return !ticked || game_listens(); } // for the window thread: before the first tick the game's memory may not be there yet
static std::atomic<u64> last_tick; static u64 film_play_test() { static const u64 ms = getenv("KZ_FILM_PLAY") ? atoi(getenv("KZ_FILM_PLAY")) : 0; return ms; } // tests: play goes on for so many ms after a film has opened
bool kz3_in_game() { if (const u64 ms = film_play_test()) if (const u64 o = film_opened; o && now_ms() - o < ms) return true; return now_ms() - last_tick < 150; } unsigned long long kz3_last_play() { return last_tick; }
bool kz3_film_on() { return ld32(P(0x15FF7B8)) != 0; } // the MovieResource being played (docs/INPUT_KZ3.md)

// ---- the engine's actions (its EDeviceFunction, the table at EA72BC) and ours
constexpr int FN = 84; enum : int { F_FIRE = 0, F_ALTFIRE = 1, F_ZOOM = 2, F_ZOOMMODE = 3, F_SPRINT = 4, F_NEXTWEAPON = 17, F_SKIP = 28, F_GRAB_L = 30, F_GRAB_R = 31, F_SLOT = 78 }; // F_SLOT + 0, 1, 2: the weapons on the d-pad's left, down and right
// 75 opens the objectives when it is let go, but only when 77 saw the same button go down (7C9290: held for half a second with a Move, it calibrates that instead)
static const s8 fn_act[FN] = {
    A_FIRE, A_ALTFIRE, A_AIM, -1, A_SPRINT, A_JUMP, A_USE, A_RELOAD, -1, A_GRENADE, A_RELOAD, A_RELOAD, A_CROUCH, A_CROUCH, A_CROUCH, A_JUMP, -1, -1, A_USE, A_LIGHT, A_MELEE, A_ALTFIRE, A_JUMP, A_RELOAD, A_DIRECTION, // 0..24
    -1, -1, -1, -1, -1, A_FIRE, A_AIM, -1,                                                                            // 25..32: for the Move, skipping (kbm_menu_pad does that), the grabs, voice
    A_VFIRE, A_VFIRE2, A_VFIRE, A_VFIRE2, A_FORWARD, A_BACK, A_VBRAKE, A_VTURRETL, A_VTURRETR, A_VEXIT, A_VZOOM, A_VVIEW, A_FORWARD, A_BACK, A_VBOOST, A_RELOAD, // 33..48: land vehicles; 48 puts the camera back (a hint in the HAMR says so; square, which is RELOAD on foot)
    A_VBRAKE, A_VFIRE, A_VFIRE2, A_VBRAKE, A_VBRAKE, A_FORWARD, A_BACK,                                               // 49..55: buggy, Hammer
    A_VFIRE, A_VFIRE2, A_VZOOM, A_VVIEW, A_VBRAKE, A_VBOOST,                                                          // 56..61: exoskeleton
    A_VFIRE2, A_VEXIT, A_VFIRE, A_VFIRE2, A_VFIRE, A_VFIRE2, A_VZOOM,                                                 // 62..68: mounted guns
    A_JET, A_JUMP,                                                                                                    // 69 the jetpack's climb (until 27 December 2026 with SPRINT, so that Shift did both), 70 its burst
    -1, -1, -1, -1, A_OBJECTIVES, A_PAUSE, A_OBJECTIVES, A_PRIMARY, A_SIDEARM, A_HEAVY, -1, -1, -1 };
// A mounted gun with two kinds of fire (the HAMR's machine gun and cannon) asks for ZoomSwitch, the zoom on foot. Its second fire is on the same mouse button as aiming, so there the zoom is VEHICLE ZOOM.
static std::atomic<u64> gun_at[2], gun_two_at[2]; static bool two_fire_gun() { const u64 t = now_ms(); return t - gun_at[0] < 300 && t - gun_two_at[0] < 1000; } // per player
// The climb is asked for in every tick in which the weapon in the player's hands is the jetpack (69C3A0), and never otherwise. So long its key, F as at first, is the jetpack's alone: the flashlight, or whatever else has that key on
// foot, waits. But for JUMP, which is the jetpack's burst, and PAUSE.
static std::atomic<u64> jet_at[2]; static bool jet_on(u32 user) { return now_ms() - jet_at[user] < 300; }
int kz3_fn_key(int f) { // for the prompts: the key of an engine action, 0 none
    if (f == F_ZOOM && two_fire_gun()) return bound[A_VZOOM];
    if (f == F_SKIP || f == F_SKIP + 1) return 0x1C; if (f >= 71 && f <= 74) { static const s8 way[4] = { A_DIRECTION, A_SIDEARM, A_PRIMARY, A_HEAVY }; return bound[way[f - 71]]; } /* SelectUp, Down, Left, Right: only hints name them */ if (f == F_NEXTWEAPON) return bound[A_SWITCH]; if (f == F_ZOOMMODE) return bound[A_ZOOMIN]; return f >= 0 && f < FN && fn_act[f] >= 0 ? bound[fn_act[f]].load() : 0; }

// ---- calls out of the engine's own flow: a function by its address, or by its place in an object's table. False when there is nothing to call, so that an answer of 0 is never a guess
template <class... A> static bool guest_ask(PPUContext& ctx, u8* base, u32 code, u32& answer, A... a) {
    if (code - kz_text_begin >= kz_text_end - kz_text_begin || (code & 3)) return false; PPUFunc* f = kz_func_table[(code - kz_text_begin) / 4]; if (!f) return false;
    PPUContext c = ctx; c.r[1] -= 0x200; int i = 3; ((c.r[i++] = a), ...); f(c, base); answer = (u32)c.r[3]; return true;
}
template <class... A> static bool guest_ask_object(PPUContext& ctx, u8* base, u32 object, u32 slot, u32& answer, A... a) {
    if (!mem_ok(object)) return false; const u32 t = ld32(P(object)); if (!mem_ok(t)) return false; const u32 d = ld32(P(t + slot)); if (!mem_ok(d)) return false;
    PPUContext c = ctx; c.r[2] = ld32(P(d + 4)); return guest_ask(c, base, ld32(P(d)), answer, object, a...);
}
template <class... A> static u32 guest_virtual(PPUContext& ctx, u8* base, u32 object, u32 slot, A... a) { u32 v = 0; return guest_ask_object(ctx, base, object, slot, v, a...) ? v : 0; }

// ---- CO-OP in split screen. A joystick's first word is its player, 0 or 1; anything a player walks with, drives or holds knows its player (its table +130), who has the joystick at +BC. Keyboard and mouse are the first
// player's; the second always has a controller. CUSTOM CONTROLS belong to the controller: with one controller in split screen to the second player's. The profile has a block of 464 bytes per player from +E0 on.
bool kz3_split() { const u32 a = ld32(P(G + 0x778)); return mem_ok(a) && P(a + 0x100)[0]; } // IsSplitScreenGame
int kz3_paused_by() { return ld32(P(G + 0x85C)) == 1 ? 1 : 0; }
static u32 pad_user() { return pad_seated() ? 1 : 0; } constexpr u32 PLAYER = 464;
static u32 user_of(u32 at) { return mem_ok(at) && ld32(P(at)) == 1 ? 1 : 0; }
static u32 joystick_of(PPUContext& ctx, u8* base, u32 thing) { const u32 p = mem_ok(thing) ? guest_virtual(ctx, base, thing, 0x130) : 0; return mem_ok(p) ? ld32(P(p + 0xBC)) : 0; }
u32 kz3_player_at(u32 joystick) { return user_of(joystick); }
u32 kz3_player_of(PPUContext& ctx, u8* base, u32 thing) { return user_of(joystick_of(ctx, base, thing)); } // kz3_prompts.cpp: whose HUD
static bool has_keys(u32 at) { return !kz3_split() || !user_of(at); }  // may keyboard and mouse speak for this one
static bool keys_play(u32 at) { return has_keys(at) && (kbm_active() || pad_seated()); } // and do they now, rather than his controller
static bool keys_play(PPUContext& ctx, u8* base, u32 thing) { return kz3_split() ? keys_play(joystick_of(ctx, base, thing)) : kbm_active(); }
// ---- the joystick object: {+0 port, +4 one state word per button {1 down, 2 changed in this tick, 4 ignored until released}, +58 how far each is down}. Ours has the same, per action.
struct Joy { u32 at = 0; u64 used = 0; bool was_on = false, tab_moved = false; u64 tab_since = 0; u32 st[A_COUNT]{}, fn[FN]{}, seen[KEY_COUNT]{}; bool push[FN]{}; s64 mx = 0, my = 0, round = 0, side = 0; int dx = 0, dy = 0; double gx = 0, gy = 0, gyro_x = 0, gyro_y = 0; double spin = 0; PadShare share; PadShare::Set asked; int leave = -1; }; // share .. leave: CUSTOM CONTROLS (share_tick)
static Joy joys[8]; static Joy* joy(u32 at) { for (auto& j : joys) if (j.at == at && at) return &j; return nullptr; }
// ---- GYRO AIMING (gyro.h, K3XPC's issue 66, as in K2XPC): what the controller itself is turned turns the view by as many degrees, times GYRO SENSITIVITY and less through sights that enlarge, without the stick's curve, dead zone, help or sensitivity.
// It is a hand like the mouse's: each tick gets what came since the last (Joy::gx, gy), and each frame what came since the tick. On foot it is added where the engine adds what else turns the soldier (698A98), so the stick does what it always did; in
// vehicles and at guns beside the stick (4DDA48). Of a split screen game it is no part: there the sum of all controllers would turn one player.
static std::atomic<u64> soldier_tick, ride_tick, gyro_time; static bool gyro_turns() { return now_ms() - gyro_time < 500; } static float gyro_zoom(bool ride); static bool gyro_steers(bool& ride);
struct Turned { double x = 0, y = 0; }; static Turned gyro_until(u64 ns) { // degrees right and up until that time (gcm_time_ns), as far as it steered
    static std::mutex m; static Turned way; static double had_r, had_u; static s64 had_at; static bool was; std::lock_guard g(m); gyro_world = gfx_get(GFX_GYRO_TYPE) != 0; bool ride = false; const bool on = gyro_steers(ride); double r, u; if ((!on && !was) || !gyro_way(ns / 1e9, r, u)) return way;
    const double dr = r - had_r, du = u - had_u; const bool before = was && (s64)ns - had_at < 250000000; had_r = r; had_u = u; had_at = (s64)ns; was = on; if (!on || !before) return way; // what was turned before it steers does not count
    const double k = gfx_get(GFX_GYRO_SENS) / 100. * gyro_zoom(ride); way.x += dr * k; way.y += du * k; if (std::hypot(dr, du) > 1e-5) gyro_time = now_ms();
    if (static const bool log = getenv("KZ_GYRO_LOG") != nullptr; log) if (static u64 said; now_ms() - said > 100) { said = now_ms(); kz_log("gyro: right %.2f up %.2f, factor %.3f%s", r, u, k, ride ? ", vehicle" : ""); } return way;
}
static u32 player_at; static Joy* player_joy() { return joy(player_at); } // the one that the player's look or walk was asked of last
static u32 step(u32 was, bool down) { u32 n = (down ? 1u : 0u) | ((was & 1) != (u32)down ? 2u : 0u); if (was & 4 && n & 1) n = (n | 4) & ~3u; return n; } // as in 4DC190
// The weapon display. SWITCH WEAPON tapped is the next weapon. Held, the game's own display of the three weapons (left, down, right, as on the d-pad) stays open and the mouse stops turning the
// view: a flick to a side takes the weapon there, the wheel goes from one to the next. The engine is told that the d-pad is held that way, so everything about the choice is its own.
static u32 player_body, soldier_self;                                  // the player's soldier and its controller (69A078)
u32 kz3_player() { return (u32)player_body; } u32 kz3_soldier() { return soldier_self; } // tests (port_menu.cpp, KZ_LUA_LIVE)
static std::atomic<bool> tab_open{ false }; static int tab_slot = -1; static double tab_x, tab_y; constexpr u64 TAB_AFTER = 180; constexpr double FLICK = 70;
static void weapon_tab(Joy& j, bool on, bool key, int wheel) {
    const u64 t = now_ms(); const bool was = tab_open;
    if (!on) { tab_open = false; tab_slot = -1; j.tab_since = 0; return; }
    if (key) {
        if (!j.tab_since) { j.tab_since = t; tab_slot = -1; tab_x = tab_y = 0; }
        if (t - j.tab_since >= TAB_AFTER || wheel) tab_open = true;     // the wheel asks for it at once
        if (tab_open) {
            tab_x += j.dx; tab_y += j.dy; j.dx = j.dy = 0; if (std::hypot(tab_x, tab_y) > FLICK) { const int s = std::fabs(tab_x) > std::fabs(tab_y) ? (tab_x < 0 ? 0 : 2) : tab_y > 0 ? 1 : -1; if (s >= 0) tab_slot = s; tab_x = tab_y = 0; }
            if (wheel && soldier_self) { const auto item = [](int k) { return ld32(P(soldier_self + 0x2C4 + k * 16)); }; int k = tab_slot; if (k < 0) for (int i = 0; i < 3; i++) if (const u32 h = ld32(P(soldier_self + 0xE0)); h && item(i) == h - 12) k = i; // from the weapon in his hands on, past empty places
                for (int i = 0; i < 3; i++) { k = k < 0 ? 0 : (k + (wheel > 0 ? 1 : 2)) % 3; if (item(k)) break; } tab_slot = k; }
        }
    } else { if (j.tab_since && !tab_open) j.push[F_NEXTWEAPON] = true; j.tab_since = 0; tab_open = false; tab_slot = -1; }
    if (logs() && tab_open != was) kz_log("weapon display: %s", tab_open ? "open" : "closed");
}

static void share_tick(Joy& j, u32 at, bool listens); bool kz3_skip_asked(); // kz3_cutscene.cpp
static u32 skip_from = 0; static u64 skip_at = 0; PPU_FUNC(orig_004DE160);
// The game compares analog pressure with the joystick settings' per-button bytes.
// The stock L2/R2 values are 150/255 (~59%); use 13/255 (~5%) so the host gate controls activation.
// Leave non-stock settings untouched; input.cpp gates analog pressure and digital bits together.
static void lower_trigger_thresholds(u32 at) {
    constexpr u32 settings_offset = 0x19C, pressure_offset = 0x28;
    constexpr u8 stock = 150, threshold = 13;
    static_assert(PB_L2 == 4 && PB_R2 == 5);
    if (!mem_ok(at) || !guest_mapped(at + settings_offset)) return;
    const u32 settings = ld32(P(at + settings_offset));
    if (!mem_ok(settings) || !guest_mapped(settings + pressure_offset + PB_L2)
        || !guest_mapped(settings + pressure_offset + PB_R2)) return;
    u8* pressure = P(settings + pressure_offset);
    if (pressure[PB_L2] == stock && pressure[PB_R2] == stock)
        pressure[PB_L2] = pressure[PB_R2] = threshold;
}
HOOK(004DC190) { // one update per logic tick: (joystick)
    const u32 at = (u32)ctx.r[3]; if (static const bool old = getenv("KZ_TRIGGER_OLD") != nullptr; !old) lower_trigger_thresholds(at); orig_004DC190(ctx, base);
    if (static const bool tell = getenv("KZ_TRIGGER_LOG") != nullptr; tell) if (const u32 set = ld32(P(at + 0x19C)); mem_ok(set)) { static u32 was = ~0u; const u32 now = (at & 0xFFF0) << 12 | (ld32(P(at + 4 + 4 * PB_L2)) & 1) | (ld32(P(at + 4 + 4 * PB_R2)) & 1) << 1; if (now != was) { was = now; std::string all; for (u32 i = 0; i < 16; i++) all += std::to_string(*P(set + 0x28 + i)) + " "; kz_log("triggers: joystick %08X left %d right %d, wanted %s", at, now & 1, now >> 1 & 1, all.c_str()); } }
    Joy* j = joy(at); if (!j) { j = &joys[0]; for (auto& k : joys) if (k.used < j->used) j = &k; *j = {}; j->at = at; for (int k = 0; k < KEY_COUNT; k++) j->seen[k] = presses[k]; j->mx = moved_x; j->my = moved_y; { const Turned t = gyro_until(gcm_time_ns()); j->gyro_x = t.x; j->gyro_y = t.y; } j->round = circled; j->side = sided; }
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
    ticked = true;
    const bool hears = game_listens(), accepts = hears && has_keys(at);
    // The keyboard path bypasses cellPadGetData. Drain presses and mouse deltas
    // while the restore is hidden, but leave pause/cancel and readiness intact.
    const bool on = accepts && !manual_restore_cover();
    j->used = now_ms(); if (hears) last_tick = j->used; share_tick(*j, at, hears);
#else
    ticked = true; const bool hears = game_listens(), on = hears && has_keys(at); j->used = now_ms(); if (hears) last_tick = j->used; share_tick(*j, at, hears);
#endif
    if (static bool said; kz3_split() != said) { said = !said; kz_log("split screen: %s", said ? pad_seated() ? "keyboard and mouse, and a controller" : "two controllers" : "over"); }
    s64 x = moved_x, y = moved_y; if (int k = bound[A_FIRE]; k && on && presses[k] != j->seen[k]) { x = shot_x; y = shot_y; } // a shot goes where the player aimed when pressing; the rest of the way counts for the next tick
    j->dx = on ? (int)(x - j->mx) : 0; j->dy = on ? (int)(y - j->my) : 0; j->mx = x; j->my = y; { const Turned t = gyro_until(gcm_time_ns()); j->gx = on ? t.x - j->gyro_x : 0; j->gy = on ? t.y - j->gyro_y : 0; j->gyro_x = t.x; j->gyro_y = t.y; }
    if (on) { bool any = j->dx || j->dy || std::hypot(j->gx, j->gy) > .02; for (int k = 0; k < KEY_COUNT && !any; k++) any = held[k] || presses[k] != j->seen[k]; if (any) st32(P(at + 488), ld32(P(ld32(P(GAME)) + 212))); } // somebody plays (kz3_difficulty.cpp)
    { const s64 c = circled, l = sided; j->spin = on ? (c - j->round) / 1000. + (l - j->side) * .0004 * mouse_speed : 0; j->round = c; j->side = l; } // radians
    const bool enter = on && (held[0x1C] || held[0x11C] || presses[0x1C] != j->seen[0x1C] || presses[0x11C] != j->seen[0x11C]); if (on && !j->was_on && enter) j->fn[F_SKIP] = 4; // Enter skips; the one that chose something in a menu does not
    bool down[A_COUNT]{}; for (int a = 0; a < A_COUNT; a++) { const int k = bound[a]; if (!k) continue; bool d = held[k]; const u32 n = presses[k]; if (k >= KEY_WHEEL_UP) d = n != j->seen[k] && !(j->st[a] & 1); else d |= n != j->seen[k];
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
        down[a] = d && (a == A_PAUSE ? accepts : on);
#else
        down[a] = d && on;
#endif
    }
    if (const int k = bound[A_JET]; k && jet_on(user_of(at))) for (int a = 0; a < A_COUNT; a++) if (a != A_JET && a != A_JUMP && a != A_PAUSE && bound[a] == k && down[a]) { down[a] = false; if (logs() && j->st[A_JET] == 0) kz_log("jetpack: its key does not reach %s", kbm_actions[a].id); }
    for (int k = 0; k < KEY_COUNT; k++) if (u32 n = presses[k]; n != j->seen[k]) { if (k >= KEY_WHEEL_UP && on && n - j->seen[k] < 8) { bool took = false; for (int a = 0; a < A_COUNT; a++) took |= bound[a] == k && down[a]; j->seen[k] += took; if (!took) { bool any = false; for (auto& b : bound) any |= b == k; if (!any) j->seen[k] = n; } } else j->seen[k] = n; } // each notch of the wheel is a press of its own
    if (on && !j->was_on) { for (int a = 0; a < A_COUNT; a++) if (down[a]) j->st[a] = 4; for (int f = 0; f < FN; f++) if (fn_act[f] >= 0 && down[fn_act[f]]) j->fn[f] = 4; } j->was_on = on; // the click on RESUME is not a shot
    for (int a = 0; a < A_COUNT; a++) j->st[a] = step(j->st[a], down[a]);
    const int notch = (j->st[A_ZOOMIN] == 3) - (j->st[A_ZOOMOUT] == 3); if (at == player_at) weapon_tab(*j, on, j->st[A_SWITCH] & 1, notch); if (notch && !tab_open) j->push[F_ZOOMMODE] = true;
    // Where the player's layout has both kinds of fire on one button (as it is at first: R1), the engine hears both from it: so FIRE is both here too
    const u32 pr = profile(); const bool both = pr && ld32(P(pr + 0xE4 + F_FIRE * 4)) == ld32(P(pr + 0xE4 + F_ALTFIRE * 4));
    const bool two = two_fire_gun();
    for (int f = 0; f < FN; f++) {
        bool d = f == F_ZOOM && two ? down[A_VZOOM] : f == F_SKIP ? enter : fn_act[f] >= 0 && down[fn_act[f]]; if (f == F_ALTFIRE && both) d |= down[A_FIRE]; if (f >= F_SLOT && f < F_SLOT + 3 && tab_open && tab_slot == f - F_SLOT) d = true;
        d |= j->push[f] && !(j->fn[f] & 1); if (tab_open && (f == F_FIRE || f == F_ALTFIRE)) d = false; j->fn[f] = step(j->fn[f], d); j->push[f] = false;
    }
    // A real-time cut scene looks at the skip button in every second tick only, and "pressed" holds for one: half of the quick presses were lost, a controller's too. A press waits until the scene has seen it.
    if (kz3_skip_asked()) { const u64 r3 = ctx.r[3], r4 = ctx.r[4]; bool pressed = j->fn[F_SKIP] == 3; for (u32 f = F_SKIP; f <= F_SKIP + 1 && !pressed; f++) { ctx.r[3] = at; ctx.r[4] = f; orig_004DE160(ctx, base); pressed = (u32)ctx.r[3] != 0; } ctx.r[3] = r3; ctx.r[4] = r4; if (pressed) { skip_from = at; skip_at = j->used; } }
}
bool kz3_skip_pressed(u32 at) { const bool yes = at && skip_from == at && now_ms() - skip_at < 300; if (yes) skip_from = 0; return yes; } // once per press; 71CC68, the same thread
// tests: each action the engine asks about, once per place in its code
static void asked(u32 f, u32 lr, u32 user) { if (f == 62 || f == 65) gun_two_at[user] = now_ms(); if (lr == 0x69C3A0) jet_at[user] = now_ms(); static const bool on = getenv("KZ_ASK_LOG") != nullptr; if (!on) return; static std::mutex m; std::lock_guard g(m); static std::map<u64, u64> said; u64& t = said[(u64)f << 32 | lr]; const u64 n = now_ms(); if (!t) kz_log("asks: action %u from %08X", f, lr); t = n; }
static void acted(u32 f, u32 yes) { static const bool on = getenv("KZ_PAD_CHECK") != nullptr; if (!on || !yes || f >= FN || kbm_active()) return; static u64 last[FN]; const u64 t = now_ms(); if (t - last[f] > 150) kz_log("pad act: %u", f); last[f] = t; } // tests: an action that the engine hears from a controller, once per press
static bool share_answer(u32 a, u32 at, u32 f, u32 from, u32& answer); static void share_drop(u32 at, u32 f, bool ignored);
#define ASK(a, test) HOOK(a) { const u32 at = (u32)ctx.r[3], f = (u32)ctx.r[4], from = (u32)ctx.lr; orig_##a(ctx, base); if (u32 n = (u32)ctx.r[3]; share_answer(0x##a, at, f, from, n)) ctx.r[3] = n; asked(f, from, user_of(at)); if (0x##a != 0x004D4218 && 0x##a != 0x004DE444 && 0x##a != 0x004DE268) acted(f, (u32)ctx.r[3]); if (Joy* j = f < FN ? joy(at) : nullptr) { const u32 s = j->fn[f]; test; } }
ASK(004DD798, if (s & 1) ctx.r[3] = 1)                                 // is it down
bool kz3_skip_answer(u32 action, bool yes); // kz3_cutscene.cpp
ASK(004DE160, if (s == 3) ctx.r[3] = 1; if (f == F_SKIP || f == F_SKIP + 1) ctx.r[3] = kz3_skip_answer(f, ctx.r[3] != 0))                                // pressed in this tick
ASK(004DE268, if (s == 2) ctx.r[3] = 1)                                // let go in this tick
ASK(004DE36C, if (s & 1) ctx.r[3] = 255)                               // how far
ASK(004D4218, j->fn[f] = (s | 4) & ~3u; share_drop(at, f, true))                                // ignored until let go
ASK(004DE444, j->fn[f] = s & ~2u; share_drop(at, f, false))                                      // no longer new

bool pad_life_shown(); // input.cpp
static thread_local bool steering;                                     // the ice saw asks (6445E0)
HOOK(004DD428) { // walking: (joystick, float* right, float* forward, curve). Keys give the full value at once.
    const u32 at = (u32)ctx.r[3], px = (u32)ctx.r[4], py = (u32)ctx.r[5]; orig_004DD428(ctx, base); Joy* j = joy(at); if (!j) return;
    const int x = (int)(j->st[A_RIGHT] & 1) - (int)(j->st[A_LEFT] & 1), y = (int)(j->st[A_FORWARD] & 1) - (int)(j->st[A_BACK] & 1); if (x || y) { const float k = x && y ? .70710678f : 1.f; stf(px, x * k); stf(py, y * k); } else if (pad_life_shown()) { stf(px, 0); stf(py, 0); }
    // The ice saw is only steered, with this stick: the mouse does it as well. It pushes a stick of its own to the side, which goes back to the middle when the hand rests.
    if (steering && has_keys(at)) { static float stick; static u64 at_ms; const u64 t = now_ms(); if (t != at_ms) { const float dt = std::min((t - at_ms) / 1000.f, .1f); at_ms = t; stick = std::min(std::max(stick * std::exp(-dt * 4) + j->dx * .0006f * vehicle_speed, -1.f), 1.f); } if (!x && std::fabs(stick) > .02f) stf(px, std::min(std::max(ldf(px) + stick, -1.f), 1.f)); }
}

// ---- looking. The callers take a fraction of the top turning speed, times the sensitivity of the stick (4DDEE0), times the tick. The mouse is divided by exactly that, so a count is always the same
// angle, whatever the frame rate, without curve, dead zone or acceleration.
struct LookCx { int kind = 0; float vx = 0, vy = 0, dt = 0; bool mouse = false; float up = 1; bool exo = false; }; static thread_local LookCx cx; static std::atomic<float> last_dt{ 1 / 15.f }; // kind 1 the soldier, 2 anything he drives or holds; degrees per second at full stick; up: what the mouse does up and down beside sideways
struct Within { LookCx was; Within(int kind, float vx, float vy, float dt, bool mouse, float up = 1, bool exo = false) : was(cx) { cx = { kind, vx, vy, dt, mouse, up, exo }; if (dt > 1e-4f) last_dt = dt; } ~Within() { cx = was; } };
static float sens(int i, u32 user = 0) { const u32 p = profile(); const float v = p ? ldf(p + user * PLAYER + 0x25C + i * 4) : .5f; return v > .5f ? v : .25f + v * .5f; } // 4DDEE0: what the sensitivity sliders do, 0 sideways, 1 up and down
static float aim_now = 1; static bool aiming_now = false;
static bool stick_zooms = false; static float stick_zoom = 1; static u32 sight_curve = 0, hip_curve = 0; // CUSTOM CONTROLS: the stick that turns the soldier goes with the zoom (custom_look). What the game does instead is left out then: the sights in use {the gun's +378 object} have a number for the stick, +4C, +58 while firing, in matches +50 and +5C (790B88, 790BE0), and may have a response curve of their own, +84 (675428)

// ---- CUSTOM CONTROLS (pad_map.h): a controller's buttons as the player has set them. The profile of a player {+E0 a Move is in use, +E4 the button of each action, +234 the four axes of walking and looking, +25C +260 sensitivity,
// +268 +269 look inverted up, sideways, +26C aiming and +274 crouching by pressing once, +27C sticks and their clicks exchanged, +27D L1 with L2, +27E R1 with R2}. Every question about a button, from play or from a prompt, goes through 4D40B8,
// and every one about a stick through 4DD344. They are answered here; the profile itself is never written. The pages of the game's own OPTIONS (BB1584, BB15A4) go on showing what they set.
bool pad_game_layout(PadLayout& l) {
    const u32 p = profile(); if (!p) return false; const bool sticks = P(p + 0x27C)[0], left = P(p + 0x27D)[0], right = P(p + 0x27E)[0];
    for (int f = 0; f < PAD_FN; f++) { int b = (s32)ld32(P(p + 0xE4 + f * 4)); if (left && (b == PB_L1 || b == PB_L2)) b = PB_L1 + PB_L2 - b; else if (right && (b == PB_R1 || b == PB_R2)) b = PB_R1 + PB_R2 - b; else if (sticks && (b == PB_L3 || b == PB_R3)) b = PB_L3 + PB_R3 - b; l.button[f] = (signed char)(b < 0 || b >= PB_COUNT ? -1 : b); }
    const u32 look = ld32(P(p + 0x234 + 8)); l.swap = (look < 2) != sticks; l.invert_y = P(p + 0x268)[0]; l.invert_x = P(p + 0x269)[0]; l.aim_toggle = ld32(P(p + 0x26C)) != 0; l.crouch_toggle = P(p + 0x274)[0]; l.sprint_toggle = true;
    const float side = sens(0), up = sens(1); const auto five = [](float v, int least, int most) { return std::min(std::max((int)std::lround(v / 5) * 5, least), most); }; l.look = l.aim = five(side * 200, 10, 400); l.vertical = five(up / side * 100, 25, 200); return true;
}
static int custom_button(int f) { return pad_button(f == F_ZOOM && now_ms() - gun_at[pad_user()] < 300 ? 68 : f); } // a mounted gun asks for the zoom on foot; TURRET ZOOM is what it means
int kz3_fn_button(int f) { if (f < 0 || f >= PAD_FN) return -1; if (pad_custom()) return custom_button(f); PadLayout l; return pad_game_layout(l) ? l.button[f] : -1; } // for the prompts
static bool pad_check() { static const bool on = getenv("KZ_PAD_CHECK") != nullptr; return on; } // tests: each answer beside the engine's own, as long as the layout is a copy of the game's
static void checked(const char* what, u32 id, s32 ours, s32 theirs) { static std::mutex m; std::lock_guard g(m); static u64 all, bad, next; all++; if (ours != theirs) { bad++; static std::set<u32> said; if (said.insert(id << 8 | (ours & 15) << 4 | (theirs & 15)).second) kz_log("pad check: %s %u is %d here and %d in the game", what, id, ours, theirs); } if (now_ms() > next) { next = now_ms() + 3000; kz_log("pad check: %llu answers, %llu different", (unsigned long long)all, (unsigned long long)bad); } }
HOOK(004D40B8) { // (profiles, action, player): the button, or -1
    const u32 f = (u32)ctx.r[4]; if ((u32)ctx.r[5] != pad_user() || f >= PAD_FN || !pad_custom() || (u32)ctx.lr == 0xBB1594 || P((u32)ctx.r[3] + (u32)ctx.r[5] * PLAYER + 0xE0)[0]) { orig_004D40B8(ctx, base); return; }
    static const PadLayout game = pad_first_layout(); if (game.button[f] < 0) { orig_004D40B8(ctx, base); return; } // none, or one of the Move's buttons
    const int b = custom_button((int)f); if (pad_check()) { orig_004D40B8(ctx, base); checked("the button of action", f, b, (s32)ctx.r[3]); } ctx.r[3] = (u64)(s64)b;
}
HOOK(004DD344) { // (profiles, 0 1 walking, 2 3 looking, player): the axis, 0 1 the left stick, 2 3 the right one
    const u32 f = (u32)ctx.r[4]; if ((u32)ctx.r[5] != pad_user() || f > 3 || !pad_custom() || (u32)ctx.lr == 0xBB15B4 || P((u32)ctx.r[3] + (u32)ctx.r[5] * PLAYER + 0xE0)[0]) { orig_004DD344(ctx, base); return; }
    const u32 a = pad_swap() ? f ^ 2 : f; if (pad_check()) { orig_004DD344(ctx, base); checked("the axis of", 100 + f, (s32)a, (s32)ctx.r[3]); } ctx.r[3] = a;
}
// One button with several actions (ACTIONS PER BUTTON: SEVERAL): pad_share.h says which of them a press means. What it has to know: the soldier's controller {+290 +294 the things to use in reach, 12 bytes each, the thing at -10, its data
// at +18 of that, the action that uses it at +58 of the data; +2A8 a weapon to pick up; +2C1 it has been picked up with this press} (6979B8), and from which place in the code the engine asks for the action that gets one off a gun, a valve
// or a charge, since that comes from the thing as well (5F6BB4, 61AC20, 612380). Vehicles: LandVehicleExit.
static thread_local u32 soldier_now; static u32 foot_self; static bool gun_magazine; // whose update is running; the player's, if he was on foot since the last tick; the gun he holds has a magazine
static bool share_player(u32 at) { return pad_custom() && ld32(P(at)) == pad_user(); }
static bool mapped(u32 a) { return mem_ok(a) && guest_mapped(a); }
static PadShare::Set things_to_use(u32 self) {
    PadShare::Set s; const u32 n = ld32(P(self + 0x290)), list = ld32(P(self + 0x294)); if (!n || n > 16 || !mapped(list)) return s;
    for (u32 i = 0; i < n; i++) { const u32 h = ld32(P(list + i * 12)), d = mapped(h) ? ld32(P(h - 16 + 24)) : 0; if (mapped(d)) if (const u32 f = ld32(P(d + 0x58)); f < FN) s.add((int)f); } return s;
}
static bool gun_reloads(u32 gun) { // one of the two weapons of a mounted gun has a magazine: {+10 its data: +10 {+C endless, +10 rounds}}, as 73EA5C asks
    for (u32 a : { 700u, 712u }) { const u32 h = ld32(P(gun + a)); if (!mapped(h)) continue; const u32 d = ld32(P(h - 8 + 16)), m = mapped(d) ? ld32(P(d + 16)) : 0; if (mapped(m) && !P(m + 12)[0] && (s32)ld32(P(m + 16)) > 0) return true; } return false;
}
// The update of the player's hands at a mounted gun: (controller). +20 is the gun, not the soldier. Until 29 December 2026 the weapons were looked for in the soldier who had walked last, where other things stand: a crash as soon as they
// looked like an address, mostly in Pyrrhus Evac, which begins at a gun (K3XPC's issue 13). They are looked at here, while the gun is certainly there.
HOOK(005F6BB4) {
    const u32 gun = ld32(P((u32)ctx.r[3] + 0x20)); orig_005F6BB4(ctx, base);
    if (pad_custom() && mapped(gun) && (!kz3_split() || user_of(joystick_of(ctx, base, gun)) == pad_user())) { gun_magazine = gun_reloads(gun);
        if (static const bool log = getenv("KZ_SHARE_LOG") != nullptr; log) if (static u32 was; was != gun) { was = gun; for (u32 a : { 700u, 712u }) if (const u32 h = ld32(P(gun + a)); mapped(h)) { const u32 d = ld32(P(h - 8 + 16)), m = mapped(d) ? ld32(P(d + 16)) : 0; kz_log("share: gun %08X weapon %08X: endless %d, %d rounds", gun, h - 8, mapped(m) ? P(m + 12)[0] : -1, mapped(m) ? (s32)ld32(P(m + 16)) : -1); } } }
}
static void share_tick(Joy& j, u32 at, bool listens) { // the engine has just read the controller
    if (!share_player(at)) { j.share.clear(); j.asked = {}; j.leave = -1; return; }
    const u32 self = foot_self; foot_self = 0; const PadShare::Set asked = j.asked; const int leave = j.leave; j.asked = {}; j.leave = -1; const bool magazine = gun_magazine; gun_magazine = false;
    if (!listens || keys_play(at)) j.share.clear(); else {
        static const PadLayout game = pad_first_layout(); u32 raw[PB_COUNT]; signed char button[FN]; for (int b = 0; b < PB_COUNT; b++) raw[b] = ld32(P(at + 4 + b * 4)); for (int f = 0; f < FN; f++) button[f] = (signed char)custom_button(f);
        const bool foot = mapped(self); const PadShare::Set near_use = foot ? things_to_use(self) : PadShare::Set{}; const bool weapon = foot && ld32(P(self + 0x2A8)), reloads = !foot && leave >= 0 && magazine;
        j.share.tick({ raw, button, game.button, asked, leave, foot, near_use, weapon, foot && P(self + 0x2C1)[0], reloads, pad_crouch_toggle(), pad_sprint_toggle(), now_ms() });
        if (static const bool log = getenv("KZ_SHARE_LOG") != nullptr; log) { static std::string was; char b[200]; int n = snprintf(b, sizeof b, "share: %s use", foot ? "foot" : j.share.ride ? "rides" : "-"); for (int f = 0; f < FN; f++) if (near_use.has(f)) n += snprintf(b + n, sizeof b - n, " %d", f); n += snprintf(b + n, sizeof b - n, " weapon %d leave %d reloads %d", weapon, leave, reloads);
            for (int k = 0; k < PB_COUNT; k++) if (j.share.claim[k]) n += snprintf(b + n, sizeof b - n, " [%d %d]", k, j.share.claim[k]); if (was != b) { was = b; kz_log("%s", b); } }
    }
}
static bool share_answer(u32 a, u32 at, u32 f, u32 from, u32& answer) {
    if (a == 0x4D4218 || a == 0x4DE444 || f >= FN || !share_player(at)) return false; Joy* const j = joy(at); if (!j) return false; j->asked.add((int)f); if (soldier_now) foot_self = soldier_now;
    if (from == 0x5F6D6C || from == 0x612484 || from == 0x61AD04 || f == 42) j->leave = (int)f;
    if (!j->share.own[f]) return false; const u32 s = j->share.val[f];
    answer = a == 0x4DD798 ? s & 1 : a == 0x4DE160 ? (s & 3) == 3 : a == 0x4DE268 ? (s & 3) == 2 : s & 1 ? answer ? answer : 255 : 0; return true;
}
static void share_drop(u32 at, u32 f, bool ignored) { // the engine has dealt with the press: for every action of that button
    if (f >= FN || !share_player(at)) return; Joy* const j = joy(at); const int b = custom_button((int)f); if (j && b >= 0) for (int g = 0; g < FN; g++) if (custom_button(g) == b) j->share.val[g] = ignored ? 0 : j->share.val[g] & ~2u;
}
static void custom_look(u32 at, u32 px, u32 py) { // what the stick turns: the player's own inversion and sensitivity instead of the profile's
    const u32 user = pad_user(); if (!share_player(at)) return; u32 pr = profile(); if (!pr || P((pr += user * PLAYER) + 0xE0)[0]) return; float x = 1, y = 1; if (cx.kind == 1) { x = pad_look_factor(aiming_now, false) / sens(0, user); y = pad_look_factor(aiming_now, true) / sens(1, user); if (stick_zooms) x *= stick_zoom, y *= stick_zoom; } else if (cx.kind == 2) x = y = pad_vehicle_factor();
    if ((P(pr + 0x269)[0] != 0) != pad_invert_x()) x = -x; if ((P(pr + 0x268)[0] != 0) != pad_invert_y()) y = -y; if (x != 1) stf(px, ldf(px) * x); if (y != 1) stf(py, ldf(py) * y);
}
// The game's logic, aiming included, runs a few times a second, and frames show a blend of its last two states. For a stick that is fine; a mouse has to move the view in the very next frame. So each
// frame gets what the blend lacks: all the mouse has turned until now, minus the part of it that is in the blend.
static struct Late { double yaw[2]{}, pitch[2]{}; s64 mx = 0, my = 0; double kx = 0, ky = 0, at = 0, lo = 0, hi = 0, gx = 0, gy = 0; u64 time = 0, ticks = 0; bool on = false, took = false, turned = false; } late; static std::mutex late_lock;
// ---- the mouse in the exoskeleton, straight: a count is the same angle whichever way and however quickly, at once. The engine makes weight out of a stick, and the mouse got it as inertia. What it does in each tick, 15 a second:
// its controller (7881B0) turns up and down itself, by exactly what is asked, but sideways it only asks (+130 of it), and the legs (783418 > 782E08) go over to that speed by no more than +244 of the settings (100 degrees a second)
// per tick: of a quick turn a good part was lost. Then the guns swing to where it looks (63B348 has their limits: 180 degrees a second), and the upper part with the cockpit and the player's eyes stands where the legs were a tick before, so the view trailed behind
// by up to 25 degrees, and the shots with it. With the mouse the legs have the speed at once, the guns are there in the same tick, and each frame gets what the mouse did since. A controller has all of it as on the console.
struct ExoMouse { u32 self = 0, who = 0, pilot = 0; u64 time = 0, ticks = 0, eye_time = 0; bool asked = false, on = false, keys = false; float slow = 1; double mx = 0, my = 0, done = 0, gx = 0, gy = 0, gyro_done = 0, by = 0, stick_x = 0, stick_y = 0, kx = 0, ky = 0, up[2]{}, turn[2]{}, lo = 0, hi = 0; float eye[6]{}; }; // mx, my: the counts of its last look, done: those its heading has in it; kx, ky: degrees per count; up: the last two ticks' angle, lo, hi its limits; turn: how far it turned in them; eye: where the player's eye is and which way its right points, seen from the exoskeleton
// gx, gy, gyro_done: the same of the gyro, in degrees, by: what came in the last tick; stick_x, stick_y: what a stick turned beside the gyro in the last tick, which is blended into the frames as ever
static ExoMouse exo; // under late_lock where frames read it
static bool exo_mouse(u32 who) { return who && who == exo.who && exo.on && now_ms() - exo.time < 200; }
static float gyro_zoom(bool ride) { return ride ? exo.on && now_ms() - exo.time < 200 ? exo.slow : 1.f : stick_zoom; }
static float ride_factor[2] = { 1, 1 }; static void ride_begin() { ride_tick = now_ms(); ride_factor[1] = ride_factor[0]; ride_factor[0] = 1; } // the number of the weapon in use that a mounted gun or an exoskeleton multiplies the turning by (weapon_factor), of this tick and the last
static bool gyro_steers(bool& ride) { // with a controller in use; on foot in WHILE AIMING only while he aims, in vehicles and at guns always
    const int how = gfx_get(GFX_GYRO); if (!how || kbm_active() || tab_open || kz3_split() || !game_listens()) return false; const u64 t = now_ms(), s = soldier_tick, v = ride_tick; ride = v > s; return t - std::max(s, v) <= 250 && (ride || how == 2 || aiming_now); }
HOOK(00698A98) { // (controller, .., float* turning, radians a second to the left and up), seconds in f1: what turns the soldier beside the stick
    const u32 out = (u32)ctx.r[7]; const double dt = ctx.f[1].d; orig_00698A98(ctx, base); const Joy* j = player_joy(); if (cx.kind != 1 || cx.mouse || !j || dt < 1e-4 || !gfx_get(GFX_GYRO) || kz3_split()) return;
    late.turned = true; if (j->gx || j->gy) { stf(out, ldf(out) - (float)(j->gx / 57.29578 / dt)); stf(out + 4, ldf(out + 4) + (float)(j->gy / 57.29578 / dt)); }
}
HOOK(004DDA48) { // (joystick, float* right, float* up, curve)
    const u32 at = (u32)ctx.r[3], px = (u32)ctx.r[4], py = (u32)ctx.r[5]; if (cx.kind == 1 && stick_zooms && sight_curve && (u32)ctx.r[6] == sight_curve && share_player(at)) ctx.r[6] = hip_curve; orig_004DDA48(ctx, base); custom_look(at, px, py); Joy* j = joy(at); if (!j || !has_keys(at)) return; if (cx.kind) player_at = at; if (cx.kind == 1) late.took = true; if (cx.exo) exo.asked = true;
    const bool turns = cx.kind == 2 && !cx.mouse && (j->gx || j->gy); if (!j->dx && !j->dy && !turns) return; const float dt = cx.dt > 1e-4f ? cx.dt : last_dt.load(); const auto ok = [](float v) { return v > .1f && v < 5000; }; const float vx = ok(cx.vx) ? cx.vx : 120, vy = ok(cx.vy) ? cx.vy : 90; // where the speeds are not known: a soldier's
    if (turns) { const float f = ride_factor[0] != 1 ? ride_factor[0] : ride_factor[1]; stf(px, ldf(px) + (float)j->gx / (vx * dt * f)); stf(py, ldf(py) + (float)j->gy / (vy * dt * f)); }
    const float deg = cx.kind == 1 ? .005f * mouse_speed * aim_now : .005f * vehicle_speed; stf(px, ldf(px) + j->dx * (invert_x ? -deg : deg) / (vx * dt)); stf(py, ldf(py) + (invert_y ? 1 : -1) * j->dy * deg * cx.up / (vy * dt));
}
// A pointer to what bends the stick's turning towards targets, or smooths it, is out of the way while the mouse steers.
struct Without { u32 at, was; bool on; Without(u32 a, bool mouse) : at(a), was(ld32(P(a))), on(mouse && was) { if (on) st32(P(at), 0); } ~Without() { if (on && !ld32(P(at))) st32(P(at), was); } };
// Is he looking through a weapon's sights? As 69A078 itself finds out for the stick's speeds: the weapon in his hands (61F8F8), asked (+384) whether it is at the first of its sights, which is none (its +1D8).
static void curves(PPUContext& ctx, u8* base, u32 who, u32 data) { // the sights' own response curve and the one there is without them, 0 the joystick's
    sight_curve = 0; u32 weapon = 0, sight = 0; if (!stick_zooms || !guest_ask(ctx, base, 0x61F8F8, weapon, who) || !weapon || !guest_ask_object(ctx, base, weapon, 0x378, sight) || !mem_ok(sight)) return;
    sight_curve = ld32(P(sight + 0x84)); hip_curve = mem_ok(data) ? ld32(P(data + 0xC8)) : 0;
}
static bool aims(PPUContext& ctx, u8* base, u32 who) { u32 weapon = 0, hip = 1; return guest_ask(ctx, base, 0x61F8F8, weapon, who) && weapon && guest_ask_object(ctx, base, weapon, 0x384, hip) && !hip; }
// The angles of view the player chose (PC SETTINGS, GRAPHICS), as K2XPC has them. They are part of the game's data: a camera of the first person (table F46B98) has {+68 zoom, +70 the horizontal angle of the
// world, +74 the one of weapon and arms}. The soldier has one (his data +AC: 80 and 60 degrees) and so has each of a weapon's sights (table F76AD0, +C), with a zoom of its own; the first of a weapon's
// sights is none. Changed there, the engine itself goes from one to the other. The player's numbers stand for 80, 60 and, for what is seen while aiming, 70; every camera changes in proportion to what it had,
// and telescopic sights, which show less than 40 degrees, stay as they are. Cameras of films and of vehicles seen from outside are of other kinds and are left alone.
// Others of the first person belong to what the soldier does: in cover (the cover's data +C4), a knife attack (+34), at a gun (+164), reloading (a weapon's +20C), at an ammo box, a valve or a door (+AC), dying. Until 29 December 2026 those kept 80 degrees, and
// the view jumped there and back (K3XPC's issue 4). They are met when they begin (camera_met).
constexpr u32 CAMERA = 0xF46B98, DEATH = 0xF47220, SIGHTS = 0xF76AD0; static bool a_record(u32 t) { return t == CAMERA || t == DEATH; } // the first person's (FirstPersonCameraEntityResource) and the one that goes on when the player dies
struct Cam { float world, arms, put_world, put_arms; bool aims; std::set<float> given; }; static std::map<u32, Cam> cams; static std::recursive_mutex cams_m; // given: every angle of the world it had
// A camera at work {+1C table F468F8, +E4 its record, +164 the angle of the world} takes the angle from its record only while it begins (35FE98: so much of the record before, so much of its own). Those that began are kept here, and one whose angle came from a
// record of the player's follows it; an angle that the engine changes itself (a film, a fade between two cameras) is another number and stays.
static std::set<u32> at_work;
static bool camera_is(u32 cam) { return mapped(cam) && mapped(cam + 0x164) && (ld32(P(cam + 0x1C)) == 0xF468F8 || ld32(P(cam + 0x1C)) == 0xF475DC); }
static constexpr float HALF_DEGREE = 3.14159265f / 360;
static bool cam_ok(u32 c) { if (!mapped(c) || !mapped(c + 0x74) || !a_record(ld32(P(c)))) return false; const float w = ldf(c + 0x70), a = ldf(c + 0x74); return w > 5 && w < 170 && a > 5 && a < 170; }
static void cam_add(u32 c) { if (!cam_ok(c)) return; const bool aims = ldf(c + 0x68) > 1.05f; /* a sight that enlarges nothing (heavy weapons) shows what the bare eye shows */ const float w = ldf(c + 0x70), a = ldf(c + 0x74); if (auto i = cams.find(c); i != cams.end() && i->second.put_world == w && i->second.put_arms == a) { i->second.aims |= aims; return; } cams[c] = { w, a, w, a, aims, { w } }; if (logs()) kz_log("camera %08X%s: zoom %.2f, world %.2f, weapon %.2f", c, aims ? " (sights)" : "", ldf(c + 0x68), w, a); }
static void cam_put(u32 c, Cam& m, const PortSettings& p) {
    constexpr float k = HALF_DEGREE; const auto scale = [](float a, int chosen, float normal) { return (float)chosen == normal ? a : atanf(tanf(a * k) * tanf(chosen * k) / tanf(normal * k)) / k; };
    const float zoom = std::max(ldf(c + 0x68), .1f), shown = atanf(tanf(m.world * k) / zoom) / k; const bool scope = m.aims && shown < 40;
    m.put_world = scope ? m.world : m.aims ? scale(m.world, p.aim_fov, 70) : scale(m.world, p.fov, 80); m.put_arms = scope ? m.arms : !m.aims && m.arms == m.world ? m.put_world /* both alike: the hands touch something of the world, an ammo box, a valve, an enemy, and have to stay on it */ : scale(m.arms, p.weapon_fov, 60); if (ldf(c + 0x70) != m.put_world || ldf(c + 0x74) != m.put_arms) { stf(c + 0x70, m.put_world); stf(c + 0x74, m.put_arms); m.given.insert(m.put_world); }
}
static void camera_met(u32 cam) { // a camera of the first person is about to begin: its record gets the player's angle now, so that the engine goes over to that. One that enlarges is a sight
    if (!camera_is(cam)) return; const u32 c = ld32(P(cam + 0xE4)); if (!cam_ok(c)) return; cam_add(c); if (const auto i = cams.find(c); i != cams.end()) cam_put(c, i->second, port_settings()); }
static void camera_follow(u32 cam) { const auto i = cams.find(ld32(P(cam + 0xE4))); if (i == cams.end()) return; if (const float a = ldf(cam + 0x164); a != i->second.put_world && i->second.given.count(a)) stf(cam + 0x164, i->second.put_world); }
HOOK(0035FE98) {
    const u32 cam = (u32)ctx.r[3]; { std::lock_guard g(cams_m); camera_met(cam); }
    if (logs() && mapped(cam)) { const u32 rec = ld32(P(cam + 0xE4)), old = ld32(P(cam + 0x154)); static std::map<u32, u32> last; if (last[cam] != rec) { last[cam] = rec; kz_log("camera %08X (table %08X) takes record %08X (table %08X): %szoom %.2f world %.2f arms %.2f, before %08X, %.2f, from %X", cam, ld32(P(cam + 0x1C)), rec, ld32(P(rec)), camera_is(cam) && cams.count(rec) ? "" : "(left alone) ", ldf(rec + 0x68), ldf(rec + 0x70), ldf(rec + 0x74), old, ctx.f[1].d, (u32)ctx.lr); } }
    orig_0035FE98(ctx, base); if (!camera_is(cam)) { if (logs()) kz_log("camera at %08X began, another kind", cam); return; }
    std::lock_guard g(cams_m); if (at_work.insert(cam).second && logs()) kz_log("camera at %08X began: record %08X, world %.2f", cam, ld32(P(cam + 0xE4)), ldf(cam + 0x164)); camera_follow(cam);
}
// Aiming goes with the zoom, always (the user, 30 December 2026; K2XPC the same): how much less than from the hip the picture shows now, as a factor for the mouse and for a controller with CUSTOM CONTROLS, so that what it points at moves across the screen as far as it does from the hip, whatever the sights enlarge.
// The angle is the one the picture is drawn with at this moment, on the way to the sights too: the player (table F397C0) +80, there +10 the camera's view (table F34000) {+64 the angle from top to bottom, degrees, +68 the shape}, which 397C38 fills.
static float zoom_factor(PPUContext& ctx, u8* base, u32 who, u32 own, u32 user = 0) {
    const u32 player = guest_virtual(ctx, base, who, 0x130), eyes = mem_ok(player) ? ld32(P(player + 0x80)) : 0, view = mapped(eyes) && mapped(eyes + 0x10) ? ld32(P(eyes + 0x10)) : 0; if (!mapped(view) || !mapped(view + 0x68) || ld32(P(view)) != 0xF34000 || !cam_ok(own)) return 1; // not there yet when a level begins
    constexpr float normal = 16 / 9.f; const float shape = picture_shape(), by = ldf(view + 0x68) * (shape > normal ? normal / shape : 1) /* the shape the angle from side to side was divided by: kz3_aspect.cpp */, now = tanf(ldf(view + 0x64) * HALF_DEGREE) * by, full = tanf(ldf(own + 0x70) * HALF_DEGREE); float hip = full;
    if (kz3_split()) { // half a screen has an angle of its own, which the engine makes of the camera's: from the hip is what was seen last while he did not aim and the view stood still
        static struct { float seen, before, of; } s[2]; auto& [seen, before, of] = s[user & 1]; if (of != full) { of = full; seen = 0; } if (!aiming_now && std::fabs(now - before) < 1e-4f) seen = now; before = now; if (seen > 0) hip = seen; }
    if (static const bool l = getenv("KZ_ZOOM_LOG") != nullptr; l) if (static float was[2]; was[0] != ldf(view + 0x64) || was[1] != ldf(view + 0x68)) { was[0] = ldf(view + 0x64); was[1] = ldf(view + 0x68); kz_log("zoom: view %08X %.3f degrees from top to bottom, shape %.4f, picture %.4f, from the hip %.2f from side to side: %.4f", view, was[0], was[1], shape, ldf(own + 0x70), now / hip); }
    return now > 0 && hip > 0 ? std::min(std::max(now / hip, .01f), 1.f) : 1; // at most 1: a view wider than from the hip belongs to something else
}
static void camera_angles(PPUContext& ctx, u8* base, u32 who) {
    std::lock_guard cams_g(cams_m); // recursive: the engine is asked things below
    const u32 data = ld32(P(who + 0xE4)), own = mapped(data) ? ld32(P(data + 0xAC)) : 0; cam_add(own);
    static u32 was; u32 weapon = 0; if (!guest_ask(ctx, base, 0x61F8F8, weapon, who) || !mapped(weapon)) weapon = 0;
    if (weapon && weapon != was) { const u32 table = ld32(P(weapon)), d = mapped(table) ? ld32(P(table + 0x378)) : 0; u32 list = 0; // which sights are in use is asked at +378 of a weapon's table; the function there takes them from this list {count, sights}
        if (mapped(d) && ld32(P(d)) == 0x6CD580 && guest_ask(ctx, base, 0x6C97D4, list, weapon) && mapped(list)) { const u32 n = ld32(P(list)), items = ld32(P(list + 4)); if (n <= 8 && mapped(items)) for (u32 i = 1; i < n; i++) if (const u32 z = ld32(P(items + i * 4)); mapped(z) && ld32(P(z)) == SIGHTS) cam_add(ld32(P(z + 0xC))); } }
    was = weapon;
    const PortSettings p = port_settings(); for (auto i = cams.begin(); i != cams.end();) {
        const u32 c = i->first; Cam& m = i->second; if (!mapped(c) || !a_record(ld32(P(c))) || ldf(c + 0x70) != m.put_world || ldf(c + 0x74) != m.put_arms) { i = cams.erase(i); was = 0; continue; } // another level
        cam_put(c, m, p); ++i;
    }
    for (auto i = at_work.begin(); i != at_work.end();) if (camera_is(*i)) camera_follow(*i++); else i = at_work.erase(i);
}
// Test aid, KZ_PAD_LOG=1: what the engine gives the motors of a controller (pad, small, large) and who does it.
HOOK(00AEAD80) {
    if (static const bool log = getenv("KZ_PAD_LOG"); log) { static std::atomic<u32> n{ 0 }; static std::atomic<u32> last{ ~0u }; const u32 v = (u32)ctx.r[4] << 8 & 0xFF00 | (u32)ctx.r[5] & 0xFF; n++; if (last.exchange(v) != v) kz_log("motors: pad %08X port %u small %u large %u, call %u, from %llX", (u32)ctx.r[3], ld32(P((u32)ctx.r[3] + 32)), v >> 8, v & 255, n.load(), (unsigned long long)ctx.lr); }
    orig_00AEAD80(ctx, base);
}
HOOK(0069A078) { // the soldier's turning: (controller, seconds). +20 the soldier, +34C the help, +A0 how far he looks up; the soldier: +E4 his data {+2C0 sideways, +9C up, degrees per second}, +1C4 +1C8 the limits
    const u32 self = (u32)ctx.r[3], who = ld32(P(self + 0x20)); const float dt = (float)ctx.f[1].d; if (!mem_ok(who)) { orig_0069A078(ctx, base); return; } const u32 data = ld32(P(who + 0xE4)); const u32 at = kz3_split() ? joystick_of(ctx, base, who) : 0, user = user_of(at); const bool mouse = at ? keys_play(at) : kbm_active();
    if (static const bool log = getenv("KZ_COOP_LOG") != nullptr; log) if (static u64 next[2]; now_ms() > next[user]) { next[user] = now_ms() + 100; const Joy* j = joy(at ? at : player_at); // tests: where each player is, and what his joystick says
        kz_log("player %u: joystick %08X mouse %d at %.2f %.2f %.2f looks %.1f up %.1f keys %d %d", user + 1, at, mouse, ldf(who + 0xD0), ldf(who + 0xD4), ldf(who + 0xD8), atan2f(ldf(who + 0xB0), ldf(who + 0xB4)) * 57.29578f, ldf(self + 0xA0) * 57.29578f, j ? (int)(j->st[A_FORWARD] & 1) : -1, j ? (int)(j->fn[F_FIRE] & 1) : -1); }
    const u32 own = mem_ok(data) ? ld32(P(data + 0xAC)) : 0;
    if (user) { camera_angles(ctx, base, who); aiming_now = aims(ctx, base, who); stick_zooms = pad_custom() && user == pad_user(); stick_zoom = stick_zooms ? zoom_factor(ctx, base, who, own, user) : 1; curves(ctx, base, who, data); { Within w(1, 0, 0, dt, false); orig_0069A078(ctx, base); } stick_zooms = false; return; } // the second player of a split screen game
    player_body = who; soldier_self = self; me_x = ldf(who + 0xD0); me_y = ldf(who + 0xD4); me_z = ldf(who + 0xD8); me_dir = atan2f(ldf(who + 0xB0), ldf(who + 0xB4)) * 57.29578f;
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
    if (manual_probe_installed) manual_soldier_tick(ctx);
#endif
    camera_angles(ctx, base, who); if (!kz3_split()) soldier_tick = now_ms(); const bool aiming = aiming_now = aims(ctx, base, who); stick_zoom = zoom_factor(ctx, base, who, own); stick_zooms = !mouse && pad_custom() && user == pad_user(); curves(ctx, base, who, data); aim_now = (aiming ? aim_speed / 100 : 1.f) * stick_zoom;
    late.took = late.turned = false; { Within w(1, mem_ok(data) ? ldf(data + 0x2C0) * sens(0) : 0, mem_ok(data) ? ldf(data + 0x9C) * sens(1) : 0, dt, mouse); Without help(self + 0x34C, mouse); orig_0069A078(ctx, base); stick_zooms = false; }
    if (Joy* j = player_joy()) {
        const double deg = .005 * mouse_speed * aim_now, lo = ldf(who + 0x1C4) * 57.29578, hi = ldf(who + 0x1C8) * 57.29578; std::lock_guard g(late_lock); auto& l = late; l.on = (l.took && mouse) || (l.turned && gyro_turns()); l.time = now_ms(); l.ticks++; l.kx = invert_x ? -deg : deg; l.ky = invert_y ? deg : -deg; l.lo = lo; l.hi = hi;
        const double up = j->dy * l.ky + (l.turned ? j->gy : 0); l.gx = j->gyro_x; l.gy = j->gyro_y; l.at = ldf(self + 0xA0) * 57.29578; l.mx = j->mx; l.my = j->my; l.yaw[0] = l.yaw[1]; l.pitch[0] = l.pitch[1];
        if (l.took || l.turned) { l.yaw[1] += j->dx * l.kx + (l.turned ? j->gx : 0); double by = up; if (lo < hi) { if (l.at >= hi - 1e-3 && up > 0) by = 0; if (l.at <= lo + 1e-3 && up < 0) by = 0; } l.pitch[1] += by; }
    }
    if (cam_logs()) kz_log("%llu tick dt %.4f mouse %lld %lld pitch %.4f yaw %.4f on %d aim %d limits %.1f %.1f sprint %d eye %.2f times %.4f", now_ms(), dt, late.mx, late.my, late.at, me_dir.load(), late.on, aiming, late.lo, late.hi, P(self + 0x40A)[0], ldf(who + 0xD8), aim_now);
}
// Mounted guns and the exoskeleton multiply all that by a factor of the weapon in use (its own turning speed, or that while it is aimed). While the mouse turns them it is 1; an exoskeleton that is zoomed in keeps being slower, by as much as with a stick.
static void weapon_factor(PPUContext& ctx, float hip_now = 0) { // hip_now: the same weapon's number without its sights, where it has them on
    if (cx.kind == 1 && !cx.mouse && stick_zooms) { // on foot, CUSTOM CONTROLS: the picture's zoom stands for the sights' number (custom_look), so what holds is the number from the hip, 1 but for heavy guns
        static float hip = 1; const float now = (float)ctx.f[1].d; if (!aiming_now) { hip = now; return; } ctx.f[1].d = hip;
        if (static const bool l = getenv("KZ_ZOOM_LOG") != nullptr; l) if (static float said; said != now) { said = now; kz_log("zoom: the sights' own factor for a stick %.4f, from the hip %.4f, the picture's %.4f", now, hip, stick_zoom); } return; }
    if (cx.kind != 2) return; if (!cx.mouse) ride_factor[0] = ctx.f[1].d > .05 ? (float)ctx.f[1].d : 1; if (!cx.mouse && !cx.exo) return; if (cx.exo) { const float k = hip_now > .01f ? (float)ctx.f[1].d / hip_now : 1; exo.slow = k > .05f && k <= 1 ? k : 1; } if (!cx.mouse) return; if (const Joy* j = player_joy(); j && (j->dx || j->dy)) ctx.f[1].d = cx.exo ? exo.slow : 1;
}
HOOK(00790B88) { orig_00790B88(ctx, base); weapon_factor(ctx); }
HOOK(00790BE0) { float hip = 0; if (cx.exo) { PPUContext c = ctx; c.r[1] -= 0x200; orig_00790B88(c, base); hip = (float)c.f[1].d; } orig_00790BE0(ctx, base); weapon_factor(ctx, hip); }
static void seen_thing(const char* what, u32 self) { if (!logs()) return; static std::map<u32, u64> said; u64& t = said[self]; if (now_ms() - t < 1000) return; t = now_ms(); const Joy* j = player_joy(); kz_log("looks: %s %08X (table %08X), mouse %d %d", what, self, ld32(P(self)), j ? j->dx : 0, j ? j->dy : 0); }
static void gun_zoom_log(u32 gun) { // tests: the gun's zoom switch {+204, +208 the action it asks for, +211 change the zoom, for one step} and what is held, when one of them changes
    static const bool on = getenv("KZ_ZOOM_LOG") != nullptr; if (!on) return; static int was = -1; static std::string held_was; std::string h; for (int k : { KEY_MOUSE1, KEY_MOUSE2, KEY_MOUSE3 }) if (held[k]) h += " mouse" + std::to_string(k - KEY_MOUSE1 + 1);
    const int z = P(gun + 0x211)[0]; if (h != held_was || z != was) { held_was = h; was = z; kz_log("zoom: %llu action %u, %s, held:%s", now_ms(), ld32(P(gun + 0x208)), z ? "ZOOM CHANGES" : "-", h.c_str()); }
}
HOOK(005F7970) { // a mounted gun: (controller, ..), seconds in f1. +10C the pull towards targets
    const u32 holder = ld32(P(ld32(P((u32)ctx.r[3] + 0x20)) + 560)), at = kz3_split() && holder ? joystick_of(ctx, base, holder - 12) : 0; const bool mouse = at ? keys_play(at) : kbm_active(); gun_at[user_of(at)] = now_ms(); seen_thing("mounted gun", (u32)ctx.r[3]); gun_zoom_log((u32)ctx.r[3]); if (!kz3_split()) ride_begin(); const u32 self = (u32)ctx.r[3], gun = ld32(P(self + 0x20)), data = mem_ok(gun) ? ld32(P(gun + 0xE4)) : 0; Within w(2, mem_ok(data) ? ldf(data + 0x88) * sens(0) : 0, mem_ok(data) ? ldf(data + 0x9C) * sens(1) : 0, (float)ctx.f[1].d, mouse); Without help(self + 0x10C, mouse); orig_005F7970(ctx, base);
    if (cam_logs()) if (const Joy* j = player_joy()) kz_log("%llu gun yaw %.3f pitch %.3f mouse %d %d", now_ms(), ldf(self + 0x9C) * 57.29578f, ldf(self + 0xA0) * 57.29578f, j->dx, j->dy);
}
HOOK(007881B0) { // the exoskeleton: (controller), seconds in f1
    seen_thing("exoskeleton", (u32)ctx.r[3]); const u32 self = (u32)ctx.r[3], who = ld32(P(self + 0x20)), data = mem_ok(who) ? ld32(P(who + 0xE4)) : 0; const bool keys = keys_play(ctx, base, who), mouse = keys || (!kz3_split() && gyro_turns()) /* straight for both */; const float up = vehicle_up / 100; const u64 t = now_ms(); if (!kz3_split()) ride_begin();
    exo.slow = 1; if (mouse) exo.asked = false; { Within w(2, mem_ok(data) ? ldf(data + 0x230) * sens(0) : 0, mem_ok(data) ? ldf(data + 0x9C) * sens(1) : 0, (float)ctx.f[1].d, keys, up, mouse); orig_007881B0(ctx, base); }
    const Joy* j = player_joy(); std::lock_guard g(late_lock); auto& e = exo; if (!mouse || !j || !mem_ok(who)) { if (e.self == self) e.on = false; return; }
    const double d = .005 * vehicle_speed * e.slow, at = ldf(self + 160) * 57.29578; const u32 mode = ld32(P(who + 904)); if (e.self != self || t - e.time > 200) { e.done = j->mx - j->dx; e.gyro_done = j->gyro_x - j->gx; e.stick_x = 0; e.up[1] = at; e.turn[0] = e.turn[1] = 0; e.on = false; } // just boarded
    e.self = self; e.who = who; e.keys = keys; e.time = t; e.ticks++; e.mx = j->mx; e.my = j->my; e.gx = j->gyro_x; e.gy = j->gyro_y; e.by = keys ? 0 : j->gx; e.kx = invert_x ? -d : d; e.ky = (invert_y ? d : -d) * up; e.up[0] = e.up[1]; e.up[1] = at; e.stick_y = keys ? 0 : e.up[1] - e.up[0] - j->gy; e.hi = mode < 2 ? ldf(who + 864 + mode * 4) * 57.29578 : 0; e.lo = mode < 2 ? ldf(who + 872 + mode * 4) * 57.29578 : 0;
}
HOOK(005AB570) { // the camera behind a vehicle: (camera), seconds in f1. +1B4 +1B8 its speeds in radians, +1BC how much of a new speed counts at once, +1D8 the pull towards targets
    seen_thing("vehicle camera", (u32)ctx.r[3]); const u32 self = (u32)ctx.r[3]; const bool mouse = keys_play(ctx, base, ld32(P(self + 240))); if (!kz3_split()) ride_begin(); Within w(2, ldf(self + 0x1B4) * 57.29578f, ldf(self + 0x1B8) * 57.29578f, (float)ctx.f[1].d, mouse, vehicle_up / 100); Without help(self + 0x1D8, mouse); const float some = ldf(self + 0x1BC); const bool straight_on = mouse || (!kz3_split() && gyro_turns()); if (straight_on) stf(self + 0x1BC, 1); orig_005AB570(ctx, base); if (straight_on) stf(self + 0x1BC, some);
}
HOOK(00642430) { seen_thing("land vehicle", (u32)ctx.r[3]); Within w(2, 0, 0, (float)ctx.f[1].d, keys_play(ctx, base, ld32(P((u32)ctx.r[3] + 0x20)))); orig_00642430(ctx, base); } // a land vehicle looks whether the view is being turned
HOOK(006445E0) { seen_thing("ice saw", (u32)ctx.r[3]); steering = true; orig_006445E0(ctx, base); steering = false; }
HOOK(006431C0) { seen_thing("land vehicle, second", (u32)ctx.r[3]); Within w(2, 0, 0, (float)ctx.f[1].d, keys_play(ctx, base, ld32(P((u32)ctx.r[3] + 0x20)))); orig_006431C0(ctx, base); }

// ---- AIM ASSIST. The stick's pull towards targets and its slowing near them are out of the way for the mouse above (Without). The engine also bends the shots themselves: where the player's soldier works out the point he aims at
// (69E348) it first looks along the crosshair (8ED60C); hits nothing, it takes the best target in a shape around it (8EDAC0; how wide and how far is in the weapon's data: AimHull, AimShapeCurve), and for whatever it found it adds how far
// that will have moved when the shot arrives (6CF580, the time of flight of the guns that are carried). OFF: with the mouse neither of the two. The look along the crosshair stays, so it still turns red over an enemy.
// Only guns the player carries, and none that locks on: the class InventoryRocketLauncher (launchers, WASP) and any gun whose ejector looks for targets by itself keep everything. Mounted guns (5F8638), vehicles (642B84, 6447CC) and the exoskeleton
// (7890F8) aim elsewhere and are never touched: their missiles lock on to what this search finds, and their cannons need the lead (K2XPC, issue 82).
static thread_local bool straight;                                     // the player's soldier is working out his aim, and nobody helps him
static bool locks_on(u32 weapon) { // +23C and +248 its two ejectors, with their data at +8 (6CF428): +90 IsAutoHoming, +94 HomingLockConeAngle, +181 PrioritiseAutoAim
    if (ld32(P(weapon)) == 0xF5E2D0) return true;
    const u32 part = ld32(P(weapon + 0x174)), f = mapped(part) ? ld32(P(part + 0x34)) : 0; if (!mapped(f) || ld32(P(f)) != 0x6CF580) return false; // knives, grenades and tools have no ejectors; guns and the jetpack do
    for (u32 at : { 0x23Cu, 0x248u }) { const u32 e = ld32(P(weapon + at)), d = mapped(e) ? ld32(P(e + 8)) : 0; if (mapped(d) && (P(d + 0x90)[0] || ldf(d + 0x94) > 0 || P(d + 0x181)[0])) return true; } return false;
}
static bool aim_free(PPUContext& ctx, u8* base, u32 who) { static const bool keep = getenv("KZ_AIM_ASSIST") != nullptr; /* tests: as on the console */ return !aim_assist_now() && (!keep || net_online()) && keys_play(ctx, base, who); }
// tests, KZ_AIM_LOG=1: once a second how often each place in the code searched and found a target, and how far the soldier's shots go beside his view
static void aim_log(u32 from, bool found, float beside, u32 self) {
    static const bool on = getenv("KZ_AIM_LOG") != nullptr; if (!on) return; static std::mutex m; std::lock_guard g(m); struct N { u32 asked = 0, found = 0; float most = 0; }; static std::map<u32, N> n; static u64 next; N& x = n[from]; x.asked++; x.found += found; x.most = std::max(x.most, beside);
    if (const u64 t = now_ms(); t > next) { next = t + 1000; for (auto& [k, v] : n) kz_log("aim: %08X asked %u found %u beside %.2f degrees, AIM ASSIST %s, keyboard %d", k, v.asked, v.found, v.most, aim_assist_now() ? "on" : "off", (int)kbm_active()); n.clear(); }
}
HOOK(0069E348) { // the soldier aims: (controller). It keeps the target at +28 and the direction of the shot at +6C
    const u32 self = (u32)ctx.r[3], who = ld32(P(self + 0x20)); u32 weapon = 0; const bool off = mem_ok(who) && aim_free(ctx, base, who) && guest_ask(ctx, base, 0x61F8F8, weapon, who) && mapped(weapon) && !locks_on(weapon);
    if (static const bool on = getenv("KZ_AIM_LOG") != nullptr; on) if (static u32 was; mem_ok(who)) { u32 w = weapon; if (!w) guest_ask(ctx, base, 0x61F8F8, w, who); if (w != was && mapped(w)) { was = w; kz_log("weapon in hand: class %08X, %s", ld32(P(w)), locks_on(w) ? "LOCKS ON, keeps its aim" : off ? "nobody helps" : "as on the console"); } }
    straight = off; orig_0069E348(ctx, base); straight = false;
    const float yaw = me_dir / 57.29578f, up = ldf(self + 0xA0), x = sinf(yaw) * cosf(up), y = cosf(yaw) * cosf(up), z = sinf(up), d = x * ldf(self + 0x6C) + y * ldf(self + 0x70) + z * ldf(self + 0x74); aim_log(off ? 0x69E349 : 0x69E348, ld32(P(self + 0x28)) != 0, acosf(std::min(std::max(d, -1.f), 1.f)) * 57.29578f, self);
}
HOOK(008EDAC0) { const u32 from = (u32)ctx.lr; if (straight) { ctx.r[3] = 0; return; } orig_008EDAC0(ctx, base); aim_log(from, (u32)ctx.r[3] != 0, 0, 0); } // (the weapon's aim part, ..) -> the target, or 0
HOOK(006CF580) { if (straight) { ctx.f[1].d = 0; return; } orig_006CF580(ctx, base); } // (the weapon's aim part, ..) -> seconds

// ---- the soldier's whole update: (controller, seconds). +40A sprinting, which the button starts and ends; a key is held. Crouching and aiming have the game's own switches in the profile
// (+274 crouch, +26C aim: 0 held, 1 press and press again); ours stand there while keyboard and mouse are in use, during the update only.
HOOK(0069DAB8) {
    if (static const bool god = getenv("KZ_TEST_GOD") != nullptr; god) { // tests only: the player's damage is taken back every tick, so that a scripted player gets through a level. An entity's parts: +104 {+44 count, +48 states of 0x70 bytes, the damage first}
        static bool said; if (!said) { said = true; kz_log("TEST: the player takes no lasting damage (KZ_TEST_GOD)"); }
        if (const u32 who = ld32(P((u32)ctx.r[3] + 0x20)); mem_ok(who)) if (const u32 d = ld32(P(who + 0x104)); mem_ok(d)) { const u32 n = ld32(P(d + 0x44)), st = ld32(P(d + 0x48)); if (n <= 32 && mem_ok(st)) for (u32 i = 0; i < n; i++) stf(st + i * 0x70, 0); } }
    if (static const char* weak = getenv("KZ_TEST_WEAK"); weak) { // tests only, in a match (there the states begin with the health that is left): the player never has more than this, so that the next hit ends his life
        static const float most = (float)atof(weak); if (const u32 who = ld32(P((u32)ctx.r[3] + 0x20)); mem_ok(who)) if (const u32 d = ld32(P(who + 0x104)); mem_ok(d)) { const u32 n = ld32(P(d + 0x44)), st = ld32(P(d + 0x48));
            if (n <= 64 && mem_ok(st)) for (u32 i = 0; i < n; i++) if (const float h = ldf(st + i * 0x70); h > most && h < 1000) stf(st + i * 0x70, most); } }
    cheats_soldier(ctx, base, ld32(P((u32)ctx.r[3] + 0x20)));
    const u32 self = (u32)ctx.r[3], at = kz3_split() ? joystick_of(ctx, base, ld32(P(self + 0x20))) : player_at, user = kz3_split() ? user_of(at) : 0, pr = profile() ? profile() + user * PLAYER : 0; const bool mouse = pr && (kz3_split() ? keys_play(at) : kbm_active()); Joy* j = joy(at); if (j && !toggle_sprint && j->st[A_SPRINT] == 2) P(self + 0x40A)[0] = 0;
    const bool pad = !mouse && pr && pad_custom() && user == pad_user(), own = mouse || pad; if (pad && !pad_sprint_toggle()) if (const int b = pad_button(F_SPRINT); b >= 0 && at && ld32(P(at + 4 + b * 4)) == 2) P(self + 0x40A)[0] = 0; // let go in this tick
    struct Now { u32 was; Now(u32 s) : was(soldier_now) { soldier_now = s; } ~Now() { soldier_now = was; } } soldier_g(self);
    const u8 crouch = own ? P(pr + 0x274)[0] : 0; const u32 aim = own ? ld32(P(pr + 0x26C)) : 0; if (own) { P(pr + 0x274)[0] = mouse ? toggle_crouch.load() : pad_crouch_toggle(); st32(P(pr + 0x26C), (mouse ? toggle_aim.load() : pad_aim_toggle()) ? 1 : 0); }
    orig_0069DAB8(ctx, base); if (own) { P(pr + 0x274)[0] = crouch; st32(P(pr + 0x26C), aim); }
}
// The weapon display on the HUD comes in two kinds (the second is HUDWeaponSelect, the campaign's): (element, seconds) -> visible. State: 0 hidden, 1 all three weapons, 2 the chosen one; seconds left; how long
// it stays is in its resource, +8 of it.
static bool tab_mine(PPUContext& ctx, u8* base, u32 element) { u32 whose = 0; return tab_open && (!kz3_split() || (guest_ask(ctx, base, 0x854AC4, whose, element) && whose == soldier_self)); } // each player of a split screen game has one
static void keep_open(PPUContext& ctx, u8* base, PPUFunc* orig, u32 state, u32 left, u32 stays) {
    const u32 self = (u32)ctx.r[3], res = ld32(P(self + 8)); const bool open = mem_ok(res) && tab_mine(ctx, base, self); if (open) { st32(P(self + state), 1); stf(self + left, ldf(res + stays)); }
    orig(ctx, base); if (open && ld32(P(self + state)) == 2) st32(P(self + state), 1);
}
HOOK(0084FE18) { keep_open(ctx, base, orig_0084FE18, 0x284, 0x280, 0x5E8); }
HOOK(00854690) { keep_open(ctx, base, orig_00854690, 0x238, 0x234, 0x5CC); }
HOOK(00854D94) { if (tab_open && !ld32(P((u32)ctx.r[3] + 0x238)) && tab_mine(ctx, base, (u32)ctx.r[3])) st32(P((u32)ctx.r[3] + 0x238), 1); orig_00854D94(ctx, base); } // hidden, only this is asked: does it want to be seen

// ---- the view between the ticks. Every drawn thing has a list of matrices that an SPU job blends for the frame: {count, entries {old, new, result, result before}, ..} at +190 of it, the old and the new
// one in its entity at +60 and +A0 (rows right, forward, up, position). For the player's soldier and the camera in his head the job gets copies that are turned by what the mouse did meanwhile, both
// about the eye, so arms and weapon keep their place on the screen. The game's own matrices stay as they are.
struct Basis { float m[12]; }; static Basis basis(u32 at) { Basis b; for (int i = 0; i < 12; i++) b.m[i] = ldf(at + i / 3 * 16 + i % 3 * 4); return b; }
static void turn_about(Basis& b, const float* eye, const float* right, double pitch, double yaw) { // up about `right`, then to the right about the world's up, both through the eye
    const float c = cosf((float)pitch / 57.29578f), n = sinf((float)pitch / 57.29578f), C = cosf((float)yaw / 57.29578f), N = sinf((float)yaw / 57.29578f);
    for (int i = 0; i < 12; i += 3) {
        float v[3]; for (int k = 0; k < 3; k++) v[k] = b.m[i + k] - (i == 9 ? eye[k] : 0); const float d = (v[0] * right[0] + v[1] * right[1] + v[2] * right[2]) * (1 - c), x[3] = { right[1] * v[2] - right[2] * v[1], right[2] * v[0] - right[0] * v[2], right[0] * v[1] - right[1] * v[0] };
        for (int k = 0; k < 3; k++) v[k] = v[k] * c + x[k] * n + right[k] * d; const float w[3] = { v[0] * C + v[1] * N, v[1] * C - v[0] * N, v[2] }; for (int k = 0; k < 3; k++) b.m[i + k] = w[k] + (i == 9 ? eye[k] : 0);
    }
}
static struct { u64 time = 0; float a = -1; double yaw = 0, pitch = 0; bool on = false; std::set<u32> used; } turn_now; // the same turn for everything in one frame. Under late_lock
// The moment for which a frame takes the mouse. Not when it happens to get here: in the frames in which the game's own step runs (30 a second) that is some 4 ms later than in the others, and at 120 fps an even turn of the mouse came out as steps of
// 160, 60, 80 and 100 %, 30 times a second. So the frames' moments are as far apart as the frames are, and lie where the early ones get here. UNCAPPED has no beat: then it is now.
// Since 27 Dec 2026 every frame knows the time it shows, evenly spaced also below the limit and UNCAPPED (pacing.cpp): the moment is that time, put where the early frames get here. What follows is for when nobody keeps it.
void pace_note(u32 what, u64 value); // pacing.cpp
void timeline(const char* what, u32 a = 0, u32 b = 0); // gcm.cpp
u64 gcm_mouse_wait(bool mouse); // gcm.cpp: waits until just before the frame has to be ready
static u64 moment_used; static u64 frame_moment(bool mouse) {
    static u64 given; if (const u64 w = gcm_mouse_wait(mouse)) return given = std::max(given, std::min(w, gcm_time_ns()));
    if (static const bool even = [] { const char* e = getenv("KZ_PACING"); return !e || *e == '1'; }(); even) if (const u64 w = pace_world()) {
        static u64 last; static double room; const u64 at = gcm_time_ns(); if (w == last) return std::min(given, at); const double r = (double)(s64)(at - w); if (!last || w - last > 100000000 || std::fabs(r - room) > 20e6) room = r; else room += (r - room) * (r < room ? .2 : .001);
        last = w; return given = std::max(given, std::min((u64)((s64)w + (s64)room), at)); }
    const u64 now = gcm_time_ns(), blank = gcm_blank_ns(); static u64 at, was; static const bool off = [] { const char* e = getenv("KZ_MOUSE_EVEN"); return e && *e == '0'; }(); if (off || !blank || blank != was || !at || now + 20000000 < at || now > at + 100000000) { was = blank; return at = now; }
    if (now < at + blank * 6 / 10) return std::min(at, now); // asked again in the same frame
    const u64 k = std::max<u64>(1, (u64)((double)(now - at) / blank + .15)); at += k * blank; if (at <= now) { at += (now - at) / 1000; return at; } const u64 over = at - now; at -= over > 4000000 ? over : over / 6; return now; // the beat moves by little at a time, or it would bring jitter of its own
}
static bool late_turn(u32 who, float blend, double& yaw, double& pitch) {
    auto& l = late; auto& t = turn_now; const float a = std::min(std::max(blend, 0.f), 1.f);
    if (t.used.count(who) || t.a != a || t.time != l.ticks) {
        t.used.clear(); t.yaw = t.pitch = 0; t.a = a; t.time = l.ticks; double mx, my; t.on = l.on && now_ms() - l.time <= 200 && game_listens() && !tab_open; mouse_at(moment_used = frame_moment(t.on), mx, my); const Turned g = gyro_until(moment_used); const double gx = l.turned ? g.x - l.gx : 0, gy = l.turned ? g.y - l.gy : 0; pace_note(12, moment_used); timeline("mouse read");
        if (t.on) { t.yaw = l.yaw[1] + (mx - l.mx) * l.kx + gx - (l.yaw[0] + (l.yaw[1] - l.yaw[0]) * a); double more = (my - l.my) * l.ky + gy; if (l.lo < l.hi) more = std::min(std::max(l.at + more, l.lo), l.hi) - l.at; t.pitch = l.pitch[1] + more - (l.pitch[0] + (l.pitch[1] - l.pitch[0]) * a); }
    }
    t.used.insert(who); yaw = t.yaw; pitch = t.pitch; return t.on;
}
// The camera is no blended thing of its own: after the blend the soldier's step (5D1030) takes it from his skeleton, so it turns with him. Where the eye is and which way its right points, seen from his
// matrix, is kept from the frame before. The camera's rep: player +6C, +150, +14, +DC.
static float eye_in_body[6]; static u64 eye_time; static u32 player_rep;
static u32 camera_rep(PPUContext& ctx, u8* base, u32 who) { u32 a = guest_virtual(ctx, base, who, 0x130); for (u32 o : { 0x6Cu, 0x150u, 0x14u, 0xDCu }) { if (!mem_ok(a)) return 0; a = ld32(P(a + o)); } return mem_ok(a) ? a : 0; }
static struct { u64 time = 0; float a = -1; double yaw = 0, pitch = 0; bool on = false; std::set<u32> used; } exo_now; // the same turn for everything in one frame. Under late_lock
static void eye_from(const Basis& b, const Basis& c, float* in) { for (int i = 0; i < 3; i++) { const float* r = b.m + i * 3; in[i] = (c.m[9] - b.m[9]) * r[0] + (c.m[10] - b.m[10]) * r[1] + (c.m[11] - b.m[11]) * r[2]; in[3 + i] = c.m[0] * r[0] + c.m[1] * r[1] + c.m[2] * r[2]; } }
HOOK(005D1030) { // (a character's rep, the frame): what hangs on his skeleton is placed
    const u32 rep = (u32)ctx.r[3]; orig_005D1030(ctx, base); const u32 who = ld32(P(rep + 0x12C)); if (!who) return;
    if (exo.on && now_ms() - exo.time < 200) if (const u32 pl = guest_virtual(ctx, base, who, 0x130); mem_ok(pl) && ld32(P(pl + 0x6C)) == exo.who) { if (who != exo.who) { exo.pilot = who; return; } /* the camera is placed with the exoskeleton, before the player in it */ const u32 cam = camera_rep(ctx, base, who), its = ld32(P(exo.who + 0xE8)); if (cam && mapped(its)) { std::lock_guard g(late_lock); const Basis b = basis(its + 0x60), c = basis(cam + 0x60);
        exo.eye_time = now_ms(); eye_from(b, c, exo.eye); if (cam_logs()) kz_log("%llu exo view yaw %.4f pitch %.4f slow %.3f straight %d", now_ms(), atan2f(c.m[3], c.m[4]) * 57.29578f, asinf(std::min(std::max(c.m[5], -1.f), 1.f)) * 57.29578f, exo.slow, exo.on); } return; }
    if (who != player_body) return; const u32 cam = camera_rep(ctx, base, who); if (!cam) return;
    const Basis b = basis(rep + 0x60), c = basis(cam + 0x60); player_rep = rep; std::lock_guard g(late_lock);
    eye_from(b, c, eye_in_body); eye_time = now_ms();
    if (cam_logs()) kz_log("%llu view yaw %.4f pitch %.4f body yaw %.4f at %.3f %.3f %.3f turned %.4f %.4f mouse %lld", now_ms(), atan2f(c.m[3], c.m[4]) * 57.29578f, asinf(std::min(std::max(c.m[5], -1.f), 1.f)) * 57.29578f, atan2f(b.m[3], b.m[4]) * 57.29578f, c.m[9], c.m[10], c.m[11], turn_now.yaw, turn_now.pitch, moved_x.load());
}
// The exoskeleton as it is drawn, with the player in it and the guns it carries: each of them has a blend of its own. Both states of a blend are turned to the newest heading and what the mouse did since, each about where the
// exoskeleton stood in it, so that nothing is left to blend but its walking; and up and down about the eye, as on foot.
// Its upper part, with the cockpit, the arms and the player's eye, is posed before the legs turn, so in each tick it still stands as far back as the legs then turned (turn): the exoskeleton itself is turned by that much more.
static bool exo_turn(u32 rec, float blend, double& yaw, double& pitch) { // since the newest heading, and beside the blend of the two angles
    auto& e = exo; auto& t = exo_now; const float a = std::min(std::max(blend, 0.f), 1.f); if (t.used.count(rec) || t.a != a || t.time != e.ticks) {
        t.used.clear(); t.yaw = t.pitch = 0; t.a = a; t.time = e.ticks; double mx, my; t.on = e.on && now_ms() - e.time <= 200 && now_ms() - e.eye_time < 200 && game_listens(); mouse_at(moment_used = frame_moment(t.on), mx, my); const Turned g = gyro_until(moment_used); pace_note(12, moment_used); timeline("mouse read");
        if (t.on) { t.yaw = (mx - e.done) * e.kx + g.x - e.gyro_done - e.stick_x * (1 - a); double to = e.up[1] + (my - e.my) * e.ky + g.y - e.gy - e.stick_y * (1 - a); if (e.lo < e.hi) to = std::clamp(to, std::min(e.lo, e.up[1]), std::max(e.hi, e.up[1])); t.pitch = to - (e.up[0] + (e.up[1] - e.up[0]) * a); } }
    t.used.insert(rec); yaw = t.yaw; pitch = t.pitch; return t.on;
}
static bool exo_part(u32 who) { return who && exo.who && (who == exo.who || who == exo.pilot || who == ld32(P(exo.who + 672)) - 12 || who == ld32(P(exo.who + 684)) - 12); } // +2A0, +2AC: its two guns
struct Lent { u32 list = 0, own = 0; std::vector<std::pair<u32, u32>> was; }; static std::map<u32, Lent> lent; // per record: the entries' own addresses, and our copies
HOOK(00376E9C) { // (batch, record, .., flag), the blend 0..1 in f1: the record's job goes out
    const u32 rec = (u32)ctx.r[4], rep = rec - 0x190, who = ld32(P(rep + 0x12C)), n = ld32(P(rec)), list = ld32(P(rec + 4)); const float a = (float)ctx.f[1].d;
    if (auto i = lent.find(rec); i != lent.end()) { Lent& l = i->second; if (l.list == list) for (u32 k = 0; k < n && k < l.was.size(); k++) if (const u32 e = list + k * 16; l.was[k].first && ld32(P(e)) == l.own + k * 128) { st32(P(e), l.was[k].first); st32(P(e + 4), l.was[k].second); } l.was.clear(); } // the game's own again
    if (static const bool all = getenv("KZ_BLEND_LOG") != nullptr; all && player_body && who) if (static std::map<u32, u64> said; n && n <= 64 && mem_ok(list) && now_ms() - said[rec] > 4000) { const u32 e0 = ld32(P(list)); if (mem_ok(e0) && std::hypot(ldf(e0 + 0x30) - me_x, ldf(e0 + 0x34) - me_y) < 2.5f) {
        said[rec] = now_ms(); kz_log("blend: rep %08X (table %08X) of %08X (table %08X)%s, %u matrices", rep, ld32(P(rep)), who, ld32(P(who)), who == player_body ? " THE PLAYER" : "", n); for (u32 k = 0; k < n && k < 8; k++) { const u32 e = list + k * 16; kz_log("blend:   %08X %08X -> %08X %08X  at %.2f %.2f %.2f", ld32(P(e)), ld32(P(e + 4)), ld32(P(e + 8)), ld32(P(e + 12)), ldf(ld32(P(e)) + 0x30), ldf(ld32(P(e)) + 0x34), ldf(ld32(P(e)) + 0x38)); } } }
    if (exo.on && n && n <= 64 && mem_ok(list) && exo_part(who)) {
        double yaw, pitch, back; bool on; float in[6]; { std::lock_guard g(late_lock); on = exo_turn(rec, a, yaw, pitch); memcpy(in, exo.eye, sizeof in); back = exo.turn[0] + (exo.turn[1] - exo.turn[0]) * std::clamp(a, 0.f, 1.f); }
        if (on) {
            const Basis was[2] = { basis(exo.who + 0x60), basis(exo.who + 0xA0) }; const float to = atan2f(was[1].m[3], was[1].m[4]) * 57.29578f + (float)yaw; Lent& l = lent[rec]; if (!l.own) l.own = svc_alloc(64 * 128, 128); l.list = list; l.was.assign(n, { 0, 0 });
            for (u32 k = 0; k < n; k++) { const u32 e = list + k * 16, from[2] = { ld32(P(e)), ld32(P(e + 4)) }; if (!mem_ok(from[0]) || !mem_ok(from[1]) || std::hypot(ldf(from[0] + 0x30) - was[0].m[9], ldf(from[0] + 0x34) - was[0].m[10]) > 6 || std::fabs(ldf(from[0] + 0x38) - was[0].m[11]) > 8) continue; // matrices in the world, at its place
                l.was[k] = { from[0], from[1] }; for (int s = 0; s < 2; s++) { const u32 at = l.own + k * 128 + s * 64; memcpy(P(at), P(from[s]), 64); Basis b = basis(at), o = was[s]; const float* mid = was[s].m + 9; const float turn = std::remainder(to - atan2f(o.m[3], o.m[4]) * 57.29578f, 360.f); turn_about(o, mid, o.m, 0, turn + back); turn_about(b, mid, o.m, 0, who == exo.who ? turn + back : turn);
                    float eye[3], right[3]; for (int i = 0; i < 3; i++) { eye[i] = o.m[9 + i] + in[0] * o.m[i] + in[1] * o.m[3 + i] + in[2] * o.m[6 + i]; right[i] = in[3] * o.m[i] + in[4] * o.m[3 + i] + in[5] * o.m[6 + i]; } const float len = std::sqrt(right[0] * right[0] + right[1] * right[1] + right[2] * right[2]); if (len > .5f) for (float& r : right) r /= len;
                    turn_about(b, eye, right, pitch, 0); for (int i = 0; i < 12; i++) stf(at + i / 3 * 16 + i % 3 * 4, b.m[i]); st32(P(e + s * 4), at); } }
        }
    }
    else if (who && who == player_body && n && n <= 64 && mem_ok(list)) {
        double yaw, pitch; bool on; float in[6]; { std::lock_guard g(late_lock); on = late_turn(rec, a, yaw, pitch) && now_ms() - eye_time < 200; memcpy(in, eye_in_body, sizeof in); }
        if (on && (yaw || pitch)) {
            const Basis o = basis(who + 0x60), w = basis(who + 0xA0); float eye[3], right[3]; for (int k = 0; k < 3; k++) { eye[k] = o.m[9 + k] + (w.m[9 + k] - o.m[9 + k]) * a; right[k] = 0; for (int i = 0; i < 3; i++) { const float r = o.m[i * 3 + k] + (w.m[i * 3 + k] - o.m[i * 3 + k]) * a; eye[k] += in[i] * r; right[k] += in[3 + i] * r; } }
            const float len = std::sqrt(right[0] * right[0] + right[1] * right[1] + right[2] * right[2]); if (len > .5f) for (float& r : right) r /= len;
            Lent& l = lent[rec]; if (!l.own) l.own = svc_alloc(64 * 128, 128); l.list = list; l.was.assign(n, { 0, 0 });
            for (u32 k = 0; k < n; k++) { const u32 e = list + k * 16, from[2] = { ld32(P(e)), ld32(P(e + 4)) }; if (!mem_ok(from[0]) || !mem_ok(from[1]) || std::hypot(ldf(from[0] + 0x30) - o.m[9], ldf(from[0] + 0x34) - o.m[10]) > 3 || std::fabs(ldf(from[0] + 0x38) - o.m[11]) > 3) continue; // matrices in the world, at the soldier's place
                l.was[k] = { from[0], from[1] }; for (int s = 0; s < 2; s++) { const u32 to = l.own + k * 128 + s * 64; memcpy(P(to), P(from[s]), 64); Basis b = basis(to); turn_about(b, eye, right, pitch, yaw); for (int i = 0; i < 12; i++) stf(to + i / 3 * 16 + i % 3 * 4, b.m[i]); st32(P(e + s * 4), to); } }
        }
        if (cam_logs()) kz_log("%llu frame alpha %.4f late %.4f %.4f on %d ns %llu mouse %lld", now_ms(), a, yaw, pitch, on, (unsigned long long)gcm_time_ns(), moved_x.load());
        if (cam_logs()) kz_log("moment %llu", (unsigned long long)moment_used);
    }
    orig_00376E9C(ctx, base);
}

// ---- things the console turns with the controller in the player's hands: valves and charges. Here the mouse goes round in circles, or left (anticlockwise) and right, or A and D are held.
static double turning(Joy* j, double speed) { return j->spin + ((int)(j->st[A_RIGHT] & 1) - (int)(j->st[A_LEFT] & 1)) * speed * last_dt; }
static bool holding_on(Joy* j) { return j->fn[F_GRAB_L] & j->fn[F_GRAB_R] & 1; } // both mouse buttons
static u32 valve_control; static Hands::Want valve_want; static bool valve_ours;
static void valve_hands(u32 who) { stf(who + 0x108, (float)valve_want.hand); stf(who + 0x10C, !valve_want.closed); stf(who + 0x110, !valve_want.closed); }
HOOK(0061AEB4) { const u32 who = (u32)ctx.r[3]; orig_0061AEB4(ctx, base); if (!kz3_split() || has_keys(joystick_of(ctx, base, ld32(P(who + 0x20))))) valve_control = who; if (valve_ours) valve_hands(who); } // who turns a valve: {+108 where the hands want to be, +10C +110 0 while the left and right hand hold on, 1 while they are open}
// tests: every sentence a level's script asks for by name (voice, sentence)
HOOK(0086C168) { if (static const bool on = getenv("KZ_SPEECH_LOG") != nullptr; on) kz_log("speech: \"%s\" \"%s\"", ctx.r[4] ? (const char*)P((u32)ctx.r[4]) : "", ctx.r[5] ? (const char*)P((u32)ctx.r[5]) : ""); orig_0086C168(ctx, base); }
HOOK(00619A28) { // a valve: (valve, seconds). +150 who turns it, +288 how far it is turned, +290 where the hands are; data +18C..190 the valve's range, +198..19C how far arms reach, +1A0 how fast, in degrees. Clockwise is positive
    if (static const bool where = getenv("KZ_SPEECH_LOG") != nullptr; where) if (static std::map<u32, bool> known; !known[(u32)ctx.r[3]]) { const u32 v = (u32)ctx.r[3]; known[v] = true; kz_log("valve %08X at %.1f %.1f %.1f", v, ldf(v + 0xD0), ldf(v + 0xD4), ldf(v + 0xD8)); }
    const u32 self = (u32)ctx.r[3], who = ld32(P(self + 0x150)); Joy* j = player_joy(); if (!who || who != valve_control || !j || !keys_play(ctx, base, ld32(P(who + 0x20)))) { valve_ours = false; orig_00619A28(ctx, base); return; }
    static u32 valve; static Hands hands; const u32 data = ld32(P(self + 0xE4)); const double rad = .01745329, lo = ldf(data + 0x198) * rad, hi = ldf(data + 0x19C) * rad, fast = ldf(data + 0x1A0) * rad, hand = ldf(self + 0x290), now = ldf(self + 0x288);
    if (valve != self) { valve = self; hands = {}; hands.way = ldf(data + 0x190) * rad - now > now - ldf(data + 0x18C) * rad ? 1 : -1; }              // most likely it has to go to the end that is further away: the hands begin there
    valve_want = hands.want(holding_on(j), turning(j, fast) / 3, hand, lo, hi); valve_ours = true; valve_hands(who); orig_00619A28(ctx, base); valve_ours = false; hands.moved(ldf(self + 0x290) - hand);
    if (logs()) kz_log("valve: owed %.3f hand %.3f of %.3f..%.3f at %.1f, %s, valve %.3f of %.1f..%.1f, way %d", hands.owed, ldf(self + 0x290), lo, hi, fast, valve_want.closed ? "hold" : "back", ldf(self + 0x288), ldf(data + 0x18C), ldf(data + 0x190), hands.way);
}
HOOK(006126E4) { // a charge being armed: +108 how far the hands are turned, +114 held still
    const u32 self = (u32)ctx.r[3]; orig_006126E4(ctx, base); Joy* j = player_joy(); if (!j || !keys_play(ctx, base, ld32(P(self + 0x20)))) return; static u32 charge; static double at; static u64 seen; if (charge != self || now_ms() - seen > 500) { charge = self; at = 0; } seen = now_ms();
    at = std::min(std::max(at + turning(j, 4) / 2, -1.5708), 1.5708); stf(self + 0x108, (float)at); if (logs()) kz_log("charge: %.3f still %d hands %.0f %.0f", at, P(self + 0x114)[0], ldf(self + 0x10C), ldf(self + 0x110));
}
// ---- two of the exoskeleton's own steps, called only through its tables, so they are replaced in the list of functions (as in kz3_physics.cpp)
static PPUFunc *legs_orig, *limits_orig;
static void exo_legs(PPUContext& ctx, u8* base) { // (its legs, seconds): +14 whose, +60 how fast it turns, radians a second
    const u32 self = (u32)ctx.r[3], who = mapped(self) ? ld32(P(self + 0x14)) : 0, c = mapped(who) ? ld32(P(who + 0x150)) : 0; if (!c || c != exo.self || now_ms() - exo.time > 200) { legs_orig(ctx, base); return; }
    const u32 data = ld32(P(who + 0xE4)); const bool on = exo.asked && mapped(data) && ld32(P(who + 0x270)) == 3 && !P(who + 0x3C8)[0]; // in any other state they take no turning, and in some an animation turns it (77F908)
    const float was = atan2f(ldf(who + 0xB0), ldf(who + 0xB4)); if (on) stf(self + 0x60, ldf(data + 0x230) * .017453292f * ldf(c + 0x130)); legs_orig(ctx, base);
    const float by = std::remainder(atan2f(ldf(who + 0xB0), ldf(who + 0xB4)) - was, 6.2831853f); if (on && by) for (u32 p : { who + 0x17C, who + 0x188 }) { // where its two guns aim was worked out before this turn: the points go along, or the shots would trail behind
        const float x = ldf(p) - ldf(who + 0xD0), y = ldf(p + 4) - ldf(who + 0xD4), C = cosf(by), N = sinf(by); stf(p, ldf(who + 0xD0) + x * C + y * N); stf(p + 4, ldf(who + 0xD4) + y * C - x * N); }
    std::lock_guard g(late_lock); exo.turn[0] = exo.turn[1]; exo.turn[1] = by * 57.29578; exo.on = on; exo.asked = false; exo.done = exo.mx; exo.gyro_done = exo.gx; exo.stick_x = exo.keys ? 0 : exo.turn[1] - exo.by; // it has that speed already, so nothing is held back
}
static void exo_limits(PPUContext& ctx, u8* base) { // (whose, {+C sideways, +10 more per tick, +1C up and down, +20 more per tick, radians}, matrix): how its guns swing
    const u32 who = (u32)ctx.r[3], l = (u32)ctx.r[4]; limits_orig(ctx, base); if (exo_mouse(who)) for (u32 o : { 0xCu, 0x10u, 0x1Cu, 0x20u }) stf(l + o, 1e4f);
}
void kz3_input_init() {
    const auto put = [](u32 a, PPUFunc* f) { PPUFunc*& at = kz_func_table[(a - kz_text_begin) / 4]; PPUFunc* was = at; at = f; return was; }; legs_orig = put(0x783418, exo_legs); limits_orig = put(0x63B348, exo_limits);
}
#endif
