#pragma once

// Private Windows probe, included by port_menu.cpp. Not a production save
// format: a captured 1.14 US snapshot may only be loaded against the exact
// factory checkpoint from which it was captured. Userdata is isolated.
static constexpr u32 probe_disk_capacity = 0x80000;
static constexpr u32 probe_disk_header = 76;
static PPUFunc* probe_disk_world_tick_a;
static PPUFunc* probe_disk_world_tick_b;

static bool probe_disk_hash(const u8* data, size_t n, u8* hash) {
    BCRYPT_ALG_HANDLE alg = nullptr; BCRYPT_HASH_HANDLE h = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return false;
    bool ok = BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) == 0;
    if (ok) ok = BCryptHashData(h, const_cast<u8*>(data), (ULONG)n, 0) == 0 &&
        BCryptFinishHash(h, hash, 32, 0) == 0;
    if (h) BCryptDestroyHash(h);
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}
static bool probe_disk_small_file(const std::filesystem::path& p, std::vector<u8>& d, size_t max) {
    std::error_code ec; auto n = std::filesystem::file_size(p, ec);
    return !ec && n > 0 && n <= max && read_file(p, d) && d.size() == n;
}
static bool probe_disk_snapshot(const u8* d, size_t n) {
    return n >= 64 && n <= probe_disk_capacity && be(d, 4) == 0xBC && be(d + 4, 4) == 0x00040401;
}
static bool probe_disk_read(std::vector<u8>& slot) {
    if (strcmp(fs_title_id(), "BCUS98234")) return false;
    const auto root = fs_user_root();
    if (!probe_disk_small_file(root / "manual_saves" / "probe-slot-01.kzs", slot, probe_disk_capacity + probe_disk_header)
        || slot.size() < probe_disk_header + 64 || memcmp(slot.data(), "KZMSP001", 8)) return false;
    const u32 n = (u32)slot[8] | (u32)slot[9] << 8 | (u32)slot[10] << 16 | (u32)slot[11] << 24;
    if (n != slot.size() - probe_disk_header || !probe_disk_snapshot(slot.data() + probe_disk_header, n)) return false;
    u8 hash[32]; std::vector<u8> checkpoint;
    return probe_disk_hash(slot.data() + probe_disk_header, n, hash) && !memcmp(hash, slot.data() + 44, 32) &&
        probe_disk_small_file(root / "dev_hdd1" / "BCUS98234" / "savegame" / "savedata.dat", checkpoint, probe_disk_capacity) &&
        probe_disk_hash(checkpoint.data(), checkpoint.size(), hash) && !memcmp(hash, slot.data() + 12, 32);
}
static bool probe_disk_range(u32 at, u32 n) {
    if (at < 0x10000 || !n || (u64)at + n > 0x40000000ull) return false;
    for (u64 a = at; a < (u64)at + n;) {
        MEMORY_BASIC_INFORMATION m;
        if (!VirtualQuery(P((u32)a), &m, sizeof m) || m.State != MEM_COMMIT ||
            (m.Protect & (PAGE_NOACCESS | PAGE_GUARD)) ||
            ((m.Protect & 0xff) != PAGE_READWRITE && (m.Protect & 0xff) != PAGE_WRITECOPY)) return false;
        const u64 next = (u64)(uintptr_t)m.BaseAddress - (u64)(uintptr_t)g_mem + m.RegionSize;
        if (next <= a) return false;
        a = next;
    }
    return true;
}
// The direct native restore call cannot be intercepted using only the dispatch
// table (the recompiled module calls it directly). Instead intercept its two
// virtual world-update entry points. In native state 2, with file I/O finished,
// the synchronous native reader consumes the current saved buffer and length.
// Temporarily substitute ONLY that byte range for this update. Never replace
// its native allocation or retain a guest pointer across a world change.
static void probe_disk_tick(PPUFunc* orig, PPUContext& ctx, u8* base) {
    static thread_local bool nested = false;
    static thread_local u32 last_state = ~0u;
    if (nested || !manual_probe_disk_pending.load()) { last_state = ~0u; orig(ctx, base); return; }
    const u32 world = manual_probe_game(), manager = world + 0x17C;
    if (!world || world != manual_probe_world.load() || GetTickCount64() - manual_probe_since.load() > 15000 ||
        !manual_probe_solo(ctx, false)) {
        manual_probe_disk_pending = false;
        kz_log("manual save probe: disk load cancelled (world/mode/time changed)"); orig(ctx, base); return;
    }
    if (!probe_disk_range(manager, 0x44) || ld32(P(manager)) != 0x00F39640) {
        orig(ctx, base); return;
    }
    const u32 before_state = ld32(P(manager + 4));
    if (before_state != last_state) { last_state = before_state; kz_log("manual save probe: disk load native state %u", before_state); }
    if (before_state != 2) { orig(ctx, base); return; }
    const u32 io = ld32(P(manager + 0x30));
    if (io && (!guest_mapped(io) || P(io)[0])) { orig(ctx, base); return; }
    const u32 at = ld32(P(manager + 0x34)), old_n = ld32(P(manager + 0x38));
    std::vector<u8> slot;
    if (!probe_disk_read(slot) || !probe_disk_range(at, probe_disk_capacity) || !probe_disk_snapshot(P(at), old_n)) {
        manual_probe_disk_pending = false;
        kz_log("manual save probe: disk restore rejected at native read (integrity/checkpoint/buffer mismatch); stock restore proceeds");
        orig(ctx, base); return;
    }
    const u32 n = (u32)slot.size() - probe_disk_header;
    const u32 backup_n = std::max(old_n, n);
    std::vector<u8> previous(P(at), P(at) + backup_n);
    memcpy(P(at), slot.data() + probe_disk_header, n);
    st32(P(manager + 0x38), n);
    nested = true;
    orig(ctx, base);
    nested = false;
    if (manual_probe_game() == world && probe_disk_range(manager, 0x44) &&
        ld32(P(manager)) == 0x00F39640 && ld32(P(manager + 0x34)) == at && probe_disk_range(at, backup_n)) {
        const u32 state = ld32(P(manager + 4));
        memcpy(P(at), previous.data(), previous.size());
        st32(P(manager + 0x38), old_n);
        if (state != 2) {
            manual_probe_disk_pending = false;
            kz_log("manual save probe: disk buffer supplied (%u bytes), native state %u, previous native buffer restored; verify gameplay", n, state);
        }
    } else {
        manual_probe_disk_pending = false;
        kz_log("manual save probe: world changed during disk load; old guest buffer no longer safe to access; verify gameplay");
    }
}
static void probe_disk_tick_a(PPUContext& c, u8* b) { probe_disk_tick(probe_disk_world_tick_a, c, b); }
static void probe_disk_tick_b(PPUContext& c, u8* b) { probe_disk_tick(probe_disk_world_tick_b, c, b); }
static bool probe_disk_init() {
    constexpr u32 a = 0x7CE718, b = 0x7D4A98;
    if (strcmp(fs_title_id(), "BCUS98234") || ld32(P(0x13852F0)) != a || ld32(P(0x1385408)) != b ||
        ld32(P(0x501BA0)) != 0x3CC00008 || ld32(P(0x502018)) != 0x4BFFDB1D) return false;
    for (u32 f : {a, b})
        if (f < kz_text_begin || f >= kz_text_end || !kz_func_table[(f - kz_text_begin) / 4]) return false;
    probe_disk_world_tick_a = kz_func_table[(a - kz_text_begin) / 4];
    probe_disk_world_tick_b = kz_func_table[(b - kz_text_begin) / 4];
    kz_func_table[(a - kz_text_begin) / 4] = probe_disk_tick_a;
    kz_func_table[(b - kz_text_begin) / 4] = probe_disk_tick_b;
    kz_log("manual save probe: disk restore update hooks installed");
    return true;
}
