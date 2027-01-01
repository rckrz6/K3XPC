#pragma once

#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))

// Manual saves. V2 stores the live level and section, separate
// from the engine's per-session scratch file and the old PowerShell capture.
static constexpr u32 probe_disk_capacity = 0x80000, probe_disk_header = 192;
static PPUFunc *probe_disk_world_tick_a, *probe_disk_world_tick_b;
static std::atomic<int> probe_index{1};
static std::string probe_context;
// Byte 61 was zero-filled in V2. Reserve zero for legacy slots.
static u8 probe_difficulty_code;
static constexpr const char* probe_difficulty_label(unsigned code) {
    switch (code) {
        case 1: return "Recruit";
        case 2: return "Trooper";
        case 3: return "Veteran";
        case 4: return "Elite";
        default: return "Unknown";
    }
}
static std::vector<u8> probe_loaded;
static std::vector<u8> probe_previous;
static u32 probe_address;
static constexpr int quick_slot = 6;
static std::filesystem::path probe_path(int index) {
    if (index == quick_slot) return fs_user_root() / "manual_saves" / "quicksave.kzs";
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
#ifdef _WIN32
    BCRYPT_ALG_HANDLE alg = nullptr; BCRYPT_HASH_HANDLE h = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return false;
    bool ok = BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) == 0;
    if (ok) ok = BCryptHashData(h, const_cast<u8*>(data), (ULONG)n, 0) == 0 &&
        BCryptFinishHash(h, hash, 32, 0) == 0;
    if (h) BCryptDestroyHash(h);
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
#else
    // Linux winlite supplies one-shot SHA-256 via the existing Mbed TLS build.
    return n <= probe_disk_capacity + 224 &&
        BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, const_cast<u8*>(data),
                   static_cast<ULONG>(n), hash, 32) == 0;
