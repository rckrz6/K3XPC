// What the keyboard and the mouse did, between kbm.cpp (Windows, the settings, the names of keys) and the files that answer the engine from it (kz3_input.cpp: play, kz3_prompts.cpp: pictures,
// kz3_cursor.cpp: menus). Written by the window thread or a test script, read by the game at its own pace. Counters never go back, so nothing is lost or seen twice.
#pragma once
#include "kbm.h"
#include <atomic>
#include <string>
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
// Only expose the beta controls once the game and save hooks have been verified.
inline std::atomic<bool> manual_probe_installed{false};
// The same settings page opens in solo and in modes that hide its quick keys.
inline std::atomic<bool> manual_keys_visible{false};
// Only the guest thread checks the game mode. The window thread reads this flag.
inline std::atomic<bool> manual_gameplay_allowed{false};
inline std::atomic<u32> manual_soldier_world{0};
// One fresh key edge, consumed on the campaign scripting thread.
inline std::atomic<u64> quick_edge{0};
#endif
inline std::atomic<bool> held[KEY_COUNT]; inline std::atomic<u32> presses[KEY_COUNT]; inline std::atomic<s64> moved_x, moved_y; void mouse_at(u64 ns, double& x, double& y); /* where they stood at that time (gcm_time_ns), kbm.cpp */
inline std::atomic<s64> shot_x, shot_y;                                // where the mouse was when the fire key went down
inline std::atomic<s64> circled, sided;                                // for valves: thousandths of a radian the mouse went round clockwise, and counts to the right in straight strokes
inline std::atomic<int> bound[A_COUNT];                                // action -> key
inline std::atomic<float> mouse_speed{ 10 }, aim_speed{ 100 }, vehicle_speed{ 10 }, vehicle_up{ 70 }; // VEHICLE VERTICAL: up and down in exoskeletons and vehicles, per cent of sideways, mounted guns not. VEHICLE SENSITIVITY: vehicles, exoskeletons, mounted guns. AIM SENSITIVITY: per cent of the mouse's while aiming, on top of what the sights enlarge (zoom_factor in kz3_input.cpp)
inline std::atomic<bool> aim_assist; bool aim_assist_now();            // AIM ASSIST: with the mouse, off unless asked for (kz3_input.cpp). _now: as it counts in what is played now, off online whatever is set
inline std::atomic<bool> invert_x, invert_y, toggle_aim, toggle_sprint, toggle_crouch;
inline std::atomic<int> waiting{ -1 };                                 // the row of the options page that waits for a key
inline std::atomic<u32> bindings_version{ 1 };
inline std::atomic<float> cursor_x{ -1 }, cursor_y{ -1 }; inline std::atomic<u32> cursor_moves; // the pointer, in a picture of 1280x720
unsigned long long kbm_now();                                          // GetTickCount64
// kz3_input.cpp
bool kz3_in_game();                                                    // the game, not a menu, has listened to the controller within the last 150 ms
bool kz3_film_on();                                                    // the engine plays a film that has a page (the game's own pointer to it), whatever the page said
unsigned long long kz3_last_play();                                    // when it last did (kbm_now)
void kz3_input_init(); void kz3_input_log();
inline std::atomic<float> me_x, me_y, me_z, me_dir;                    // for test scripts: where the player is and which way they look (degrees, clockwise from north)
// The film pages (port_menu.cpp, k3_film): 0 none, 1 a film plays, 2 paused while the game still loads, 3 paused and SKIP is offered
enum : int { FILM_NONE, FILM_PLAYS, FILM_WAITS, FILM_SKIP }; inline std::atomic<int> film_state{ FILM_NONE }; inline std::atomic<unsigned long long> film_opened{ 0 }; // film_opened: when its page came up (kbm_now), 0 without one
// kz3_cursor.cpp
bool kz3_menu_visible();                                               // a menu has been drawn within the last 300 ms
void kz3_cursor_init(); u16 kz3_menu_push();                           // the button the pointer presses now, as in PadState: d1 << 8 | d2
inline std::atomic<unsigned long long> sliders_moved;                  // when one of them last changed (kbm_now)
inline std::atomic<bool> rows_changed;                                 // of the options page
