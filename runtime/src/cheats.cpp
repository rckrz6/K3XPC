// The page CHEATS, for Killzone 3 1.14. Each cheat answers a question that the engine asks anyway; nothing of the game's code or files is changed.
//  - INFINITE AMMO, INFINITE GRENADES: before a thing in a soldier's hands counts down, the engine asks whether its owner has ammunition without end (6C0F98; a switch from its makers' tests, which nothing in the
//    finished game turns on). So guns get the answer of one switch and what is thrown or placed that of the other, and only the players' own things. On reloading an endless gun gets a reserve of two magazines;
//    it keeps what it had instead, so that nothing is won or lost by the cheat. With NO RELOADING the magazine is filled up every tick, and so are guns that cannot be reloaded at all.
//  - GOD MODE: every hit on anything alive or built goes through 344EA8. With NO HIT EFFECTS one on a player, or on what they ride or steer, ends there. WITH HIT EFFECTS it takes its whole way, blood, jolt and sound
//    included, with so much health that nothing can break, and then the health is what it was. What the engine marks as deadly in any case (falling out of the level, a story's death) passes.
//  - NO REVIVES (campaign only): whether a soldier is left wounded on the ground, to be revived, is in his data (+3B0, CanBeMortallyWounded; 62AD2C reads it). For the player it says no, so he dies at once and goes on from the
//    checkpoint. NO AMMO BOXES (campaign only): what is within reach is asked how it may be used (the +40 of its table, 361A54); an ammo box gives the answer of a thing that cannot be used, so there is no prompt and no ammunition.
//  - CROSSHAIR ON ELITE: a weapon's crosshair may say that it hides on the highest difficulty; the two functions that look at it (833958, 834220) are told a lower one. The game's own DISPLAY CROSSHAIR still counts.
//  - UNLOCK ALL LEVELS: the menus ask the profile "is everything unlocked" (+11F18, which is not part of the save). UNLOCK ELITE DIFFICULTY is the same question asked by the list of difficulties (8C9180) alone.
//    What is played with either of them on is a campaign of its own: its saves go to <name>-CHEATS, which begins as a copy of the player's. When both are off again the player's own campaign is back exactly
//    as it was; the other one is kept for the next time. Settings and what belongs to BOTZONE are not part of it: they stay as they are now.
#include "cheats.h"
#include "port_settings.h"
#include "runtime.h"
#include "save_store.h"
#include "services.h"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstring>
#include <fstream>
#include <mutex>
#include <vector>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#define HOOK(a) PPU_FUNC(orig_##a); PPU_FUNC(sub_##a)

constexpr u32 G = 0x15FCF80, GAME = 0x141C030;                         // +77C the player profile; the running game
static bool ok(u32 a) { return a >= 0x10000 && a < 0xE0000000 && !(a & 3); }
static float ldf(u32 a) { return std::bit_cast<float>(ld32(P(a))); }
static u32 profile() { const u32 p = ld32(P(G + 0x77C)); return ok(p) ? p : 0; }
bool cheats_playing() { return ld32(P(GAME)) != 0; }
static bool logs() { static const bool on = getenv("KZ_CHEAT_LOG") != nullptr; return on; } // tests
static u32 ask(PPUContext& ctx, u8* base, u32 object, u32 slot) {      // a function of the object's table that takes nothing else
    if (!ok(object)) return 0; const u32 t = ld32(P(object)); if (!ok(t)) return 0; const u32 d = ld32(P(t + slot)); if (!ok(d)) return 0; const u32 f = ld32(P(d));
    if (f - kz_text_begin >= kz_text_end - kz_text_begin || (f & 3) || !kz_func_table[(f - kz_text_begin) / 4]) return 0;
    PPUContext c = ctx; c.r[1] -= 0x200; c.r[2] = ld32(P(d + 4)); c.r[3] = object; kz_func_table[(f - kz_text_begin) / 4](c, base); return (u32)c.r[3];
}
// ---- who is a player: a thing's table +130 names the player who is it or steers it, and a player with a joystick (+BC) sits at this PC; bots have none. The game has its players at +38 (+34 how many); a player's +68 is
// their soldier, +6C what they are at present, a mounted gun for example, and +F0 of anything what it stands on: the HAMR under its gun
static u32 player_of(PPUContext& ctx, u8* base, u32 thing) { const u32 p = ask(ctx, base, thing, 0x130); return ok(p) && ld32(P(p + 0xBC)) ? p : 0; }
template <class F> static void each_player(F f) { const u32 g = ld32(P(GAME)), n = ok(g) ? ld32(P(g + 0x34)) : 0, list = ok(g) ? ld32(P(g + 0x38)) : 0; if (n <= 64 && ok(list)) for (u32 i = 0; i < n; i++) if (const u32 p = ld32(P(list + i * 4)); ok(p) && ld32(P(p + 0xBC))) f(p); }
static bool mine(PPUContext& ctx, u8* base, u32 thing) {
    if (player_of(ctx, base, thing)) return true; bool yes = false;
    each_player([&](u32 p) { for (u32 o : { 0x68u, 0x6Cu }) { u32 on = ld32(P(p + o)); for (int i = 0; i < 5 && ok(on); i++, on = ld32(P(on + 0xF0))) yes |= on == thing; } }); return yes;
}

