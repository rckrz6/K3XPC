// See launcher.h. Drawn with Direct2D and DirectWrite in the manner of Killzone 3's own menus on the PS3: a red hologram on black, scan lines, a list on the left whose chosen entry glows between brackets.
// Every shape is K3XPC's own; the lettering is the project's (runtime/res/k3xpc_title.png), and the game's picture behind it all is the player's own (PIC1 from their PS3_GAME folder, read at run time,
// never shipped). Everything is laid out on a 1280x720 page and scaled to the window. Keyboard, mouse or controller.
#include "launcher.h"
#include "game_build.h"
#include "runtime.h"
#include "updater.h"
#include "iso.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <shellapi.h>
#include <xinput.h>
#include "sdl_pad.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include "films3d.h"
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "xinput.lib")

namespace fs = std::filesystem;

namespace {
template <class T> struct Com { T* p = nullptr; Com() = default; Com(const Com&) = delete; Com(Com&& o) noexcept : p(o.p) { o.p = nullptr; }
    Com& operator=(Com&& o) noexcept { if (this != &o) { if (p) p->Release(); p = o.p; o.p = nullptr; } return *this; } ~Com() { if (p) p->Release(); } T* operator->() const { return p; } T** put() { if (p) { p->Release(); p = nullptr; } return &p; } operator T*() const { return p; } };

constexpr char SYSTEM[] = "Windows"; // what opens the .iso
#include "launcher_data.inc"

// CHOOSE FOLDER: another folder to look in for the game and the updates, kept in k3xpc.cfg. Choosing K3XPC's own folder goes back to it.
bool pick_data_folder(HWND owner) {
    IFileOpenDialog* d = nullptr; if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return false;
    DWORD o = 0; d->GetOptions(&o); d->SetOptions(o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST); d->SetTitle(L"Choose the folder with the game and update 1.14");
    IShellItem* start = nullptr; std::error_code ec; if (fs::is_directory(data_folder, ec) && SUCCEEDED(SHCreateItemFromParsingName(data_folder.c_str(), nullptr, IID_PPV_ARGS(&start)))) { d->SetFolder(start); start->Release(); }
    bool ok = false; IShellItem* r = nullptr; wchar_t* p = nullptr;
    if (SUCCEEDED(d->Show(owner)) && SUCCEEDED(d->GetResult(&r)) && SUCCEEDED(r->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
        const fs::path f = fs::path(p).lexically_normal(); chosen_scan = fs::equivalent(f, default_data_folder(), ec) ? fs::path() : f; data_folder = chosen_scan.empty() ? default_data_folder() : chosen_scan; save_folder(); ok = true; }
    if (p) CoTaskMemFree(p); if (r) r->Release(); d->Release(); return ok;
}

// ---- the page
constexpr float W = 1280, H = 720;
// DESKTOP SHORTCUT: a shortcut on the desktop to K3XPC.exe --play, which starts the game without showing the launcher. Only when the player asks for it; pressed again it is written anew (after the folder was moved).
// It stands for K3XPC Skip Launcher.exe of up to 1.1.0, a second program of the kind that virus scanners took for a trojan in K2XPC. Returns what to tell the player. Tests: KZ_SHORTCUT_DIR=folder instead of the desktop
std::string make_shortcut() {
    fs::path dir; if (const wchar_t* e = _wgetenv(L"KZ_SHORTCUT_DIR")) dir = e; else { wchar_t* d = nullptr; if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &d))) dir = d; CoTaskMemFree(d); }
    std::wstring self(32768, L'\0'); self.resize(GetModuleFileNameW(nullptr, self.data(), (DWORD)self.size())); const fs::path file = dir / L"Killzone 3 (K3XPC).lnk";
    IShellLinkW* l = nullptr; IPersistFile* f = nullptr; HRESULT h = dir.empty() ? E_FAIL : CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&l));
    if (SUCCEEDED(h)) h = l->SetPath(self.c_str()); if (SUCCEEDED(h)) h = l->SetArguments(L"--play"); if (SUCCEEDED(h)) h = l->SetWorkingDirectory(fs::path(self).parent_path().c_str());
    if (SUCCEEDED(h)) l->SetDescription(L"Starts the game without the K3XPC launcher"); if (SUCCEEDED(h)) h = l->QueryInterface(IID_PPV_ARGS(&f)); if (SUCCEEDED(h)) h = f->Save(file.c_str(), TRUE);
    if (f) f->Release(); if (l) l->Release(); kz_log("launcher: shortcut %ls: %08lX", file.c_str(), (unsigned long)h);
    return SUCCEEDED(h) ? "Shortcut \"Killzone 3 (K3XPC)\" is on your desktop. It starts the game without the launcher. Start K3XPC.exe to see the launcher again." : "The shortcut could not be put on your desktop.";
}

struct Button { std::wstring label; std::function<void()> act; D2D1_RECT_F r{}; bool news = false; }; // news: UPDATE TO ..
constexpr uint32_t RED = 0xFF3A28, DIM = 0xB3281C, HOT = 0xFFF3CC, AMBER = 0xFFB347, TEXT = 0xF6E2D6, BAD = 0xFF8C76; // the hologram: red, its darker parts, what glows, labels, texts, what is wrong

// UPDATE (updater.h). The launcher looks up the newest release when it opens and when CHECK FOR UPDATES is pressed; downloading and installing it is the player's decision.
Updater updater; std::thread update_thread;
void look_for_update(bool asked = false) { if (const char* e = getenv("KZ_NO_UPDATE"); !asked && ((e && *e == '1') || !look_up)) return; updater.state = UpdateState::checking; if (update_thread.joinable()) update_thread.join(); update_thread = std::thread([] { updater.look(root); }); }
void start_update() { if (updater.busy()) return; if (update_thread.joinable()) update_thread.join(); updater.state = UpdateState::downloading; update_thread = std::thread([] { updater.install(root); }); }

struct Ui {
    HWND hwnd = nullptr; Com<ID2D1Factory> d2d; Com<ID2D1RenderTarget> rt; Com<ID2D1HwndRenderTarget> hrt; Com<IWICBitmap> offscreen; Com<IDWriteFactory> dw; Com<IWICImagingFactory> wic; // offscreen: KZ_LAUNCHER_SHOTS, for tests
    Com<IDWriteTextFormat> f_sub, f_title, f_label, f_value, f_menu, f_small, f_clock;
    Com<ID2D1Bitmap> pic, lettering; fs::path art_from; bool known_art = false; // known_art: the picture of the discs K3XPC knows (the same on both), whose eyes are where the glow is
    std::vector<Button> buttons; int focus = 0; float scale = 1, ox = 0, oy = 0; double t0 = 0; bool quit = false, updated = false, asked = false; LaunchChoice choice;
    bool films_ask = false, films_bad = false; std::wstring films_said; // REMOVE 3D FILMS (films3d.h): the question is on the page; what came of it
    // What costs is drawn once and kept: the field (picture, scan lines), and the page with its texts, on layers of the window's size. A frame is then the field, what glows and drifts (one small picture),
    // the brackets of the chosen entry and the page. The page is drawn again when what it says changes (page_key), and once a second.
    Com<ID2D1BitmapRenderTarget> field, page_layer; Com<ID2D1Bitmap> glow_picture; bool by_pad = false; LPARAM mouse_last = -1; /* a controller was used last: its buttons are named */ std::wstring drawn_key; double drawn_at = -9, painted = -9; bool active = true, shown = true;
    float need = 300, bar_y = -1; double bar_at = 0; double cost = 0, cost_glow = 0, cost_wait = 0; int cost_n = 0, page_n = 0; // need: how high the panel has to be; bar_y: where the brackets are on their way to the chosen entry. KZ_LAUNCHER_COST
    static double now() { static const double f = [] { LARGE_INTEGER q; QueryPerformanceFrequency(&q); return (double)q.QuadPart; }(); LARGE_INTEGER c; QueryPerformanceCounter(&c); return c.QuadPart / f; }
    void drop_layers() { field = {}; page_layer = {}; glow_picture = {}; drawn_key.clear(); }
    WORD pad_last = 0; float stick_last = 0; bool nintendo_labels = false; double pad_look[4]{}; std::wstring own_version = wide(updater_own_version());