#endif
}
static bool probe_disk_small_file(const std::filesystem::path& p, std::vector<u8>& d, size_t max) {
    std::error_code ec; auto n = std::filesystem::file_size(p, ec);
    return !ec && n > 0 && n <= max && read_file(p, d) && d.size() == n;
}
// BCUS98234 1.14. The second word varies across campaign sections.
// Validate the embedded settings block before trusting any launch fields.
static bool probe_disk_snapshot(const u8* d, size_t n) {
    if (!d || n < 64+4+136 || n > probe_disk_capacity || be(d,4)!=0xBC) return false;
    const auto* launch=d+64;
    const auto level=be(launch+80,2);
    return be(launch,4)==136 && be(launch+4,2)==0xbc && launch[6]==0xff &&
        launch[76]<128 && level>0 && level<0x8000;
}
// Compare only after routing to the destination. The previous mission's
// checkpoint need not match a slot selected for cross-mission travel.
static bool probe_matches_checkpoint(const u8* data,size_t n,const u8* checkpoint,size_t size) {
    return probe_disk_snapshot(checkpoint,size) && probe_disk_snapshot(data,n) &&
        !memcmp(data,checkpoint,8);
}
static bool probe_disk_read(int index, std::vector<u8>& slot, std::string& context) {
    if (index < 1 || index > quick_slot || !probe_disk_small_file(probe_path(index),slot,224+probe_disk_capacity)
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
    if (index<1 || index>quick_slot || !probe_context_ok(probe_context) || !probe_disk_snapshot(data.data(),data.size())) return false;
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
// First character encodes availability for the native menu. No save bytes
// or unchecked strings are interpreted as menu markup or Lua.
static std::string probe_row(int index) {
    const std::string prefix=index==quick_slot ? "QUICK - " : std::to_string(index)+". ";
    std::error_code ec;
    const bool exists=std::filesystem::exists(probe_path(index),ec);
    if (ec) return "!"+prefix+"UNAVAILABLE";
    if (!exists) return "E"+prefix+"EMPTY";
    std::vector<u8> slot;
    std::string section;
    if (!probe_disk_read(index,slot,section)) return "X"+prefix+"UNREADABLE";
    section.erase(0,section.find('|')+1);
    if (section.compare(0,8,"Section_")==0) section.erase(0,8);
    for (char& c:section) if (c=='_') c=' ';
    // Native dialog options have fixed-height rows. Keep the timestamp in
    // the file, and reserve space here for the longest difficulty name.
    if (section.empty()) section="Campaign";
    if (index==quick_slot) return "V"+prefix+(section.size()>14 ? section.substr(0,11)+"..." : section);
    if (section.size()>11) section=section.substr(0,8)+"...";
    return "V"+prefix+section+" - "+probe_difficulty_label(slot[61]);
}
static bool probe_disk_range(u32 at, u32 n) {
    if (at < 0x10000 || !n || (u64)at + n > 0x40000000ull) return false;
    for (u64 a = at; a < (u64)at + n;) {
        MEMORY_BASIC_INFORMATION m;
        if (!VirtualQuery(P((u32)a), &m, sizeof m) || m.State != MEM_COMMIT ||
            (m.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
        const auto access = m.Protect & 0xff;
#ifdef _WIN32
        if (access != PAGE_READWRITE && access != PAGE_WRITECOPY) return false;
#else
        if (access != PAGE_READWRITE) return false;
#endif
        const u64 next = (u64)(uintptr_t)m.BaseAddress - (u64)(uintptr_t)g_mem + m.RegionSize;
        if (next <= a) return false;
        a = next;
    }
    return true;
}
static bool probe_manager_idle(u32 m) {
    if (!probe_disk_range(m,0x44) || ld32(P(m))!=0x00F39640) return false;
    // Native restore starts in state 1 and consumes the buffer in state 2.
    // File I/O and the queue can already be empty while the reader is active.
    const u32 state=ld32(P(m+4));
    return state!=1 && state!=2 && !ld32(P(m+8)) && !ld32(P(m+0x30)) && !ld32(P(m+0x2C));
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
// One offline campaign launch at a time, using the active profile.
enum class ManualRoute { Idle, Returning, Lobby, Armed, Waiting };
static std::atomic<ManualRoute> probe_route{ManualRoute::Idle};
static std::atomic<u64> probe_until{0};

static std::vector<u8> probe_target;
static std::atomic<bool> probe_skip_once{false};
// The main menu is a necessary stop only for an intentional cross-mission
// load. Never carry a hotkey, in-flight write, or screen cover into a match.
static void manual_leave_play(bool main_menu) {
    manual_gameplay_allowed=false;
    manual_soldier_world=0;
    quick_edge=0;
    manual_probe_request=0;
    manual_probe_disk_pending=0;
    manual_probe_world=0;
    manual_probe_since=0;
    probe_skip_once=false;
    rsx::show_manual_notice(rsx::ClearManualNotices);
    if (main_menu && probe_route.load()==ManualRoute::Returning &&
        GetTickCount64()<=probe_until.load() && manual_mode()!=ManualMode::Blocked) return;
    manual_selected_slot=0;
    manual_cover_until=0;
    probe_route=ManualRoute::Idle;
    probe_until=0;
}
static void probe_stage(ManualRoute next, u64 ms) {
    probe_until=GetTickCount64()+ms;
    probe_route=next;
}
static ManualRoute probe_stage_now() {
    auto stage=probe_route.load();
    if (stage!=ManualRoute::Idle && GetTickCount64()>probe_until.load() &&
        probe_route.compare_exchange_strong(stage,ManualRoute::Idle))
        {
            manual_cover_until=0;
            probe_skip_once=false;
            rsx::show_manual_notice(rsx::LoadCancelled);
            kz_log("manual saves: cancelled expired campaign transition");
        }
    return probe_route.load();
}
// Called by the soldier update, including the first tick of a new world.
void manual_soldier_tick(PPUContext&) {
    const auto mode=manual_mode();
    if (mode==ManualMode::Solo) {
        manual_soldier_world.store(manual_probe_game());
        manual_gameplay_allowed=true;
        return;
    }
    if (mode==ManualMode::Transition && probe_stage_now()!=ManualRoute::Idle) {
        // No input while the mode object is being replaced. The pending
        // campaign launch must survive this gap to reach the new section.
        manual_gameplay_allowed=false;
        manual_soldier_world=0;
        quick_edge=0;
        return;
    }
    if (manual_gameplay_allowed || quick_edge || manual_probe_request || manual_probe_disk_pending ||
        manual_cover_until || probe_route.load()!=ManualRoute::Idle) manual_leave_play(false);
}
static bool probe_launch_ok(const std::vector<u8>& d) {
    return d.size()>probe_disk_header && d[61] && d[61]<=4 &&
        probe_disk_snapshot(d.data()+probe_disk_header,d.size()-probe_disk_header);
}
static bool probe_begin(int index, ManualRoute stage) {
    std::string context;
    if (!probe_disk_read(index,probe_target,context) || !probe_launch_ok(probe_target)) {
        rsx::show_manual_notice(rsx::LoadCancelled);
        return false;
    }
    manual_selected_slot=index;
    rsx::show_manual_notice(rsx::ClearLoadNotice);
    probe_stage(stage,30000);
    kz_log("manual saves: routing to %s difficulty %u",context.c_str(),(unsigned)probe_target[61]);
    return true;
}
// Native deserializer at 0x4DA964 copies settings byte 0x48 to the
// SetStartNodeNumber field (+0x34). The round array begins at 0x4C.
// Use the campaign menu to start it, without touching the Continue record.
static std::string probe_menu(PPUContext& ctx,const char* op) {
    if (!manual_probe_installed) return "0";
    const auto mode=manual_mode();
    if (mode==ManualMode::Blocked) {
        manual_leave_play(false);
        return "0";
    }
    // Only CampaignLobby.gum sends the @ picker commands. It can browse
    // and launch a campaign, never write, delete or restore a live buffer.
    const bool lobby=*op=='@';
    if (lobby) ++op;
    if (lobby || !strcmp(op,"lobby") || !strcmp(op,"launch")) {
        if (manual_probe_game()) return "0";
        if (!strcmp(op,"lobby")) return "1";
    } else if (mode!=ManualMode::Solo && strcmp(op,"return") && strcmp(op,"early") &&
        strcmp(op,"basic") && strcmp(op,"skip") && probe_route.load()!=ManualRoute::Armed) {
        return "0";
    }
    if (!strcmp(op,"keys")) return mode==ManualMode::Solo ? "1" : "0";
    if (!strcmp(op,"savekey") || !strcmp(op,"loadkey")) {
        const int key=kbm_binding(*op=='s' ? A_QUICK_SAVE : A_QUICK_LOAD);
        return key ? kbm_key_name(key) : "UNBOUND";
    }
    const auto stage=probe_stage_now();
    // A pause can suspend the level script entirely. Discard only unstarted
    // hotkey requests here, never a menu request or a routed campaign restore.
    if (!strcmp(op,"visible") || !strcmp(op,"return")) {
        quick_edge.store(0);
        int expected=manual_probe_request.load();
        if ((expected==quick_load_request || expected==quick_save_request) &&
            manual_probe_request.compare_exchange_strong(expected,0)) {
            rsx::show_manual_notice(expected==quick_save_request ? rsx::QuickSaveCancelled : rsx::QuickLoadCancelled);
            kz_log("manual saves: quick %s cancelled (menu opened)",expected==quick_save_request ? "save":"load");
        }
    }
    if (!strcmp(op,"opening") || !strcmp(op,"missing") || !strcmp(op,"titled") ||
        !strcmp(op,"ready") || !strcmp(op,"closed")) {
        kz_log("manual saves: slot picker %s",op);
        return "1";
    }
    if (!strcmp(op,"basic")) {
        if (stage!=ManualRoute::Waiting || !manual_restore_cover()) return "0";
        probe_skip_once=false;
        kz_log("manual saves: BasicLoading opened; checking current load status");
        return "1";
    }
    if (!strcmp(op,"early")) {
        if (stage!=ManualRoute::Waiting || !probe_skip_once.load() || !manual_restore_cover()) return "0";
        kz_log("manual saves: requesting native BasicLoading handoff");
        return "1";
    }
    if (!strcmp(op,"skip")) {
        if (stage!=ManualRoute::Waiting || !manual_restore_cover() || !probe_skip_once.exchange(false)) return "0";
        manual_cover_until=probe_until.load();
        kz_log("manual saves: loading complete, skipping campaign loading movie");
        return "1";
    }
    if (!strcmp(op,"visible")) {
        manual_cover_until=0;
        return manual_probe_solo(ctx,false) ? "1":"0";
    }
    if (!strcmp(op,"return")) {
        if (stage!=ManualRoute::Returning) {
            manual_cover_until=0;
            probe_route=ManualRoute::Idle;
            return "0";
        }
        probe_stage(ManualRoute::Lobby,15000);
        manual_cover_until=probe_until.load();
        return "1";
    }
    if (!strcmp(op,"launch")) {
        if (stage!=ManualRoute::Lobby) return "0";
        probe_stage(ManualRoute::Armed,15000); return "1";
    }
    if (!strcmp(op,"waiting")) return stage==ManualRoute::Waiting ? "1":"0";
    if (!strcmp(op,"cancel")) {
        manual_cover_until=0;
        auto expected=ManualRoute::Waiting;
        if (probe_route.compare_exchange_strong(expected,ManualRoute::Idle))
            kz_log("manual saves: user cancelled pending restore from pause");
        return "0";
    }
    if (stage==ManualRoute::Armed && probe_launch_ok(probe_target)) {
        const auto* launch=probe_target.data()+probe_disk_header+64;
        const unsigned level=(unsigned)be(launch+80,2), node=launch[76];
        if (!strcmp(op,"level")) return std::to_string(level);
        if (!strcmp(op,"node")) return std::to_string(node);
        if (!strcmp(op,"difficulty")) return std::to_string(probe_target[61]);
        if (!strcmp(op,"started")) {
            manual_soldier_world.store(0);
            kz_log("manual saves: selected campaign level %u node %u difficulty code %u",level,node,(unsigned)probe_target[61]);
            probe_skip_once=true;
            probe_stage(ManualRoute::Waiting,120000);
            manual_cover_until=probe_until.load();
            return "1";
        }
        if (!strcmp(op,"failed")) {
            manual_cover_until=0;
            probe_route=ManualRoute::Idle;
            kz_log("manual saves: unavailable campaign level %u node %u",level,node);
            rsx::show_manual_notice(rsx::LoadCancelled);
            return "0";
        }
    }
    if (stage!=ManualRoute::Idle || manual_probe_request.load() || manual_probe_disk_pending.load()) return "0";
    const std::string_view cmd(op);
    if (!cmd.empty() && cmd.back()>='1' && cmd.back()<='6') {
        const int index=cmd.back()-'0';
        const auto verb=cmd.substr(0,cmd.size()-1);
        // The menu script only needs a display label and a one-character
        // availability flag. Read each slot once and recheck on selection.
        static thread_local char display_state[quick_slot]{};
        if (verb=="row") {
            const auto row=probe_row(index);
            display_state[index-1]=row[0];
            kz_log("manual saves: preparing row %d state %c",index,row[0]);
            return row.substr(1);
        }
        if (verb=="display") {
            kz_log("manual saves: labelled row %d",index);
            return std::string(1,display_state[index-1]);
        }
        if (verb=="state") {
            const auto row=probe_row(index);
            kz_log("manual saves: selected slot %d state %c",index,row[0]);
            return row.substr(0,1);
        }
        kz_log("manual saves: %s requested",op);
        if (lobby) return verb=="campaign" && probe_begin(index,ManualRoute::Lobby) ? "1":"0";
        if (verb=="campaign") return "0";
        if (index==quick_slot && verb!="load" && verb!="delete") return "0";
        if (!manual_probe_solo(ctx) || !manual_player_ready()) return "0";
        const auto row=probe_row(index);
        if (verb=="delete") {
            const auto path=probe_path(index);
            std::error_code ec;
            const bool ok=row[0]=='V' && std::filesystem::is_regular_file(std::filesystem::symlink_status(path,ec)) &&
                std::filesystem::remove(path,ec);
            kz_log("manual saves: delete slot %d result %d",index,(int)ok);
            rsx::show_manual_notice(ok ? rsx::SlotDeleted : rsx::DeleteFailed);
            return "0";
        }
        const int action=verb=="load" ? 2 : (verb=="save" || verb=="replace") ? 1 : 0;
        if (!action || row[0]=='!' || (verb=="save" && row[0]!='E') || (action==2 && row[0]!='V')) {
            rsx::show_manual_notice(rsx::SaveFailed);
            return "0";
        }
        manual_selected_slot=index;
        manual_probe_world=manual_probe_game(); manual_probe_since=GetTickCount64();
        if (action==2) {
            rsx::show_manual_notice(rsx::ClearLoadNotice);
            manual_cover_until=GetTickCount64()+5000;
        }
        manual_probe_request=action;
        return "1";
    }
    if (!strcmp(op,"allowed") && manual_probe_solo(ctx) && manual_player_ready()) return "1";
    return "0";
}
static bool probe_can_restore(u32 manager) {
    const u32 at=ld32(P(manager+0x34)), n=ld32(P(manager+0x38));
    return probe_loaded.size()>probe_disk_header && probe_disk_range(at,probe_disk_capacity) &&
        probe_matches_checkpoint(probe_loaded.data()+probe_disk_header,probe_loaded.size()-probe_disk_header,P(at),n);
}
static bool probe_prepare_capture(u32 manager) {
    probe_address=ld32(P(manager+0x34));
    const u32 n=ld32(P(manager+0x38));
    if (!probe_disk_range(probe_address,probe_disk_capacity)) {
        kz_log("manual saves: checkpoint buffer unavailable, length %u",n);
        return false;
    }
    if (!probe_disk_snapshot(P(probe_address),n)) {
        kz_log("manual saves: rejected checkpoint length %u, header %08X %08X",n,
            (unsigned)be(P(probe_address),4),(unsigned)be(P(probe_address)+4,4));
        return false;
    }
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
    const int pending=manual_probe_disk_pending.load();
    if (nested || (pending!=1 && pending!=2)) { last_state = ~0u; orig(ctx, base); return; }
    if (!manual_probe_solo(ctx, false)) {
        manual_leave_play(false);
        orig(ctx,base);
        return;
    }
    const u32 world = manual_probe_game(), manager = world + 0x17C;
    if (!world || world != manual_probe_world.load() || GetTickCount64() - manual_probe_since.load() > 15000) {
        const int cancelled=manual_probe_disk_pending.exchange(0);
        manual_cover_until=0;
        if (cancelled) rsx::show_manual_notice(cancelled==1 ? rsx::SaveFailed : rsx::LoadCancelled);
        kz_log("manual saves: operation %d cancelled (world/mode/time changed)",cancelled); orig(ctx, base); return;
    }
    if (!probe_disk_range(manager, 0x44) || ld32(P(manager)) != 0x00F39640) {
        orig(ctx, base); return;
    }
    const u32 before_state = ld32(P(manager + 4));
    if (before_state != last_state) { last_state = before_state; kz_log("manual saves: disk load native state %u", before_state); }
    if (pending==1) {
        const u32 count=ld32(P(manager+8)), queue=ld32(P(manager+12));
        if ((count && (count!=1 || !probe_disk_range(queue,12) || ld32(P(queue))>2 || P(queue+4)[0])) ||
            ld32(P(manager+0x2c)) || ld32(P(manager+0x30))) {
            kz_log("manual saves: unexpected native queue or file activity, skipping capture");
            rsx::show_manual_notice(rsx::SaveFailed);
            manual_probe_disk_pending=0; orig(ctx,base); return;
        }
        const auto& previous=probe_previous;
        const u32 at=probe_address, old_n=(u32)previous.size();
        if (at!=ld32(P(manager+0x34)) || !probe_disk_range(at,probe_disk_capacity) || !old_n) {
            rsx::show_manual_notice(rsx::SaveFailed);
            kz_log("manual saves: no valid previous checkpoint"); manual_probe_disk_pending=0; orig(ctx,base); return;
        }
        nested=true; orig(ctx,base); nested=false;
        if (manual_probe_game()!=world || !probe_disk_range(manager,0x44) || ld32(P(manager))!=0x00F39640 || ld32(P(manager+0x34))!=at ||
            !probe_disk_range(at,probe_disk_capacity) || ld32(P(manager+0x2c)) || ld32(P(manager+0x30))) {
            rsx::show_manual_notice(rsx::SaveFailed);
            kz_log("manual saves: manager changed during capture, check the campaign checkpoint"); manual_probe_disk_pending=0; return;
        }
        const u32 n=ld32(P(manager+0x38));
        const bool changed=n!=old_n || memcmp(previous.data(),P(at),old_n)!=0;
        if (!changed) {
            if (!manual_probe_solo(ctx, false)) manual_leave_play(false);
            return;
        }
        std::vector<u8> data;
        if (probe_matches_checkpoint(P(at),n,previous.data(),old_n)) data.assign(P(at),P(at)+n);
        memcpy(P(at),previous.data(),old_n); st32(P(manager+0x38),old_n);
        // A native callback can change modes. Restore the checkpoint first,
        // then recheck ownership before committing anything to a custom slot.
        if (manual_probe_disk_pending.load()!=pending || manual_probe_world.load()!=world ||
            !manual_probe_solo(ctx, false)) {
            manual_leave_play(false);
            return;
        }
        const int index=probe_index.load();
        const bool ok=!data.empty() && probe_write(index,data);
        rsx::show_manual_notice(ok ? (index==quick_slot ? rsx::QuickSaveComplete : index) : rsx::SaveFailed);
        kz_log("manual saves: slot %d %s, %u bytes, %s, previous checkpoint buffer restored",
            index,ok?"written":"capture failed",n,probe_context.c_str());
        manual_probe_disk_pending=0; return;
    }
    if (before_state != 2) { orig(ctx, base); return; }
    const u32 io = ld32(P(manager + 0x30));
    if (io && (!guest_mapped(io) || P(io)[0])) { orig(ctx, base); return; }
    const u32 at = ld32(P(manager + 0x34)), old_n = ld32(P(manager + 0x38));
    const auto& slot=probe_loaded;
    if (slot.size() < probe_disk_header+64 || !probe_disk_range(at, probe_disk_capacity) ||
        !probe_matches_checkpoint(slot.data()+probe_disk_header,slot.size()-probe_disk_header,P(at),old_n)) {
        manual_probe_disk_pending = false;
        manual_cover_until=0;
        rsx::show_manual_notice(rsx::LoadCancelled);
        kz_log("manual saves: disk restore rejected at native read (integrity/checkpoint/buffer mismatch); stock restore proceeds");
        orig(ctx, base); return;
    }
    const u32 n = (u32)slot.size() - probe_disk_header;
    const u32 backup_n = std::max(old_n, n);
    std::vector<u8> previous(P(at), P(at) + backup_n);
    if (manual_probe_disk_pending.load()!=pending || manual_probe_world.load()!=world ||
        manual_probe_game()!=world || !manual_probe_solo(ctx, false)) {
        manual_leave_play(false);
        orig(ctx,base);
        return;
    }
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
        if (manual_probe_disk_pending.load()!=pending || manual_probe_world.load()!=world ||
            !manual_probe_solo(ctx, false)) {
            manual_leave_play(false);
            return;
        }
        if (state != 2) {
            manual_probe_disk_pending = false;
            if (manual_restore_cover()) manual_cover_until=GetTickCount64()+350;
            kz_log("manual saves: disk buffer supplied (%u bytes), native state %u, previous native buffer restored; verify gameplay", n, state);
        }
    } else {
        manual_leave_play(false);
        kz_log("manual saves: world changed during disk load; old guest buffer no longer safe to access; verify gameplay");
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
    kz_log("manual saves: Mission Select routing enabled");
    probe_disk_world_tick_a = kz_func_table[(a - kz_text_begin) / 4];
    probe_disk_world_tick_b = kz_func_table[(b - kz_text_begin) / 4];
    kz_func_table[(a - kz_text_begin) / 4] = probe_disk_tick_a;
    kz_func_table[(b - kz_text_begin) / 4] = probe_disk_tick_b;
    kz_log("manual saves: disk restore update hooks installed");
    return true;
}
#endif
