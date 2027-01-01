// Settings of the port itself: what the "PC SETTINGS" pages change. Kept as text in userdata/port_settings.txt; KZ_HEIGHT and KZ_FPS override them for a run.
#pragma once
#include <atomic>
#include <string>
#include <vector>
void picture_shape_changed(); // gpu/vk.cpp: a window takes the shape of the picture
struct PortSettings { int width = 1280, height = 720; int fps = 30; int fov = 80; int weapon_fov = 60; int aim_fov = 70; bool direct_input = true; int display = 1; bool vibration = true; int counter = 0; int msaa = 0, post_height = 0; unsigned fx_off = 0; int cut_fps = 30; int shadows = 0, lod = 100; bool trophies = true; }; // cut_fps: 30 cut scenes at the console's rate (ORIGINAL), 1 at FRAME RATE (UNLOCKED) // fps: 30, 45, 60, 75, 90, 120, 0 the monitor's refresh, -2 half of it, -1 UNCAPPED. counter: 0 off, 1 FPS, 2 DETAILED // display: 0 a window, 1 borderless over the whole monitor, 2 exclusive fullscreen // direct_input: the controller turns the view in every frame, as the mouse does (kbm.cpp); off: the console's 15 Hz // these are what the console does. The last three are horizontal angles: the world, the weapon and arms, the world while aiming
extern std::atomic<bool> in_match;                                     // Killzone 3: a BOTZONE or multiplayer match; its score stands top right, so the FPS counter goes below it
int stereo_layout();                                                  // system.cpp: 0 the game draws one picture, else its own 3D is on (docs/STEREO3D.md) and the eyes go to the screen 1 side by side, 2 one above the other. Any thread
float picture_shape();                                                 // width / height of the picture: 16 / 9, or what ASPECT RATIO makes it. Any thread
PortSettings port_settings();                                          // any thread
bool gpu_shares_power();                                               // gpu/vk.cpp: the same of the card in use, once there is one
bool gpu_integrated();                                                 // gpu/vk.cpp: no graphics card of its own, only what is built into the processor. Makes a Vulkan instance: not for every frame
void port_settings_load();
// The rows of the pages DISPLAY (up to GFX_SHADOWS), GRAPHICS (up to GFX_PAD), CONTROLLER (up to GFX_TROPHIES) and TROPHIES > TROPHY OPTIONS, each a value between two arrows
enum { GFX_DISPLAY, GFX_ASPECT, GFX_RESOLUTION, GFX_MSAA, GFX_FPS, GFX_CUT_FPS, GFX_COUNTER, GFX_SATURATION, GFX_HDR, GFX_HDR_WHITE, GFX_HDR_PEAK, GFX_FOV, GFX_WEAPON_FOV, GFX_AIM_FOV, GFX_SHADOWS, GFX_LOD, GFX_POST, GFX_POST_RES = GFX_POST, GFX_MOTION, GFX_DOF, GFX_BLOOM, GFX_LENS, GFX_GRAIN, GFX_COLOR, GFX_VIGNETTE, GFX_MLAA, GFX_PAD, GFX_VIBRATION = GFX_PAD, GFX_INPUT, GFX_TROPHIES, GFX_3D_FORMAT, GFX_ZONE_LEFT, GFX_ZONE_RIGHT, GFX_GYRO, GFX_BUTTON_ICONS, GFX_CHEATS, GFX_AMMO = GFX_CHEATS, GFX_GRENADES, GFX_GOD, GFX_NO_REVIVE, GFX_NO_BOXES, GFX_CROSSHAIR, GFX_LEVELS, GFX_ELITE, GFX_TRIGGER_THRESHOLD, GFX_ROWS };
// Presentation only: -1 follows the connected/last-used pad; 0 PS, 2 Xbox, 3 Nintendo.
constexpr int pad_icon_override(int preference) { return preference == 1 ? 2 : preference == 2 ? 0 : preference == 3 ? 3 : -1; }
// msaa: 0 the console's two samples and its filter, 2, 4, 8 (1, one sample shown, only for tests: KZ_MSAA=1; it was no faster). post_height: 0 the console's 640x360, or the lines of the pictures the post effects work on. fx_off: gpu/post.h, GFX_MOTION is bit 0 and so on
// GFX_SATURATION: how strong the colours of the whole picture are, per cent, 100 the game's own. Applied as the picture goes to the screen (gpu/hdr.cpp, hdr_present); at 100 nothing is done at all
// GFX_HDR: 1 the picture goes to the screen as HDR10, if the screen shows HDR (gpu/hdr.cpp, docs/HDR.md). GFX_HDR_WHITE, GFX_HDR_PEAK: how bright white and the brightest lights are, nits; 0 AUTO: the desktop's white, the screen's peak
// GFX_ZONE_LEFT, GFX_ZONE_RIGHT: the dead zones of the sticks in per cent, 0 the engine's own (stick_zone.h). GFX_AMMO .. GFX_ELITE: the page CHEATS (cheats.h); the last two only in the main menu. GFX_AMMO: 1 the reserve never runs down, 2 the magazine neither. GFX_GOD: 1 hits are seen and felt, 2 they do nothing. GFX_NO_REVIVE, GFX_NO_BOXES: the campaign without being revived, without ammo boxes
// shadows: the width of the largest shadow map, 0: as many times the console's 1024 as the picture is larger. lod: how far detail reaches, in per cent of the console's (kz3_aspect.cpp)
void display_mode_changed(); // gpu/vk.cpp: the window takes the new DISPLAY MODE
void pad_rumble_stop();     // input.cpp: all motors off
const char* gfx_label(int row);
std::string gfx_value(int row);
void gfx_step(int row, int way);                                       // the next value (1) or the one before (-1); saved at once. Resolution and frame rate go round, angles stop at their limits
bool gfx_cut_warning();                                                // true once after CUTSCENE FRAME RATE was set to UNLOCKED: the menu asks whether the player means it
void gfx_cut_original();                                               // the answer was no
float gfx_part(int row); void gfx_part(int row, float part);             // a row between two limits (the angles) or LEVEL OF DETAIL or SATURATION as a slider: 0..1
constexpr int GFX_BARS = 6; constexpr int gfx_bar_row(int k) { return k < 3 ? GFX_FOV + k : k == 3 ? GFX_LOD : k == 4 ? GFX_SATURATION : GFX_TRIGGER_THRESHOLD; } constexpr bool gfx_bar_list(int row) { return row == GFX_LOD || row == GFX_SATURATION; } /* these have a list of values, 100 % called ORIGINAL */ constexpr int gfx_bar(int row) { for (int k = 0; k < GFX_BARS; k++) if (gfx_bar_row(k) == row) return k; return -1; } // the rows with a bar under them, which the mouse knows by their place here
int lod_percent();                                                     // LEVEL OF DETAIL for the camera, any thread and without a lock
void gfx_move(int row, int way);                                       // a step, larger ones while it goes on and on
void gfx_default();                                                    // the angles of the console
// Killzone 3's pages (port_menu.cpp) show each row's values as a list to choose from, in every language at once
std::vector<int> gfx_values(int row);
std::string gfx_text(int row, int value, int lang);                     // what the page shows for a value, in that language
int gfx_get(int row);
void gfx_set(int row, int value);                                      // as gfx_step, to that value; one not in the row's list is ignored