// ---- ammunition. An item: +F0 whose it is; a gun's two magazines +23C and +248, 8 bytes into them. A magazine: +10 resource {+10 {+C cannot be reloaded, +10 rounds}}, +24 {+C in reserve, +10 in the gun}
static bool is_thrown(u32 item) { const u32 t = ld32(P(item)); return t == 0xF5C418 || t == 0xF5EDC8 || t == 0xF5BDA0 || t == 0xF5C9E0; } // InventoryThrowable, Grenade, Placeable, C4
static bool endless(PPUContext& ctx, u8* base, u32 item) {
    const int ammo = gfx_get(GFX_AMMO), thrown = gfx_get(GFX_GRENADES); if (!ammo && !thrown) return false;
    return ok(item) && (is_thrown(item) ? thrown : ammo) && player_of(ctx, base, ld32(P(item + 0xF0)));
}
HOOK(006C0F98) { const u32 item = (u32)ctx.r[3]; orig_006C0F98(ctx, base); if (!(u32)ctx.r[3] && endless(ctx, base, item)) ctx.r[3] = 1; }
HOOK(007434FC) { // a magazine is changed: (magazine, how many)
    const u32 m = (u32)ctx.r[3], n = ld32(P(m + 0x24)), was = ok(n) ? ld32(P(n + 0xC)) : 0; const bool keep = ok(n) && !P(m + 0xA6)[0] && gfx_get(GFX_AMMO) && endless(ctx, base, ld32(P(m + 0x1C)));
    orig_007434FC(ctx, base); if (keep) st32(P(n + 0xC), was);
}
static void fill(u32 m, bool all) { // m: 8 bytes into the magazine
    if (!ok(m)) return; m -= 8; const u32 r = ld32(P(m + 0x10)), n = ld32(P(m + 0x24)); if (!ok(r) || !ok(n)) return; const u32 d = ld32(P(r + 0x10)); if (!ok(d) || !(all || P(d + 0xC)[0])) return;
    if (const s32 most = (s32)ld32(P(d + 0x10)); (s32)ld32(P(n + 0x10)) < most) st32(P(n + 0x10), (u32)most);
}

