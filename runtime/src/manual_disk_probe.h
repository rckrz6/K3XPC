#pragma once

// Isolated Windows experiment. V2 stores the live level and section, separate
// from the engine's per-session scratch file and the old PowerShell capture.
static constexpr u32 probe_disk_capacity = 0x80000, probe_disk_header = 192;
static PPUFunc *probe_disk_world_tick_a, *probe_disk_world_tick_b;
static std::atomic<int> probe_index{1};
static std::string probe_context;
// Byte 61 was zero-filled in V2. Reserve zero for legacy slots.
static u8 probe_difficulty_code;
static constexpr const wchar_t* probe_difficulty_label(unsigned code) {
    switch (code) {
        case 1: return L"Recruit";
        case 2: return L"Trooper";
        case 3: return L"Veteran";
        case 4: return L"Elite";
        default: return L"Difficulty unknown";
    }
}
static std::vector<u8> probe_loaded;
static std::vector<u8> probe_previous;
static u32 probe_address;
static std::filesystem::path probe_path(int index) {
    return fs_user_root() / "manual_saves" / ("campaign-" + std::to_string(index) + ".kzs");
}
static constexpr bool probe_context_ok(std::string_view s) {
    const auto split = s.find('|');
    if (s.size() >= 128 || split == std::string_view::npos) return false;
    // GetCurrentLevelID returns a campaign name on the Windows build.
    auto id = s.substr(0, split);
    if (id.substr(0, 11) == "SP_Mission_") id.remove_prefix(11);
    const auto section = s.substr(split+1);
    return !id.empty() && id.size() < 12 && id.find_first_not_of("0123456789") == std::string_view::npos &&
        !section.empty() && section != "nil" && section != "false" &&
        section.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_- .")==std::string_view::npos;
}
static_assert(probe_context_ok("SP_Mission_13|Section_City_Blocks"));
static_assert(probe_context_ok("13|Section_City_Blocks"));
static_assert(!probe_context_ok("SP_Mission_|Section_City_Blocks"));
static_assert(!probe_context_ok("SP_Mission_13|nil"));
static_assert(!probe_context_ok("SP_Mission_13|Section|Extra"));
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
static bool probe_disk_read(int index, std::vector<u8>& slot, std::string& context) {
    if (index < 1 || index > 5 || !probe_disk_small_file(probe_path(index),slot,224+probe_disk_capacity)
        || slot.size()<probe_disk_header+64) return false;
    const bool v3 = !memcmp(slot.data()+32,"KZMSP003",8);
    if (!v3 && memcmp(slot.data()+32,"KZMSP002",8)) return false;
    const size_t header = v3 ? 224 : probe_disk_header;
    u8 hash[32];
    if (!probe_disk_hash(slot.data()+32,slot.size()-32,hash) || memcmp(hash,slot.data(),32) ||
        be(slot.data()+40,4)!=slot.size()-header || memcmp(slot.data()+52,"BCUS98234",9) ||
        !probe_disk_snapshot(slot.data()+header,slot.size()-header)) return false;
    // Ignore the discontinued V3 extension only after checking the entire file.
    if (v3) slot.erase(slot.begin()+probe_disk_header,slot.begin()+224);
    context.assign((const char*)slot.data()+64,strnlen((const char*)slot.data()+64,128));
    return slot[61] <= 4 && probe_context_ok(context);
}
static bool probe_write(int index,const std::vector<u8>& data) {
    if (index<1 || index>5 || !probe_context_ok(probe_context) || !probe_disk_snapshot(data.data(),data.size())) return false;
    if (!probe_difficulty_code || probe_difficulty_code > 4) return false;
    std::vector<u8> d(probe_disk_header+data.size());
    d[61]=probe_difficulty_code;
    memcpy(d.data()+32,"KZMSP002",8); put(d.data()+40,4,data.size()); put(d.data()+44,8,(u64)time(nullptr));
    memcpy(d.data()+52,"BCUS98234",9); memcpy(d.data()+64,probe_context.data(),probe_context.size());
    memcpy(d.data()+probe_disk_header,data.data(),data.size());
    if (!probe_disk_hash(d.data()+32,d.size()-32,d.data())) return false;
    std::error_code ec; const auto path=probe_path(index);
    std::filesystem::create_directories(path.parent_path(),ec);
    return !ec && replace_file(path,d.data(),d.size());
}
static int probe_pick(int action) {
    std::vector<std::wstring> rows;
    bool valid[5]={}, exists[5]={};
    for (int i=0;i<5;i++) {
        std::vector<u8> slot; std::string section;
        std::error_code ec; exists[i]=std::filesystem::exists(probe_path(i+1),ec);
        if (ec) return -1;
        valid[i]=probe_disk_read(i+1,slot,section);
        std::wstring label=L"Slot "+std::to_wstring(i+1)+L"   ";
        if (valid[i]) {
            time_t ts=(time_t)be(slot.data()+44,8); struct tm local{}; wchar_t stamp[40]={};
            if (!localtime_s(&local,&ts)) wcsftime(stamp,40,L"%Y-%m-%d %H:%M",&local);
            label+=std::wstring(stamp)+L"   "+widen(section);
            label+=L"   ";
            label+=probe_difficulty_label(slot[61]);
        } else label+=exists[i]?L"Unreadable":L"Empty";
        rows.push_back(label);
    }
    const int i=dialog_pick(L"Manual saves (Alpha)",L"Solo only. Magazines may refill and bodies may disappear.",rows,
        action==1?L"Save":action==2?L"Load":L"Delete",L"Cancel");
    if(i<0 || i>=5 || (action!=1 && !valid[i])) return -1;
    if((action==1 && exists[i]) || action==3) {
        if(dialog_pick(L"Manual saves (Alpha)",action==1?L"Replace this manual save?":L"Move this save to the Recycle Bin?",
            {rows[i]},action==1?L"Replace":L"Delete",L"Cancel")!=0) return -1;
    }
    if(action==3) { bool ok=recycle(probe_path(i+1)); kz_log("manual saves: recycle slot %d result %d",i+1,(int)ok); return -1; }
    return i+1;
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
static u8 probe_active_difficulty() {
    // Mirror the live difficulty getter at 0x7BDDF8 before crosshair overrides.
    const u32 game=ld32(P(0x15FCF90));
    if (!probe_disk_range(game,16)) return 0;
    const u32 settings=ld32(P(game+12));
    if (!probe_disk_range(settings,16)) return 0;
    const u32 mode=ld32(P(settings+12));
    return mode<4 ? static_cast<u8>(mode+1) : 0;
}
// Only the isolated Windows profile can arm this one-shot offline launch.
enum class ManualRoute { Idle, Returning, Lobby, Armed, Waiting };
static std::atomic<ManualRoute> probe_route{ManualRoute::Idle};
static std::atomic<u64> probe_until{0};
static PPUFunc* probe_continue_orig=nullptr;
static std::vector<u8> probe_target;
static void probe_stage(ManualRoute next, u64 ms) {
    probe_until=GetTickCount64()+ms;
    probe_route=next;
}
static ManualRoute probe_stage_now() {
    auto stage=probe_route.load();
    if (stage!=ManualRoute::Idle && GetTickCount64()>probe_until.load() &&
        probe_route.compare_exchange_strong(stage,ManualRoute::Idle))
        kz_log("manual saves: cancelled expired campaign transition");
    return probe_route.load();
}
static bool probe_launch_ok(const std::vector<u8>& d) {
    // BCUS98234 1.14. Match only the observed 136-byte game settings block.
    if (!probe_continue_orig || d.size()<probe_disk_header+204 || !d[61] || d[61]>4) return false;
    const auto* launch=d.data()+probe_disk_header+64;
    return be(launch,4)==136 && be(launch+4,2)==0xbc && launch[6]==0xff &&
        be(launch+80,2)>0 && be(launch+80,2)<0x8000;
}
static bool probe_begin(int index, ManualRoute stage) {
    std::string context;
    if (!probe_disk_read(index,probe_target,context) || !probe_launch_ok(probe_target)) {
        dialog_pick(L"Manual saves (Alpha)",L"Missing difficulty or unsupported launch data. Load in the original section.",
            {L"Return"},L"OK",L"Cancel");
        return false;
    }
    manual_selected_slot=index;
    probe_stage(stage,30000);
    kz_log("manual saves: routing to %s difficulty %u",context.c_str(),(unsigned)probe_target[61]);
    return true;
}
static void probe_continue(PPUContext& ctx,u8* base) {
    if (probe_stage_now()!=ManualRoute::Armed) { probe_continue_orig(ctx,base); return; }
    probe_route=ManualRoute::Idle;
    // ContinueGame reads the saved profile (+77C), then configures the live
    // game (+778). Substitute just the launch record during the synchronous read.
    const u32 p=ld32(P(0x15FCF80+0x77C));
    if (!probe_launch_ok(probe_target) || !probe_disk_range(p,0x11B14) ||
        ld32(P(p+8)) || P(p+0x18)[0] || ld32(P(p+0x119D8))==0xffffffffu ||
        P(p+0x119dc)[0]==0xff || P(p+0x119df)[0] || ld32(P(p+0x11a10))!=136) {
        kz_log("manual saves: profile not ready for launch"); return;
    }
    struct Backup {
        u8* ptr; u8 original[140];
        ~Backup() { memcpy(ptr,original,sizeof original); }
    };
    {
        Backup backup{P(p+0x11a10),{}};
        memcpy(backup.original,backup.ptr,sizeof backup.original);
        memcpy(backup.ptr,probe_target.data()+probe_disk_header+64,sizeof backup.original);
        probe_continue_orig(ctx,base);
    }
    probe_stage(ManualRoute::Waiting,120000);
}
static std::string probe_menu(PPUContext& ctx,const char* op) {
    if (!manual_probe_installed) return "0";
    const auto stage=probe_stage_now();
    if (!strcmp(op,"visible")) return manual_probe_solo(ctx,false) ? "1":"0";
    if (!strcmp(op,"return")) {
        if (stage!=ManualRoute::Returning) { probe_route=ManualRoute::Idle; return "0"; }
        probe_stage(ManualRoute::Lobby,15000); return "1";
    }
    if (!strcmp(op,"launch")) {
        if (stage!=ManualRoute::Lobby) return "0";
        probe_stage(ManualRoute::Armed,1500); return "1";
    }
    if (!strcmp(op,"started")) {
        if (stage==ManualRoute::Waiting) return std::to_string(probe_target[61]);
        probe_route=ManualRoute::Idle;
        dialog_pick(L"Manual saves (Alpha)",L"Campaign launch failed. Check that Continue is available.",{L"Return"},L"OK",L"Cancel");
        return "0";
    }
    if (stage!=ManualRoute::Idle || manual_probe_request.load() || manual_probe_disk_pending.load()) return "0";
    if (!strcmp(op,"main")) {
        const int slot=probe_pick(2);
        return slot>0 && probe_begin(slot,ManualRoute::Lobby) ? "1":"0";
    }
    if (!manual_probe_solo(ctx) || !kz3_player() || !kz3_soldier()) return "0";
    if (!strcmp(op,"allowed")) return "1";
    const int action=!strcmp(op,"save") ? 1 : !strcmp(op,"load") ? 2 : !strcmp(op,"delete") ? 3 : 0;
    if (!action) return "0";
    const int slot=probe_pick(action);
    if (slot<=0 || action==3 || !manual_probe_solo(ctx)) return "0";
    manual_selected_slot=slot;
    manual_probe_world=manual_probe_game(); manual_probe_since=GetTickCount64();
    manual_probe_request=action;
    return "1";
}
static bool probe_prepare_capture(u32 manager) {
    probe_address=ld32(P(manager+0x34));
    const u32 n=ld32(P(manager+0x38));
    if (!probe_disk_range(probe_address,probe_disk_capacity) || !probe_disk_snapshot(P(probe_address),n)) return false;
    probe_previous.assign(P(probe_address),P(probe_address)+n);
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
    if (manual_probe_disk_pending.load()==1) {
        const u32 count=ld32(P(manager+8)), queue=ld32(P(manager+12));
        if ((count && (count!=1 || !probe_disk_range(queue,12) || ld32(P(queue))>2 || P(queue+4)[0])) ||
            ld32(P(manager+0x2c)) || ld32(P(manager+0x30))) {
            kz_log("manual saves: unexpected native queue or file activity, skipping capture");
            manual_probe_disk_pending=0; orig(ctx,base); return;
        }
        const auto& previous=probe_previous;
        const u32 at=probe_address, old_n=(u32)previous.size();
        if (at!=ld32(P(manager+0x34)) || !probe_disk_range(at,probe_disk_capacity) || !old_n) {
            kz_log("manual saves: no valid previous checkpoint"); manual_probe_disk_pending=0; orig(ctx,base); return;
        }
        nested=true; orig(ctx,base); nested=false;
        if (manual_probe_game()!=world || !probe_disk_range(manager,0x44) || ld32(P(manager+0x34))!=at ||
            !probe_disk_range(at,probe_disk_capacity) || ld32(P(manager+0x2c)) || ld32(P(manager+0x30))) {
            kz_log("manual saves: manager changed during capture, check test checkpoint"); manual_probe_disk_pending=0; return;
        }
        const u32 n=ld32(P(manager+0x38));
        const bool changed=n!=old_n || memcmp(previous.data(),P(at),old_n)!=0;
        if(!changed) return;
        std::vector<u8> data;
        if (changed && probe_disk_snapshot(P(at),n)) data.assign(P(at),P(at)+n);
        memcpy(P(at),previous.data(),old_n); st32(P(manager+0x38),old_n);
        const int index=probe_index.load();
        const bool ok=!data.empty() && probe_write(index,data);
        kz_log("manual saves: slot %d %s, %u bytes, %s, previous checkpoint buffer restored",
            index,ok?"written":"capture failed",n,probe_context.c_str());
        manual_probe_disk_pending=0; return;
    }
    if (before_state != 2) { orig(ctx, base); return; }
    const u32 io = ld32(P(manager + 0x30));
    if (io && (!guest_mapped(io) || P(io)[0])) { orig(ctx, base); return; }
    const u32 at = ld32(P(manager + 0x34)), old_n = ld32(P(manager + 0x38));
    const auto& slot=probe_loaded;
    if (slot.size() <= probe_disk_header || !probe_disk_range(at, probe_disk_capacity) || !probe_disk_snapshot(P(at), old_n)) {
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
    if (ld32(P(0x1389D40)) != 0x86C654 || ld32(P(0x1389CD8)) != 0x86BF58 ||
        strcmp(fs_title_id(), "BCUS98234") || ld32(P(0x13852F0)) != a || ld32(P(0x1385408)) != b ||
        ld32(P(0x501BA0)) != 0x3CC00008 || ld32(P(0x502018)) != 0x4BFFDB1D) return false;
    for (u32 f : {a, b})
        if (f < kz_text_begin || f >= kz_text_end || !kz_func_table[(f - kz_text_begin) / 4]) return false;
    constexpr u32 launch=0x4DBAB0;
    if (ld32(P(0x1362500))==launch && ld32(P(launch+0x68))==0x4BFFFE99 &&
        launch>=kz_text_begin && launch<kz_text_end) {
        auto& entry=kz_func_table[(launch-kz_text_begin)/4];
        if (entry) { probe_continue_orig=entry; entry=probe_continue; }
    }
    kz_log("manual saves: campaign launch hook %s",probe_continue_orig?"ready":"unavailable");
    probe_disk_world_tick_a = kz_func_table[(a - kz_text_begin) / 4];
    probe_disk_world_tick_b = kz_func_table[(b - kz_text_begin) / 4];
    kz_func_table[(a - kz_text_begin) / 4] = probe_disk_tick_a;
    kz_func_table[(b - kz_text_begin) / 4] = probe_disk_tick_b;
    kz_log("manual save probe: disk restore update hooks installed");
    return true;
}
