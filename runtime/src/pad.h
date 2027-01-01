// Host controllers, in PS3 terms. Buttons use the cellPad bit layout; sensors are in PS3 units (512 = zero, 113 per g, 123 per 90 deg/s).
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>

struct PadState {
    uint8_t d1 = 0, d2 = 0;                          // cellPad digital 1 (select..left) and digital 2 (L2..square)
    uint8_t lx = 128, ly = 128, rx = 128, ry = 128;  // 0 = left/up
    uint8_t l2 = 0, r2 = 0;
    bool gyro = false; float w[3] = {}, a[3] = {};    // all three axes of a PS4 or PS5 controller's gyroscope and accelerometer, as gyro.h wants them
    uint16_t sx = 512, sy = 399, sz = 512, sg = 512; // accelerometer x/y/z and yaw gyro
    bool extra_button = false; // Host-only binding feedback, never part of cellPad data.
    bool motion = false;                             // sensors come from real hardware
};

// Owned by a single live controller, never by its position in the port list.
// Apply to a copy of the raw state, under the controller's existing lock.
struct PadTriggerGate {
    int percent = 0;
    bool left = false, right = false;
    static constexpr bool down(int raw, int threshold, bool held) {
        const int gap = std::clamp((threshold + 2) / 4, 2, 5);
        return held ? raw * 100 > (threshold - gap) * 255 : raw * 100 >= threshold * 255;
    }
    constexpr void apply(PadState& p, int threshold) {
        if (!threshold) return; // raw reads for launcher, diagnostics and other games
        if (percent != threshold) { percent = threshold; left = right = false; }
        left = down(p.l2, percent, left);
        right = down(p.r2, percent, right);
        if (!left) p.l2 = 0;
        if (!right) p.r2 = 0;
        p.d2 = uint8_t((p.d2 & ~3) | (left ? 1 : 0) | (right ? 2 : 0));
    }
};

// DualShock 4. Calibration comes from the controller's own factory data.
struct Ds4Calib { float acc_bias[3] = {}, acc_per_g[3] = { 8192, 8192, 8192 }, gyro_bias = 0, gyro_per_dps = 16.4f; float zero[3] = {}, per_dps[3] = { 16.4f, 16.4f, 16.4f }; }; // gyro_bias and gyro_per_dps are those of the yaw; zero, per_dps: all three, pitch, yaw, roll
bool ds4_parse_calib(const uint8_t* report, size_t n, bool bluetooth, Ds4Calib& out); // false: implausible, out is unchanged
bool ds4_decode(const uint8_t* report, size_t n, const Ds4Calib& c, PadState& out);   // false: not an input report
// DualSense (PS5), read as itself: its own reports, sensors and motors. Its factory calibration has the layout ds4_parse_calib reads for USB.
bool ds5_decode(const uint8_t* report, size_t n, const Ds4Calib& c, PadState& out);   // false: not a full input report (Bluetooth sends short ones until asked for calibration)

// CO-OP in split screen with keyboard, mouse and one controller (Killzone 3): the game is told of two controllers whenever one is there. In menus it is the first; while the two play it is the second player's alone,
// and the first player has keyboard and mouse (docs/INPUT_KZ3.md). With two controllers each player has one, as on the console, and keyboard and mouse are the first player's too.
bool pad_seated();                                   // so it is now: one controller, and the game on is a split screen game
bool kz3_split();                                    // kz3_input.cpp: the game on is a split screen game
int kz3_paused_by();                                 // who asked for the pause menu last: 0 or 1

void ds4_start();                                    // begins looking for PS4 and PS5 controllers; they may come and go
int ds4_count();
bool ds4_get(int index, PadState& out, int threshold = 0); // index counts connected controllers
void ds4_rumble(int index, uint8_t small_on, uint8_t large);
const char* ds4_kind(int index);                     // "PS4" or "PS5", nullptr when there is no such controller

// Tilt for pads without sensors: turn is -1 (90 degrees anticlockwise) to 1 (90 degrees clockwise).
void pad_tilt(PadState& s, float turn);
