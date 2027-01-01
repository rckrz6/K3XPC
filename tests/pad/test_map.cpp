// CUSTOM CONTROLS (runtime/src/pad_map.cpp) without the game: copying, binding, swapping, presets, the file. tests/pad/run.sh
#include "../../runtime/src/pad_map.h"
#include "../../runtime/src/pad.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <string>
#define NOMINMAX
#include <windows.h>
static PadLayout game; static bool loaded = true; static int kind = 0; static int bad = 0, all = 0; static bool loud = false;
bool pad_game_layout(PadLayout& l) { if (loaded) l = game; return loaded; } int pad_prompt_mode() { return kind; } bool pad_xbox_prompts() { return kind != 0; } bool pad_deck_prompts() { return kind == 5; } const char* tr(const char* e) { return e; } const char* tr(const char* e, int) { return e; }
std::filesystem::path fs_user_root() { return "build/tests/pad/user"; } void kz_log(const char* f, ...) { if (!loud) return; va_list a; va_start(a, f); vprintf(f, a); va_end(a); puts(""); }
#define CHECK(x) do { all++; if (!(x)) { bad++; printf("line %d: %s\n", __LINE__, #x); } } while (0)
static int row(const char* label) { for (int i = 0; i < pad_rows(); i++) if (!strcmp(pad_row_label(i), label)) return i; printf("no row %s\n", label); bad++; return 0; }
static std::string val(const char* l) { return pad_row_value(row(l)); }
static PadState down(int b) { static const unsigned bits[16] = { 1 << 12, 1 << 13, 1 << 14, 1 << 15, 1 << 8, 1 << 9, 1 << 10, 1 << 11, 8, 1, 2, 4, 16, 32, 64, 128 }; PadState p; p.d1 = (uint8_t)bits[b]; p.d2 = (uint8_t)(bits[b] >> 8); p.lx = 10; return p; }
static bool hidden(PadState p) { pad_capture(p); return !p.d1 && !p.d2 && p.lx == 128; }
static void set(int r, int b) { pad_row_press(r); CHECK(pad_waiting()); CHECK(hidden(down(PB_CROSS))); CHECK(pad_waiting()); /* the press that opened it */ CHECK(hidden({})); CHECK(hidden(down(b))); CHECK(!pad_waiting()); CHECK(hidden(down(b))); hidden({}); PadState q = down(PB_CROSS); pad_capture(q); CHECK(q.d2 == 64); }
int main() {
    std::error_code ec; std::filesystem::create_directories("build/tests/pad/user"); std::filesystem::remove("build/tests/pad/user/controller.txt", ec);
    // the six layouts of the game's own menu, as Killzone 2 has them, with the numbers of Killzone 3
    struct S { bool swap; std::map<int, int> b; } S[6] = { { false, {} }, { false, { { 0, PB_R2 }, { 1, PB_R2 }, { 9, PB_R1 } } }, { true, { { 2, PB_L3 }, { 4, PB_R3 }, { 19, PB_L3 } } }, { true, { { 0, PB_R2 }, { 1, PB_R2 }, { 9, PB_R1 }, { 2, PB_L3 }, { 4, PB_R3 }, { 19, PB_L3 } } },
        { false, { { 9, PB_L1 }, { 17, PB_R2 }, { 20, PB_TRIANGLE }, { 21, PB_TRIANGLE } } }, { false, { { 2, PB_L1 }, { 19, PB_L1 }, { 20, PB_R3 }, { 21, PB_R3 } } } };
    pad_map_load(); CHECK(!pad_custom()); CHECK(val("CUSTOM CONTROLS") == "OFF"); CHECK(val("FIRE") == "-"); pad_row_press(row("FIRE")); CHECK(!pad_waiting()); pad_row_step(row("AIM SENSITIVITY"), 1); CHECK(pad_look_factor(true, false) == .5f);
    for (auto& s : S) { std::filesystem::remove("build/tests/pad/user/controller.txt", ec); pad_map_load(); game = pad_first_layout(); for (auto [f, b] : s.b) game.button[f] = (signed char)b; game.swap = s.swap; game.invert_y = true; game.look = game.aim = 180; game.aim_toggle = false;
        pad_row_press(PR_CUSTOM); CHECK(pad_custom()); for (int f = 0; f < PAD_FN; f++) CHECK(pad_button(f) == game.button[f]); CHECK(pad_swap() == s.swap); CHECK(pad_invert_y() && !pad_invert_x()); CHECK(!pad_aim_toggle() && pad_sprint_toggle() && !pad_crouch_toggle()); CHECK(std::abs(pad_look_factor(false, false) - .9f) < 1e-5f && std::abs(pad_look_factor(true, true) - .9f) < 1e-5f);
        pad_map_load(); CHECK(pad_custom()); for (int f = 0; f < PAD_FN; f++) CHECK(pad_button(f) == game.button[f]); CHECK(pad_swap() == s.swap && pad_invert_y()); } // and from the file again
    // the sixth is the user's: fire R1, aim L1. The triggers instead
    CHECK(val("FIRE") == "R1"); set(row("FIRE"), PB_R2); CHECK(val("FIRE") == "R2" && val("THROW GRENADE") == "R1" && val("TURRET FIRE") == "R2" && pad_button(1) == PB_R2); set(row("AIM / ZOOM"), PB_L2); CHECK(val("AIM / ZOOM") == "L2" && val("CROUCH / COVER") == "L1" && val("FLASHLIGHT") == "L2" && pad_button(13) == PB_L1);
    set(row("FLASHLIGHT"), PB_UP); CHECK(val("AIM / ZOOM") == "L2" && val("FLASHLIGHT") == "D-PAD UP" && val("SHOW DIRECTION") == "D-PAD UP"); kind = 2; CHECK(val("FIRE") == "RT" && val("JUMP") == "A"); kind = 3;
    CHECK(val("FIRE") == "ZR" && val("AIM / ZOOM") == "ZL" && val("JUMP") == "B");
    CHECK(pad_button_name(PB_CIRCLE) == "A" && pad_button_name(PB_TRIANGLE) == "X" && pad_button_name(PB_SQUARE) == "Y");
    CHECK(pad_button_name(PB_START) == "+" && pad_button_name(PB_SELECT) == "-");
    kind = 5; CHECK(val("JUMP") == "A" && val("FIRE") == "R2");
    kind = 0; CHECK(val("JUMP") == "CROSS");
    {
        PadState extra{};
        extra.extra_button = true;
        const unsigned before = pad_map_version();
        pad_row_press(row("JUMP"));
        CHECK(hidden(extra) && pad_waiting());
        hidden({});
        CHECK(hidden(extra) && !pad_waiting());
        CHECK(pad_rows_changed() && val("JUMP") == "UNSUPPORTED BUTTON");
        hidden({});
        Sleep(2050);
        CHECK(pad_rows_changed() && val("JUMP") == "CROSS" && pad_map_version() == before);
        pad_row_press(row("JUMP"));
        hidden({});
        extra.d2 = 64;
        CHECK(hidden(extra) && !pad_waiting() && val("JUMP") == "CROSS");
        hidden({});
    }
    CHECK(pad_button(30) == PB_L1 && pad_button(31) == PB_R1 && pad_button(76) == PB_START && pad_button(22) == PB_CROSS && pad_button(72) == PB_DOWN);
    { const std::string was = val("FIRE"); pad_row_press(row("FIRE")); hidden({}); hidden(down(PB_START)); CHECK(!pad_waiting() && val("FIRE") == was); hidden({}); pad_row_press(row("FIRE")); pad_wait_cancel(); CHECK(!pad_waiting() && val("FIRE") == was); hidden({}); } // START and a key: no
    // presets
    CHECK(val("PRESET") == "1 (EMPTY)"); pad_row_press(row("LOAD PRESET")); CHECK(val("FIRE") == "R2"); pad_row_press(row("SAVE PRESET")); CHECK(val("SAVE PRESET") == "SAVED" && val("PRESET") == "1"); pad_row_step(row("LOOK SENSITIVITY"), 1); CHECK(val("LOOK SENSITIVITY") == "185%"); pad_row_step(PR_CROUCH, -1); CHECK(pad_crouch_toggle() && val("CROUCH") == "TOGGLE");
    pad_row_step(PR_PRESET, 1); CHECK(val("PRESET") == "2 (EMPTY)"); pad_row_press(PR_SAVE); pad_row_step(PR_PRESET, -1); pad_row_press(PR_LOAD); CHECK(val("LOAD PRESET") == "LOADED" && val("LOOK SENSITIVITY") == "180%" && !pad_crouch_toggle()); pad_row_step(PR_LOOK, -1); pad_row_press(PR_SAVE); CHECK(val("SAVE PRESET") == "REPLACE?"); pad_row_step(PR_PRESET, 1); CHECK(val("SAVE PRESET") == " "); pad_row_press(PR_LOAD); CHECK(val("LOOK SENSITIVITY") == "185%" && pad_crouch_toggle());
    pad_row_step(PR_PRESET, -1); pad_row_press(PR_LOAD); CHECK(val("LOOK SENSITIVITY") == "180%"); /* not replaced */ pad_row_step(PR_LOOK, -1); pad_row_press(PR_SAVE); pad_row_press(PR_SAVE); pad_map_load(); pad_row_press(PR_LOAD); CHECK(val("LOOK SENSITIVITY") == "175%"); pad_row_step(PR_PRESET, -1); CHECK(val("PRESET") == "MODERN"); pad_row_press(PR_SAVE); pad_row_press(PR_LOAD);
    CHECK(val("FIRE") == "R2" && val("AIM / ZOOM") == "L2" && val("CROUCH / COVER") == "CIRCLE" && val("USE / INTERACT") == "SQUARE" && val("RELOAD / PICK UP WEAPON") == "SQUARE" && val("ACTIONS PER BUTTON") == "SEVERAL" && val("THROW GRENADE") == "R1" && val("MELEE") == "R3" && val("CROUCH") == "TOGGLE" && val("AIM") == "HOLD" && val("LOOK SENSITIVITY") == "175%");
    pad_row_step(PR_PRESET, 1); for (int i = 2; i < 5; i++) { pad_row_step(PR_PRESET, 1); pad_row_step(PR_PRESET, i == 4 ? 0 : 0); pad_row_press(PR_SAVE); } CHECK(val("PRESET") == "4"); pad_row_step(PR_PRESET, 1); pad_row_press(PR_SAVE); CHECK(val("PRESET") == "5"); // five of them
    // off and on again keeps the player's own; COPY takes the game's
    pad_row_press(PR_CUSTOM); CHECK(!pad_custom()); pad_row_press(PR_CUSTOM); CHECK(val("FIRE") == "R2"); pad_row_press(row("COPY THE GAME'S CONTROLS")); for (int f = 0; f < PAD_FN; f++) CHECK(pad_button(f) == game.button[f]);
    // ACTIONS PER BUTTON
    pad_row_press(row("COPY THE GAME'S CONTROLS")); { const std::string reload = val("RELOAD / PICK UP WEAPON"), use = val("USE / INTERACT"), jump = val("JUMP"); CHECK(val("ACTIONS PER BUTTON") == "SEVERAL"); /* since MODERN was loaded: it stays until the player changes it */ pad_row_step(PR_SHARE, 1); CHECK(val("ACTIONS PER BUTTON") == "ONE"); pad_row_step(PR_SHARE, 1); CHECK(val("ACTIONS PER BUTTON") == "SEVERAL");
      set(row("USE / INTERACT"), PB_SQUARE); CHECK(val("USE / INTERACT") == "SQUARE" && val("RELOAD / PICK UP WEAPON") == "SQUARE" && pad_button(6) == PB_SQUARE && pad_button(18) == PB_SQUARE && pad_button(10) == PB_SQUARE && pad_button(7) == PB_SQUARE); set(row("JUMP"), PB_SQUARE); CHECK(val("JUMP") == "SQUARE" && val("USE / INTERACT") == "SQUARE" && val("RELOAD / PICK UP WEAPON") == "SQUARE");
      pad_map_load(); CHECK(val("ACTIONS PER BUTTON") == "SEVERAL" && val("JUMP") == "SQUARE" && val("USE / INTERACT") == "SQUARE" && val("RELOAD / PICK UP WEAPON") == "SQUARE"); pad_row_step(PR_SHARE, -1); CHECK(val("ACTIONS PER BUTTON") == "ONE" && val("JUMP") == "SQUARE" && val("USE / INTERACT") == "SQUARE"); /* what is shared stays */
      set(row("NEXT WEAPON"), PB_SQUARE); CHECK(val("NEXT WEAPON") == "SQUARE" && val("JUMP") == "TRIANGLE" && val("USE / INTERACT") == "TRIANGLE" && val("RELOAD / PICK UP WEAPON") == "TRIANGLE"); /* they move together */ set(row("JUMP"), PB_CIRCLE); CHECK(val("JUMP") == "CIRCLE" && val("USE / INTERACT") == "TRIANGLE");
      pad_row_step(PR_SHARE, 1); for (int i = PR_BINDS; i < pad_rows() - 1; i++) set(i, PB_SQUARE); for (int i = PR_BINDS; i < pad_rows() - 1; i++) CHECK(pad_row_value(i) == "SQUARE"); CHECK(pad_button(30) == PB_L1 && pad_button(76) == PB_START); pad_row_step(PR_SHARE, 1); pad_row_press(row("COPY THE GAME'S CONTROLS")); CHECK(val("JUMP") == jump && val("USE / INTERACT") == use && val("RELOAD / PICK UP WEAPON") == reload); }
    // sliders: limits and places
    for (int r = PR_LOOK; r <= PR_VEHICLE; r++) { for (int i = 0; i < 100; i++) pad_row_step(r, 1); CHECK(pad_slider(r) == 1); for (int i = 0; i < 100; i++) pad_row_step(r, -1); CHECK(pad_slider(r) == 0); pad_slider(r, .5f); CHECK(std::abs(pad_slider(r) - .5f) < .02f); pad_slider(r, 9); CHECK(pad_slider(r) == 1); }
    // any order of choices: no button does two things in one place that the game does not have on one, nothing gets lost, what has no row stays
    std::mt19937 rnd(7); const PadLayout f0 = pad_first_layout(); int none = 0; for (int n = 0; n < 20000; n++) { if (n % 500 == 0) { game = f0; for (auto [f, b] : S[rnd() % 6].b) game.button[f] = (signed char)b; pad_row_press(row("COPY THE GAME'S CONTROLS")); } const int r = PR_BINDS + rnd() % (pad_rows() - 1 - PR_BINDS); int b = rnd() % 16; if (b == PB_START) continue; pad_row_press(r); PadState z; pad_capture(z); PadState q = down(b); pad_capture(q); PadState y; pad_capture(y); 
        CHECK(pad_row_value(r) == pad_button_name(b)); if (pad_button(0) == pad_button(9) || pad_button(0) == pad_button(2) || pad_button(0) == pad_button(12) || pad_button(5) == pad_button(12) || pad_button(5) == pad_button(20) || pad_button(4) == pad_button(17) || pad_button(56) == pad_button(57) || pad_button(66) == pad_button(62)) if (pad_button(0) >= 0) CHECK(false); CHECK(pad_button(0) == pad_button(1) && pad_button(12) == pad_button(13) && pad_button(7) == pad_button(10)); CHECK(pad_button(76) == PB_START && pad_button(30) == PB_L1 && pad_button(71) == PB_UP); for (int i = 0; i < PAD_FN; i++) if (f0.button[i] >= 0 && pad_button(i) < 0) none++; }
    CHECK(none == 0);
    // a file somebody spoiled
    { std::ofstream o("build/tests/pad/user/controller.txt", std::ios::trunc); o << "custom 1\npreset 99\nlook_sensitivity 5\nlayout 0\nlook_sensitivity 9999\nPrimaryFire R9\nOptionScreen none\nJump none\nrubbish 3\nlayout 77\nJump L1\n"; } pad_map_load(); CHECK(pad_custom() && val("LOOK SENSITIVITY") == "400%" && val("FIRE") == "R1" && val("JUMP") == "-" && pad_button(76) == PB_START && val("PRESET") == "MODERN");
    { std::ofstream o("build/tests/pad/user/controller.txt", std::ios::trunc); o << "custom 1\n"; } pad_map_load(); CHECK(!pad_custom()); loaded = false; pad_row_press(PR_CUSTOM); CHECK(pad_custom() && val("FIRE") == "R1");
    { pad_row_press(row("JUMP")); hidden({}); Sleep(6100); CHECK(hidden(down(PB_L3))); CHECK(!pad_waiting() && val("JUMP") == "CROSS"); } // six seconds
    // Killzone 3's own: what goes along, the jetpack, MODERN on guns and in the exoskeleton
    loaded = true; game = pad_first_layout(); pad_row_press(row("COPY THE GAME'S CONTROLS")); set(row("MELEE"), PB_R3); CHECK(val("DETONATE") == "R3" && val("JETPACK HOVER") == "R3" && val("AIM / ZOOM") == "L1" && pad_button(30) == PB_L1); set(row("JUMP"), PB_L3); CHECK(val("JETPACK BOOST") == "L3" && pad_button(15) == PB_L3 && pad_button(4) == PB_CROSS);
    for (int i = 0; i < 6 && val("PRESET") != "MODERN"; i++) pad_row_step(PR_PRESET, 1); pad_row_press(PR_LOAD); CHECK(val("TURRET FIRE") == "R2" && val("TURRET SECONDARY FIRE") == "L2" && val("TURRET ZOOM") == "R3" && val("EXO FIRE") == "L2" && val("EXO SECONDARY FIRE") == "R2" && val("VEHICLE FIRE") == "L2" && val("VEHICLE SECONDARY FIRE") == "R2" && val("JETPACK HOVER") == "L1");
    for (int a = PR_BINDS; a < pad_rows() - 1; a++) CHECK(pad_row_value(a) != "-");
    printf("custom controls: %d checks, %d wrong\n", all, bad); return bad != 0;
}