// ---- god mode. A hit: +8 flags {2 4 deadly in any case}, +C how much, +28 from whom. What can be hit: +104 {+24 health, +44 how many parts, +48 the parts, 70 bytes each with the health that is left first, +C0}
static bool lost;                                                      // falling and falling: who has left the level has to die to get back to the checkpoint
HOOK(00344EA8) {
    const u32 who = (u32)ctx.r[3], hit = (u32)ctx.r[4]; const int god = gfx_get(GFX_GOD); const u32 flags = ld16(P(hit + 8)); const bool ours = (god || logs()) && mine(ctx, base, who);
    if (ours && logs()) { const u32 b = ld32(P(who + 0x104)); kz_log("cheats: %08X (table %08X) is hit, flags %X, %.1f, by %08X, health %.1f", who, ld32(P(who)), flags, ldf(hit + 0xC), ld32(P(hit + 0x28)), ok(b) ? ldf(b + 0x24) : -1.f); }
    if (!ours && logs()) { static u32 said[16]; static int k; bool old = false; for (u32 w : said) old |= w == who; if (!old) { said[k++ & 15] = who; std::string on; char w[24]; each_player([&](u32 p) { on += ":"; for (u32 v = ld32(P(p + 0x6C)), i = 0; ok(v) && i < 5; i++, v = ld32(P(v + 0xF0))) { snprintf(w, 24, " %08X(%X)", v, ld32(P(v))); on += w; } });
        kz_log("cheats: somebody else, %08X (table %08X), is hit, flags %X, %.1f; the player%s", who, ld32(P(who)), flags, ldf(hit + 0xC), on.c_str()); } }
    if (static const char* frail = getenv("KZ_TEST_FRAIL"); frail) if (mine(ctx, base, who)) st32(P(hit + 0xC), std::bit_cast<u32>(ldf(hit + 0xC) * (float)atof(frail))); // tests only: every hit on the player counts this many times
    if (!ours || !god || lost || flags & 6) { orig_00344EA8(ctx, base); return; }
    if (god == 2) return;
    const u32 b = ld32(P(who + 0x104)), n = ok(b) ? ld32(P(b + 0x44)) : 0, parts = ok(b) ? ld32(P(b + 0x48)) : 0; constexpr u32 MOST = 64; if (!n || n > MOST || !ok(parts)) return;
    u32 left[MOST]; const u32 health = ld32(P(b + 0x24)), more = ld32(P(b + 0xC0)); for (u32 i = 0; i < n; i++) { left[i] = ld32(P(parts + i * 0x70)); if (std::bit_cast<float>(left[i]) > 0) st32(P(parts + i * 0x70), std::bit_cast<u32>(1e6f)); }
    orig_00344EA8(ctx, base);
    if (ld32(P(who + 0x104)) == b && ld32(P(b + 0x48)) == parts && ld32(P(b + 0x44)) == n) { for (u32 i = 0; i < n; i++) st32(P(parts + i * 0x70), left[i]); st32(P(b + 0x24), health); st32(P(b + 0xC0), more); }
}
// NO HIT EFFECTS: an explosion close by does not shake the picture either. The engine keeps a list of shakes, each with a bit for every player it is for: (list, players, place, what). Those of effects (6B0EE4) are for nobody then;
// the player's own weapon and the story's scenes put theirs in elsewhere, and they stay
HOOK(000E298C) { const u32 from = (u32)ctx.lr; if ((from == 0x6B12F8 || from == 0x6B1310) && gfx_get(GFX_GOD) == 2) ctx.r[4] = 0; orig_000E298C(ctx, base); }
static void no_revive(u32 who);
void cheats_soldier(PPUContext& ctx, u8* base, u32 who) {
    const u32 p = player_of(ctx, base, who); if (!p) return;
#if KZ_GAME == 3 && defined(_WIN32)
    extern void manual_probe_ammo_tick(PPUContext&,u8*,u32);
    manual_probe_ammo_tick(ctx,base,who);
#endif
    static u32 whose; static float z0, z; static u64 since; if (const int god = gfx_get(GFX_GOD); god) { const u64 t = GetTickCount64(); const float h = ldf(who + 0xD8); // the height, metres
        if (who != whose || !(h < z)) { whose = who; z0 = h; since = t; if (lost) kz_log("cheats: no longer falling"); lost = false; } else if (!lost && t - since > 3000 && z0 - h > 40) { lost = true; kz_log("cheats: %.0f m down, god mode is off until the next life", z0 - h); } z = h; } else lost = false;
    no_revive(who); if (!gfx_get(GFX_AMMO) && !logs()) return; PPUContext c = ctx; c.r[1] -= 0x200; c.r[3] = who; kz_func_table[(0x61F8F8 - kz_text_begin) / 4](c, base); const u32 item = (u32)c.r[3]; if (!ok(item)) return; // what is in the hands
    const u32 table = ld32(P(item)); const bool gun = table == 0xF5B198 || table == 0xF5D5B0 || table == 0xF5E2D0 || table == 0xF5DB68; // InventoryWeapon, AmmoEjector, RocketLauncher, Jetpack
    if (const int how = gfx_get(GFX_AMMO); gun && how) { fill(ld32(P(item + 0x23C)), how == 2); fill(ld32(P(item + 0x248)), how == 2); }
    if (logs()) { static u64 at_; if (const u64 t = GetTickCount64(); t - at_ > 500) { at_ = t; std::string s; char w[96]; const u32 b = ld32(P(who + 0x104)); snprintf(w, 96, "health %.1f, item %08X table %08X:", ok(b) ? ldf(b + 0x24) : -1.f, item, table); s = w;
        if (gun) for (u32 o : { 0x23Cu, 0x248u }) if (const u32 m = ld32(P(item + o)); ok(m)) if (const u32 k = ld32(P(m - 8 + 0x24)); ok(k)) { snprintf(w, 96, " %d/%d", (int)ld32(P(k + 0x10)), (int)ld32(P(k + 0xC))); s += w; }
        if (is_thrown(item)) { snprintf(w, 96, " %d", (int)ld32(P(item + 0x1C0))); s += w; } kz_log("cheats: %s", s.c_str()); } }
}

