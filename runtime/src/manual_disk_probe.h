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
// Index zero is reserved for a validation capture. Never write it to a slot.
static constexpr int stream_check_index=0;
static constexpr int verified_stream_read=3;
static u32 probe_address, probe_save_queue;
static u8 probe_save_entry[12];
static unsigned probe_settle_ticks;
static u64 probe_settle_start;
static thread_local u64 probe_enqueued;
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
static constexpr bool probe_disk_snapshot(const u8* d, size_t n) {
    if (!d || n < 64+4+136 || n > probe_disk_capacity || be(d,4)!=0xBC) return false;
    const auto* launch=d+64;
    const auto level=be(launch+80,2);
    return be(launch,4)==136 && be(launch+4,2)==0xbc && launch[6]==0xff &&
        launch[76]<128 && level>0 && level<0x8000;
}
// A streamed section can share an unlocked start node with the native
// checkpoint. Section IDs describe the path taken, not chapter menu indices.
static constexpr std::string_view probe_stream_section(std::string_view context) {
    if (!probe_context_ok(context)) return {};
    const auto name=context.substr(context.find('|')+1);
    // Only this restricted identifier may be passed to the mission script.
    if (name.size()<=8 || name.substr(0,8)!="Section_" ||
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")!=std::string_view::npos)
        return {};
    return name;
}
static constexpr bool probe_same_stream_mission(std::string_view current,std::string_view target) {
    return !probe_stream_section(current).empty() && !probe_stream_section(target).empty() &&
        current.substr(0,current.find('|'))==target.substr(0,target.find('|'));
}
// Call only after validating snapshot sizes. The list fills at most the 56
// bytes before the settings block. Refuse loops and ambiguous destinations.
static constexpr bool probe_stream_history(const u8* d) {
    const unsigned count=d[7];
    if (!count || count>56 || d[5]!=d[6] || d[5]!=d[64+77] || d[8+count-1]!=d[5]) return false;
    for (unsigned i=0;i<count;++i) {
        if (d[8+i]==0xff) return false;
        for (unsigned j=0;j<i;++j) if (d[8+i]==d[8+j]) return false;
    }
    return true;
}
static constexpr bool probe_same_anchor(const u8* a,const u8* b) {
    return a[4]==b[4] && a[64+76]==b[64+76] && be(a+64+80,2)==be(b+64+80,2);
}
static constexpr bool probe_stream_snapshots(const u8* seed,size_t seed_n,
                                             const u8* dest,size_t dest_n) {
    if (!probe_disk_snapshot(seed,seed_n) || !probe_disk_snapshot(dest,dest_n) ||
        !probe_same_anchor(seed,dest) || !probe_stream_history(seed) ||
        !probe_stream_history(dest) || seed[7]>=dest[7]) return false;
    for (unsigned i=0;i<seed[7];++i) if (seed[8+i]!=dest[8+i]) return false;
    return true;
}
static constexpr bool probe_stream_capture_allowed(std::string_view context,unsigned expected,
                                                    unsigned actual,const u8* seed,size_t seed_n,
                                                    const u8* live,size_t live_n) {
    return !probe_stream_section(context).empty() && expected>=1 && expected<=4 && expected==actual &&
        probe_stream_snapshots(seed,seed_n,live,live_n);
}
// A direct stream can omit intermediate sections. Accept the entire saved
// path or exactly the preserved prefix plus the verified destination.
static constexpr bool probe_verified_path(const u8* seed,size_t seed_n,const u8* dest,size_t dest_n,
                                          const u8* live,size_t live_n) {
    if (!probe_stream_snapshots(seed,seed_n,dest,dest_n) ||
        !probe_stream_snapshots(seed,seed_n,live,live_n) || live[5]!=dest[5]) return false;
    if (live[7]==seed[7]+1) return true;
    if (live[7]!=dest[7]) return false;
    for (unsigned i=seed[7];i<live[7];++i) if (live[8+i]!=dest[8+i]) return false;
    return true;
}
// For multi-section snapshots, matching counts and active IDs alone
// cannot distinguish different paths through the level.
static constexpr bool probe_matches_checkpoint(const u8* data,size_t n,const u8* checkpoint,size_t size) {
    if (!probe_disk_snapshot(checkpoint,size) || !probe_disk_snapshot(data,n)) return false;
    for (unsigned i=0;i<8;++i) if (data[i]!=checkpoint[i]) return false;
    if (data[7]<=1) return true;
    if (!probe_same_anchor(data,checkpoint) || !probe_stream_history(data) ||
        !probe_stream_history(checkpoint)) return false;
    for (unsigned i=0;i<data[7];++i) if (data[8+i]!=checkpoint[8+i]) return false;
    return true;
}
// Exercise the header rules in every build without booting a campaign.
static_assert(probe_same_stream_mission("SP_Mission_13|Section_City_Blocks","SP_Mission_13|Section_Courtyard_Battle"));
static_assert(probe_same_stream_mission("2|Section_A","2|Section_07_cable_cart"));
static_assert(!probe_same_stream_mission("SP_Mission_1|Section_A","SP_Mission_10|Section_B"));
static_assert(probe_stream_section("2|Section_").empty());
static_assert(probe_stream_section("2|Section_foo'").empty());
static_assert(probe_stream_section("2|Section_x.y").empty());
static_assert([] {
    u8 seed[204]={}, live[204]={}, dest[204]={};
    const auto init=[](u8* d,unsigned node,unsigned level) {
        d[3]=0xbc; d[67]=136; d[69]=0xbc; d[70]=0xff;
        d[140]=u8(node); d[144]=u8(level>>8); d[145]=u8(level);
    };
    const auto capture=[&] {
        return probe_stream_capture_allowed("SP_Mission_1|Section_Target",1,1,seed,sizeof seed,live,sizeof live);
    };
    const auto verified=[&] {
        return probe_verified_path(seed,sizeof seed,dest,sizeof dest,live,sizeof live);
    };
    // Original two-section regression.
    init(seed,5,202); init(live,5,202);
    seed[5]=seed[6]=seed[8]=seed[141]=4; seed[7]=1;
    live[5]=live[6]=live[9]=live[141]=5; live[7]=2; live[8]=4;
    if (!capture() || probe_stream_snapshots(live,sizeof live,seed,sizeof seed) ||
        probe_stream_snapshots(seed,sizeof seed,live,203) ||
        probe_stream_capture_allowed("1|Section_Target",1,2,seed,sizeof seed,live,sizeof live) ||
        probe_stream_capture_allowed("invalid",1,1,seed,sizeof seed,live,sizeof live)) return false;
    // Different mission, node, two-section seed, nonconsecutive IDs and
    // a longer destination reached directly or through the entire path.
    init(seed,12,307); init(live,12,307); init(dest,12,307);
    seed[7]=2; live[7]=3; dest[7]=4;
    seed[8]=live[8]=dest[8]=10; seed[9]=live[9]=dest[9]=4;
    dest[10]=18; dest[11]=dest[5]=dest[6]=dest[141]=live[10]=7;
    live[5]=live[6]=live[141]=7;
    if (!capture() || !verified()) return false;
    live[7]=4; live[10]=18; live[11]=7;
    if (!verified() || !probe_matches_checkpoint(dest,sizeof dest,live,sizeof live)) return false;
    live[10]=15; if (verified() || probe_matches_checkpoint(dest,sizeof dest,live,sizeof live)) return false;
    live[10]=10; if (capture()) return false;
    live[10]=18; live[8]=3; if (capture()) return false;
    live[8]=10; live[145]=201; if (capture()) return false;
    live[145]=51; live[140]=6; if (capture()) return false;
    live[140]=12; live[141]=4; if (capture()) return false;
    live[141]=7; live[7]=57; if (capture()) return false;
    live[7]=0; return !capture();
}());
// A fresh Mission Select checkpoint may only list the destination.
// The caller already checked the exact live mission, section and difficulty.
// Keep the stricter comparison for save capture.
static bool probe_restore_compatible(const u8* data,size_t n,const u8* checkpoint,size_t size) {
    if (probe_matches_checkpoint(data,n,checkpoint,size)) return true;
    if (!probe_disk_snapshot(data,n) || !probe_disk_snapshot(checkpoint,size)) return false;
    return probe_stream_history(data) && probe_stream_history(checkpoint) &&
        (data[7]==1 || checkpoint[7]==1) && !memcmp(data,checkpoint,7) &&
        be(data+64+80,2)==be(checkpoint+64+80,2) &&
        !memcmp(data+64+72,checkpoint+64+72,4);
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
static std::mutex probe_slot_mutex;
// Bind destructive actions to the file shown by the picker, including its
// profile. A damaged save need not have a valid header or checksum to do this.
struct ProbeSlotFile {
    std::filesystem::path path;
    u64 device=0, id=0, size=0, modified=0, changed=0;
    // Moving a file changes its path and change time. Check the other fields
    // again after a move to catch a replacement during the operation.
    bool same_file(const ProbeSlotFile& other) const {
        return !path.empty() && !other.path.empty() && device==other.device &&
            id==other.id && size==other.size && modified==other.modified;
    }
    bool matches(const ProbeSlotFile& other) const {
        return path==other.path && changed==other.changed && same_file(other);
    }
};
#ifdef _WIN32
static ProbeSlotFile probe_slot_info(const std::filesystem::path& path,HANDLE file) {
    BY_HANDLE_FILE_INFORMATION info{};
    FILE_BASIC_INFO basic{};
    if (!GetFileInformationByHandle(file,&info) ||
        !GetFileInformationByHandleEx(file,FileBasicInfo,&basic,sizeof basic) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return {};
    return {path,info.dwVolumeSerialNumber,((u64)info.nFileIndexHigh<<32)|info.nFileIndexLow,
        ((u64)info.nFileSizeHigh<<32)|info.nFileSizeLow,
        ((u64)info.ftLastWriteTime.dwHighDateTime<<32)|info.ftLastWriteTime.dwLowDateTime,
        (u64)basic.ChangeTime.QuadPart};
}
static ProbeSlotFile probe_slot_file(const std::filesystem::path& path) {
    HANDLE file=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if (file==INVALID_HANDLE_VALUE) return {};
    const auto target=probe_slot_info(path,file);
    CloseHandle(file);
    return target;
}
static bool probe_remove_file(const std::filesystem::path& path,const ProbeSlotFile& target) {
    // Delete through the checked handle. Do not reopen by name after checking.
    HANDLE file=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES|DELETE,FILE_SHARE_READ,
        nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if (file==INVALID_HANDLE_VALUE) return false;
    FILE_DISPOSITION_INFO disposition{TRUE};
    const bool ok=target.matches(probe_slot_info(path,file)) &&
        SetFileInformationByHandle(file,FileDispositionInfo,&disposition,sizeof disposition);
    CloseHandle(file);
    return ok;
}
#else
static ProbeSlotFile probe_slot_file(const std::filesystem::path& path) {
    struct stat s{};
    if (lstat(path.c_str(),&s) || !S_ISREG(s.st_mode)) return {};
    return {path,(u64)s.st_dev,(u64)s.st_ino,(u64)s.st_size,
        (u64)s.st_mtim.tv_sec*1000000000ull+s.st_mtim.tv_nsec,
        (u64)s.st_ctim.tv_sec*1000000000ull+s.st_ctim.tv_nsec};
}
static bool probe_remove_file(const std::filesystem::path& path,const ProbeSlotFile& target) {
    if (!target.matches(probe_slot_file(path))) return false;
    // Linux has no unlink-by-handle. Move aside without overwriting anything
    // and verify what actually moved before unlinking it, never the live slot.
    auto staged=path;
    staged+=".deleting";
    if (renameat2(AT_FDCWD,path.c_str(),AT_FDCWD,staged.c_str(),RENAME_NOREPLACE)) return false;
    if (target.same_file(probe_slot_file(staged)) && !unlink(staged.c_str())) return true;
    if (renameat2(AT_FDCWD,staged.c_str(),AT_FDCWD,path.c_str(),RENAME_NOREPLACE))
        kz_log("manual saves: could not restore slot after cancelled deletion, check %s",staged.c_str());
    return false;
}
#endif
// Protect the numbered slot across the delay between leaving pause and
// receiving the snapshot. F5 deliberately replaces only the quicksave.
static std::filesystem::path probe_write_path;
static ProbeSlotFile probe_write_target; // no file when saving to an empty slot
static bool probe_move_new(const std::filesystem::path& from,const std::filesystem::path& to) {
#ifdef _WIN32
    return MoveFileExW(from.c_str(),to.c_str(),MOVEFILE_WRITE_THROUGH)!=0;
#else
    return !renameat2(AT_FDCWD,from.c_str(),AT_FDCWD,to.c_str(),RENAME_NOREPLACE);
#endif
}
static bool probe_commit_numbered(const std::filesystem::path& path,const std::vector<u8>& data) {
    if (path!=probe_write_path) return false;
    auto staging=path;
    staging+=".writing";
    std::error_code ec;
    // Only use our own staging directory. Leave any prior recovery files alone.
    if (!std::filesystem::create_directory(staging,ec)) return false;
    const auto next=staging/"next", previous=staging/"previous";
    bool ok=false;
    if (replace_file(next,data.data(),data.size())) {
        if (probe_write_target.path.empty()) {
            ok=probe_move_new(next,path);
        } else if (probe_write_target.matches(probe_slot_file(path)) && probe_move_new(path,previous)) {
            // Every move refuses to replace a file. If sync wins the final
            // race, preserve both the live file and the prior slot.
            ok=probe_write_target.same_file(probe_slot_file(previous)) && probe_move_new(next,path);
            if (ok) std::filesystem::remove(previous,ec);
            else if (!probe_move_new(previous,path))
                kz_log("manual saves: slot changed during write, previous file retained in .writing/previous");
        }
    }
    if (!ok) {
        std::filesystem::remove(next,ec);
        std::filesystem::remove(staging/"next.tmp",ec);
    }
    std::filesystem::remove(staging,ec);
    return ok;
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
    std::lock_guard<std::mutex> lock(probe_slot_mutex);
    std::error_code ec; const auto path=probe_path(index);
    std::filesystem::create_directories(path.parent_path(),ec);
    if (ec) return false;
    if (index==quick_slot) return replace_file(path,d.data(),d.size());
    return probe_commit_numbered(path,d);
}
// First character encodes availability for the native menu. No save bytes
// or unchecked strings are interpreted as menu markup or Lua.
static std::string probe_row(int index) {
    const std::string prefix=index==quick_slot ? "QUICK - " : std::to_string(index)+". ";
    std::error_code ec;
    const auto status=std::filesystem::symlink_status(probe_path(index),ec);
    if (status.type()==std::filesystem::file_type::not_found) return "E"+prefix+"EMPTY";
    if (ec || !std::filesystem::is_regular_file(status)) return "!"+prefix+"UNAVAILABLE";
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
static const char* probe_manager_blocker(u32 m) {
    if (!probe_disk_range(m,0x44) || ld32(P(m))!=0x00F39640) return "manager unavailable";
    // Native restore starts in state 1 and consumes the buffer in state 2.
    // File I/O and the queue can already be empty while the reader is active.
    const u32 state=ld32(P(m+4));
    if (state==1 || state==2) return "native restore";
    if (ld32(P(m+8))) return "native queue";
    if (ld32(P(m+0x30)) || ld32(P(m+0x2C))) return "native file I/O";
    return nullptr;
}
static bool probe_manager_idle(u32 m) { return !probe_manager_blocker(m); }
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
// CampaignLobby is a front-end page. Its profile and world may still
// describe the last mission. Never use this check for live slot writes.
static bool probe_frontend_allowed() {
    return manual_probe_installed && !in_match && !net_online() && !kz3_split();
}
// Pausing cancels queued hotkeys. A movie also invalidates a pending
// slot save. Never disturb an in-flight capture or a routed restore.
static constexpr bool manual_cancel_on_interrupt(int request,bool film) {
    return request==quick_save_request || request==quick_load_request ||
        (film && request==menu_save_request);
}
static_assert(manual_cancel_on_interrupt(quick_save_request,false));
static_assert(manual_cancel_on_interrupt(quick_save_request,true));
static_assert(manual_cancel_on_interrupt(quick_load_request,true));
static_assert(!manual_cancel_on_interrupt(menu_save_request,false));
static_assert(manual_cancel_on_interrupt(menu_save_request,true));
static_assert(!manual_cancel_on_interrupt(routed_load_request,true));
static_assert(!manual_cancel_on_interrupt(stream_wait_request,true));
static_assert(!manual_cancel_on_interrupt(stream_checked_request,true));
static void manual_cancel_unstarted(bool film) {
    quick_edge.store(0);
    int request=manual_probe_request.load();
    if (!manual_cancel_on_interrupt(request,film) ||
        !manual_probe_request.compare_exchange_strong(request,0)) return;
    rsx::show_manual_notice(request==quick_save_request ? rsx::QuickSaveCancelled :
        request==quick_load_request ? rsx::QuickLoadCancelled : rsx::SaveFailed);
    kz_log("manual saves: %s cancelled (%s)",request==quick_save_request ? "quick save" :
        request==quick_load_request ? "quick load" : "save",film ? "movie started" : "menu opened");
}
static void manual_leave_play(bool main_menu) {
    manual_gameplay_allowed=false;
    manual_keys_visible=false;
    manual_cover_paused=false;
    manual_soldier_world=0;
    quick_edge=0;
    manual_probe_request=0;
    manual_probe_disk_pending=0;
    manual_probe_world=0;
    manual_probe_since=0;
    probe_skip_once=false;
    rsx::show_manual_notice(rsx::ClearManualNotices);
    if (main_menu && probe_route.load()==ManualRoute::Returning &&
        GetTickCount64()<=probe_until.load() && probe_frontend_allowed()) return;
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
// Capture the selected slot before leaving the menu or queuing F8. The
// scripting thread checks these bytes again when it can dispatch the read.
static std::string probe_target_context;
static bool probe_select_load(int index,const ProbeSlotFile* shown=nullptr) {
    const auto path=probe_path(index);
    const auto current=probe_slot_file(path);
    if (current.path.empty() || (shown && !shown->path.empty() && !shown->matches(current))) return false;
    return probe_disk_read(index,probe_target,probe_target_context) && current.matches(probe_slot_file(path));
}
static bool probe_begin(int index, ManualRoute stage) {
    if (!probe_launch_ok(probe_target)) {
        rsx::show_manual_notice(rsx::LoadCancelled);
        return false;
    }
    manual_selected_slot=index;
    rsx::show_manual_notice(rsx::ClearLoadNotice);
    probe_stage(stage,30000);
    kz_log("manual saves: routing to %s difficulty %u",probe_target_context.c_str(),(unsigned)probe_target[61]);
    return true;
}
// Native deserializer at 0x4DA964 copies settings byte 0x48 to the
// SetStartNodeNumber field (+0x34). The round array begins at 0x4C.
// Use the campaign menu to start it, without touching the Continue record.
static std::string probe_menu(PPUContext& ctx,const char* op) {
    if (!manual_probe_installed) return "0";
    const bool lobby=*op=='@';
    if (lobby) ++op;
    const bool frontend=lobby || !strcmp(op,"lobby") || !strcmp(op,"launch") ||
        !strcmp(op,"return") || (probe_route.load()==ManualRoute::Armed &&
        (!strcmp(op,"level") || !strcmp(op,"node") || !strcmp(op,"difficulty") ||
         !strcmp(op,"started") || !strcmp(op,"failed")));
    const auto mode=frontend ? (probe_frontend_allowed() ? ManualMode::Transition : ManualMode::Blocked)
                             : manual_mode();
    if (!strcmp(op,"lobby"))
        kz_log("manual saves: campaign load row %s (match %d online %d split %d)",
            mode==ManualMode::Blocked ? "blocked" : "enabled", (int)in_match.load(),
            (int)net_online(), (int)kz3_split());
    if (mode==ManualMode::Blocked) {
        manual_leave_play(false);
        return "0";
    }
    if (!strcmp(op,"lobby")) return "1";
    if (!frontend && mode!=ManualMode::Solo && strcmp(op,"early") &&
        strcmp(op,"basic") && strcmp(op,"skip") && probe_route.load()!=ManualRoute::Armed) {
        return "0";
    }
    if (!strcmp(op,"keys")) return mode==ManualMode::Solo ? "1" : "0";
    if (!strcmp(op,"savekey") || !strcmp(op,"loadkey")) {
        const int key=kbm_binding(*op=='s' ? A_QUICK_SAVE : A_QUICK_LOAD);
        return key ? kbm_key_name(key) : "UNBOUND";
    }
    const auto stage=probe_stage_now();
    if (!strcmp(op,"visible") || !strcmp(op,"return")) manual_cancel_unstarted(false);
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
        manual_cover_paused=manual_cover_until.load()>GetTickCount64();
        return manual_probe_solo(ctx,false) ? "1":"0";
    }
    if (!strcmp(op,"resume")) {
        manual_cover_paused=false;
        return "1";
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
    if (stage==ManualRoute::Armed && probe_launch_ok(probe_target)) {
        const auto* launch=probe_target.data()+probe_disk_header+64;
        const unsigned level=(unsigned)be(launch+80,2), node=launch[76];
        if (!strcmp(op,"level")) return std::to_string(level);
        if (!strcmp(op,"node")) return std::to_string(node);
        if (!strcmp(op,"difficulty")) return std::to_string(probe_target[61]);
        if (!strcmp(op,"started")) {
            manual_soldier_world.store(0);
            kz_log("manual saves: selected campaign level %u base node %u difficulty code %u",level,node,(unsigned)probe_target[61]);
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
        static ProbeSlotFile displayed[quick_slot], selected;
        if (verb=="row" || (verb=="deleterow" && !lobby)) {
            std::lock_guard<std::mutex> lock(probe_slot_mutex);
            selected={};
            auto& file=displayed[index-1];
            file=probe_slot_file(probe_path(index));
            const auto row=probe_row(index);
            display_state[index-1]=row[0];
            if (verb=="deleterow" && file.path.empty() && row[0]!='E') display_state[index-1]='!';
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
        if (verb=="deletestate" && !lobby) {
            std::lock_guard<std::mutex> lock(probe_slot_mutex);
            selected={};
            const auto& file=displayed[index-1];
            if (!file.matches(probe_slot_file(probe_path(index)))) {
                rsx::show_manual_notice(rsx::DeleteFailed);
                return "!";
            }
            selected=file;
            return probe_row(index).substr(0,1);
        }
        kz_log("manual saves: %s requested",op);
        if (lobby) {
            if (verb!="campaign") return "0";
            if (!probe_select_load(index,&displayed[index-1])) {
                rsx::show_manual_notice(rsx::LoadCancelled);
                return "0";
            }
            return probe_begin(index,ManualRoute::Lobby) ? "1":"0";
        }
        if (verb=="campaign") return "0";
        if (index==quick_slot && verb!="load" && verb!="delete") return "0";
        if (!manual_probe_solo(ctx) || !manual_player_ready()) return "0";
        if (verb=="delete") {
            std::lock_guard<std::mutex> lock(probe_slot_mutex);
            const bool ok=probe_remove_file(probe_path(index),selected);
            selected={};
            kz_log("manual saves: delete slot %d result %d",index,(int)ok);
            rsx::show_manual_notice(ok ? rsx::SlotDeleted : rsx::DeleteFailed);
            return "0";
        }
        const int action=verb=="load" ? 2 : (verb=="save" || verb=="replace") ? menu_save_request : 0;
        if (!action) return "0";
        if (action==menu_save_request) {
            std::lock_guard<std::mutex> lock(probe_slot_mutex);
            const auto path=probe_path(index);
            const auto& shown=displayed[index-1];
            if (verb=="replace" ? !shown.matches(probe_slot_file(path)) : probe_row(index)[0]!='E') {
                rsx::show_manual_notice(rsx::SaveFailed);
                return "0";
            }
            probe_write_path=path;
            probe_write_target=verb=="replace" ? shown : ProbeSlotFile{};
        } else if (!probe_select_load(index,&displayed[index-1])) {
            rsx::show_manual_notice(rsx::LoadCancelled);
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
        probe_restore_compatible(probe_loaded.data()+probe_disk_header,probe_loaded.size()-probe_disk_header,P(at),n);
}
static bool probe_prepare_capture(u32 manager) {
    if (!probe_manager_idle(manager)) return false;
    probe_save_queue=0;
    probe_settle_ticks=0;
    probe_settle_start=0;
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
// The script returning "queued" confirms only that Lua ran. A save must
// produce a snapshot immediately or leave one identifiable queue entry.
// Never wait for an arbitrary later change to the checkpoint buffer.
static bool probe_capture_buffer(u32 world) {
    const u32 m=world+0x17C;
    return world && manual_probe_game()==world && probe_disk_range(m,0x44) &&
        ld32(P(m))==0x00F39640 && ld32(P(m+0x34))==probe_address &&
        probe_disk_range(probe_address,probe_disk_capacity) && !probe_previous.empty() &&
        !ld32(P(m+0x2c)) && !ld32(P(m+0x30));
}
static bool probe_unmodified(u32 m) {
    return ld32(P(m+0x38))==probe_previous.size() &&
        !memcmp(probe_previous.data(),P(probe_address),probe_previous.size());
}
// Require the slot originally selected and its original launch settings.
static bool probe_stream_pair(u32 manager) {
    const u32 at=ld32(P(manager+0x34)), n=ld32(P(manager+0x38));
    return !probe_stream_section(probe_target_context).empty() && probe_loaded==probe_target &&
        probe_launch_ok(probe_loaded) && probe_disk_range(at,probe_disk_capacity) &&
        probe_active_difficulty()==probe_loaded[61] &&
        probe_stream_snapshots(P(at),n,probe_loaded.data()+probe_disk_header,
                               probe_loaded.size()-probe_disk_header);
}
static bool probe_stream_seed_intact(u32 world) {
    const u32 m=world+0x17C;
    // The native reader can own an I/O handle here. Its own readiness
    // check runs before this comparison in probe_disk_tick.
    return world && manual_probe_game()==world && probe_disk_range(m,0x44) &&
        ld32(P(m))==0x00F39640 && ld32(P(m+0x34))==probe_address &&
        probe_disk_range(probe_address,probe_disk_capacity) && !probe_previous.empty() &&
        probe_unmodified(m) && probe_stream_pair(m);
}
static bool probe_same_save(u32 m) {
    return ld32(P(m+8))==1 && ld32(P(m+12))==probe_save_queue &&
        probe_disk_range(probe_save_queue,sizeof probe_save_entry) &&
        !memcmp(P(probe_save_queue),probe_save_entry,sizeof probe_save_entry);
}
// Check the exact entry on entry to the native update. The engine may
// advance the record in place during that call. Only carry its new bytes
// forward while the same single save remains in the same storage.
static bool probe_advance_save(u32 m) {
    if (probe_same_save(m)) return true;
    const u32 queue=ld32(P(m+12));
    if (!probe_save_queue || ld32(P(m+8))!=1 || queue!=probe_save_queue ||
        !probe_disk_range(queue,sizeof probe_save_entry)) {
        kz_log("manual saves: queue storage changed %08X -> %08X",probe_save_queue,queue);
        return false;
    }
    const u32 phase=ld32(P(queue)), flag=P(queue+4)[0];
    unsigned mask=0;
    for (unsigned i=0; i<sizeof probe_save_entry; ++i)
        if (P(queue)[i]!=probe_save_entry[i]) mask|=1u<<i;
    kz_log("manual saves: native queue update phase %u -> %u flag %u changed bytes %03X manager %u snapshot changed %d",
        (unsigned)be(probe_save_entry,4),phase,flag,mask,ld32(P(m+4)),(int)!probe_unmodified(m));
    if (phase>2 || flag || ld32(P(m+4))==1 || ld32(P(m+4))==2) return false;
    memcpy(probe_save_entry,P(queue),sizeof probe_save_entry);
    return true;
}
static void probe_fail_capture(const char* reason="manager unavailable") {
    int saving=1;
    if (manual_probe_disk_pending.compare_exchange_strong(saving,0)) {
        if (probe_index.load()==stream_check_index) {
            manual_cover_until=0;
            rsx::show_manual_notice(rsx::LoadCancelled);
        } else rsx::show_manual_notice(rsx::SaveFailed);
        kz_log("manual saves: capture stopped: %s (settle ticks %u)",reason,probe_settle_ticks);
    }
}
// A verified queue entry can be consumed before serialization finishes.
// Permit only a few consecutive updates of the same idle manager. Never
// adopt a second queue entry or wait for a later checkpoint indefinitely.
static bool probe_settle_expired() {
    return probe_settle_ticks && (probe_settle_ticks>6 ||
        GetTickCount64()-probe_settle_start>250);
}
static void probe_finish_capture(PPUContext& ctx,u32 world,bool dispatch,bool updated=false) {
    if (manual_probe_disk_pending.load()!=1) return;
    if (!probe_capture_buffer(world)) { probe_fail_capture("buffer or file activity"); return; }
    const u32 m=world+0x17C, at=probe_address;
    const u32 count=ld32(P(m+8));
    if (dispatch) kz_log("manual saves: dispatch queue %u state %u",count,ld32(P(m+4)));
    if (count) {
        if (probe_settle_ticks || count!=1) { probe_fail_capture("competing queue"); return; }
        if (dispatch) {
            const u32 queue=ld32(P(m+12));
            if (!probe_disk_range(queue,sizeof probe_save_entry) || ld32(P(queue))>2 || P(queue+4)[0]) {
                probe_fail_capture("unexpected queue entry"); return;
            }
            probe_save_queue=queue;
            memcpy(probe_save_entry,P(queue),sizeof probe_save_entry);
            ++probe_enqueued;
        }
        if (!(updated ? probe_advance_save(m) : probe_same_save(m))) {
            probe_fail_capture("queue identity or state changed"); return;
        }
        if (probe_unmodified(m)) return;
    } else {
        if (probe_settle_expired()) { probe_fail_capture("snapshot deadline"); return; }
        if (!probe_manager_idle(m)) { probe_fail_capture("native reader active"); return; }
        if (probe_unmodified(m)) {
            if (dispatch || !probe_save_queue) {
                probe_fail_capture("no owned request or manager busy"); return;
            }
            if (!probe_settle_ticks) {
                probe_settle_start=GetTickCount64();
                kz_log("manual saves: native request consumed, awaiting snapshot");
            }
            ++probe_settle_ticks;
            return;
        }
    }
    const u32 n=ld32(P(m+0x38)), old_n=(u32)probe_previous.size();
    std::vector<u8> data;
    const bool checking=probe_index.load()==stream_check_index;
    const bool verified=checking && probe_loaded.size()>probe_disk_header &&
        probe_verified_path(probe_previous.data(),old_n,probe_loaded.data()+probe_disk_header,
                            probe_loaded.size()-probe_disk_header,P(at),n);
    if (checking) kz_log("manual saves: streamed snapshot bytes %u active %u count %u compatible %d",
        n,n>=8 ? unsigned(P(at)[5]):0u,n>=8 ? unsigned(P(at)[7]):0u,int(verified));
    else if (probe_matches_checkpoint(P(at),n,probe_previous.data(),old_n)) {
        data.assign(P(at),P(at)+n);
    } else if (probe_stream_capture_allowed(probe_context,probe_difficulty_code,probe_active_difficulty(),
                                             probe_previous.data(),old_n,P(at),n)) {
        data.assign(P(at),P(at)+n);
        kz_log("manual saves: accepted streamed capture %s, level %u node %u, checkpoint %u -> active %u",
            probe_context.c_str(),unsigned(be(P(at)+144,2)),unsigned(P(at)[140]),
            unsigned(probe_previous[5]),unsigned(P(at)[5]));
    } else {
        kz_log("manual saves: capture header rejected, checkpoint active %u count %u, snapshot valid %d active %u count %u",
            unsigned(probe_previous[5]),unsigned(probe_previous[7]),int(probe_disk_snapshot(P(at),n)),
            n>=8 ? unsigned(P(at)[5]):0u,n>=8 ? unsigned(P(at)[7]):0u);
    }
    memcpy(P(at),probe_previous.data(),old_n);
    st32(P(m+0x38),old_n);
    // A callback may change modes. Restore the checkpoint before checking
    // whether the original player still owns this manual save.
    if (manual_probe_disk_pending.load()!=1 || manual_probe_world.load()!=world ||
        !manual_probe_solo(ctx,false)) {
        manual_leave_play(false);
        return;
    }
    const int index=probe_index.load();
    if (checking || index==stream_check_index) {
        if (verified && probe_stream_seed_intact(world)) {
            manual_probe_since=GetTickCount64();
            manual_probe_request=stream_checked_request;
        } else {
            manual_cover_until=0;
            rsx::show_manual_notice(rsx::LoadCancelled);
        }
        manual_probe_disk_pending=0;
        return;
    }
    const bool ok=!data.empty() && probe_write(index,data);
    if (!ok && !data.empty()) kz_log("manual saves: slot %d write failed after capture validation",index);
    rsx::show_manual_notice(ok ? (index==quick_slot ? rsx::QuickSaveComplete : index) : rsx::SaveFailed);
    kz_log("manual saves: slot %d %s, %u bytes, %s, previous checkpoint buffer restored",
        index,ok?"written":"capture failed",n,probe_context.c_str());
    manual_probe_disk_pending=0;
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
    if (nested) { orig(ctx,base); return; }
    if (!pending) {
        last_state=~0u;
        // CreateSaveGame can run inside this update. Observe consumption
        // here too, before a later update can start another checkpoint.
        const auto before=probe_enqueued;
        orig(ctx,base);
        if (before!=probe_enqueued && manual_probe_disk_pending.load()==1)
            probe_finish_capture(ctx,manual_probe_world.load(),false,true);
        return;
    }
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
        if (pending==1) probe_fail_capture();
        orig(ctx, base); return;
    }
    const u32 before_state = ld32(P(manager + 4));
    if (before_state != last_state) { last_state = before_state; kz_log("manual saves: disk load native state %u", before_state); }
    if (pending==1) {
        if (!probe_capture_buffer(world) || !probe_save_queue || probe_settle_expired()) {
            probe_fail_capture("pre-update buffer, ownership or deadline");
            orig(ctx,base); return;
        }
        const bool queued=ld32(P(manager+8))!=0;
        if (queued && (probe_settle_ticks || !probe_same_save(manager))) {
            probe_fail_capture("pre-update queue changed");
            orig(ctx,base); return;
        }
        if (!probe_unmodified(manager)) {
            probe_finish_capture(ctx,world,false);
            orig(ctx,base); return;
        }
        if (!queued && !probe_settle_ticks) {
            // Do not let another request take the place of a consumed one.
            probe_settle_start=GetTickCount64();
            probe_settle_ticks=1;
        }
        if (!queued && !probe_manager_idle(manager)) {
            probe_fail_capture("native reader active");
            orig(ctx,base); return;
        }
        nested=true; orig(ctx,base); nested=false;
        probe_finish_capture(ctx,world,false,queued);
        return;
    }
    if (before_state != 2) { orig(ctx, base); return; }
    const u32 io = ld32(P(manager + 0x30));
    if (io && (!guest_mapped(io) || P(io)[0])) { orig(ctx, base); return; }
    const u32 at = ld32(P(manager + 0x34)), old_n = ld32(P(manager + 0x38));
    const auto& slot=probe_loaded;
    if (slot.size() < probe_disk_header+64 || !probe_disk_range(at, probe_disk_capacity) ||
        !(pending==verified_stream_read ? probe_stream_seed_intact(world) :
          probe_restore_compatible(slot.data()+probe_disk_header,slot.size()-probe_disk_header,P(at),old_n))) {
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
            // A paused restore still finishes. Do not revive a full timeout
            // on resume just because the menu temporarily hid the cover.
            const auto now=GetTickCount64();
            if (manual_cover_until.load()>now) manual_cover_until=now+350;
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
