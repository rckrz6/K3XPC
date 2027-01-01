// The rules for a button with several actions (runtime/src/pad_share.h), without the game: K2XPC's test with Killzone 3's actions. tests/pad/run.sh
#include "../../runtime/src/pad_map.h"
#include "../../runtime/src/pad_share.h"
#include <cstdio>
#include <random>
#include <vector>
enum { TRI, CIR, CRO, SQU, L2, R2, L1, R1, STA, SEL, L3, R3, UP, RIGHT, DOWN, LEFT };
static int all, bad;
#define CHECK(x) do { all++; if (!(x)) { bad++; if (bad < 40) printf("line %d: %s\n", __LINE__, #x); } } while (0)
typedef PadShare::Set Set; constexpr auto of = PadShare::of; constexpr int N = PadShare::FNS;
static constexpr Set FOOT = of({ 0, 1, 2, 3, 4, 5, 6, 7, 9, 10, 11, 12, 13, 14, 15, 17, 18, 19, 20, 21, 23, 24, 78, 79, 80 }), VALVE = of({ 6, 30, 31 }), GUN = of({ 2, 6, 10, 11, 12, 24, 62, 63, 66 }), GUN2 = of({ 2, 6, 10, 11, 12, 24, 63, 64, 65 }), CAR = of({ 24, 33, 34, 35, 36, 42, 43, 44, 47, 48 }), EXO = of({ 24, 42, 56, 57, 58, 60, 61 });
static const PadLayout game = pad_first_layout();
bool pad_game_layout(PadLayout&) { return false; } int pad_prompt_mode() { return 0; } bool pad_xbox_prompts() { return false; } bool pad_deck_prompts() { return false; } const char* tr(const char* e) { return e; } const char* tr(const char* e, int) { return e; }
#include <filesystem>
std::filesystem::path fs_user_root() { return "build/tests/pad/user"; } void kz_log(const char*, ...) {}
static bool eq(Set a, Set b) { return a.lo == b.lo && a.hi == b.hi; }
struct Pad { // the engine's side: a word for each button, and how often each action was pressed
    PadShare s; signed char b[N]; uint32_t raw[16]{}; Set asked = FOOT; int use = -1; bool weapon = false, picked = false, toggle = true, reloads = false, crouched = false; uint64_t now = 1000; int hits[N]{}; bool is[N]{}; uint32_t v[N]{}; int step_ms = 33; float held = 0;
    Pad() { memcpy(b, game.button, N); }
    void put(int to, std::initializer_list<int> f) { for (int x : f) b[x] = (signed char)to; }
    void modern() { put(R2, { 0, 1, 66, 64, 57, 36, 34 }); put(L2, { 2, 19, 62, 65, 67, 56, 35, 33 }); put(R1, { 9 }); put(SQU, { 6, 18 }); put(CIR, { 12, 13, 14 }); put(R3, { 20, 21, 68 }); }
    void tick(unsigned down) {
        now += step_ms; for (int i = 0; i < 16; i++) { const bool d = down >> i & 1; raw[i] = d ? (raw[i] & 1 ? 1 : 3) : raw[i] & 1 ? 2 : 0; } const bool foot = eq(asked, FOOT);
        s.tick({ raw, b, game.button, asked, asked.has(42) ? 42 : foot ? -1 : 6, foot, use < 0 ? Set{} : of({ use }), weapon, picked && held < .35f, reloads, toggle, true, now });
        for (int f = 0; f < N; f++) { const uint32_t x = s.own[f] ? s.val[f] : b[f] < 0 ? 0 : raw[(int)b[f]]; v[f] = x; is[f] = x & 1; hits[f] += x == 3 && asked.has(f); }
        if (foot) { if (toggle) crouched ^= v[12] == 3; else crouched = is[12]; } else if (!asked.has(12)) crouched = false; // the engine's own switch
        if (foot && weapon && is[7]) { held += step_ms * .001f; if (held >= .3f && !picked) { picked = true; hits[7] += 100; } } else { held = 0; picked = false; } // the engine: held for 0.3 s
    }
    void hold(int button, int ms) { for (int t = 0; t < ms; t += step_ms) tick(1u << button); } void rest(int ms = 100) { for (int t = 0; t < ms; t += step_ms) tick(0); } void tap(int button, int ms = 80) { hold(button, ms); rest(); } void fresh() { memset(hits, 0, sizeof hits); }
};
int main() {
    for (int ms : { 8, 16, 33 }) {
        { Pad p; p.step_ms = ms; p.put(CIR, { 12, 13, 14 }); // use and crouch on circle, crouching toggled
          p.tap(CIR); CHECK(p.crouched); p.tap(CIR); CHECK(!p.crouched); p.use = 6; p.fresh(); p.tap(CIR); CHECK(!p.crouched && p.hits[6] == 1); p.hold(CIR, 60); p.use = -1; p.hold(CIR, 600); CHECK(!p.crouched && p.hits[6] == 2); p.rest(); CHECK(!p.crouched); p.tap(CIR); CHECK(p.crouched); // the prompt goes while it is held
          p.use = 6; p.tap(CIR); CHECK(p.crouched && p.hits[6] == 4); p.use = 18; p.fresh(); p.tap(CIR); CHECK(p.crouched && p.hits[18] == 1); } // a thing that names DoItNow
        { Pad p; p.step_ms = ms; p.toggle = false; p.put(CIR, { 12, 13, 14 }); p.hold(CIR, 100); CHECK(p.crouched && p.is[14]); p.rest(); CHECK(!p.crouched); p.use = 6; p.hold(CIR, 100); CHECK(!p.crouched && !p.is[14] && p.hits[6] == 2); p.rest(); } // held crouching
        for (Set where : { GUN, GUN2 }) for (bool toggle : { true, false }) { Pad p; p.step_ms = ms; p.toggle = toggle; p.put(CIR, { 12, 13, 14 }); p.asked = where; p.rest(); p.hold(CIR, 40); CHECK(p.hits[6] == 1 && !p.is[12]); p.asked = FOOT; p.hold(CIR, 500); CHECK(p.hits[6] == 1 && !p.crouched); p.rest(); CHECK(!p.crouched); p.hold(CIR, 90); CHECK(p.crouched); p.rest(); CHECK(p.crouched == toggle); } // no gun ducks: one press gets off
        { Pad p; p.step_ms = ms; p.put(CIR, { 12, 13, 14 }); p.use = 6; p.hold(CIR, 60); p.asked = GUN; p.use = -1; p.hold(CIR, 900); CHECK(p.hits[6] == 1 && !p.is[12]); p.rest(); } // the press that got one on does not get one off
        { Pad p; p.step_ms = ms; p.modern(); p.put(L1, { 6, 18 }); p.use = 6; p.tap(L1); CHECK(p.hits[6] == 1); p.asked = VALVE; p.use = -1; p.rest(); p.fresh(); // USE on a grip, as MODERN had it at first
          for (int i = 0; i < 5; i++) { p.hold(L1, 200); CHECK(p.is[30] && !p.is[31]); p.tick(1u << L1 | 1u << R1); CHECK(p.is[30] && p.is[31]); p.rest(); } CHECK(!p.hits[6]); p.hold(CIR, 50); CHECK(p.hits[6] == 1); p.asked = FOOT; p.hold(CIR, 200); p.rest(); CHECK(!p.crouched && p.hits[6] == 1);
          p.use = 6; p.hold(L1, 60); p.asked = VALVE; p.hold(L1, 300); CHECK(p.is[30]); } // L1 held on from the press that took hold
        { Pad p; p.step_ms = ms; p.asked = VALVE; p.rest(); p.hold(CIR, 40); CHECK(p.hits[6] == 1); p.rest(); p.hold(L1, 40); CHECK(p.hits[6] == 1 && p.is[30]); } // the game's own buttons at a valve
        { Pad p; p.step_ms = ms; p.put(SQU, { 12, 13, 14 }); p.weapon = true; p.tap(SQU, 120); CHECK(p.crouched && p.hits[7] < 100); p.fresh(); p.hold(SQU, 500); p.rest(); CHECK(p.crouched && p.hits[7] >= 100); p.weapon = false; p.tick(1u << SQU); CHECK(!p.crouched); p.rest(); } // reload, pick up and crouch
        { Pad p; p.step_ms = ms; p.put(SQU, { 5, 15, 6, 18 }); p.weapon = true; p.use = 6; p.tap(SQU, 120); CHECK(p.hits[6] == 1 && !p.hits[5]); p.fresh(); p.hold(SQU, 500); p.rest(); CHECK(!p.hits[6] && !p.hits[5] && p.hits[7] >= 100); p.use = -1; p.fresh(); p.tap(SQU, 120); CHECK(p.hits[5] == 1 && !p.hits[6]); p.weapon = false; p.fresh(); p.tap(SQU); CHECK(p.hits[5] == 1); }
        { Pad p; p.step_ms = ms; p.put(L1, { 6, 18, 12, 13, 14 }); p.asked = GUN; p.rest(); p.hold(L1, 900); CHECK(!p.hits[6]); p.rest(); p.hold(CIR, 50); CHECK(p.hits[6] == 1); } // shared with the gun's second trigger: circle
        { Pad p; p.step_ms = ms; p.asked = CAR; p.put(R3, { 42 }); p.rest(); p.tap(R3); CHECK(p.hits[43] == 1 && !p.hits[42]); p.hold(R3, 600); CHECK(p.hits[42] == 1 && p.hits[43] == 2); p.rest(); p.put(L1, { 42 }); p.rest(); p.hold(L1, 900); CHECK(p.hits[42] == 1); p.rest(); p.hold(CIR, 40); CHECK(p.hits[42] == 2); }
        { Pad p; p.step_ms = ms; p.asked = EXO; p.put(CRO, { 42 }); p.rest(); p.tap(CRO); CHECK(p.hits[60] == 1 && !p.hits[42]); p.hold(CRO, 600); CHECK(p.hits[42] == 1); }
        for (bool toggle : { false, true }) for (Set where : { VALVE, CAR, GUN, GUN2 }) { Pad p; p.step_ms = ms; p.toggle = toggle; p.put(CIR, { 12, 13, 14 }); p.asked = where; const int f = eq(where, CAR) ? 42 : 6; p.rest(); p.hold(CIR, 60); CHECK(p.hits[f] == 1 && !p.is[12]); p.asked = FOOT; for (int i = 0; i < 20; i++) { p.tick(1u << CIR); CHECK(!p.is[12]); } p.rest(); CHECK(!p.crouched); p.hold(CIR, 60); CHECK(p.crouched); } // getting out of what has no crouching
        { Pad p; p.step_ms = ms; p.modern(); auto reloads = [&](int t) { int n = 0; for (int i = 0; i < t; i += ms) { p.tick(1u << SQU); n += p.v[10] != 0; } p.tick(0); n += p.v[10] == 2; p.rest(); return n; }; // MODERN: use, reload and pick up on square
          CHECK(reloads(100)); p.use = 6; p.fresh(); CHECK(!reloads(100) && p.hits[6] == 1); p.weapon = true; p.fresh(); CHECK(!reloads(100) && p.hits[6] == 1 && p.hits[7] < 100); p.fresh(); p.hold(SQU, 500); p.rest(); CHECK(!p.hits[6] && p.hits[7] >= 100); p.use = -1; p.fresh(); CHECK(reloads(100) && !p.hits[6]); p.fresh(); p.hold(SQU, 500); p.rest(); CHECK(!p.hits[6] && p.hits[7] >= 100); }
        for (Set where : { VALVE, GUN, GUN2 }) { Pad p; p.step_ms = ms; p.modern(); p.asked = where; p.rest(); p.hold(SQU, 40); CHECK(p.hits[6] == 1); p.asked = FOOT; int again = 0; for (int i = 0; i < 20; i++) { p.tick(1u << SQU); again += p.is[10] || p.is[7]; } CHECK(!again && !p.crouched); } // a short press on square lets go or gets off, and does not reload afterwards
        { Pad p; p.step_ms = ms; p.modern(); p.asked = GUN; p.reloads = true; p.rest(); p.fresh(); p.tap(SQU, 120); CHECK(p.hits[10] == 1 && !p.hits[6]); p.hold(SQU, 600); CHECK(p.hits[6] == 1); } // a gun with a magazine: press reloads, hold gets off
        for (bool reloads : { false, true }) { Pad p; p.step_ms = ms; p.asked = GUN; p.reloads = reloads; p.rest(); p.tap(CIR); CHECK(p.hits[6] == 1); p.tap(TRI); CHECK(p.hits[63] == 1); p.tap(SQU); CHECK(p.hits[10] == 1); } // the game's own buttons at a gun
        for (int act : { 73, 78, 6 }) { Pad p; p.step_ms = ms; p.put(LEFT, { 73, 78 }); const int k = act == 6 ? CIR : LEFT; if (act == 6) p.put(CIR, { 12, 13, 14 }); p.use = act; p.rest(); p.hold(k, 60); CHECK(p.is[act]); // issue 50: an engineer holds the button until it is repaired
          p.use = -1; for (int i = 0; i < 600; i += ms) { p.tick(1u << k); CHECK(p.is[act] && p.v[act] == 1); } // as the game has it: still on foot, but the box is out of the list as soon as the work begins
          p.asked = of({ 73, 78, 6 }); p.use = -1; for (int i = 0; i < 2000; i += ms) { p.tick(1u << k); CHECK(p.is[act] && p.v[act] == 1); } p.rest(); CHECK(!p.is[act]); }
    }
    // the game's own layout, and any other without a button that is shared: never a different answer, whatever is pressed
    std::mt19937 rnd(7); for (int run = 0; run < 600; run++) { Pad p; p.toggle = run & 2; if (run & 1) { std::swap(p.b[2], p.b[17]); std::swap(p.b[12], p.b[9]); p.b[13] = p.b[14] = p.b[12]; } const Set where[] = { FOOT, VALVE, GUN, GUN2, CAR, EXO }; unsigned down = 0;
        for (int i = 0; i < 400; i++) { if (rnd() % 40 == 0) { p.asked = where[rnd() % 6]; p.use = rnd() & 1 ? 6 : rnd() % 3 ? -1 : 18; p.weapon = rnd() & 1; p.reloads = rnd() & 1; } if (rnd() % 3 == 0) down ^= 1u << rnd() % 16; const Set before = p.asked; p.tick(down);
            for (int f = 0; f < N; f++) if (before.has(f)) CHECK(p.v[f] == (p.b[f] < 0 ? 0 : p.raw[(int)p.b[f]])); } }
    printf("shared buttons: %d checks, %d wrong\n", all, bad); return bad != 0;
}