// ---- the campaign without help
static bool in_campaign() { const u32 a = ld32(P(G + 0x778)); return ok(a) && !ld32(P(a + 0x104)); } // the kind of game, 0 the campaign, alone or with two
static void no_revive(u32 who) { // once per tick for each player on foot. The data is the level's: what was changed is remembered, and put back when the switch goes off or the level is another kind of game
    static std::vector<u32> changed; const u32 data = ld32(P(who + 0xE4)); if (!ok(data)) return; u8& may = P(data + 0x3B0)[0]; const auto i = std::find(changed.begin(), changed.end(), data);
    if (gfx_get(GFX_NO_REVIVE) && in_campaign()) { if (may == 1 && !ld32(P(who + 0x574))) { may = 0; if (i == changed.end()) changed.push_back(data); kz_log("cheats: nobody revives the player"); } } // +574: he lies wounded already
    else if (i != changed.end()) { if (!may) may = 1; changed.erase(i); kz_log("cheats: the player can be revived again"); }
}

static PPUFunc* may_use;                                               // 361A54, the +40 of a place where something can be used: (place, who, text) -> 0 yes; otherwise the text says why not, and without one there is nothing to see
static void use_place(PPUContext& ctx, u8* base) { // a place's data +30 names what is done there; those of an ammo box, one for each side of it, all have the same name
    if (gfx_get(GFX_NO_BOXES) && in_campaign()) { const u32 d = ld32(P((u32)ctx.r[3] + 0x18)), name = ok(d) ? ld32(P(d + 0x30)) : 0;
        if (ok(name) && !memcmp(P(name + 16), "Action_ReplenishAmmo", 21) && player_of(ctx, base, (u32)ctx.r[4])) { if (static bool said; !said) { said = true; kz_log("cheats: an ammo box gives nothing"); } ctx.r[3] = 1; return; } }
    may_use(ctx, base);
}
void cheats_init() { PPUFunc*& f = kz_func_table[(0x361A54 - kz_text_begin) / 4]; may_use = f; f = use_place; } // only ever called through the object's table, so the game that players have built stays as it is

// ---- crosshair and unlocks
HOOK(007BDDF8) { const u32 from = (u32)ctx.lr; orig_007BDDF8(ctx, base); if ((from == 0x833A64 || from == 0x834380) && (s32)ctx.r[3] == 3 && gfx_get(GFX_CROSSHAIR)) ctx.r[3] = 2; } // the difficulty, 3 Elite
constexpr u32 OPEN = 0x11F18;                                          // of the profile: everything can be played. The game asks it, and never sets it
struct Answer { u8* at; u8 was; Answer(int n) : at(profile() ? P(profile() + OPEN) : nullptr), was(at ? *at : 0) { if (at) *at = (u8)n; } ~Answer() { if (at) *at = was; } };
HOOK(008C9180) { Answer a(gfx_get(GFX_ELITE) != 0); orig_008C9180(ctx, base); } // the list of difficulties
HOOK(007BCC48) { Answer a(0); orig_007BCC48(ctx, base); }              // may this weapon be used yet: as without the cheat