    void font(Com<IDWriteTextFormat>& f, const wchar_t* family, float size, DWRITE_FONT_WEIGHT w, DWRITE_TEXT_ALIGNMENT a = DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_FONT_STRETCH st = DWRITE_FONT_STRETCH_NORMAL) {
        dw->CreateTextFormat(family, nullptr, w, DWRITE_FONT_STYLE_NORMAL, st, size, L"en-us", f.put()); f->SetTextAlignment(a); f->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    }
    void init_fonts() { // Bahnschrift, condensed: part of Windows 10 and later, near the narrow square letters of the PS3's menus
        const auto thin = DWRITE_FONT_STRETCH_CONDENSED; const auto left = DWRITE_TEXT_ALIGNMENT_LEADING;
        font(f_sub, L"Bahnschrift", 15, DWRITE_FONT_WEIGHT_SEMI_BOLD); font(f_title, L"Bahnschrift", 38, DWRITE_FONT_WEIGHT_SEMI_BOLD, left, thin); font(f_label, L"Bahnschrift", 15.5f, DWRITE_FONT_WEIGHT_BOLD, left, thin);
        font(f_value, L"Segoe UI", 16, DWRITE_FONT_WEIGHT_SEMI_BOLD); font(f_menu, L"Bahnschrift", 25, DWRITE_FONT_WEIGHT_SEMI_BOLD, left, thin); font(f_small, L"Segoe UI", 14.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        font(f_clock, L"Bahnschrift", 27, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_TRAILING, thin);
    }
    Com<ID2D1Bitmap> resource_image(int id) { // a PNG in this program
        Com<ID2D1Bitmap> out; HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10)); if (!r) return out; void* p = LockResource(LoadResource(nullptr, r)); const DWORD n = SizeofResource(nullptr, r); Com<IWICStream> st; Com<IWICBitmapDecoder> dec; Com<IWICBitmapFrameDecode> fr; Com<IWICFormatConverter> cv;
        if (!p || FAILED(wic->CreateStream(st.put())) || FAILED(st->InitializeFromMemory((BYTE*)p, n)) || FAILED(wic->CreateDecoderFromStream(st, nullptr, WICDecodeMetadataCacheOnLoad, dec.put())) || FAILED(dec->GetFrame(0, fr.put())) || FAILED(wic->CreateFormatConverter(cv.put())) || FAILED(cv->Initialize(fr, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return out;
        rt->CreateBitmapFromWicBitmap(cv, nullptr, out.put()); return out;
    }
    Com<ID2D1Bitmap> image(const fs::path& p) {
        Com<ID2D1Bitmap> out; Com<IWICBitmapDecoder> dec; Com<IWICBitmapFrameDecode> fr; Com<IWICFormatConverter> cv;
        if (FAILED(wic->CreateDecoderFromFilename(p.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, dec.put())) || FAILED(dec->GetFrame(0, fr.put())) || FAILED(wic->CreateFormatConverter(cv.put()))) return out;
        if (FAILED(cv->Initialize(fr, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return out;
        rt->CreateBitmapFromWicBitmap(cv, nullptr, out.put()); return out;
    }
    D2D1_COLOR_F rgb(uint32_t c, float a = 1) { return D2D1::ColorF(((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f, a); }
    // Every text stands on its own dark shadow, so that nothing that moves behind it can swallow it
    void text(const std::wstring& s, IDWriteTextFormat* f, D2D1_RECT_F r, uint32_t c, float a = 1) {
        Com<ID2D1SolidColorBrush> b, d; rt->CreateSolidColorBrush(rgb(c, a), b.put()); rt->CreateSolidColorBrush(rgb(0x000000, 0.55f * a), d.put());
        for (const auto [dx, dy] : { std::pair{ 0.f, 1.5f }, std::pair{ 1.2f, 1.2f }, std::pair{ -1.f, .8f } }) rt->DrawText(s.c_str(), (UINT32)s.size(), f, { r.left + dx, r.top + dy, r.right + dx, r.bottom + dy }, d, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        rt->DrawText(s.c_str(), (UINT32)s.size(), f, r, b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    D2D1_SIZE_F measure(const std::wstring& s, IDWriteTextFormat* f, float width) { Com<IDWriteTextLayout> l; DWRITE_TEXT_METRICS m{}; if (SUCCEEDED(dw->CreateTextLayout(s.c_str(), (UINT32)s.size(), f, width, 1000, l.put()))) l->GetMetrics(&m); return { m.widthIncludingTrailingWhitespace, m.height }; }
    std::wstring fit(const std::wstring& s, IDWriteTextFormat* f, float width) { // one line: a long path loses its middle, its beginning and its end say more
        if (measure(s, f, 5000).width <= width) return s; for (size_t cut = 1; cut + 8 < s.size(); cut++) { const size_t keep = s.size() - cut, head = keep * 2 / 5; const std::wstring t = s.substr(0, head) + L"\x2026" + s.substr(s.size() - (keep - head)); if (measure(t, f, 5000).width <= width) return t; } return s;
    }
    void fill(D2D1_RECT_F r, uint32_t c, float a) { Com<ID2D1SolidColorBrush> b; rt->CreateSolidColorBrush(rgb(c, a), b.put()); rt->FillRectangle(r, b); }
    void line(D2D1_POINT_2F a, D2D1_POINT_2F b, uint32_t c, float al, float w = 1) { Com<ID2D1SolidColorBrush> br; rt->CreateSolidColorBrush(rgb(c, al), br.put()); rt->DrawLine(a, b, br, w); }
    // What glows on the PS3's menu: a warm light around the letters, then the letters. Drawn once, on the page's layer.
    void glow_text(const std::wstring& s, IDWriteTextFormat* f, D2D1_RECT_F r, uint32_t c, uint32_t light = 0xFF5A12, float strength = 1) {
        Com<ID2D1SolidColorBrush> b, l; rt->CreateSolidColorBrush(rgb(c), b.put()); rt->CreateSolidColorBrush(rgb(light, .075f * strength), l.put());
        for (const float d : { 5.5f, 3.6f, 2.f }) for (int k = 0; k < 8; k++) { const float x = d * cosf(k * .7854f), y = d * sinf(k * .7854f); rt->DrawText(s.c_str(), (UINT32)s.size(), f, { r.left + x, r.top + y, r.right + x, r.bottom + y }, l, D2D1_DRAW_TEXT_OPTIONS_NONE); }
        rt->DrawText(s.c_str(), (UINT32)s.size(), f, r, b, D2D1_DRAW_TEXT_OPTIONS_NONE);
    }
    void corner(float x, float y, float dx, float dy, float n, uint32_t c, float a, float w = 1.6f) { line({ x, y }, { x + dx * n, y }, c, a, w); line({ x, y }, { x, y + dy * n }, c, a, w); }
    void panel(D2D1_RECT_F r) { // two corners cut off, a thin frame, bright marks at the others
        constexpr float CUT = 20; Com<ID2D1PathGeometry> g; Com<ID2D1GeometrySink> k; Com<ID2D1SolidColorBrush> b, e; if (FAILED(d2d->CreatePathGeometry(g.put())) || FAILED(g->Open(k.put()))) return;
        const D2D1_POINT_2F p[] = { { r.right - CUT, r.top }, { r.right, r.top + CUT }, { r.right, r.bottom }, { r.left + CUT, r.bottom }, { r.left, r.bottom - CUT } }; k->BeginFigure({ r.left, r.top }, D2D1_FIGURE_BEGIN_FILLED); k->AddLines(p, 5); k->EndFigure(D2D1_FIGURE_END_CLOSED); k->Close();
        rt->CreateSolidColorBrush(rgb(0x0C0203, 0.86f), b.put()); rt->CreateSolidColorBrush(rgb(RED, 0.42f), e.put()); rt->FillGeometry(g, b); rt->DrawGeometry(g, e, 1);
        corner(r.left - 5, r.top - 5, 1, 1, 14, HOT, .85f); corner(r.right + 5, r.bottom + 5, -1, -1, 14, HOT, .85f);
    }

    // What moves behind the page: sparks that rise and flicker, a soft band of light that runs down the screen like on an old tube, blurred red shapes as the PS3's menu has them out of focus, and the light of the
    // eyes in the player's picture. Worked out here into a picture of a quarter of the page's resolution, which the graphics card stretches (that softens it further): a fraction of a millisecond, whatever
    // the graphics card or its driver. The transparency is in the picture, not in a gradient brush: K2XPC's issue 25 was a PC where that of gradients did nothing.
    void glow(double t) {
        constexpr int PW = 320, PH = 180; static float px[PH][PW][3]; static uint32_t out[PH][PW]; memset(px, 0, sizeof px); const float T = (float)t;
        auto add = [&](float cx, float cy, float rx, float ry, float r, float g, float b, float a) { // a soft spot, in page units
            const int x0 = std::max(0, (int)((cx - rx) / 4)), x1 = std::min(PW - 1, (int)((cx + rx) / 4)), y0 = std::max(0, (int)((cy - ry) / 4)), y1 = std::min(PH - 1, (int)((cy + ry) / 4));
            for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) { const float u = ((x + .5f) * 4 - cx) / rx, v = ((y + .5f) * 4 - cy) / ry, d = 1 - u * u - v * v; if (d <= 0) continue; const float m = a * d * d; px[y][x][0] += b * m; px[y][x][1] += g * m; px[y][x][2] += r * m; } };
        static const struct { float x, y, w, h, s; } blur[] = { { 210, 250, 170, 26, .13f }, { 330, 350, 90, 22, .19f }, { 150, 480, 60, 60, .11f }, { 350, 560, 150, 20, .16f }, { 1185, 190, 26, 90, .12f }, { 1230, 420, 20, 120, .17f }, { 640, 668, 240, 14, .10f } };
        for (auto& b : blur) add(b.x + 16 * sinf(T * b.s + b.x), b.y + 7 * sinf(T * b.s * 1.7f + b.y), b.w, b.h, .62f, .04f, .02f, .30f + .10f * sinf(T * b.s * 3 + b.h));
        if (known_art && pic) for (const float x : { 753.f, 1045.f }) { const float beat = .72f + .2f * sinf(T * 1.1f) + .08f * sinf(T * 7.3f + x); add(x, 232, 150, 96, .62f, .10f, .02f, .55f * beat); add(x, 230, 62, 34, .95f, .38f, .08f, .60f * beat); }
        const float band = fmodf(T * 95, 1000) - 140; for (int y = 0; y < PH; y++) { const float d = 1 - std::abs((y + .5f) * 4 - band) / 70; if (d > 0) for (int x = 0; x < PW; x++) { px[y][x][2] += .075f * d * d; px[y][x][1] += .012f * d * d; } }
        for (int k = 0; k < 46; k++) { // sparks: each has its own path, over and over
            const float h = k * 0.6180339f, u = h - floorf(h), life = 7 + 6 * u, at = fmodf(T + k * 3.77f, life) / life, x = 60 + 1200 * fmodf(u * 7.31f + k * .137f, 1.f) + 46 * sinf(T * (.3f + u) + k) + 90 * at, y = 740 - (430 + 330 * u) * at, a = sinf(at * 3.1416f) * (.55f + .45f * sinf(T * (5 + 9 * u) + k * 2)); if (a <= 0) continue;
            add(x, y, 9, 9, .9f, .34f, .07f, .50f * a); add(x, y, 4.6f, 4.6f, 1.f, .75f, .35f, .85f * a); }
        for (int y = 0; y < PH; y++) for (int x = 0; x < PW; x++) { const float* d = px[y][x]; const float b = std::min(d[0], 1.f), g = std::min(d[1], 1.f), r = std::min(d[2], 1.f), a = std::max({ r, g, b }); // light: the picture behind shows through as far as this is dark
            out[y][x] = (uint32_t)(int)(b * 255 + .5f) | (uint32_t)(int)(g * 255 + .5f) << 8 | (uint32_t)(int)(r * 255 + .5f) << 16 | (uint32_t)(int)(a * 255 + .5f) << 24; }
        if (!glow_picture || FAILED(glow_picture->CopyFromMemory(nullptr, out, PW * 4))) { glow_picture = {}; rt->CreateBitmap(D2D1::SizeU(PW, PH), out, PW * 4, D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)), glow_picture.put()); }
        if (glow_picture) rt->DrawBitmap(glow_picture, { 0, 0, W, H }, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
    // The picture behind everything, once: the player's own background art, moved up so that its eyes stay above the panel, tinted, with the lines of a tube
    void draw_field() {
        rt->Clear(rgb(0x050102)); const float up = 96; if (pic) rt->DrawBitmap(pic, { 0, -up, W, H - up }, 0.80f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR); fill({ 0, 0, W, H }, 0x7A0A06, 0.10f);
        for (int k = 0; k < 60; k++) { const float y = H - up - 240 + k * 4; fill({ 0, y, W, y + 4 }, 0x050102, std::min(1.f, k / 54.f)); } fill({ 0, H - up, W, H }, 0x050102, 1); // its lower edge fades out
        for (int k = 0; k < 24; k++) fill({ 0, k * 4.f, W, k * 4.f + 4 }, 0x050102, .85f * (1 - k / 24.f)); for (int k = 0; k < 40; k++) fill({ k * 14.f, 0, k * 14.f + 14, H }, 0x050102, .55f * (1 - k / 40.f));
        if (!pic) { for (int n = 0; n < 5; n++) { const float r = 62.f + n * 34; D2D1_POINT_2F a{}; for (int k = 0; k <= 6; k++) { const float w = k * 1.0472f + n * .12f; const D2D1_POINT_2F b{ 848 + r * 1.3f * cosf(w), 200 + r * .62f * sinf(w) }; if (k && (k + n) % 6) line(a, b, RED, .34f - n * .05f, 1.4f); a = b; } } } // no game yet: an empty scanner
        for (float x = 560; x < W; x += 5) for (int k = 0; k < 2; k++) fill({ x, k ? 640.f : 0.f, x + 1, k ? H : 26.f }, RED, .10f);
    }
    // Lines of a tube, in the window's own pixels, so that they are even at every size
    void scan_lines() { const D2D1_SIZE_F z = rt->GetSize(); float dx = 96, dy = 96; rt->GetDpi(&dx, &dy); const float px = 96 / dy, step = std::max(3.f, floorf(z.height / px / 270)) * px; Com<ID2D1SolidColorBrush> b; rt->CreateSolidColorBrush(rgb(0x000000, .30f), b.put()); for (float y = 0; y < z.height; y += step) rt->FillRectangle({ 0, y, z.width, y + step * .4f }, b); }
    // The brackets around the chosen entry, on their way to it when it changes
    void brackets(double t) {
        if (focus < 0 || focus >= (int)buttons.size()) return; const D2D1_RECT_F& r = buttons[focus].r; const float dt = (float)std::min(t - bar_at, .1); bar_at = t; if (bar_y < 0) bar_y = r.top; bar_y += (r.top - bar_y) * (1 - expf(-dt * 22)); if (std::abs(bar_y - r.top) < .3f) bar_y = r.top;
        const float y = bar_y, h = r.bottom - r.top, beat = .5f + .5f * sinf((float)t * 3.2f), l = r.left, e = r.right; for (int k = 0; k < 30; k++) fill({ l + (e - l) * k / 30, y + 3, l + (e - l) * (k + 1) / 30, y + h - 3 }, 0xE0281A, (.34f + .08f * beat) * (1 - k / 32.f)); // fades to the right
        line({ l, y + 3 }, { e, y + 3 }, RED, .35f); line({ l, y + h - 3 }, { e, y + h - 3 }, RED, .22f);
        for (const float x : { l, e }) { const float in = x == l ? 1.f : -1.f; fill({ x - 5, y - 3, x + 5, y + h + 3 }, 0xFF4A18, .16f + .08f * beat); fill({ x - 2.5f, y - 1, x + 2.5f, y + h + 1 }, 0xFF6A20, .35f); fill({ x - 1.5f, y, x + 1.5f, y + h }, HOT, .97f); line({ x, y + 1 }, { x + in * 7, y + 1 }, HOT, .95f, 2.4f); line({ x, y + h - 1 }, { x + in * 7, y + h - 1 }, HOT, .95f, 2.4f); }
    }

#pragma clang diagnostic push
#pragma clang diagnostic error "-Wswitch" // every status says what is missing: 1.0.4 left one out, and the player saw an empty STATUS (issue 17)
    std::wstring status_line(const Info& i, uint32_t& color) {
        color = AMBER;
        switch (i.status) {
        case Status::checking: return L"Checking\x2026";
        case Status::combining: return L"Putting the update together\x2026";
        case Status::no_folder: case Status::no_game: return L"Put the game (a folder or a decrypted .iso) and update 1.14 (with its decrypted EBOOT.elf and added_data_ps3.psarc) in the DATA FOLDER above, then SCAN AGAIN.";
        case Status::iso_problem: case Status::bad_archive: color = BAD; return wide(i.detail);
        case Status::split_archive: if (!i.detail.empty()) color = BAD; return wide(split_text(i));
        case Status::joining: return L"Joining the game files\x2026";
        case Status::other_disc: color = BAD; if (i.sfo.title.starts_with("Killzone") && i.sfo.title.ends_with("2")) return L"This is Killzone 2. K3XPC plays Killzone 3 only: put the disc of Killzone 3 (USA BCUS98234, Europe BCES01007 or Asia BCAS25008) and its update 1.14 in the DATA FOLDER, then SCAN AGAIN.";
            return L"This disc is " + wide(i.sfo.title_id) + (i.detail == "other" ? L", and its update holds other game code than K3XPC is made for. Use the disc of Killzone 3 from the USA (BCUS98234), Europe (BCES01007) or Asia (BCAS25008)."
            : L", which K3XPC does not know. It works if it is Killzone 3 and its own update 1.14 is the same game code: put that update with its decrypted EBOOT.elf in the DATA FOLDER, then SCAN AGAIN.");
        case Status::no_update: return !i.detail.empty() ? L"The game is there, but not update 1.14: " + wide(i.detail) + L". Extract update 1.14 again into an empty folder of its own, with its decrypted EBOOT.elf in USRDIR, then SCAN AGAIN." : L"The game is there. Update 1.14 is missing: put it (a folder with USRDIR and its decrypted EBOOT.elf) in the DATA FOLDER, then SCAN AGAIN.";
        case Status::no_eboot: return L"Update 1.14 is there, but its USRDIR\\EBOOT.elf is missing: decrypt its EBOOT.BIN with your own tools and save it as USRDIR\\EBOOT.elf.";
        case Status::no_update_data: color = BAD; return !i.detail.empty() ? L"Putting the update together failed: " + wide(i.detail) : L"The game and the update's EBOOT are there, but not its patches: the folders patch_data_ps3_sp and patch_data_ps3_mp of update 1.14 must be in the update's USRDIR. Extract the update again, then SCAN AGAIN.";
        case Status::no_added_data: color = i.added.odd ? BAD : AMBER; return i.added.odd ? L"added_data_ps3.psarc is damaged or a different file. Decrypt the update's added_data_ps3.psarc.edat again with your own tools and save it as USRDIR\\added_data_ps3.psarc." :
            i.added.locked ? L"One file is left: the update's added_data_ps3.psarc.edat is still encrypted. Decrypt it with your own tools and save it as USRDIR\\added_data_ps3.psarc. BOTZONE needs it." :
            L"One file is left: the update's added data. Decrypt its added_data_ps3.psarc.edat with your own tools and save it as USRDIR\\added_data_ps3.psarc. BOTZONE needs it.";
        case Status::encrypted: color = BAD; return L"The update's EBOOT is still encrypted. Decrypt it with your own tools and save it as USRDIR\\EBOOT.elf.";
        case Status::not_elf: color = BAD; return L"EBOOT.elf is not a PS3 executable.";
        case Status::other_copy: color = BAD; return L"This EBOOT is not the one K3XPC is made for: it needs the decrypted EBOOT of Killzone 3's update 1.14.";
        case Status::needs_build: return L"Decrypted and matching \x2713   The game code is built from it on this PC, once.";
        case Status::building: return L"Decrypted and matching \x2713";
        case Status::build_failed: color = BAD; return L"Decrypted and matching \x2713   " + std::wstring(build && build->shaders_only ? L"Preparing the shaders failed." : L"Building the game failed.");
        case Status::needs_shaders: return L"Decrypted and matching \x2713   Game code built \x2713   The shaders are to be prepared again.";
        case Status::ready: color = HOT; return L"Decrypted and matching \x2713   Game code built \x2713   Shaders ready \x2713";
        }
        return {};
    }
#pragma clang diagnostic pop

    static std::wstring gb(uint64_t n, int digits) { wchar_t b[40]; if (n < 1000ull << 20) swprintf(b, 40, L"%.0f MB", n / 1048576.0); else swprintf(b, 40, L"%.*f GB", digits, n / 1073741824.0); return b; } // as Explorer counts
    void back() { if (films_ask) films_ask = false; else quit = true; } // ESC and B
    void remove_films() { // the player said yes. Looked for again now: only what is there and still is a 3D film with its normal film beside it
        films_ask = false; fs::path at; { std::lock_guard g(info_lock); if (!info.iso.empty() || (info.status != Status::ready && info.status != Status::needs_build)) return; at = info.ps3_game; }
        const Films3dGone g = films3d_remove(films3d_find(at)); const Films3d left = films3d_find(at); { std::lock_guard l(info_lock); info.films = left; } films_bad = g.left > 0;
        kz_log("launcher: 3D films removed from %s: %d files, %llu bytes; %d stayed (%lu)", utf8(at).c_str(), g.files, (unsigned long long)g.bytes, g.left, (unsigned long)g.why);
        films_said = (g.files ? L"\x2713  " + gb(g.bytes, 1) + L" freed, " + std::to_wstring(g.files) + L" files removed" : std::wstring(L"\x2717  nothing was removed"));
        if (g.left) films_said += L". " + std::to_wstring(g.left) + (g.why == ERROR_SHARING_VIOLATION ? L" could not be deleted, another program uses them: close the game and try again" : g.why == ERROR_ACCESS_DENIED ? L" could not be deleted: Windows does not let K3XPC change this folder" : L" could not be deleted (Windows error " + std::to_wstring(g.why) + L")");
    }
    void rebuild_buttons(Status s) {
        if (updater.busy()) { buttons.clear(); if (updater.state == UpdateState::downloading) buttons.push_back({ L"CANCEL", [] { updater.cancel = true; } }); focus = 0; return; } // nothing else while files are being replaced
        if (films_ask) { buttons.clear(); buttons.push_back({ L"NO, KEEP THEM", [this] { films_ask = false; } }); buttons.push_back({ L"YES, REMOVE THEM", [this] { remove_films(); } }); focus = 0; return; } // keeping them comes first: ENTER twice deletes nothing
        const std::wstring keep = focus >= 0 && focus < (int)buttons.size() ? buttons[focus].label : L""; buttons.clear();
        auto add = [&](const std::wstring& l, std::function<void()> f) { buttons.push_back({ l, std::move(f) }); };
        auto threads = [&] { const size_t at = buttons.size(); add(threads_label(), [this, at] { next_threads(); save_folder(); if (at < buttons.size()) buttons[at].label = threads_label(); }); };
        auto bye = [this] { quit = true; }; auto open_data = [] { ensure_data_folder(); ShellExecuteW(nullptr, L"open", data_folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL); };
        auto rescan = [] { check(); }; auto choose = [&] { add(L"CHOOSE FOLDER", [this] { if (pick_data_folder(hwnd)) check(); }); }; auto data_buttons = [&] { add(L"OPEN DATA FOLDER", open_data); choose(); add(L"SCAN AGAIN", rescan); };
        auto films = [&] { uint64_t n; { std::lock_guard g(info_lock); n = info.films.bytes; } if (n) add(L"REMOVE 3D FILMS (" + gb(n, 0) + L")", [this] { films_ask = true; films_said.clear(); }); };
        switch (s) {
        case Status::ready: add(L"PLAY", [this] { std::lock_guard g(info_lock); choice = ready_choice(); quit = true; }); add(L"OPEN DATA FOLDER", open_data); choose(); add(L"SAVES", [] { std::error_code ec; fs::create_directories(root / "userdata", ec); ShellExecuteW(nullptr, L"open", (root / "userdata").c_str(), nullptr, nullptr, SW_SHOWNORMAL); }); add(L"DESKTOP SHORTCUT", [] { const std::string said = make_shortcut(); std::lock_guard g(info_lock); info.note = said; }); add(L"REBUILD", [this] { start_build(); }); add(L"CLEAR SHADER CACHE", [this] { game_shaders_clear(root / "game", root / "userdata/gpu"); std::lock_guard g(info_lock); info.status = Status::needs_shaders; }); films(); break;
        case Status::needs_build: add(L"BUILD GAME CODE", [this] { start_build(); }); threads(); add(L"OPEN DATA FOLDER", open_data); choose(); films(); break;
        case Status::needs_shaders: add(L"PREPARE SHADERS", [this] { start_build(true); }); threads(); add(L"OPEN DATA FOLDER", open_data); choose(); break;
        case Status::build_failed: add(L"TRY AGAIN", [this] { start_build(); }); threads(); add(L"OPEN DATA FOLDER", open_data); choose(); break;
        case Status::building: add(L"CANCEL", [] { if (build) build->cancel = true; }); break;
        case Status::checking: case Status::combining: break;
        case Status::split_archive: add(L"JOIN GAME FILES", [] { start_join(); }); data_buttons(); break;
        case Status::joining: add(L"CANCEL", [] { if (joining) joining->cancel = true; }); break;
        default: data_buttons(); break;
        }
        if (const UpdateState u = updater.state; s != Status::building && s != Status::joining) { // UPDATE TO .. when there is one, else CHECK FOR UPDATES
            if (u == UpdateState::available || u == UpdateState::failed) { buttons.push_back({ u == UpdateState::failed ? L"TRY THE UPDATE AGAIN" : L"UPDATE TO " + wide(updater.version), [] { start_update(); } }); buttons.back().news = true; }
            else buttons.push_back({ u == UpdateState::checking ? L"CHECKING\x2026" : L"CHECK FOR UPDATES", [this] { if (updater.state != UpdateState::checking) { asked = true; look_for_update(true); } } });
            add(L"QUIT", bye); }
        focus = 0; (void)keep;                                       // a new state: its main action first
    }
    void start_build(bool shaders_only = false) {
        Info i; { std::lock_guard g(info_lock); i = info; } if (i.eboot.empty() || (build && build->stage != BuildStage::done && build->stage != BuildStage::failed && build->stage != BuildStage::cancelled && build->stage != BuildStage::idle)) return;
        if (build_thread.joinable()) build_thread.join();
        build = std::make_unique<GameBuild>(); build->root = root; build->eboot = i.eboot; build->disc = i.folder; build->out = root / "game"; build->gpu = root / "userdata/gpu"; build->shaders_only = shaders_only; build->jobs = build_threads; std::copy(std::begin(i.dlc.file), std::end(i.dlc.file), build->dlc); std::error_code ec; fs::create_directories(build->out, ec);
        build_started = GetTickCount64(); { std::lock_guard g(info_lock); info.status = Status::building; }
        build_thread = std::thread([b = build.get()] {
            const bool ok = game_build_run(*b); std::lock_guard g(info_lock);
            if (ok) info.status = Status::ready; else { info.status = b->stage == BuildStage::cancelled ? (b->shaders_only ? Status::needs_shaders : Status::needs_build) : Status::build_failed; info.detail = b->stage == BuildStage::cancelled ? "" : b->message(); }
        });
    }
    // Every tick, drawn or not (the window may be minimised): new states and their buttons, and the end of an update
    void follow() {
        Status bs; { std::lock_guard g(info_lock); bs = info.status; }
        static Status last = (Status)-1; static UpdateState ulast = UpdateState::idle; const UpdateState us = updater.state; if (bs != Status::ready && bs != Status::needs_build) films_ask = false; static bool flast = false;
        if (films_ask != flast && bs == last && us == ulast) { static int from; if (films_ask) from = focus; rebuild_buttons(bs); if (!films_ask) focus = films_said.empty() ? std::min(from, (int)buttons.size() - 1) : 0; flast = films_ask; }
        flast = films_ask; if (bs != last || us != ulast) { const int at = focus; const bool same = bs == last && !updater.busy() && ulast < UpdateState::downloading; rebuild_buttons(bs); if (same && at < (int)buttons.size()) focus = at; last = bs; ulast = us; }
        if (us == UpdateState::done) { updated = true; quit = true; }
    }
    // Everything the page shows that can change: another key, another page
    std::wstring page_key() {
        std::wstring k; auto add = [&](auto v) { k += std::to_wstring((long long)v); k += L' '; }; RECT cr; GetClientRect(hwnd, &cr); SYSTEMTIME st; GetLocalTime(&st);
        add(cr.right); add(cr.bottom); add(st.wMinute); add(focus); add(by_pad); add(nintendo_labels); add(films_ask); k += films_said; add((int)updater.state.load()); add(asked); if (updater.busy()) add((uint64_t)updater.got / 500000); if (build) { add((int)build->stage.load()); add(build->done.load()); add(build->total.load()); }
        for (auto& b : buttons) k += b.label + L'|'; std::lock_guard g(info_lock); add((int)info.status); if (info.status == Status::joining && joining) add(joining->done / 50000000); if (info.status == Status::building) add((GetTickCount64() - build_started) / 1000); k += info.folder.wstring() + L'|' + info.iso.wstring() + L'|' + info.update.wstring() + L'|' + info.data.wstring() + L'|' + data_folder.wstring() + L'|' + wide(info.detail) + wide(info.note); return k;
    }
    bool changed() { return page_key() != drawn_key; }
    Com<ID2D1BitmapRenderTarget> layer() { Com<ID2D1BitmapRenderTarget> l; rt->CreateCompatibleRenderTarget(l.put()); if (l) l->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE); return l; }
    // Draws with everything this struct has into a layer instead of the window
    template <class F> void into(Com<ID2D1BitmapRenderTarget>& l, F&& f) { Com<ID2D1RenderTarget> window = std::move(rt); rt = {}; l->QueryInterface(rt.put()); rt->BeginDraw(); rt->SetTransform(D2D1::Matrix3x2F::Identity()); f(); rt->SetTransform(D2D1::Matrix3x2F::Identity()); rt->EndDraw(); rt = std::move(window); }
    void stamp(Com<ID2D1BitmapRenderTarget>& l) { Com<ID2D1Bitmap> b; l->GetBitmap(b.put()); if (!b) return; const D2D1_SIZE_F z = b->GetSize(); rt->DrawBitmap(b, { 0, 0, z.width, z.height }, 1, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR); }
    void draw() {
        const double from = now(), t = GetTickCount64() / 1000.0 - t0; Info i; { std::lock_guard g(info_lock); i = info; }
        if (i.ps3_game != art_from) { drop_layers(); art_from = i.ps3_game; pic = {}; known_art = game_version(i.sfo.title_id) != nullptr; if (!i.ps3_game.empty()) pic = image(i.ps3_game / "PIC1.PNG"); }
        if (!lettering) lettering = resource_image(2);
        RECT cr; GetClientRect(hwnd, &cr); const D2D1_SIZE_F sz = rt->GetSize(); scale = std::min(sz.width / W, sz.height / H); ox = (sz.width - W * scale) / 2; oy = (sz.height - H * scale) / 2;
        const D2D1_MATRIX_3X2_F at = D2D1::Matrix3x2F::Scale(scale, scale) * D2D1::Matrix3x2F::Translation(ox, oy);
        if (!field) { field = layer(); if (field) into(field, [&] { rt->SetTransform(at); draw_field(); rt->SetTransform(D2D1::Matrix3x2F::Identity()); scan_lines(); }); }
        if (std::wstring key = page_key(); key != drawn_key || !page_layer || now() - drawn_at > 1) { if (!page_layer) page_layer = layer(); for (int again = 0; page_layer && again < 2; again++) { const float before = need; into(page_layer, [&] { rt->Clear(D2D1::ColorF(0, 0.f)); rt->SetTransform(at); page_texts(i); }); if (need == before) break; } drawn_key = std::move(key); drawn_at = now(); page_n++; }
        rt->BeginDraw(); rt->SetTransform(D2D1::Matrix3x2F::Identity()); rt->Clear(rgb(0x050102)); if (field) stamp(field);
        rt->SetTransform(at); { const double r = now(); glow(t); cost_glow += now() - r; } brackets(t);
        rt->SetTransform(D2D1::Matrix3x2F::Identity()); if (page_layer) stamp(page_layer);
        const double e = now(); const HRESULT ended = rt->EndDraw(); cost_wait += now() - e;
        if (ended == D2DERR_RECREATE_TARGET) { drop_layers(); lettering = {}; pic = {}; art_from.clear(); if (!make_target()) quit = true; }
        painted = now(); cost += painted - from; cost_n++;
    }
    void page_texts(const Info& i) {
        const UpdateState us = updater.state;
        // the title, as the PS3's menu heads its pages: bars from the edge of the screen, a small sign, the name in brackets
        const float ty = 42, th = 50; for (const float y : { ty, ty + th }) { line({ 0, y }, { 62, y }, 0xFF5A20, .30f, 6); line({ 0, y }, { 62, y }, HOT, .95f, 2); } line({ 62, ty }, { 62, ty + th }, HOT, .95f, 2);
        { Com<ID2D1SolidColorBrush> b; rt->CreateSolidColorBrush(rgb(HOT, .95f), b.put()); rt->DrawRectangle({ 24, ty + 11, 52, ty + 39 }, b, 2); fill({ 30, ty + 17, 46, ty + 21 }, HOT, .95f); fill({ 30, ty + 23, 40, ty + 27 }, HOT, .95f); fill({ 30, ty + 29, 46, ty + 33 }, HOT, .95f); }
        float right = 330; if (lettering) { const D2D1_SIZE_F z = lettering->GetSize(); const float w = 38 * z.width / z.height; rt->DrawBitmap(lettering, { 76, ty + 6, 76 + w, ty + 44 }, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR); right = 76 + w + 12; } else glow_text(L"K3XPC", f_title, { 76, ty + 1, 400, ty + 50 }, HOT);
        line({ right, ty - 1 }, { right, ty + th + 1 }, HOT, .95f, 2); line({ right - 7, ty }, { right, ty }, HOT, .95f, 2); line({ right - 7, ty + th }, { right, ty + th }, HOT, .95f, 2);
        text(L"RUNS YOUR OWN COPY ON THIS PC", f_sub, { 66, ty + th + 10, 600, ty + th + 32 }, 0xE9A08C);
        SYSTEMTIME st; GetLocalTime(&st); wchar_t clk[16]; swprintf(clk, 16, L"%02d:%02d", st.wHour, st.wMinute); text(clk, f_clock, { W - 264, ty - 2, W - 64, ty + 34 }, HOT);
        if (!own_version.empty()) { uint32_t vc = 0xE9A08C; std::wstring v = L"VERSION " + own_version; if (us == UpdateState::newest) { v += L"  \x2713  UP TO DATE"; vc = HOT; } else if (us == UpdateState::unknown && asked) { const std::string why = updater.error(); v += why.empty() ? L"  \x00B7  GITHUB COULD NOT BE REACHED" : L"  \x00B7  " + wide(why); vc = AMBER; }
            const float w = measure(v, f_sub, 2000).width; text(v, f_sub, { W - 65 - w, ty + 38, W - 40, ty + 60 }, vc); }
        // the list: what there is to do. The chosen entry glows; its brackets move and are drawn every frame
        const float mx = 64, mw = 356, mh = std::min(46.f, 486.f / std::max<size_t>(buttons.size(), 1) - 5); float my = std::max(150.f, 372 - buttons.size() * (mh + 5) / 2); if (buttons.size() < 5) my = 262; const float list_top = my;
        for (size_t k = 0; k < buttons.size(); k++) { Button& b = buttons[k]; b.r = { mx, my, mx + mw, my + mh }; my += mh + 5; const D2D1_RECT_F tr{ b.r.left + 26, b.r.top + 8, b.r.right - 8, b.r.bottom }; const bool on = (int)k == focus;
            if (on) glow_text(fit(b.label, f_menu, mw - 34), f_menu, tr, HOT); else { line({ b.r.left + 6, b.r.top + 8 }, { b.r.left + 6, b.r.bottom - 8 }, b.news ? AMBER : RED, .75f, 2); if (b.news) glow_text(fit(b.label, f_menu, mw - 34), f_menu, tr, AMBER, 0xFF7A12, .7f); else text(fit(b.label, f_menu, mw - 34), f_menu, tr, RED); } }
        for (float y = list_top - 14; y < my + 10; y += 9) line({ mx - 22, y }, { mx - ((int)((y - list_top + 14) / 9) % 5 ? 17.f : 11.f), y }, RED, .40f);
        // the player's copy: its name, then what was found and what is still needed, on a panel as high as its texts need, with its lower edge in place
        const float bottom = 646, pt = std::max(150.f, std::min(330.f, bottom - need)); const D2D1_RECT_F box{ 470, pt, W - 64, std::max(bottom - 90, pt + need) }; panel(box);
        const std::wstring title = i.sfo.title.empty() ? (i.status == Status::checking ? L"Looking for your game\x2026" : L"No game found") : wide(i.sfo.title); glow_text(title, f_title, { box.left + 2, pt - 60, box.right, pt - 8 }, HOT, 0xFF4A12, .8f);
        if (!i.sfo.title_id.empty()) { const float w = measure(title, f_title, 2000).width; text(wide(i.sfo.title_id) + L"   \x00B7   VERSION " + wide(i.have_update ? std::string(kGameRequired.app_ver) : !i.update_sfo.app_ver.empty() ? i.update_sfo.app_ver : i.sfo.app_ver.empty() ? i.sfo.version : i.sfo.app_ver), f_sub, { box.left + w + 26, pt - 38, box.right, pt - 14 }, 0xFFC0A8); }
        float y = box.top + 16; const float lx = box.left + 22, vx = lx + 118, rx = box.right - 22;
        auto row = [&](const wchar_t* label, const std::wstring& v, uint32_t c = TEXT, bool one_line = false) { const std::wstring t = one_line ? fit(v, f_value, rx - vx) : v; const float h = std::max(measure(t, f_value, rx - vx).height, 21.f); text(label, f_label, { lx, y + 2, vx - 6, y + 24 }, AMBER); text(t, f_value, { vx, y, rx, y + h + 2 }, c); y += h + 9; };
        auto where = [&](const fs::path& p) { if (p.empty()) return std::wstring(L"\x2717  not found"); const fs::path r = p.lexically_relative(data_folder); fs::path s = !r.empty() && *r.begin() != L".." ? r : p; if (s == L".") return std::wstring(L"\x2713  right in the DATA FOLDER"); return L"\x2713  " + s.make_preferred().wstring(); };
        const bool have_data = !i.data.empty() || (!i.update.empty() && update_has_data(i.update)), have_update = i.have_update; const GameVersion* gv = game_version(i.sfo.title_id);
        if (films_ask) { // REMOVE 3D FILMS: what goes, what stays, and that it is for good
            row(L"3D FILMS", L"Remove the films made for the game's 3D mode? That frees " + gb(i.films.bytes, 1) + L" (" + std::to_wstring(i.films.file.size()) + L" files).", HOT);
            row(L"STAYS", L"All normal films and cut scenes. In 2D nothing changes. With VIEW IN 3D turned on, the films are flat from then on; the game itself is still in 3D.");
            row(L"GOES", L"Only the files ending in _3D.BIK, in STEREO and TABOO\\STEREO of this folder:\n" + (i.ps3_game / L"USRDIR\\MOVIES").make_preferred().wstring());
            row(L"FOR GOOD", L"They are deleted, not moved to the Recycle Bin. To have them back, extract your disc again.", AMBER);
        } else {
        row(L"DATA FOLDER", fs::path(data_folder).make_preferred().wstring() + (chosen_scan.empty() ? L"" : L"   (chosen)"), TEXT, true);
        if (i.status != Status::checking) {
            row(L"GAME", i.status == Status::iso_problem ? L"\x2717  " + i.iso.filename().wstring() : i.status == Status::bad_archive || i.status == Status::split_archive || i.status == Status::joining ? L"\x2717" + where(i.iso.empty() ? i.folder : i.iso).substr(1) : where(i.ps3_game.empty() ? fs::path() : i.iso.empty() ? i.folder : i.iso), i.ps3_game.empty() || i.status == Status::bad_archive || i.status == Status::split_archive || i.status == Status::joining ? AMBER : TEXT, true);
            if (i.status != Status::other_disc) { row(L"UPDATE 1.14", !have_update ? where({}) : have_data ? where(i.update) : L"\x2717" + where(i.update).substr(1) + L"   (its patches are missing)", have_update && have_data ? TEXT : AMBER, true); if (!i.data.empty()) row(L"ITS PATCHES", where(i.data), TEXT, true); }
            if (i.status != Status::other_disc && (!have_update || i.ps3_game.empty())) row(L"REQUIRED", L"Killzone 3 (USA BCUS98234, Europe BCES01007 or Asia BCAS25008) and update " + wide(kGameRequired.app_ver) + L" with its EBOOT and added data decrypted", AMBER); // once all of it is there, STATUS says so
            if (have_update) { const Added& a = i.added; row(L"ADDED DATA", !a.file.empty() ? where(a.file) : a.odd ? L"\x2717  damaged or a different file" : a.locked ? L"\x2717  still encrypted" : L"\x2717  not found", a.file.empty() ? AMBER : TEXT, true); }
            if (!i.ps3_game.empty()) { const std::string have = dlc_list(i.dlc, 0), locked = dlc_list(i.dlc, 1), odd = dlc_list(i.dlc, 2); std::wstring t; auto add = [&](const std::string& l, const wchar_t* mark, const wchar_t* tail) { if (!l.empty()) t += (t.empty() ? L"" : L"\n") + std::wstring(mark) + (l.size() > 1 ? L"  map packs " : L"  map pack ") + wide(l) + tail; };
                add(have, L"\x2713", L""); add(locked, L"\x2717", L" still encrypted, not used"); add(odd, L"\x2717", L" damaged or not Killzone 3's, not used"); row(L"DLC", t.empty() ? L"none (optional)" : t, locked.empty() && odd.empty() ? TEXT : AMBER); } }
        if (!i.note.empty()) row(L"NOTE", wide(i.note));
        if (!gv && !i.eboot.empty()) row(L"NOTE", L"K3XPC was not tested with " + wide(i.sfo.title_id) + L", but its update 1.14 is the same game code. Please report anything that looks wrong.", AMBER);
        uint32_t sc; const std::wstring sl = status_line(i, sc); row(L"STATUS", sl, sc);
        auto say = [&](const std::wstring& t, uint32_t c = 0xE8C9BB) { const float h = measure(t, f_small, rx - lx).height; text(t, f_small, { lx, y, rx, y + h + 2 }, c); y += h + 6; };
        auto bar = [&](float part) { constexpr int N = 48; const float w = (rx - lx + 3) / N; for (int k = 0; k < N; k++) { const float a = std::clamp(part * N - k, 0.f, 1.f), x = lx + k * w; fill({ x, y + 3, x + w - 3, y + 15 }, RED, .17f); if (a > .02f) { fill({ x - 1, y + 1, x + w - 2, y + 17 }, 0xFF5A12, .20f * a); fill({ x, y + 3, x + w - 3, y + 15 }, k + 1 >= part * N ? HOT : 0xFF7A2C, a); } } y += 24; };
        // an update, the build while it runs, or its error when it failed
        if (updater.busy() || (us == UpdateState::failed && i.status != Status::building)) {
            const double g = (double)updater.got, n = (double)std::max<uint64_t>(updater.size, 1), f = std::min(g / n, 1.0); wchar_t b[200];
            if (us == UpdateState::failed) say(L"The update was not installed: " + wide(updater.error()) + L". K3XPC still works as it is.", BAD);
            else { bar((float)(us == UpdateState::downloading ? .8 * f : us == UpdateState::checking_file ? .8 : us == UpdateState::unpacking ? .8 + .15 * f : .95 + .05 * f));
                if (us == UpdateState::downloading) swprintf(b, 200, L"Downloading K3XPC %ls from GitHub   %.0f of %.0f MB", wide(updater.version).c_str(), g / 1e6, n / 1e6); else swprintf(b, 200, L"%ls", us == UpdateState::checking_file ? L"Checking the download" : us == UpdateState::unpacking ? L"Unpacking" : L"Installing");
                say(b, HOT); say(L"Your saves, settings and game files stay as they are. K3XPC restarts by itself and shows what changed."); }
        } else if (i.status == Status::joining && joining) {
            const double d = (double)joining->done, n = (double)std::max<uint64_t>(i.split.size, 1); bar((float)std::min(d / n, 1.0)); wchar_t b[100]; swprintf(b, 100, L"Joining data_ps3.psarc   %.1f of %.1f GB", d / 1073741824, n / 1073741824); say(b, HOT); say(L"This happens once. The pieces stay as they are.");
        } else if (i.status == Status::building && build) {
            static const wchar_t* names[] = { L"", L"Checking the EBOOT", L"Translating the game's code", L"Translating the SPU programs", L"Compiling", L"Linking", L"Collecting the shaders from your copy", L"Preparing the shaders for your graphics card", L"Done", L"Failed", L"Cancelled" };
            const BuildStage s = build->stage; const uint32_t d = build->done, n = build->total; const double el = (GetTickCount64() - build_started) / 1000.0; const bool only = build->shaders_only; const float from = only ? .03f : .70f;
            bar(s == BuildStage::compile && n ? 0.08f + 0.58f * d / n : s == BuildStage::link ? 0.67f : s == BuildStage::shaders ? from : s == BuildStage::pipelines ? from + (n ? (1 - from) * d / n : 0) : s == BuildStage::spu ? 0.05f : s == BuildStage::ppu ? 0.03f : 0.01f);
            wchar_t b[160]; swprintf(b, 160, L"%ls%ls   %.0f s", names[(int)s], s == BuildStage::compile ? (L"  " + std::to_wstring(d) + L" of " + std::to_wstring(n) + L" files").c_str() : s == BuildStage::pipelines && n ? (L"  " + std::to_wstring(d) + L" of " + std::to_wstring(n)).c_str() : L"", el);
            say(b, HOT); say(L"This happens once: the game's code and shaders are made from your copy and compiled on this PC.");
        } else if (i.status == Status::build_failed) {
            const std::wstring w = wide(i.detail); const float each = measure(L"X", f_small, 100).height, h = std::min(measure(w, f_small, rx - lx).height, floorf(220 / each) * each); text(w, f_small, { lx, y, rx, y + h + 2 }, BAD); y += h + 6; say(L"All of it is in userdata\\k3xpc.log, in K3XPC's folder.");
        } else if (i.status == Status::needs_shaders) {
            say(L"PREPARE SHADERS has your graphics card's driver compile every shader of the game now (after a map pack was added: only what is new), so that nothing waits for one while you play. It takes from half a minute to a few minutes.");
        } else if (i.status == Status::needs_build) {
            say(L"First launch: a few minutes, longer on an older PC. It builds the game's code and compiles every shader for your graphics card. Nothing is downloaded, and nothing of the game leaves this PC.");
            say(L"THREADS: more is faster. Each compiler can use up to 256 MB of memory; AUTO uses as many as the free memory allows.");
        }
        if (!films_said.empty()) row(L"3D FILMS", films_said, films_bad ? BAD : TEXT);
        }
        need = y + 12 - box.top;
        line({ 64, H - 60 }, { W - 64, H - 60 }, RED, .35f);
        const wchar_t* buttons_hint = !by_pad ? L"ENTER  SELECT      ESC  " : nintendo_labels ? L"\x24B7  SELECT      \x24B6  " : L"\x24B6  SELECT      \x24B7  ";
        text(std::wstring(L"\x2191 \x2193  CHOOSE      ") + buttons_hint + (films_ask ? L"BACK" : L"QUIT"), f_sub, { 64, H - 48, 640, H - 24 }, 0xFFB09A);
        { const std::wstring own = L"K3XPC needs your own copy of the game. It ships nothing of it."; text(own, f_small, { W - 64 - measure(own, f_small, 2000).width - 2, H - 49, W - 60, H - 24 }, 0xD79F8D); }
    }
    bool make_target() {
        drop_layers(); rt = {}; hrt = {};
        if (offscreen) { d2d->CreateWicBitmapRenderTarget(offscreen, D2D1::RenderTargetProperties(), rt.put()); return rt != nullptr; }
        RECT r; GetClientRect(hwnd, &r); const D2D1_SIZE_U px = D2D1::SizeU(std::max<LONG>(1, r.right), std::max<LONG>(1, r.bottom));
        HRESULT h = d2d->CreateHwndRenderTarget(D2D1::RenderTargetProperties(), D2D1::HwndRenderTargetProperties(hwnd, px), hrt.put());
        if (FAILED(h)) { // the graphics driver would not: Direct2D's own software renderer then
            kz_log("launcher: no hardware render target (%08lX), drawing in software", (unsigned long)h);
            h = d2d->CreateHwndRenderTarget(D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE), D2D1::HwndRenderTargetProperties(hwnd, px), hrt.put());
        }
        if (FAILED(h) || !hrt) { kz_log("launcher: cannot draw its window (%08lX)", (unsigned long)h); return false; }
        const UINT dpi = GetDpiForWindow(hwnd); hrt->SetDpi((float)dpi, (float)dpi); hrt->QueryInterface(rt.put()); return rt != nullptr;
    }
    void save_shot(const fs::path& p) { // the offscreen page as PNG
        Com<IWICStream> st; Com<IWICBitmapEncoder> e; Com<IWICBitmapFrameEncode> fr;
        if (FAILED(wic->CreateStream(st.put())) || FAILED(st->InitializeFromFilename(p.c_str(), GENERIC_WRITE)) || FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, e.put()))) return;
        e->Initialize(st, WICBitmapEncoderNoCache); e->CreateNewFrame(fr.put(), nullptr); fr->Initialize(nullptr); fr->WriteSource(offscreen, nullptr); fr->Commit(); e->Commit();
    }
    void activate() { if (focus >= 0 && focus < (int)buttons.size()) { auto f = buttons[focus].act; f(); } }
    void move(int d) { if (!buttons.empty()) focus = (focus + d + (int)buttons.size()) % (int)buttons.size(); }
    D2D1_POINT_2F page(LPARAM lp) { const float dpi = (float)GetDpiForWindow(hwnd) / 96.f; return { (GET_X_LPARAM(lp) / dpi - ox) / scale, (GET_Y_LPARAM(lp) / dpi - oy) / scale }; }
    int hit(D2D1_POINT_2F p) { for (size_t k = 0; k < buttons.size(); k++) { auto& r = buttons[k].r; if (p.x >= r.left && p.x < r.right && p.y >= r.top && p.y < r.bottom) return (int)k; } return -1; }
    void pad() {
        XINPUT_STATE s; WORD held = 0; float sx = 0; const double now_s = now();
        for (DWORD u = 0; u < 4; u++) if (now_s < pad_look[u]) continue; else if (XInputGetState(u, &s) != ERROR_SUCCESS) pad_look[u] = now_s + 1.5; else { held |= s.Gamepad.wButtons; if (std::abs(s.Gamepad.sThumbLX) > std::abs(sx)) sx = s.Gamepad.sThumbLX; } // asking for a controller that is not there is slow: every 1.5 s
        // Settings are loaded after the launcher. Follow the pad that navigated it.
        int button_pad = -1, stick_pad = -1; // -1 denotes native XInput
        for (int i = 0; i < 4; ++i) {
            PadState p;
            if (!sdl_pad_read(i, p)) continue;
            const WORD before = held;
            if (p.d1 & 16) held |= XINPUT_GAMEPAD_DPAD_UP;
            if (p.d1 & 32) held |= XINPUT_GAMEPAD_DPAD_RIGHT;
            if (p.d1 & 64) held |= XINPUT_GAMEPAD_DPAD_DOWN;
            if (p.d1 & 128) held |= XINPUT_GAMEPAD_DPAD_LEFT;
            if (p.d2 & 64) held |= XINPUT_GAMEPAD_A;
            if (p.d2 & 32) held |= XINPUT_GAMEPAD_B;
            if (held & ~before & ~pad_last) button_pad = i;
            const float x = float((int(p.lx) - 128) * 256);
            if (std::abs(x) > std::abs(sx)) { sx = x; stick_pad = i; }
        }
        const WORD down = held & ~pad_last; pad_last = held;
        const float st = sx > 16000 ? 1.f : sx < -16000 ? -1.f : 0.f;
        if (down || (st && (!by_pad || st != stick_last))) {
            const int source = down ? button_pad : stick_pad;
            nintendo_labels = source >= 0 && sdl_pad_switch_layout(source);
            by_pad = true;
        }
        if (down & (XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_UP)) move(-1); if (down & (XINPUT_GAMEPAD_DPAD_RIGHT | XINPUT_GAMEPAD_DPAD_DOWN)) move(1);
        if (st != stick_last && st) move((int)st); stick_last = st;
        if (down & XINPUT_GAMEPAD_A) activate(); if (down & XINPUT_GAMEPAD_B) back();
    }
};
Ui* ui;

LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_SIZE: if (ui) { ui->shown = w != SIZE_MINIMIZED; if (ui->hrt && ui->shown) { ui->hrt->Resize(D2D1::SizeU(LOWORD(l), HIWORD(l))); ui->drop_layers(); } } return 0;
    case WM_PAINT: ValidateRect(h, nullptr); if (ui) ui->drawn_key.clear(); return 0;
    case WM_DPICHANGED: { const RECT* r = (const RECT*)l; SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); if (ui && ui->hrt) { ui->hrt->SetDpi((float)HIWORD(w), (float)HIWORD(w)); ui->drop_layers(); } return 0; }
    case WM_MOUSEMOVE: if (ui) { if (l != ui->mouse_last) { if (ui->mouse_last != -1) ui->by_pad = false; ui->mouse_last = l; } // Windows also sends it when nothing moved
        const int k = ui->hit(ui->page(l)); if (k >= 0) ui->focus = k; } return 0;
    case WM_LBUTTONUP: if (ui) { const int k = ui->hit(ui->page(l)); if (k >= 0) { ui->focus = k; ui->activate(); } } return 0;
    case WM_KEYDOWN: if (ui) ui->by_pad = false;
        if (!ui) break;
        if (w == VK_LEFT || w == VK_UP || (w == VK_TAB && GetKeyState(VK_SHIFT) < 0)) ui->move(-1); else if (w == VK_RIGHT || w == VK_DOWN || w == VK_TAB) ui->move(1);
        else if (w == VK_RETURN || w == VK_SPACE) ui->activate(); else if (w == VK_ESCAPE) ui->back();
        return 0;
    case WM_CLOSE: if (ui) ui->quit = true; return 0;
    case WM_ACTIVATE: if (ui) ui->active = LOWORD(w) != WA_INACTIVE; if (ui && LOWORD(w) != WA_INACTIVE) { Status st; bool failed; { std::lock_guard g(info_lock); st = info.status; failed = !info.detail.empty(); } // back from Explorer: look at the data folder again
        if (st == Status::no_folder || st == Status::no_game || st == Status::other_disc || st == Status::bad_archive || (st == Status::split_archive && !failed) || st == Status::no_update || st == Status::no_update_data || st == Status::no_added_data || st == Status::no_eboot || st == Status::encrypted || st == Status::other_copy || st == Status::not_elf) check(); } break;
    }
    return DefWindowProcW(h, m, w, l);
}
}

// The new version starts in a process of its own, with the notes beside it
static void restart_updated() {
    const fs::path exe = root / "K3XPC.exe", notes = root / "what changed.txt"; STARTUPINFOW si{ sizeof si }; PROCESS_INFORMATION pi{}; std::wstring cmd = L"\"" + exe.wstring() + L"\"";
    if (!getenv("KZ_LAUNCHER_SHOTS")) ShellExecuteW(nullptr, L"open", notes.c_str(), nullptr, root.c_str(), SW_SHOWNORMAL);
    SetEnvironmentVariableW(L"KZ_UPDATE_AS", nullptr); kz_log("update: starting the new version"); FILE* x; _wfreopen_s(&x, L"NUL", L"w", stderr); _wfreopen_s(&x, L"NUL", L"w", stdout); // lets go of k3xpc.log, which the new one keeps as the log before
    if (CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, root.c_str(), &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); } else MessageBoxW(nullptr, L"The update is installed. Start K3XPC.exe again.", L"K3XPC", MB_OK | MB_ICONINFORMATION);
}
static LaunchChoice run_page(bool checked = false) {
    Ui u; ui = &u; u.t0 = GetTickCount64() / 1000.0;
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, u.d2d.put());
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(u.dw.put()));
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(u.wic.put()));
    u.init_fonts();
    WNDCLASSEXW c{ sizeof c }; c.lpfnWndProc = proc; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"k3xpc_launcher";
    c.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));   /* the arrow */
    c.hIcon = LoadIconW(c.hInstance, MAKEINTRESOURCEW(1));        /* K3XPC's (runtime/res/k3xpc.rc) */
    if (!RegisterClassExW(&c)) kz_log("launcher: RegisterClassExW failed (%lu)", GetLastError());
    const UINT dpi = GetDpiForSystem(); RECT work{ 0, 0, 1920, 1080 }; SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0); const int ww = work.right - work.left, wh = work.bottom - work.top;
    // The page grows with its window: on a large screen the window takes 72 % of its height, so that the texts are not tiny on 1440 or 2160 lines without Windows' scaling
    const int ph = std::min({ std::max(MulDiv(720, dpi, 96), wh * 72 / 100), wh * 92 / 100, ww * 92 / 100 * 9 / 16 }), pw = ph * 16 / 9; RECT r{ 0, 0, pw, ph }; AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
    u.hwnd = CreateWindowExW(0, c.lpszClassName, L"K3XPC", WS_OVERLAPPEDWINDOW, work.left + (ww - (r.right - r.left)) / 2, work.top + std::max(0L, (wh - (r.bottom - r.top)) / 2), r.right - r.left, r.bottom - r.top, nullptr, nullptr, c.hInstance, nullptr);
    if (!u.hwnd) kz_log("launcher: CreateWindowExW failed (%lu)", GetLastError());
    // Tests: KZ_LAUNCHER_SHOTS=folder draws off screen (no window shown) and saves the page every 2 s; KZ_LAUNCHER_KEYS="2:right,3:enter" presses keys
    fs::path shots; if (const wchar_t* e = _wgetenv(L"KZ_LAUNCHER_SHOTS")) { shots = e; fs::create_directories(shots); u.wic->CreateBitmap(1280, 720, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, u.offscreen.put()); }
    struct Key { double at; WPARAM vk; }; std::vector<Key> keys;
    if (const char* e = getenv("KZ_LAUNCHER_KEYS")) for (std::string k : [&] { std::vector<std::string> v; std::string x = e; size_t a = 0; for (size_t b; (b = x.find(',', a)) != std::string::npos; a = b + 1) v.push_back(x.substr(a, b - a)); v.push_back(x.substr(a)); return v; }()) {
        const size_t c = k.find(':'); if (c == std::string::npos) continue; const std::string n = k.substr(c + 1);
        keys.push_back({ atof(k.c_str()), (WPARAM)(n == "left" || n == "up" ? VK_UP : n == "right" || n == "down" ? VK_DOWN : n == "enter" ? VK_RETURN : n == "esc" ? VK_ESCAPE : 0) });
    }
    if (!u.make_target()) {
        MessageBoxW(nullptr, L"K3XPC cannot draw its window on this PC (Direct2D). Updating the graphics driver may help; userdata\\k3xpc.log has the details.", L"K3XPC", MB_OK | MB_ICONERROR);
        DestroyWindow(u.hwnd); UnregisterClassW(c.lpszClassName, c.hInstance); ui = nullptr; return {};
    }
    if (shots.empty()) ShowWindow(u.hwnd, SW_SHOWNORMAL);
    double next_shot = 1.0; int shot_n = 0;
    Updater::tidy(root); look_for_update(); ensure_data_folder(); if (!checked) check(); // checked: a start with --play already looked, and found something to show
    while (!u.quit) {
        MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        if (u.quit || !u.rt) break;
        // In front: 30 frames a second, and at once when something changes. Behind another window: nothing moves, and it is drawn only when it says something new. Minimised: nothing is drawn.
        const bool front = u.active || !shots.empty(); if (front) u.pad(); u.follow(); if (u.shown && (front ? Ui::now() - u.painted > 0.031 || u.changed() : u.changed())) u.draw(); if (u.quit) break;
        if (shots.empty()) MsgWaitForMultipleObjectsEx(0, nullptr, front && u.shown ? 10 : 200, QS_ALLINPUT, MWMO_INPUTAVAILABLE); // sleeps until then or until the mouse, a key or Windows has something
        { const double t = GetTickCount64() / 1000.0 - u.t0; for (auto& k : keys) if (k.vk && t >= k.at) { proc(u.hwnd, WM_KEYDOWN, k.vk, 0); k.vk = 0; } }
        if (!shots.empty()) {
            const double t = GetTickCount64() / 1000.0 - u.t0; Sleep(16);
            if (t >= next_shot) { wchar_t n[32]; swprintf(n, 32, L"launcher_%03d.png", shot_n++); u.save_shot(shots / n); next_shot += 2; }
            if (shot_n > 120) u.quit = true;
        }
    }
    if (getenv("KZ_LAUNCHER_COST")) kz_log("launcher: cost %.3f ms a frame, of it what glows %.3f, handing it over and waiting for the monitor %.3f; %d frames, the page %d times", 1000 * u.cost / std::max(u.cost_n, 1), 1000 * u.cost_glow / std::max(u.cost_n, 1), 1000 * u.cost_wait / std::max(u.cost_n, 1), u.cost_n, u.page_n);
    end_join(); if (build) build->cancel = true; if (build_thread.joinable()) build_thread.join(); updater.cancel = true; if (update_thread.joinable()) update_thread.join();
    if (u.updated) { u.choice = {}; restart_updated(); }
    DestroyWindow(u.hwnd); UnregisterClassW(c.lpszClassName, c.hInstance); ui = nullptr;
    return u.choice;                                                // u and its COM objects go here, before CoUninitialize
}

LaunchChoice launcher_run(bool direct) {
    root = game_install_root(); config_file = root / "k3xpc.cfg"; load_folder();
    if (direct) { // --play, the DESKTOP SHORTCUT: the same checks without a window; when all is ready the game starts at once, else the launcher shows what is missing
        ensure_data_folder(); check();
        for (;;) { { std::lock_guard g(info_lock); if (info.status != Status::checking && info.status != Status::combining) { if (info.status == Status::ready) return ready_choice(); break; } } Sleep(10); }
        kz_log("launcher: started with --play, but not ready: the launcher shows why");
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    LaunchChoice out = run_page(direct);
    CoUninitialize(); return out;
}
