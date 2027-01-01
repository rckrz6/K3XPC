#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "host.h"
#include "../../runtime/src/gcm.h"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#ifndef _WIN32
void display_frame_done(double) {}
#include <sys/mman.h>
#include <unistd.h>
void winlite_watch_pages(void* base, size_t n); void winlite_pages_are(void* p, size_t n, DWORD protect);
#endif
bool display_dead(int) { return false; } // the tests have no screen to follow
u8* g_mem, * g_video; unsigned short host_io[512];
void kz_log(const char* f, ...) { static bool quiet = [] { const char* e = getenv("QUIET"); return e && *e == '1'; }(); if (quiet) return; va_list v; va_start(v, f); vfprintf(stderr, f, v); va_end(v); fputc('\n', stderr); }
[[noreturn]] void kz_fatal(PPUContext*, const char* f, ...) { va_list v; va_start(v, f); fputs("FATAL: ", stderr); vfprintf(stderr, f, v); va_end(v); fputc('\n', stderr); fflush(nullptr); TerminateProcess(GetCurrentProcess(), 3); for (;;); }
[[noreturn]] void kz_end(int code) { fflush(nullptr); TerminateProcess(GetCurrentProcess(), code); for (;;); }
void kz_log_flush() {}
u32 gcm_io_to_ea(u32 io) { unsigned short e = io >> 20 < 512 ? host_io[io >> 20] : 0xFFFF; return e == 0xFFFF ? 0 : (u32)e << 20 | (io & 0xFFFFF); }
u32 gcm_local(u32 o) { return 0xC0000000 + o; }
u32 gcm_report_ea(u32 dma, u32 o) { if (dma == 0x66626660) return 0xE0001400 + o; return gcm_io_to_ea(o); }
bool pace_on() { return false; } u64 pace_due(u64, u64 ready) { return ready; } void pace_note(u32, u64) {} u64 pace_flip_shows() { return 0; } // pacing.cpp
u64 gcm_time_ns() { LARGE_INTEGER f, t; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t); return (u64)(t.QuadPart * 1e9 / f.QuadPart); }
static std::pair<u32, u32> live[] = { { 0xC0000000, 0x0F900000 }, { 0x20000000, 64 << 20 }, { 0xE0000000, 0x40000 } };
void host_init() {
    // The video memory has two views, as in the game (runtime.cpp, mem_init); KZ_LOCAL_VIEW=0: one
#ifdef _WIN32
    HMODULE k = GetModuleHandleW(L"kernelbase.dll"); auto alloc2 = (decltype(&VirtualAlloc2))GetProcAddress(k, "VirtualAlloc2"); auto map3 = (decltype(&MapViewOfFile3))GetProcAddress(k, "MapViewOfFile3"); const char* e = getenv("KZ_LOCAL_VIEW");
    if (const u32 at = live[0].first, n = live[0].second; alloc2 && map3 && !(e && *e == '0')) {
        const u64 all = (1ull << 32) + 0x10000; g_mem = (u8*)alloc2(nullptr, nullptr, all, MEM_RESERVE | MEM_RESERVE_PLACEHOLDER, PAGE_NOACCESS, nullptr, 0); HANDLE h = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, n, nullptr);
        VirtualFree(g_mem, at, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER); VirtualFree(g_mem + at, n, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER); g_video = (u8*)MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, n);
        if (!g_video || !map3(h, nullptr, g_mem + at, 0, n, MEM_REPLACE_PLACEHOLDER, PAGE_READWRITE, nullptr, 0) || !alloc2(nullptr, g_mem, at, MEM_RESERVE | MEM_REPLACE_PLACEHOLDER, PAGE_READWRITE, nullptr, 0) || !alloc2(nullptr, g_mem + at + n, all - at - n, MEM_RESERVE | MEM_REPLACE_PLACEHOLDER, PAGE_READWRITE, nullptr, 0)) kz_fatal(nullptr, "no video memory");
    } else g_mem = (u8*)VirtualAlloc(nullptr, (1ull << 32) + 0x10000, MEM_RESERVE, PAGE_READWRITE);
#else
    g_mem = (u8*)VirtualAlloc(nullptr, (1ull << 32) + 0x10000, MEM_RESERVE, PAGE_READWRITE); winlite_watch_pages(g_mem, (1ull << 32) + 0x10000); const char* e = getenv("KZ_LOCAL_VIEW");
    if (const u32 at = live[0].first, n = live[0].second; !(e && *e == '0')) { const int f = memfd_create("video", MFD_CLOEXEC); if (f < 0 || ftruncate(f, n)) kz_fatal(nullptr, "no video memory");
        g_video = (u8*)mmap(nullptr, n, PROT_READ | PROT_WRITE, MAP_SHARED, f, 0); if (g_video == MAP_FAILED || mmap(g_mem + at, n, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, f, 0) == MAP_FAILED) kz_fatal(nullptr, "no video memory"); close(f); winlite_pages_are(g_mem + at, n, PAGE_READWRITE); }
#endif
    for (auto [a, n] : live) if (!(g_video && a == live[0].first) && !VirtualAlloc(g_mem + a, n, MEM_COMMIT, PAGE_READWRITE)) kz_fatal(nullptr, "no memory");
    for (u32 i = 0; i < 512; i++) host_io[i] = i < 64 ? (unsigned short)(0x200 + i) : 0xFFFF;
}
#ifndef HOST_CAPTURE
bool rsx_capturing() { return false; }
void rsx_capture_memory(u32, u32) {}
#endif
void mem_commit(u32 a, u32 n) { if (!VirtualAlloc(g_mem + a, n, MEM_COMMIT, PAGE_READWRITE)) kz_fatal(nullptr, "no memory at %08X", a); }
#include "../../runtime/src/port_settings.h"
PortSettings port_settings() { return {}; }
#include <filesystem>
std::filesystem::path fs_disc_root() { return {}; }
float picture_shape() { return 16 / 9.f; }
void timeline(const char*, u32, u32) {}
void thread_critical() {} void thread_role(char) {} // placement.cpp: no game threads here
int pad_prompt_mode() { return 0; }
u64 host_flips; u64 gcm_flips() { return host_flips; }                 // counted by whoever sends the flips (tools/rsxreplay): KZ_GPU_PASSES divides by them
void display_window(void*) {}
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
bool manual_restore_cover() { return false; }
#endif
// no trophies here: the thread that paints their pop-ups waits for ever
#include "../../runtime/src/trophy.h"
bool trophy_wait_notice(TrophyNotice&, unsigned) { Sleep(INFINITE); return false; }
int trophy_count() { return 0; } bool trophy_complete(int) { return false; } std::vector<unsigned char> trophy_icon(int) { return {}; }

std::atomic<bool> in_match{ false }; // port_settings.cpp has it in the game; the detailed counter in vk.cpp asks

// hdr.cpp and warm.cpp: no settings (HDR off unless KZ_HDR says otherwise) and no archive here
int gfx_get(int) { return 0; }
u64 fs_archive_quiet_ms() { return ~0ull; }
std::filesystem::path fs_dlc(int) { return {}; } // no map packs in the tests
bool movie_start_films() { return false; } double cpu_late() { return 0; } u64 thread_main_cycles() { return 0; } // for warm.cpp and the long frames of state.cpp
int stereo_layout() { return 0; } bool kz3_menu_visible() { return false; } bool kz3_in_game() { return false; } // the game's 3D and its pointer
std::atomic<int> kz_ab{ 0 };