// ---- the two campaigns. PROFILE.DAT is the profile from +30 on; of it the campaign is: the missions' history and statistics, where CONTINUE goes on, what the checkpoint keeps
constexpr u32 SAVED = 0x30, SAVED_SIZE = 0x11EE8; static const struct { u32 from, to; } campaign_parts[] = { { 0xF44, 0xD3A4 }, { 0x119D8, 0x119E4 }, { 0x11A10, 0x11B14 } };
static bool wanted() { return gfx_get(GFX_LEVELS) || gfx_get(GFX_ELITE); }
static std::atomic<int> campaign{ -1 };                                // 1: the one with unlocked missions, 0: the player's own, -1: not settled yet
static int current() { if (campaign < 0) campaign = wanted(); return campaign; }
std::string cheats_save_dir(SaveStore& store, const std::string& name) {
    if (!current()) return name; const std::string other = name + "-CHEATS"; if (!SaveStore::valid_dir(other)) return name;
    static std::mutex m; std::lock_guard g(m); store.recover(name); store.recover(other); if (store.exists(other) || !store.exists(name)) return other;
    namespace fs = std::filesystem; const fs::path to = store.dir(other), half = store.dir(other + ".tmp"); std::error_code e; fs::remove_all(half, e); fs::copy(store.dir(name), half, fs::copy_options::recursive, e); if (!e) fs::rename(half, to, e); // recover() clears a half made one away
    if (e) kz_log("cheats: the campaign cannot be copied to %s: %s", to.string().c_str(), e.message().c_str()); else kz_log("cheats: %s begins as a copy of %s", other.c_str(), name.c_str()); return other;
}
static SaveStore* saves; static std::string save_name;                 // the game's one save
static std::vector<u8> fresh;                                          // the campaign nobody has begun: how the profile is before the first save is read
void cheats_saves(SaveStore& s, const std::string& name) { save_name = name; if (const u32 p = profile(); p && !saves) fresh.assign(P(p + SAVED), P(p + SAVED + SAVED_SIZE)); saves = &s; }
static void change_campaign(u32 p) { // the profile's saving: +8 what it is doing, +18 asked for, +28 something is to be saved
    static int failed = -1; const int want = wanted(); if (want == current()) { failed = -1; return; } if (failed == want || !saves || cheats_playing() || ld32(P(p + 8)) || P(p + 0x18)[0]) return;
    if (P(p + 0x28)[0]) { P(p + 0x18)[0] = 1; return; }                // first what belongs to the campaign that is there
    campaign = want; const std::string dir = cheats_save_dir(*saves, save_name); std::vector<u8> d;
    if (!saves->exists(dir)) d = fresh;                                // cheats from the very first start on: the player's own campaign is still to be begun
    else { std::ifstream f(saves->dir(dir) / "PROFILE.DAT", std::ios::binary); d.assign(std::istreambuf_iterator<char>(f), {}); }
    if (d.size() != SAVED_SIZE || memcmp(d.data(), P(p + SAVED), 4)) { kz_log("cheats: %s has no profile that fits (%zu bytes); the other campaign stays", dir.c_str(), d.size()); campaign = !want; failed = want; return; }
    for (const auto& c : campaign_parts) memcpy(P(p + c.from), &d[c.from - SAVED], c.to - c.from);
    P(p + 0x28)[0] = 1; P(p + 0x18)[0] = 1; kz_log("cheats: the campaign in %s", dir.c_str()); // saved, so that the settings are the same in both
}
HOOK(004D5B50) { // (profile): its saving, once a frame
    const u32 p = (u32)ctx.r[3]; if (ok(p) && p == profile()) { static bool ours; const bool open = gfx_get(GFX_LEVELS) != 0; if (open || ours) { P(p + OPEN)[0] = open; ours = open; } change_campaign(p); }
    orig_004D5B50(ctx, base);
}
