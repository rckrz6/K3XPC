#include "cheats.h"
#include "pad_map.h"
#include "port_menu.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <fstream>
#include <windows.h>
#ifdef _WIN32
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#else
#include "hashes.h"
#if KZ_GAME == 3 && defined(K2XPC_LINUX)
#include <bcrypt.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#endif
#include "sysutil.h"
#include "hle.h"
#include "kbm_state.h"
#include "port_settings.h"
#include <algorithm>
#include "port_text.h"
#include "services.h"
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
#include "net.h"
#include "dialogs.h"
#include "game_build.h"
#endif
#include "trophy.h"
#include "trophy_rows.h"
#include <atomic>
#include <ctime>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <string>
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
#include <string_view>
#endif

// ---- inflate (RFC 1950, 1951)
namespace {
struct Inflate {
    const u8* p, * e; u32 bits = 0, n = 0; bool bad = false; std::vector<u8>& o;
    u32 get(u32 k) { while (n < k) { if (p == e) { bad = true; return 0; } bits |= (u32)*p++ << n; n += 8; } u32 v = bits & ((1u << k) - 1); bits >>= k; n -= k; return v; }
    struct Huff { u16 count[16]{}, sym[288]; };
    static void build(Huff& h, const u8* len, u32 k) { memset(h.count, 0, sizeof h.count); for (u32 i = 0; i < k; i++) h.count[len[i]]++; h.count[0] = 0; u16 at[16]{}; for (int i = 1; i < 15; i++) at[i + 1] = at[i] + h.count[i]; for (u32 i = 0; i < k; i++) if (len[i]) h.sym[at[len[i]]++] = (u16)i; }
    u32 decode(const Huff& h) { int code = 0, first = 0, index = 0; for (int l = 1; l < 16; l++) { code |= get(1); if (bad) return 0; int c = h.count[l]; if (code - c < first) return h.sym[index + code - first]; index += c; first = (first + c) << 1; code <<= 1; } bad = true; return 0; }
    void codes(const Huff& lit, const Huff& dist) {
        static const u16 lb[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 }, db[] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
        static const u8 le[] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 }, de[] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
        while (!bad) {
            u32 s = decode(lit); if (s < 256) { o.push_back((u8)s); continue; } if (s == 256) return; s -= 257; if (s >= 29) { bad = true; return; }
            u32 len = lb[s] + get(le[s]), d = decode(dist); if (d >= 30) { bad = true; return; } size_t back = db[d] + get(de[d]); if (back > o.size()) { bad = true; return; } while (len--) o.push_back(o[o.size() - back]);
        }
    }
    bool run() {
        if (e - p < 6 || (p[0] & 15) != 8 || (p[0] << 8 | p[1]) % 31 || p[1] & 32) return false; p += 2;
        for (bool last = false; !last && !bad;) {
            last = get(1); u32 type = get(2);
            if (type == 0) { bits = n = 0; if (e - p < 4) return false; u32 len = p[0] | p[1] << 8; p += 4; if ((size_t)(e - p) < len) return false; o.insert(o.end(), p, p + len); p += len; }
            else if (type == 1) { u8 l[320]; for (int i = 0; i < 288; i++) l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8; memset(l + 288, 5, 30); Huff a, b; build(a, l, 288); build(b, l + 288, 30); codes(a, b); }
            else if (type == 2) {
                u32 hl = get(5) + 257, hd = get(5) + 1, hc = get(4) + 4; static const u8 ord[] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 }; u8 l[320]{}; for (u32 i = 0; i < hc; i++) l[ord[i]] = (u8)get(3); Huff c, a, b; build(c, l, 19); memset(l, 0, sizeof l); if (hl > 286 || hd > 30) return false;
                for (u32 i = 0; i < hl + hd && !bad;) { u32 s = decode(c), r; u8 v = 0; if (s < 16) { l[i++] = (u8)s; continue; } if (s == 16) { if (!i) return false; v = l[i - 1]; r = 3 + get(2); } else r = s == 17 ? 3 + get(3) : 11 + get(7); if (i + r > hl + hd) return false; while (r--) l[i++] = v; }
                build(a, l, hl); build(b, l + hl, hd); codes(a, b);
            } else return false;
        }
        return !bad;
    }
};
}
static constexpr u64 be(const u8* p, int n) { u64 v = 0; while (n--) v = v << 8 | *p++; return v; }
static void put(u8* p, int n, u64 v) { while (n--) { p[n] = (u8)v; v >>= 8; } }

// ---- the page
static bool replace_once(std::string& s, const std::string& a, const std::string& b) { size_t i = s.find(a); if (i == s.npos || s.find(a, i + 1) != s.npos) { kz_log("port menu: \"%.60s\" is not in the page exactly once", a.c_str()); return false; } s.replace(i, a.size(), b); return true; }
// The page being edited is in this language (its path in the archive says which): what we add is said in it. The page reports it as it opens (says_lang).
static int page_lang = LANG_EN; static std::string T(const char* english) { return tr(english, page_lang); }
static const std::string nl = "\r\n"; static std::string tag(const char* what, int g) { return std::string("<_") + what + ": name=\"!\" g=\"" + std::to_string(g) + "\" />"; }
// The graphics options, the same in the main and in the pause menu: rows like the button mapping of the original menu, a value between two arrows. The value is a list with one entry; what the arrows do to it is up to us (PORTD, PORTG).
// Three lists: GRAPHICS (rows 0 .. GFX_POST - 1, then SET FOV TO DEFAULT), POST PROCESSING (up to GFX_PAD) and CONTROLLER (the rest). Tags are numbered: GRAPHICS gets g, its rows g + 1 .., the default
// g + 1 + GFX_POST; then each further list and its rows after it (GFX_OWN in all). The values are numbered from `inner` on, two for each row (2 * GFX_ROWS).
static constexpr int GFX_OWN = GFX_ROWS + 4, GFX_NUMBERS = GFX_OWN + 2 * GFX_ROWS;
static std::string gfx_list(const std::string& script, int g, int inner) {
    auto rows = [&](const char* name, int first, int end, int at) {
        std::string list = " <_l name=\"" + std::string(name) + "\" c=\"_Normal\" p=\"16,14,620," + std::to_string((std::max<int>(GFX_POST, GFX_PAD - GFX_POST) + 2) * 29) + "\" a=\"true\" bn=\"DOWN_BUTTON\" bp=\"UP_BUTTON\" g=\"" + std::to_string(at) + "\" />";
        for (int i = first; i < end; i++) { const std::string n = std::to_string(i); const int v = inner + i * 2, k = i - first;
            list += " <_i name=\"gi" + n + "\" c=\"_Medium\" p=\"," + (k ? std::to_string(k * 29) : "") + ",620,29\" g=\"" + std::to_string(at + 1 + k) + "\" /> <_t name=\"gn" + n + "\" c=\"_Medium\" >" + T(gfx_label(i)) + "</_t> <_l name=\"gl" + n + "\" c=\"ArrowedListbox\" p=\"280,,220,29\" a=\"true\" bn=\"RIGHT_BUTTON\" bp=\"LEFT_BUTTON\" g=\"" + std::to_string(v) + "\" m=\"true\" /> <_i name=\"go" + n + "\" c=\"TransparentCenteredItem\" p=\",,220,\" g=\"" + std::to_string(v + 1) + "\" />" + tag("i", v + 1) + " " + tag("l", v) + " " + tag("i", at + 1 + k); }
        return list; };
    const int post = g + 2 + GFX_POST, pad = post + 1 + GFX_PAD - GFX_POST;
    return rows("listPortGraphics", 0, GFX_POST, g) + " <_i name=\"giR\" c=\"_Medium\" p=\"," + std::to_string(GFX_POST * 29 + 29) + ",620,29\" g=\"" + std::to_string(g + 1 + GFX_POST) + "\" h=\"static://script." + script + ".GR()\" t=\"" + T("SET FOV TO DEFAULT") + "\" />" + tag("i", g + 1 + GFX_POST) + " " + tag("l", g)
        + rows("listPortPost", GFX_POST, GFX_PAD, post) + " " + tag("l", post) + rows("listPortPad", GFX_PAD, GFX_ROWS, pad) + " " + tag("l", pad);
}
// MOUSE AND KEYBOARD, in the main and in the pause menu: a slider and rows with what kbm.cpp says. The list is longer than its window and scrolls.
// Tags: the list gets g, the sliders' rows g + 1 (mouse) and g + 2 (vehicles), the rows g + 3 .. (KEY_NUMBERS in all)
static constexpr int KEY_NUMBERS = ROW_COUNT + 3;
static std::string keys_list(const std::string& script, int g) {
    std::string list = " <_l name=\"listPortKeys\" c=\"TransparentListScroll\" p=\"16,-12,620,401\" a=\"true\" bn=\"DOWN_BUTTON\" bp=\"UP_BUTTON\" g=\"" + std::to_string(g) + "\" m=\"true\" sa=\"300\" sh=\"false\" /> <_i name=\"ks\" c=\"_Medium\" p=\",,600,29\" g=\"" + std::to_string(g + 1) + "\" t=\"" + T("MOUSE SENSITIVITY") + "\" /> <_r name=\"sliderPort\" c=\"_SliderMedium\" p=\"330,,220,\" a=\"true\" d=\"LEFT_BUTTON\" i=\"RIGHT_BUTTON\" m=\"0\" s=\"0.025\" u=\"1\" x=\"1\" /> " + tag("i", g + 1) + " <_i name=\"kv\" c=\"_Medium\" p=\",29,600,29\" g=\"" + std::to_string(g + 2) + "\" t=\"" + T("VEHICLE SENSITIVITY") + "\" /> <_r name=\"sliderVehicle\" c=\"_SliderMedium\" p=\"330,,220,\" a=\"true\" d=\"LEFT_BUTTON\" i=\"RIGHT_BUTTON\" m=\"0\" s=\"0.025\" u=\"1\" x=\"1\" /> " + tag("i", g + 2);
    for (int i = 0; i < ROW_COUNT; i++) { std::string n = std::to_string(i); list += " <_i name=\"k" + n + "\" c=\"_Medium\" p=\"," + std::to_string(58 + i * 29) + ",600,29\" g=\"" + std::to_string(g + 3 + i) + "\" h=\"static://script." + script + ".K(" + n + ")\" /> <_t name=\"a" + n + "\" c=\"_Medium\" >" + T(kbm_row_label(i)) + "</_t> <_t name=\"b" + n + "\" c=\"_Medium\" p=\"330,,,\" a=\"true\" > </_t> " + tag("i", g + 3 + i); }
    return list + " " + tag("l", g);
}
static std::string keys_functions() {
    return "function K(n)" + nl + "ceTrace(\"PORTK\" .. n)" + nl + "end" + nl + "function KS()" + nl + "ceTrace(\"PORTS\" .. gBrowser:GetTagByName(\"sliderPort\"):GetCurrentValue())" + nl + "end" + nl +
        "function KW()" + nl + "ceTrace(\"PORTW\" .. gBrowser:GetTagByName(\"sliderVehicle\"):GetCurrentValue())" + nl + "end" + nl + "function KV()" + nl + "gBrowser:GetTagByName(\"sliderPort\"):SetCurrentValue(tonumber(ceTrace(\"PORTs\")))" + nl + "gBrowser:GetTagByName(\"sliderVehicle\"):SetCurrentValue(tonumber(ceTrace(\"PORTw\")))" + nl + "for i = 0, " + std::to_string(ROW_COUNT - 1) + nl + "do" + nl + "gBrowser:GetTagByName(\"b\" .. i):SetValue(ceTrace(\"PORTV\" .. i))" + nl + "end" + nl + "end" + nl;
}
// QUIT TO DESKTOP, in the main and in the pause menu: the game's own question, then the same request to quit as closing the window (PORTQ)
static std::string quit_item(const std::string& script, int y, int g) { return " <_i name=\"itemQuitDesktop\" c=\"_Medium\" p=\"," + std::to_string(y) + ",,29\" g=\"" + std::to_string(g) + "\" h=\"static://script." + script + ".QD()\" t=\"" + T("QUIT TO DESKTOP") + "\" />" + tag("i", g); }
static std::string quit_functions(const std::string& script) {
    return "function QD()" + nl + "gBrowserContext:SetPageValue(\"popup.scriptname\", \"" + script + "\")" + nl + "gBrowserContext:SetPageValue(\"popup.id\", \"quitdesktop\")" + nl +
        "gBrowserContext:SetPageValue(\"popup.message\", \"" + T("Are you sure you want to close the game?") + "\")" + nl + "gBrowserContext:SetPageValue(\"popup.ok\", \"" + T("OK") + "\")" + nl + "gBrowserContext:SetPageValue(\"popup.cancel\", \"" + T("CANCEL") + "\")" + nl +
        "gBrowser:OpenPopup(\"file:///kin/menu/popups/popupgeneric.jsp\")" + nl + "end" + nl;
}
static const std::string quit_answer = "if (id == \"quitdesktop\" and value == \"ok\") then" + nl + "ceTrace(\"PORTQ\")" + nl + "end" + nl
    + "if (id == \"cutfps\" and value ~= \"ok\") then" + nl + "ceTrace(\"PORTU\")" + nl + "GV()" + nl + "end" + nl; // CUTSCENE FRAME RATE: only on OK does it stay UNLOCKED
// The warning when CUTSCENE FRAME RATE becomes UNLOCKED: the same popup as QUIT TO DESKTOP
static std::string cut_functions(const std::string& script) {
    return "function CW()" + nl + "gBrowserContext:SetPageValue(\"popup.scriptname\", \"" + script + "\")" + nl + "gBrowserContext:SetPageValue(\"popup.id\", \"cutfps\")" + nl +
        "gBrowserContext:SetPageValue(\"popup.message\", \"" + T("Above 30 frames a second some cutscenes may crash the game. Unlock the cutscene frame rate?") + "\")" + nl + "gBrowserContext:SetPageValue(\"popup.ok\", \"" + T("OK") + "\")" + nl + "gBrowserContext:SetPageValue(\"popup.cancel\", \"" + T("CANCEL") + "\")" + nl +
        "gBrowser:OpenPopup(\"file:///kin/menu/popups/popupgeneric.jsp\")" + nl + "end" + nl;
}
static std::string entry_text(const char* title, const char* about) { return "title = \"" + T(title) + "\", description = \"" + T(about) + "\""; }
static std::string quit_menu() { return "{ " + entry_text("QUIT TO DESKTOP", "Close the game and return to Windows") + ", links = nil }"; }
static std::string says_lang() { return "ceTrace(\"PORTL" + std::to_string(page_lang) + "\")" + nl; }
static std::string gfx_functions() {
    return "function GV()" + nl + says_lang() + "for i = 0, " + std::to_string(GFX_ROWS - 1) + nl + "do" + nl + "gBrowser:GetTagByName(\"go\" .. i):SetCaption(ceTrace(\"PORTT\" .. i))" + nl + "end" + nl + "end" + nl + "function GD()" + nl + "if gBrowser:GetTagByName(\"listPortGraphics\"):IsVisible() then" + nl + "ceTrace(\"PORTG\" .. gBrowser:GetTagByName(\"listPortGraphics\"):GetSelectedIndex())" + nl + "GV()" + nl + "if ceTrace(\"PORTX\") then" + nl + "CW()" + nl + "end" + nl + "end" + nl
        + "if gBrowser:GetTagByName(\"listPortPost\"):IsVisible() then" + nl + "ceTrace(\"PORTG\" .. (gBrowser:GetTagByName(\"listPortPost\"):GetSelectedIndex() + " + std::to_string(GFX_POST) + "))" + nl + "GV()" + nl + "end" + nl
        + "if gBrowser:GetTagByName(\"listPortPad\"):IsVisible() then" + nl + "ceTrace(\"PORTG\" .. (gBrowser:GetTagByName(\"listPortPad\"):GetSelectedIndex() + " + std::to_string(GFX_PAD) + "))" + nl + "GV()" + nl + "end" + nl + "end" + nl + "function GR()" + nl + "ceTrace(\"PORTR\")" + nl + "GV()" + nl + "end" + nl;
}
static const std::string gfx_poll = "if ceTrace(\"PORTD\") then" + nl + "GD()" + nl + "end" + nl;
// The entries of PC SETTINGS, and of OPTIONS in the pause menu from `first` on; the language only in the main menu, as a mission loads its texts and voices when it starts
static std::string port_entries(const std::string& script, int first, bool language) {
    auto entry = [&](int k, const char* list, const char* title, const char* about) { return "{ " + entry_text(title, about) + ", link = \"static://script." + script + ".ShowOptionsSubMenu(" + std::to_string(first + k) + ")\", sub_menu_list=\"" + list + "\", links = {}}," + nl; };
    return entry(0, "listPortGraphics", "GRAPHICS", "Display mode, resolution, MSAA, frame rate and field of view") + entry(1, "listPortPost", "POST PROCESSING", "Change the resolution of the post effects, and switch single ones off")
        + entry(2, "listPortKeys", "MOUSE AND KEYBOARD", "Change the controls") + entry(3, "listPortPad", "CONTROLLER", "Turn vibration off, and choose how quickly the view follows the stick")
        + (language ? "{ " + entry_text("LANGUAGE", "Change the language of the game") + ", link = \"file:///kin/menu/options/languageselect.jsp\", links = {}}," + nl : "");
}
// The port's widget numbers (g) follow the page's own: they were chosen just above 1.01's highest (62 on both pages), and update 1.29
// uses 63 for an item of its own (the engine asserts on a number used twice). So they move up by as much as the page's highest did.
static int numbers_after(const std::string& s, int was_top) { int top = 0; for (size_t i = 0; (i = s.find(" g=\"", i)) != s.npos; i += 4) top = std::max(top, atoi(s.c_str() + i + 4)); return std::max(0, top - was_top); }
static bool edit_page(std::string& s) { // the main menu
    const int d = numbers_after(s, 62);
    // The main list: one entry more below OPTIONS, the two after it move down.
    const int quit_g = 71 + KEY_NUMBERS + GFX_NUMBERS + d; // after the numbers of the graphics and controller lists
    std::string entry = tag("i", 5) + " <_i name=\"itemPort\" c=\"_Medium\" p=\",116,,29\" g=\"" + std::to_string(63 + d) + "\" h=\"static://script.mainmenuscript.SetFocusFirstMenu()\" t=\"" + T("PC SETTINGS") + "\" />" + tag("i", 63 + d), list = tag("l", 29) + "";
    list += gfx_list("mainmenuscript", 71 + KEY_NUMBERS + 2 * GFX_ROWS + d, 71 + KEY_NUMBERS + d); // after every other number on this page: 71 on belong to the key list, which grows with the actions
    // MOUSE AND KEYBOARD: a slider and rows with what kbm.cpp says. The list is longer than its window and scrolls.
    list += keys_list("mainmenuscript", 71 + d);
    const std::string hide = "gBrowser:GetTagByName(\"listPortGraphics\"):SetVisible(false)" + nl + "gBrowser:GetTagByName(\"listPortPost\"):SetVisible(false)" + nl + "gBrowser:GetTagByName(\"listPortPad\"):SetVisible(false)" + nl + "gBrowser:GetTagByName(\"listPortKeys\"):SetVisible(false)" + nl;
    return replace_once(s, "name=\"itemCredits\" c=\"_Medium\" p=\",145,", "name=\"itemCredits\" c=\"_Medium\" p=\",174,") && replace_once(s, tag("i", 7), tag("i", 7) + quit_item("mainmenuscript", 203, quit_g))
        && replace_once(s, "function OnPopupClose(id, value)" + nl, "function OnPopupClose(id, value)" + nl + quit_answer) && replace_once(s, "name=\"itemWebaccess\" c=\"_Medium\" p=\",116,", "name=\"itemWebaccess\" c=\"_Medium\" p=\",145,") && replace_once(s, tag("i", 5), entry) && replace_once(s, tag("l", 29), list)
        && replace_once(s, "function OnEnterPage()" + nl + "gModule:CheckCampaignTrophyUnlocks()",
            "function OnEnterPage()" + nl + says_lang() + "if getn(gMenu) == 6 then" + nl + "gMenu[8] = " + quit_menu() + nl + "gMenu[7] = gMenu[6]" + nl + "gMenu[6] = gMenu[5]" + nl + "gMenu[5] = { " + entry_text("PC SETTINGS", "Settings of the PC version") + ", links = {" + nl + port_entries("mainmenuscript", 1, true) + "} }" + nl + "end" + nl + "gBrowser:GetTagByName(\"sliderPort\"):SetOnChange(\"mainmenuscript.KS\")" + nl + "gBrowser:GetTagByName(\"sliderVehicle\"):SetOnChange(\"mainmenuscript.KW\")" + nl + hide + "gModule:CheckCampaignTrophyUnlocks()")
        && replace_once(s, "function HideAllSettingOptions()" + nl, "function HideAllSettingOptions()" + nl + hide)
        && replace_once(s, "function ShowOptionsSubMenu(subMenuIdx)" + nl, "function ShowOptionsSubMenu(subMenuIdx)" + nl + "gOptionsTable = gMenu[4]" + nl + "if gList:GetSelectedIndex() == 4 then" + nl + "gOptionsTable = gMenu[5]" + nl + "GV()" + nl + "KV()" + nl + "end" + nl)
        && replace_once(s, "function TestMenu()" + nl, gfx_functions() + keys_functions() + quit_functions("mainmenuscript") + cut_functions("mainmenuscript") + "function TestMenu()" + nl)
        && replace_once(s, "function OnUpdatePage()" + nl + "if (gMenuSelectChange", "function OnUpdatePage()" + nl + "if ceTrace(\"PORTC\") then" + nl + "KV()" + nl + "end" + nl + gfx_poll + "if (gMenuSelectChange");
}
static bool edit_pause(std::string& s) { // the pause menu: GRAPHICS, POST PROCESSING, MOUSE AND KEYBOARD and CONTROLLER are the fourth to seventh of its OPTIONS
    const std::string hide = "gBrowser:GetTagByName(\"listPortGraphics\"):SetVisible(false)" + nl + "gBrowser:GetTagByName(\"listPortPost\"):SetVisible(false)" + nl + "gBrowser:GetTagByName(\"listPortPad\"):SetVisible(false)" + nl + "gBrowser:GetTagByName(\"listPortKeys\"):SetVisible(false)" + nl, go = "function ShowOptionsSubMenu(subMenuIdx)" + nl; // the descriptions are in the player's language, so the line is found by its list
    const size_t from = s.find("sub_menu_list=\"listControlSettings\""), to = from == s.npos ? from : s.find("links = {}}," + nl, from); if (to == s.npos || to - from > 1000) { kz_log("port menu: the options of the pause menu are not where they should be"); return false; } const std::string controls = s.substr(from, to - from) + "links = {}}," + nl;
    const int d = numbers_after(s, 62), keys = 63 + GFX_NUMBERS + d, quit_g = keys + KEY_NUMBERS; // after the graphics list's numbers, then after the key list's
    return replace_once(s, tag("l", 29), tag("l", 29) + gfx_list("ingameoptionsscript", 63 + d, 63 + GFX_OWN + d) + keys_list("ingameoptionsscript", keys))
        && replace_once(s, controls, controls + port_entries("ingameoptionsscript", 4, false))
        && replace_once(s, tag("i", 15), tag("i", 15) + " <_i name=\"item6\" c=\"_Medium\" p=\",174,,29\" g=\"" + std::to_string(quit_g + 1) + "\" />" + tag("i", quit_g + 1)) // the page has six places for the entries of OPTIONS; this is the seventh
        && replace_once(s, tag("i", 5), tag("i", 5) + quit_item("ingameoptionsscript", 116, quit_g)) && replace_once(s, "global gPanel = nil", "gMenu[5] = " + quit_menu() + nl + "global gPanel = nil")
        && replace_once(s, "function OnPopupClose(id, value)" + nl, "function OnPopupClose(id, value)" + nl + quit_answer)
        && replace_once(s, "function HideAllSettingOptions()" + nl, "function HideAllSettingOptions()" + nl + hide)
        && replace_once(s, go, go + "GV()" + nl + "KV()" + nl + "gBrowser:GetTagByName(\"sliderPort\"):SetOnChange(\"ingameoptionsscript.KS\")" + nl + "gBrowser:GetTagByName(\"sliderVehicle\"):SetOnChange(\"ingameoptionsscript.KW\")" + nl)
        && replace_once(s, "function DebugMenu()" + nl, gfx_functions() + keys_functions() + quit_functions("ingameoptionsscript") + cut_functions("ingameoptionsscript") + "function DebugMenu()" + nl)
        && replace_once(s, "function OnUpdatePage()" + nl + "if (gMenuSelectChange", "function OnUpdatePage()" + nl + "if ceTrace(\"PORTC\") then" + nl + "KV()" + nl + "end" + nl + gfx_poll + "if (gMenuSelectChange");
}
// The title screen of update 1.29: "Press START button" (in each language) says "Press ENTER to start" while the keyboard or the mouse was
// used last (asked with ceTrace("PORTP") as the page updates), MENU for START with an Xbox controller, and the game's own text with any other.
// Other languages get ENTER for START in their own sentence; a text without START (en-gb's placeholder) stays as it is.
static bool edit_title(std::string& s) {
    const size_t at = s.find("<_t name=\"textPressStart\""), from = at == s.npos ? at : s.find('>', at), to = from == s.npos ? from : s.find("</_t>", from);
    if (to == s.npos || to - from > 200) { kz_log("port menu: the title screen has no START text where it should be"); return false; }
    const std::string text = s.substr(from + 1, to - from - 1); const size_t w = text.find("START"); if (w == text.npos) return true;
    if (text.find_first_of("\"\\\r\n") != text.npos) { kz_log("port menu: the START text of the title screen has signs a script cannot hold"); return false; }
    const std::string keys = page_lang == LANG_EN ? "Press ENTER to start" : std::string(text).replace(w, 5, "ENTER"), xbox = std::string(text).replace(w, 5, "MENU"), set = "gBrowser:GetTagByName(\"textPressStart\"):SetValue(\"";
    const std::string first = "function OnEnterPage()" + nl + "gBrowser:GetTagByName(\"itemPressStart\")"; // the title's own script, not the music's
    return replace_once(s, first, "global gPortKeys = \"0\"" + nl + "function OnUpdatePage()" + nl + "local k = ceTrace(\"PORTP\")" + nl + "if k ~= gPortKeys then" + nl + "gPortKeys = k" + nl +
        "if k == \"1\" then" + nl + set + keys + "\")" + nl + "elseif k == \"2\" then" + nl + set + xbox + "\")" + nl + "else" + nl + set + text + "\")" + nl + "end" + nl + "end" + nl + "end" + nl + "function OnEnterPage()" + nl + says_lang() + "gBrowser:GetTagByName(\"itemPressStart\")");
}
// The intro of update 1.29 lets X skip it only once a timer of 18 s has run (SetCanAdvanceFlag; 1.01 took X at once). The film's pause menu
// (movie_pause.cpp) offers SKIP from that moment: the timer tells it with ceTrace("PORTF"). A page without the timer stays as it is.
static bool edit_intro(std::string& s) {
    const std::string enter = "function OnEnterPage()" + nl + "gMovie = "; if (s.find(enter) != s.npos && !replace_once(s, enter, "function OnEnterPage()" + nl + says_lang() + "gMovie = ")) return false; // the film's pause menu speaks it too
    const std::string at = "function SetCanAdvanceFlag()" + nl + "gForward = false" + nl; if (s.find(at) == s.npos) return true;
    if (getenv("KZ_FAST_START") && !replace_once(s, "\"SetCanAdvanceFlag\", 18000)", "\"SetCanAdvanceFlag\", 500)")) return false; // tests only: the timer runs half a second
    return replace_once(s, at, at + "ceTrace(\"PORTF\")" + nl);
}
// The page on which the game asks for the language at its first start. PC SETTINGS > LANGUAGE opens it as well: then its title says LANGUAGE (in the
// language under the cursor) instead of the welcome, and it can be left without choosing. The European game leaves out Japanese, Chinese and
// Korean, although their texts are on the disc: they are added in the places the Asian versions have them, and the rows move together for 16 of them.
#ifndef _WIN32
static int windows_lang() { // what the system speaks: LC_ALL, LC_MESSAGES or LANG, as de_DE.UTF-8. Steam in Game Mode gives the language chosen in Steam as well
    const char* v = nullptr; for (const char* k : { "LC_ALL", "LC_MESSAGES", "LANG" }) if ((v = getenv(k)) && *v) break; const std::string id = v ? std::string(v).substr(0, 2) : "";
    static const struct { const char* id; int lang; } all[] = { { "fr", LANG_FR }, { "it", LANG_IT }, { "de", LANG_DE }, { "es", LANG_ES }, { "nl", LANG_NL }, { "pt", LANG_PT }, { "da", LANG_DA }, { "fi", LANG_FI }, { "nb", LANG_NO }, { "nn", LANG_NO }, { "no", LANG_NO }, { "pl", LANG_PL }, { "sv", LANG_SV }, { "ru", LANG_RU }, { "ja", LANG_JA }, { "ko", LANG_KO }, { "zh", LANG_ZH } };
    for (auto& a : all) if (id == a.id) return a.lang; return LANG_EN;
}
#else
static int windows_lang() {
    const LANGID id = GetUserDefaultUILanguage();
    switch (PRIMARYLANGID(id)) { case LANG_FRENCH: return LANG_FR; case LANG_ITALIAN: return LANG_IT; case LANG_GERMAN: return LANG_DE; case LANG_SPANISH: return LANG_ES; case LANG_DUTCH: return LANG_NL; case LANG_PORTUGUESE: return LANG_PT; case LANG_DANISH: return LANG_DA; case LANG_FINNISH: return LANG_FI; case LANG_NORWEGIAN: return LANG_NO;
    case LANG_POLISH: return LANG_PL; case LANG_SWEDISH: return LANG_SV; case LANG_RUSSIAN: return LANG_RU; case LANG_JAPANESE: return LANG_JA; case LANG_KOREAN: return LANG_KO; case LANG_CHINESE: return LANG_ZH; default: return LANG_EN; }
}
#endif
static bool edit_language(std::string& s) {
    for (int i = 0; i < 18; i++) { const std::string n = std::to_string(i); if (!replace_once(s, "name=\"itemLanguage" + n + "\" c=\"_Medium\" p=\"," + (i ? std::to_string(i * 29) : "") + ",,29\"", "name=\"itemLanguage" + n + "\" c=\"_Medium\" p=\"," + (i ? std::to_string(i * 23) : "") + ",,23\"")) return false; }
    const size_t other = s.find("else" + nl + "gLanguages = {"), russian = other == s.npos ? other : s.find("{ val = RUSSIAN,", other); if (russian == s.npos) { kz_log("port menu: the list of languages is not where it should be"); return false; }
    s.insert(russian, "{ val = JAPANESE, caption = \"日本語\", select_button = \"選択\", page_title = \"KILLZONE<trademark>2 へようこそ\" }," + nl + "{ val = CHINESE_TRADITIONAL, caption = \"繁體中文\", select_button = \"確定\", page_title = \"歡迎來到KILLZONE<trademark>2\" }," + nl + "{ val = KOREAN, caption = \"한국어\", select_button = \"선택\", page_title = \"KILLZONE<trademark>2에 오신 것을 환영합니다.\" }," + nl);
    std::string titles = "gPortTitles = { "; static const char* const names[LANG_COUNT] = { "ENGLISH", "FRENCH", "ITALIAN", "GERMAN", "SPANISH", "DUTCH", "PORTUGUESE", "DANISH", "FINNISH", "NORWEGIAN", "POLISH", "SWEDISH", "RUSSIAN", "JAPANESE", "KOREAN", "CHINESE_TRADITIONAL", "ENGLISH_UK", "LATAMSP", "LATAMPOR", "TUR" };
    for (int l = 0; l < LANG_COUNT; l++) titles += std::string("[") + names[l] + "] = { \"" + tr("LANGUAGE", l) + "\", \"" + tr("BACK", l) + "\", " + std::to_string(l) + " }, ";
    return replace_once(s, "global gTagLanguageList = nil" + nl, "global " + titles + "}" + nl + "global gTagLanguageList = nil" + nl)
        && replace_once(s, "gHeader:SetValue(gLanguages[selectedlanguage].page_title)" + nl, "if gModule:GetLanguage() == LANGUAGE_UNKNOWN then" + nl + "gHeader:SetValue(gLanguages[selectedlanguage].page_title)" + nl + "else" + nl + "gHeader:SetValue(gPortTitles[gLanguages[selectedlanguage].val][1])" + nl + "gBrowserContext:SetPageValue(\"buttonlegend.cancel\", gPortTitles[gLanguages[selectedlanguage].val][2])" + nl + "end" + nl)
        && replace_once(s, "if (gModule:GetLanguage() == LANGUAGE_UNKNOWN) then" + nl, "local first = gModule:GetLanguage() == LANGUAGE_UNKNOWN" + nl + "if first then" + nl)
        && replace_once(s, "gModule:SetLanguage(0+gTagLanguageList:GetValue())" + nl, "gModule:SetLanguage(0+gTagLanguageList:GetValue())" + nl + "ceTrace(\"PORTL\" .. gPortTitles[0+gTagLanguageList:GetValue()][3])" + nl + "if not first then" + nl + "gPlayerProfile:SavePlayerProfile()" + nl + "end" + nl) // as the game's options do; at the first start it saves the new profile by itself
        && replace_once(s, "gTagLanguageList:SetValue(\"\"..gModule:GetLanguage())" + nl, "if gModule:GetLanguage() == LANGUAGE_UNKNOWN then" + nl + "gTagLanguageList:SetValue(\"\".." + names[windows_lang()] + ")" + nl + "else" + nl + "gTagLanguageList:SetValue(\"\"..gModule:GetLanguage())" + nl + "end" + nl) // the first start begins at the language of Windows
        && replace_once(s, "function ClosePage()" + nl, "function ClosePage()" + nl + "if gModule:GetLanguage() == LANGUAGE_UNKNOWN then" + nl + "return" + nl + "end" + nl)
        && replace_once(s, " <_g name=\"ButtonLegend\"", " <_q a=\"static://script.selectlanguagescript.ClosePage()\" b=\"CIRCLE_BUTTON\" name=\"quicklink.back\" /> <_g name=\"ButtonLegend\"");
}
static const struct Page { const char* package, * file, * id; bool (*edit)(std::string&); } pages[] = { { "(no package)", "/kin/menu/startscreen.jsp", "", edit_title }, { "(no package)", "/kin/menu/intro/introfmvmov.jsp", "", edit_intro }, { "(no package)", "/kin/menu/options/languageselect.jsp", "", edit_language }, { "CachedJspMainMenu.core", "/kin/menu/mainmenu.jsp", "kin-preparsed_menu_mainmenu", edit_page }, { "CachedJspIngameSP.core", "/kin/menu/campaign/options.jsp", "kin-preparsed_menu_campaign_options", edit_pause } };

// ---- Killzone 3 (update 1.14). Its menu pages are plain text in the archive (INTERFACE/MENU/GUM/*.GUM: XML with Lua scripts), one for all
// languages. Ours carry every row once per language; the script shows the player's (gPlayerProfile:GetLanguage()) and hides the rest, as the
// game's own main menu hides entries with SetVisible. PC SETTINGS takes the place of a page the game has but never opens (COOP/OLD_CREATEGAME,
// a cooperative lobby from before the final one), DISPLAY that of MULTIPLAYER/CHEATS (a developer's page), GRAPHICS that of COOP/OLD_JOINGAME, CHEATS that of COMMON/DEBUGLOADINGHINTS, CONTROLLER that of CAMPAIGN/CAMPAIGNTESTLEVELS. Values are the game's own select rows, as on its display
// settings page: SetValue as the page opens, onchange when the player changes one, which the port applies at once (ceTrace "PORTZ").
static const char* const k3_lang[LANG_COUNT] = { "ENGLISH", "FRENCH", "ITALIAN", "GERMAN", "SPANISH", "DUTCH", "PORTUGUESE", "DANISH", "FINNISH", "NORWEGIAN", "POLISH", "SWEDISH", "RUSSIAN", "JAPANESE", "KOREAN", "CHINESE_TRADITIONAL", "ENGLISH_UK", "SPANISH_LA", "PORTUGUESE_LA", "TURKISH" };
static const char* const k3_keys_page = "file:///common/debugoptions.gum", * const k3_pc_page = "file:///coop/old_creategame.gum", * const k3_gfx_page = "file:///coop/old_joingame.gum", * const k3_pad_page = "file:///campaign/campaigntestlevels.gum", * const k3_disp_page = "file:///multiplayer/cheats.gum", * const k3_cheat_page = "file:///common/debugloadinghints.gum";
// TROPHIES, ALL TROPHIES and TROPHY OPTIONS take the place of three pages of the demo (GUM/PREVIEW), which the full game never opens
static const char* const k3_tro_page = "file:///preview/coverscreen.gum", * const k3_all_page = "file:///preview/playfootage.gum", * const k3_opt_page = "file:///preview/trophycheck.gum";
static std::string xml(const std::string& t) { std::string o; for (char c : t) { if (c == '&') o += "&amp;"; else if (c == '<') o += "&lt;"; else if (c == '>') o += "&gt;"; else if (c == '"') o += "&quot;"; else o += c; } return o; }
// PortLang(): the index of port_text.h for the player's language, which the port takes for its texts as well
static std::string k3_lang_function() {
    std::string s = "function PortLang()" + nl + "local t = {}" + nl;
    auto map = [&](const char* name, int l) { s += std::string("if LANGUAGE_") + name + " ~= nil then" + nl + "t[0 + LANGUAGE_" + name + "] = " + std::to_string(l) + nl + "end" + nl; };
    for (int l = 0; l < LANG_COUNT; l++) map(k3_lang[l], l); map("JAPANESE_ENGLISH", LANG_JA); map("CHINESE_SIMPLIFIED", LANG_ZH);
    return s + "local n = t[0 + gPlayerProfile:GetLanguage()]" + nl + "if n == nil then" + nl + "n = 0" + nl + "end" + nl + "ceTrace(\"PORTL\" .. n)" + nl + "return n" + nl + "end" + nl
        + "function PortShow(id, n)" + nl + "for l = 0, " + std::to_string(LANG_COUNT - 1) + " do" + nl + "gRoot:GetTag(id .. \"_\" .. l):SetVisible(l == n)" + nl + "end" + nl + "end" + nl;
}
// One entry in every language: listitem id_0 .. id_19, English shown until the script has run
static std::string k3_items(const char* id, const char* english, const char* action, const char* cls) {
    std::string s; for (int l = 0; l < LANG_COUNT; l++) s += std::string("\t\t\t<listitem") + (*cls ? std::string(" class=\"") + cls + "\"" : "") + " id=\"" + id + "_" + std::to_string(l) + "\" label=\"" + xml(tr(english, l)) + "\" onaccept=\"" + action + "\" visible=\"" + (l ? "false" : "true") + "\"/>" + nl; return s; }
static std::string k3_titles(const char* english) {
    std::string s; for (int l = 0; l < LANG_COUNT; l++) s += "\t\t<text id=\"txt_port_title_" + std::to_string(l) + "\" class=\"sectiontitle\" visible=\"" + (l ? "false" : "true") + "\">" + xml(tr(english, l)) + "</text>" + nl; return s; }
static std::string k3_page(const std::string& title, const std::string& list, const std::string& script) {
    return "\xEF\xBB\xBF<gum default-focus=\"lst_port\">" + nl + nl + "\t<texture class=\"background\"/>" + nl + "\t<movie src=\"source:movies/MenuBackground.bik\" persistid=\"movie_back\"/>" + nl + nl
        + "\t<panel class=\"safearea\" labelcancel=\"@key{menu_legend_back}\" oncancel=\"back()\" labelaccept=\"@key{menu_legend_select}\">" + nl + "\t\t@include{file:///hudelements/type2.gum}" + nl + title
        + "\t\t<list id=\"lst_port\" class=\"PEDS\">" + nl + list + "\t\t</list>" + nl + "\t</panel>" + nl + nl + "\t<script id=\"portscript\">" + nl + "<![CDATA[" + nl + k3_lang_function() + script + "]]>" + nl + "\t</script>" + nl + "</gum>" + nl;
}
static bool k3_pc(std::string& s) { // PC SETTINGS: DISPLAY, GRAPHICS, MOUSE AND KEYBOARD, CONTROLLER, CHEATS
    s = k3_page(k3_titles("PC SETTINGS"), k3_items("ltm_port_disp", "DISPLAY", (std::string("open(") + k3_disp_page + ")").c_str(), "") + k3_items("ltm_port_gfx", "GRAPHICS", (std::string("open(") + k3_gfx_page + ")").c_str(), "") + k3_items("ltm_port_keys", "MOUSE AND KEYBOARD", (std::string("open(") + k3_keys_page + ")").c_str(), "") + k3_items("ltm_port_pad", "CONTROLLER", (std::string("open(") + k3_pad_page + ")").c_str(), "") + k3_items("ltm_port_cheat", "CHEATS", (std::string("open(") + k3_cheat_page + ")").c_str(), ""),
        "function OnPageOn()" + nl + "local n = PortLang()" + nl + "PortShow(\"txt_port_title\", n)" + nl + "PortShow(\"ltm_port_disp\", n)" + nl + "PortShow(\"ltm_port_gfx\", n)" + nl + "PortShow(\"ltm_port_keys\", n)" + nl + "PortShow(\"ltm_port_pad\", n)" + nl + "PortShow(\"ltm_port_cheat\", n)" + nl + "gRoot:SetFocus(ceTrace(\"PORTp\") .. n)" + nl + "end" + nl); // the list's first row is English, hidden in other languages
    return true;
}
// DISPLAY, GRAPHICS and CONTROLLER: one set of rows, whose words the script asks for in the player's language ("PORTA" the name of a row, "PORTB" a value of it). An angle is a slider as on MOUSE AND KEYBOARD:
// a select of three values that all say the number, and a bar under it; below the last of them a row puts the console's angles back.
static bool k3_settings(std::string& s, int title, const std::vector<int>& which) {
    std::string rows, f; auto line = [&](const std::string& l) { f += l + nl; }; std::string labels, show; auto add = [&](std::string& to, const std::string& l) { to += l + nl; }; bool angles = false;
    for (int r : which) { const std::string R = std::to_string(r); add(labels, "gRoot:GetTag(\"row_" + R + "\"):SetAttribute(\"label\", ceTrace(\"PORTA" + R + "\"))");
        if (r == GFX_RESOLUTION || r == GFX_POST_RES) { angles = true; // its sizes depend on another row (ASPECT RATIO; RESOLUTION): three values that all say the size, and going to the first or the last is a step
            rows += "\t\t\t<select id=\"row_" + R + "\" label=\"\" width=\"650\" optionwidth=\"250\" onchange=\"script(portscript, Move" + R + ")\"><selectitem id=\"sa_" + R + "\" value=\"0\">.</selectitem><selectitem id=\"sb_" + R + "\" value=\"1\" selected=\"true\">.</selectitem><selectitem id=\"sc_" + R + "\" value=\"2\">.</selectitem></select>" + nl;
            add(show, "v = ceTrace(\"PORTT" + R + "\")"); for (const char* c : { "sa_", "sb_", "sc_" }) add(show, std::string("gRoot:GetTag(\"") + c + R + "\"):SetAttribute(\"text\", v)"); add(show, "gRoot:GetTag(\"row_" + R + "\"):SetValue(\"1\")");
        } else if (const int bar = gfx_bar(r); bar >= 0) { angles = true;
            rows += "\t\t\t<select id=\"row_" + R + "\" label=\"\" width=\"650\" optionwidth=\"" + ((gfx_bar_list(r) || r == GFX_TRIGGER_THRESHOLD) ? "250" : "170") + "\" onchange=\"script(portscript, Move" + R + ")\"><selectitem id=\"sa_" + R + "\" value=\"0\">.</selectitem><selectitem id=\"sb_" + R + "\" value=\"1\" selected=\"true\">.</selectitem><selectitem id=\"sc_" + R + "\" value=\"2\">.</selectitem></select>" + nl
                + "\t\t\t<progressbar id=\"bar_" + R + "\" currentvalue=\"0\" minvalue=\"0\" maxvalue=\"100\" step=\"0\" width=\"" + std::to_string(KZ3_BAR + SLIDE_COUNT + bar) + "\" showvalue=\"false\"/>" + nl;
            add(show, "v = ceTrace(\"PORT" + std::string((gfx_bar_list(r) || r == GFX_TRIGGER_THRESHOLD) ? "T" : "Y") + R + "\")"); for (const char* c : { "sa_", "sb_", "sc_" }) add(show, std::string("gRoot:GetTag(\"") + c + R + "\"):SetAttribute(\"text\", v)");
            add(show, "gRoot:GetTag(\"row_" + R + "\"):SetValue(\"1\")"); add(show, "gRoot:GetTag(\"bar_" + R + "\"):SetValue(\"\" .. (100 * ceTrace(\"PORTb" + R + "\")))");
            if (r == GFX_AIM_FOV) { rows += std::string("\t\t\t<listitem id=\"row_reset\" label=\"\" width=\"650\" onaccept=\"script(portscript, Reset)\"/>") + nl; add(labels, "gRoot:GetTag(\"row_reset\"):SetAttribute(\"label\", ceTrace(\"PORTA-3\"))"); }
        } else {
            rows += "\t\t\t<select id=\"row_" + R + "\" label=\"\" width=\"650\" optionwidth=\"250\" onchange=\"script(portscript, Set" + R + ")\">";
            for (int v : gfx_values(r)) { const std::string V = std::to_string(v), id = "val_" + R + "_" + (v < 0 ? "m" + std::to_string(-v) : V); rows += "<selectitem id=\"" + id + "\" value=\"" + V + "\">.</selectitem>"; add(labels, "gRoot:GetTag(\"" + id + "\"):SetAttribute(\"text\", ceTrace(\"PORTB" + R + "=" + V + "\"))"); }
            rows += "</select>" + nl; add(show, "gRoot:GetTag(\"row_" + R + "\"):SetValue(ceTrace(\"PORTY" + R + "\"))"); } }
    line("function Show()"); line("local v"); f += show; line("end");
    line("function OnPageOn()"); line("PortLang()"); line("gRoot:GetTag(\"txt_title\"):SetValue(ceTrace(\"PORTA" + std::to_string(title) + "\"))"); f += labels; line("Show()"); line("end");
    for (int r : which) { const std::string R = std::to_string(r); if (r == GFX_RESOLUTION || r == GFX_POST_RES || gfx_bar(r) >= 0) { line("function Move" + R + "(e)"); line("local v = e:GetSender():GetValue()"); line("if v == \"1\" then"); line("return"); line("end"); line("if v == \"0\" then"); line("ceTrace(\"PORTh" + R + "-\")"); line("else"); line("ceTrace(\"PORTh" + R + "+\")"); line("end"); line("Show()"); line("end"); }
        else { line("function Set" + R + "(e)"); line("ceTrace(\"PORTZ" + R + "=\" .. e:GetSender():GetValue())"); if (r == GFX_ASPECT) line("Show()"); if (r == GFX_HDR) { line("Light()"); } line("end"); } }
    if (std::find(which.begin(), which.end(), GFX_HDR) != which.end()) { line("function Light()"); for (int r : { GFX_HDR, GFX_HDR_WHITE, GFX_HDR_PEAK }) { const int v = r == GFX_HDR; const std::string R = std::to_string(r), V = std::to_string(v); line("gRoot:GetTag(\"val_" + R + "_" + V + "\"):SetAttribute(\"text\", ceTrace(\"PORTB" + R + "=" + V + "\"))"); } line("end"); } // what HDR and the two AUTOs say depends on the screen
    if (angles) { line("function Reset()"); line("ceTrace(\"PORTR\")"); line("Show()"); line("end"); line("function OnTimer()"); line("if ceTrace(\"PORTC\") then"); line("Show()"); line("end"); line("gRoot:GetTag(\"timer\"):Reset()"); line("end"); }
    s = "\xEF\xBB\xBF<gum default-focus=\"lst_port\">" + nl + nl + "\t<texture class=\"background\"/>" + nl + "\t<movie src=\"source:movies/MenuBackground.bik\" persistid=\"movie_back\"/>" + nl + nl
        + "\t<panel class=\"safearea\" labelcancel=\"@key{menu_legend_back}\" oncancel=\"back()\" labelaccept=\"@key{menu_legend_select}\">" + nl
        + "\t\t<text id=\"txt_title\" class=\"sectiontitle\">.</text>" + nl + "\t\t<list id=\"lst_port\" class=\"PEDS\" width=\"700\" height=\"440\">" + nl + rows + "\t\t</list>" + nl + "\t</panel>" + nl + nl
        + (angles ? std::string("\t<timer id=\"timer\" reset-on-input=\"false\" countdown=\"100\" on-timer-end=\"script(portscript, OnTimer)\"/>") + nl : std::string()) + "\t<script id=\"portscript\">" + nl + "<![CDATA[" + nl + k3_lang_function() + f + "]]>" + nl + "\t</script>" + nl + "</gum>" + nl;
    return true;
}
static bool k3_disp(std::string& s) { return k3_settings(s, -5, { GFX_DISPLAY, GFX_ASPECT, GFX_RESOLUTION, GFX_FPS, GFX_CUT_FPS, GFX_COUNTER, GFX_SATURATION, GFX_HDR, GFX_HDR_WHITE, GFX_HDR_PEAK, GFX_FOV, GFX_WEAPON_FOV, GFX_AIM_FOV }); }
// OPTIONS > SET UP 3D TV is the game's own page and works as on the console: VIEW IN 3D (main menu only) and 3D DEPTH, which it keeps in the player's profile. Ours is the row below: how the two eyes go to the screen
static bool k3_3d(std::string& s) {
    const std::string R = std::to_string(GFX_3D_FORMAT), end = "100%</selectitem>"; const size_t i = s.find(end), j = i == s.npos ? i : s.find("</select>", i); if (j == s.npos) return false;
    s.insert(j + 9, nl + "\t\t\t<select id=\"row_" + R + "\" label=\"\" onchange=\"script(settingscript, SetFormat)\"><selectitem id=\"val_" + R + "_0\" value=\"0\">.</selectitem><selectitem id=\"val_" + R + "_1\" value=\"1\">.</selectitem></select>");
    const std::string on = "function OnPageOn()"; const size_t k = s.find(on); if (k == s.npos) return false; std::string f = k3_lang_function() + "function SetFormat(e)" + nl + "ceTrace(\"PORTZ" + R + "=\" .. e:GetSender():GetValue())" + nl + "end" + nl + on + nl + "PortLang()" + nl + "gRoot:GetTag(\"row_" + R + "\"):SetAttribute(\"label\", ceTrace(\"PORTA" + R + "\"))" + nl;
    for (const char* v : { "0", "1" }) f += "gRoot:GetTag(\"val_" + R + "_" + v + "\"):SetAttribute(\"text\", ceTrace(\"PORTB" + R + "=" + v + "\"))" + nl; f += "gRoot:GetTag(\"row_" + R + "\"):SetValue(ceTrace(\"PORTY" + R + "\"))" + nl;
    s.replace(k, on.size(), f); return true;
}
// CHEATS (cheats.h). The unlocks are about what the main menu offers: while a level runs their rows are hidden
static bool k3_cheats(std::string& s) {
    if (!k3_settings(s, -7, { GFX_AMMO, GFX_GRENADES, GFX_GOD, GFX_NO_REVIVE, GFX_NO_BOXES, GFX_CROSSHAIR, GFX_LEVELS, GFX_ELITE })) return false; std::string hide = "if ceTrace(\"PORTg\") then" + nl;
    for (int r : { GFX_LEVELS, GFX_ELITE }) hide += "gRoot:GetTag(\"row_" + std::to_string(r) + "\"):SetVisible(false)" + nl; return replace_once(s, "PortLang()" + nl + "gRoot", "PortLang()" + nl + hide + "end" + nl + "gRoot");
}
static bool k3_gfx(std::string& s) { return k3_settings(s, -1, { GFX_SHADOWS, GFX_LOD, GFX_POST_RES, GFX_MOTION, GFX_DOF, GFX_BLOOM, GFX_LENS, GFX_GRAIN, GFX_COLOR, GFX_VIGNETTE, GFX_MLAA }); }
// TROPHIES, in the main menu below PC SETTINGS: ALL TROPHIES, a row for each trophy of the set in the player's own files, and TROPHY OPTIONS, the switch.
static bool k3_trophies(std::string& s) {
    const bool any = trophy_count() > 0; s = k3_page(k3_titles("TROPHIES"), (any ? k3_items("ltm_port_all", "ALL TROPHIES", (std::string("open(") + k3_all_page + ")").c_str(), "") : "") + k3_items("ltm_port_topt", "TROPHY OPTIONS", (std::string("open(") + k3_opt_page + ")").c_str(), ""),
        "function OnPageOn()" + nl + "local n = PortLang()" + nl + "PortShow(\"txt_port_title\", n)" + nl + (any ? "PortShow(\"ltm_port_all\", n)" + nl : "") + "PortShow(\"ltm_port_topt\", n)" + nl + "gRoot:SetFocus(ceTrace(\"PORTtF\") .. n)" + nl + "end" + nl); return true;
}
static bool k3_trophy_options(std::string& s) { return k3_settings(s, -6, { GFX_TROPHIES }); }
// ALL TROPHIES: name, what it asks for, its grade and the day it was completed. The texts come when the page opens, in the language in use, and each row becomes as high as they need ("PORTt": N name, E what for, M state; h the row's
// height, n the name's, e and f where the second text begins and its height, m where the third does). The icons are laid over the rows by gpu/trophies.cpp.
constexpr int TRO_WIDE = 850, TRO_NAME = 28, TRO_SMALL = 24;
static int text_lines(const std::string& s, float wide, float sign) { // how many lines of that width a text takes, with letters `sign` wide (all of them capitals): rather one too many. Chinese, Japanese and Korean signs are about twice as wide, and break anywhere
    int n = 1; float at = 0, word = 0; for (size_t i = 0; i < s.size(); i++) { const u8 c = (u8)s[i]; if ((c & 0xC0) == 0x80) continue; const bool big = c >= 0xE3 && c < 0xF0; word += c == 'I' || c == 'i' || c == ' ' || c == '.' || c == ',' || c == '\'' ? sign * .6f : big ? sign * 1.75f : c == 0xD0 || c == 0xD1 || c == 'W' || c == 'w' || c == 'M' || c == 'm' ? sign * 1.2f : sign;
        if (at + word > wide) { n++; at = 0; } if (c == ' ' || big) { at += word; word = 0; } }
    return std::min(n, 3);
}
static int trophy_place(char what, const TrophyLine& l) {
    const int n = text_lines(l.name, TRO_WIDE, 12.f), d = text_lines(l.detail, TRO_WIDE, 10.5f), e = 6 + n * TRO_NAME, m = e + d * TRO_SMALL; return what == 'h' ? std::max(TROPHY_ICON + 20, m + TRO_SMALL + 6) : what == 'n' ? n * TRO_NAME + 10 : what == 'e' ? e : what == 'f' ? d * TRO_SMALL + 10 : m; } // the boxes reach a little into the next text's place: the engine lets a text that is taller than its box scroll and fade, and its lines are taller than they look
static std::string trophy_state(const TrophyLine& l) { // "BRONZE", and when it is completed "BRONZE - COMPLETED 2026-12-27"
    std::string s = tr(l.grade == 'P' ? "PLATINUM" : l.grade == 'G' ? "GOLD" : l.grade == 'S' ? "SILVER" : "BRONZE"); if (!l.when) return s; const time_t w = (time_t)l.when; tm d{}; localtime_s(&d, &w); char b[24]; strftime(b, sizeof b, "%Y-%m-%d", &d); return s + " - " + tr("COMPLETED") + " " + b; }
static bool k3_trophy_list(std::string& s) {
    const int rows = trophy_count(); if (!rows) return false; std::string list; for (int i = 0; i < rows; i++) { const std::string I = std::to_string(i); auto text = [&](const char* id, const char* cls) { return std::string("<text id=\"") + id + I + "\"" + cls + " x=\"92\" y=\"6\" width=\"" + std::to_string(TRO_WIDE) + "\" height=\"" + std::to_string(TRO_SMALL + 10) + "\">.</text>"; };
        list += "\t\t\t<listitem id=\"tro_" + I + "\" width=\"" + std::to_string(TROPHY_LIST) + "\" height=\"" + std::to_string(TROPHY_ICON + 20) + "\">" + text("trn_", "") + text("trd_", " class=\"legalline\"") + text("trs_", " class=\"legalline\"") + "</listitem>" + nl; }
    std::string f; for (const char* l : { "function OnPageOn()", "PortLang()", "gRoot:GetTag(\"txt_title\"):SetValue(ceTrace(\"PORTtT\"))" }) f += l + nl; f += "for i = 0, " + std::to_string(rows - 1) + " do" + nl;
    for (const char* l : { "local n = gRoot:GetTag(\"trn_\" .. i)", "local d = gRoot:GetTag(\"trd_\" .. i)", "local s = gRoot:GetTag(\"trs_\" .. i)", "n:SetValue(ceTrace(\"PORTtN\" .. i))", "d:SetValue(ceTrace(\"PORTtE\" .. i))", "s:SetValue(ceTrace(\"PORTtM\" .. i))", "n:SetAttribute(\"height\", ceTrace(\"PORTtn\" .. i))",
        "d:SetAttribute(\"y\", ceTrace(\"PORTte\" .. i))", "d:SetAttribute(\"height\", ceTrace(\"PORTtf\" .. i))", "s:SetAttribute(\"y\", ceTrace(\"PORTtm\" .. i))", "gRoot:GetTag(\"tro_\" .. i):SetAttribute(\"height\", ceTrace(\"PORTth\" .. i))", "end", "end" }) f += l + nl;
    s = "\xEF\xBB\xBF<gum default-focus=\"lst_port\">" + nl + nl + "\t<texture class=\"background\"/>" + nl + "\t<movie src=\"source:movies/MenuBackground.bik\" persistid=\"movie_back\"/>" + nl + nl + "\t<panel class=\"safearea\" labelcancel=\"@key{menu_legend_back}\" oncancel=\"back()\">" + nl
        + "\t\t<text id=\"txt_title\" class=\"sectiontitle\">.</text>" + nl + "\t\t<list id=\"lst_port\" class=\"PEDS\" width=\"" + std::to_string(TROPHY_LIST) + "\" height=\"450\">" + nl + list + "\t\t</list>" + nl + "\t</panel>" + nl + nl + "\t<script id=\"portscript\">" + nl + "<![CDATA[" + nl + k3_lang_function() + f + "]]>" + nl + "\t</script>" + nl + "</gum>" + nl;
    return true;
}
// CONNECT/NETWORKERROR.GUM, where MULTIPLAYER and DOWNLOADABLE CONTENT end (offline.cpp): the page and its heading are the game's, but its texts ask the
// player to look at their connection, or say that they cancelled the login. What is really the case: the servers are gone. No error code, it says nothing.
static const char* const k3_servers = "Killzone 3's online servers have been shut down. Multiplayer and downloadable content are no longer available.";
static bool k3_neterror(std::string& s) {
    if (getenv("KZ_NET")) return true; // online play is on: the game's own words
    return replace_once(s, "function OnPageOn()" + nl, k3_lang_function() + "function OnPageOn()" + nl + "PortGamePageOn()" + nl + "PortLang()" + nl + "gRoot:GetTag(\"txt_errormsg\"):SetValue(ceTrace(\"PORTA-4\"))" + nl + "gRoot:GetTag(\"txt_errorcode\"):SetValue(\" \")" + nl + "end" + nl + "function PortGamePageOn()" + nl);
}
// CONTROLLER: VIBRATION, the dead zones of the sticks, and below them CUSTOM CONTROLS (pad_map.h), row by row as pad_map.cpp has them. A value or a slider is a select of three values that all say the same, and going to the first or the last is a step; a row that is pressed
// has one value, and accept is the press. The script speaks through "PORTw": L label, V value, S where a slider's bar stands, P press, + and - a step.
static bool k3_pad(std::string& s) {
    if (!k3_settings(s, -2, { GFX_VIBRATION, GFX_GYRO, GFX_GYRO_TYPE, GFX_GYRO_SENS, GFX_ZONE_LEFT, GFX_ZONE_RIGHT, GFX_TRIGGER_THRESHOLD, GFX_PUZZLE_MOTION, GFX_BUTTON_ICONS })) return false; std::string rows, show, labels, f; auto add = [&](std::string& to, const std::string& l) { to += l + nl; };
    const auto group = [&](std::string& to, auto is, std::initializer_list<const char*> body) { for (int r = 0; r < pad_rows(); r++) if (is(r)) { int e = r; while (e + 1 < pad_rows() && is(e + 1)) e++; add(to, "for r = " + std::to_string(r) + ", " + std::to_string(e) + " do"); for (const char* l : body) add(to, l); add(to, "end"); r = e; } };
    for (int r = 0; r < pad_rows(); r++) { const std::string R = std::to_string(r); const int kind = pad_row_kind(r);
        if (kind == PK_PRESS) { rows += "\t\t\t<select id=\"pad_" + R + "\" label=\"\" width=\"650\" optionwidth=\"250\" onaccept=\"script(portscript, PadPress)\"><selectitem id=\"padv_" + R + "\" value=\"" + R + "\">.</selectitem></select>" + nl; continue; }
        rows += "\t\t\t<select id=\"pad_" + R + "\" label=\"\" width=\"650\" optionwidth=\"" + (kind == PK_SLIDER ? "170" : "250") + "\" onchange=\"script(portscript, PadMove" + R + ")\"><selectitem id=\"pada_" + R + "\" value=\"0\">.</selectitem><selectitem id=\"padb_" + R + "\" value=\"1\" selected=\"true\">.</selectitem><selectitem id=\"padc_" + R + "\" value=\"2\">.</selectitem></select>" + nl;
        if (kind == PK_SLIDER) rows += "\t\t\t<progressbar id=\"padbar_" + R + "\" currentvalue=\"0\" minvalue=\"0\" maxvalue=\"100\" step=\"0\" width=\"" + std::to_string(KZ3_BAR + SLIDE_COUNT + GFX_BARS + r - PR_LOOK) + "\" showvalue=\"false\"/>" + nl;
        for (const char* l : { "local v = e:GetSender():GetValue()", "if v == \"1\" then", "return", "end", "if v == \"0\" then" }) { if (l[0] == 'l') add(f, "function PadMove" + R + "(e)"); add(f, l); } add(f, "ceTrace(\"PORTw-" + R + "\")"); add(f, "else"); add(f, "ceTrace(\"PORTw+" + R + "\")"); add(f, "end"); add(f, "PadShow()"); add(f, "end"); }
    group(show, [](int r) { return pad_row_kind(r) != PK_PRESS; }, { "v = ceTrace(\"PORTwV\" .. r)", "gRoot:GetTag(\"pada_\" .. r):SetAttribute(\"text\", v)", "gRoot:GetTag(\"padb_\" .. r):SetAttribute(\"text\", v)", "gRoot:GetTag(\"padc_\" .. r):SetAttribute(\"text\", v)", "gRoot:GetTag(\"pad_\" .. r):SetValue(\"1\")" });
    group(show, [](int r) { return pad_row_kind(r) == PK_SLIDER; }, { "gRoot:GetTag(\"padbar_\" .. r):SetValue(\"\" .. (100 * ceTrace(\"PORTwS\" .. r)))" });
    group(show, [](int r) { return pad_row_kind(r) == PK_PRESS; }, { "gRoot:GetTag(\"padv_\" .. r):SetAttribute(\"text\", ceTrace(\"PORTwV\" .. r))" });
    group(labels, [](int) { return true; }, { "gRoot:GetTag(\"pad_\" .. r):SetAttribute(\"label\", ceTrace(\"PORTwL\" .. r))" });
    add(f, "function PadShow()"); add(f, "local v"); f += show; add(f, "end"); for (const char* l : { "function PadPress(e)", "ceTrace(\"PORTwP\" .. e:GetSender():GetValue())", "PadShow()", "end" }) add(f, l);
    return replace_once(s, "\t\t</list>" + nl, rows + "\t\t</list>" + nl) && replace_once(s, "PortLang()" + nl + "gRoot", "PortLang()" + nl + labels + "PadShow()" + nl + "gRoot") && replace_once(s, "]]>", f + "]]>")
        && replace_once(s, "if ceTrace(\"PORTC\") then" + nl + "Show()" + nl, "if ceTrace(\"PORTC\") then" + nl + "Show()" + nl + "PadShow()" + nl);
}
// MOUSE AND KEYBOARD: one set of rows, whose words the script asks for in the player's language ("PORTM" and "PORTN"). A sensitivity is a select of three values that all say the number: going to the first
// or the last is a step down or up (PORTH), after which it stands in the middle again. Under it a bar shows where the number is; the pointer drags it, known by its width (kz3_cursor.cpp). A key's row
// has one value, the key; accept waits for a new one. The timer looks for changes ten times a second.
static bool k3_keys(std::string& s) {
    if (const char* e = getenv("KZ_GUM_TEST")) { std::ifstream f(e, std::ios::binary); std::string t((std::istreambuf_iterator<char>(f)), {}); if (!t.empty()) { s = t; return true; } } // tests: the page from a file
    std::string rows, f; const std::string last = std::to_string(ROW_RESET - 1), sliders = std::to_string(SLIDE_COUNT - 1); auto line = [&](const std::string& l) { f += l + nl; };
    for (int i = 0; i < SLIDE_COUNT; i++) { const std::string I = std::to_string(i); rows += "\t\t\t<select id=\"sens_" + I + "\" label=\"\" width=\"650\" optionwidth=\"170\" onchange=\"script(portscript, Move" + I + ")\"><selectitem id=\"sa_" + I + "\" value=\"0\">.</selectitem><selectitem id=\"sb_" + I + "\" value=\"1\" selected=\"true\">.</selectitem><selectitem id=\"sc_" + I + "\" value=\"2\">.</selectitem></select>" + nl
        + "\t\t\t<progressbar id=\"bar_" + I + "\" currentvalue=\"0\" minvalue=\"0\" maxvalue=\"100\" step=\"0\" width=\"" + std::to_string(KZ3_BAR + i) + "\" showvalue=\"false\"/>" + nl; }
    for (int r = 0; r < ROW_ACTIONS; r++) { const std::string R = std::to_string(r); const bool on = r == ROW_INVERT_X || r == ROW_INVERT || r == ROW_ASSIST; rows += "\t\t\t<select id=\"row_" + R + "\" label=\"\" width=\"650\" optionwidth=\"250\" onchange=\"script(portscript, Set" + R + ")\"><selectitem value=\"0\">@key{" + (on ? "menu_value_off" : "menu_setting_controller_hold") + "}</selectitem><selectitem value=\"1\">@key{" + (on ? "menu_value_on" : "menu_setting_controller_toggle") + "}</selectitem></select>" + nl; }
    for (int r = ROW_ACTIONS; r < ROW_RESET; r++) { const std::string R = std::to_string(r); rows += "\t\t\t<select id=\"row_" + R + "\" label=\"\" width=\"650\" optionwidth=\"250\" onaccept=\"script(portscript, Press)\"><selectitem id=\"key_" + R + "\" value=\"" + R + "\">.</selectitem></select>" + nl; }
    rows += std::string("\t\t\t<listitem id=\"row_reset\" label=\"\" width=\"650\" onaccept=\"script(portscript, Reset)\"/>") + nl;
    line("function Show()"); line("for i = 0, " + sliders + " do"); line("local v = ceTrace(\"PORTv\" .. i)"); for (const char* c : { "sa_", "sb_", "sc_" }) line(std::string("gRoot:GetTag(\"") + c + "\" .. i):SetAttribute(\"text\", v)");
    line("gRoot:GetTag(\"sens_\" .. i):SetValue(\"1\")"); line("gRoot:GetTag(\"bar_\" .. i):SetValue(\"\" .. (100 * ceTrace(\"PORTs\" .. i)))"); line("end");
    line("for r = 0, " + std::to_string(ROW_ACTIONS - 1) + " do"); line("gRoot:GetTag(\"row_\" .. r):SetValue(ceTrace(\"PORTJ\" .. r))"); line("end"); line("for r = " + std::to_string(ROW_ACTIONS) + ", " + last + " do"); line("gRoot:GetTag(\"key_\" .. r):SetAttribute(\"text\", ceTrace(\"PORTV\" .. r))"); line("end"); line("end");
    line("function OnPageOn()"); line("PortLang()"); line("gRoot:GetTag(\"txt_title\"):SetValue(ceTrace(\"PORTM-1\"))"); line("for i = 0, " + sliders + " do"); line("gRoot:GetTag(\"sens_\" .. i):SetAttribute(\"label\", ceTrace(\"PORTN\" .. i))"); line("end");
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
    // The settings page is shared. Check the current mode each time it opens.
    line("local solo = ceTrace(\"PORTjkeys\") == \"1\"");
    line("for i = " + std::to_string(ROW_ACTIONS + int(A_QUICK_SAVE)) + ", " + last + " do");
    line("local row = gRoot:GetTag(\"row_\" .. i)");
    line("row:SetVisible(solo)"); line("row:SetEnabled(solo)"); line("end");
#endif
    line("for r = 0, " + last + " do"); line("gRoot:GetTag(\"row_\" .. r):SetAttribute(\"label\", ceTrace(\"PORTM\" .. r))"); line("end"); line("gRoot:GetTag(\"row_reset\"):SetAttribute(\"label\", ceTrace(\"PORTM" + std::to_string(ROW_RESET) + "\"))"); line("Show()"); line("end");
    line("function Press(e)"); line("ceTrace(\"PORTK\" .. e:GetSender():GetValue())"); line("Show()"); line("end"); line("function Reset()"); line("ceTrace(\"PORTK" + std::to_string(ROW_RESET) + "\")"); line("Show()"); line("end");
    line("function OnTimer()"); line("if ceTrace(\"PORTC\") then"); line("Show()"); line("end"); line("gRoot:GetTag(\"timer\"):Reset()"); line("end");
    for (int i = 0; i < SLIDE_COUNT; i++) { const std::string I = std::to_string(i); line("function Move" + I + "(e)"); line("local v = e:GetSender():GetValue()"); line("if v == \"1\" then"); line("return"); line("end"); line("if v == \"0\" then"); line("ceTrace(\"PORTH" + I + "-\")"); line("else"); line("ceTrace(\"PORTH" + I + "+\")"); line("end"); line("Show()"); line("end"); }
    for (int r = 0; r < ROW_ACTIONS; r++) { const std::string R = std::to_string(r); line("function Set" + R + "(e)"); line("ceTrace(\"PORTI" + R + "=\" .. e:GetSender():GetValue())"); line("end"); }
    s = "\xEF\xBB\xBF<gum default-focus=\"lst_port\">" + nl + nl + "\t<texture class=\"background\"/>" + nl + "\t<movie src=\"source:movies/MenuBackground.bik\" persistid=\"movie_back\"/>" + nl + nl
        + "\t<panel class=\"safearea\" labelcancel=\"@key{menu_legend_back}\" oncancel=\"back()\" labelaccept=\"@key{menu_legend_select}\" onoptions=\"script(portscript, Reset)\" labeloptions=\"@key{menu_legend_default}\">" + nl
        + "\t\t<text id=\"txt_title\" class=\"sectiontitle\">.</text>" + nl + "\t\t<list id=\"lst_port\" class=\"PEDS\" width=\"700\" height=\"440\">" + nl + rows + "\t\t</list>" + nl + "\t</panel>" + nl + nl
        + "\t<timer id=\"timer\" reset-on-input=\"false\" countdown=\"100\" on-timer-end=\"script(portscript, OnTimer)\"/>" + nl + "\t<script id=\"portscript\">" + nl + "<![CDATA[" + nl + k3_lang_function() + f + "]]>" + nl + "\t</script>" + nl + "</gum>" + nl;
    return true;
}
// The films before a level and between its parts. The game pauses one on START and skips it on square, once that is allowed. The page says how things stand, so that on a keyboard Enter, Space or Esc
// pauses, Enter skips and Esc goes on (kbm.cpp), and the legend says so (kz3_prompts.cpp).
static bool k3_film(std::string& s, const char* data, const char* skip) {
    const std::string tell = std::string("function PortFilm()") + nl + "if (\"true\" ~= gRoot:GetTag(\"moviedata\"):GetData(\"moviepaused/text()\")) and not gMovieHasError then" + nl + "ceTrace(\"PORTf1\")" + nl + "elseif gMovieHasError or " + skip + " then" + nl + "ceTrace(\"PORTf3\")" + nl + "else" + nl + "ceTrace(\"PORTf2\")" + nl + "end" + nl + "end" + nl
        + "function OnPageOff()" + nl + "ceTrace(\"PORTf0\")" + nl + "end" + nl;
    const std::string on = "\t\tfunction OnPageOn()" + nl; return replace_once(s, on, tell + on + "PortFilm()" + nl) && replace_once(s, data, std::string(data) + "PortFilm()" + nl);
}
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
static std::atomic<u64> manual_cover_until{0};
// Let the user operate the pause menu without discarding the restore deadline.
static std::atomic<bool> manual_cover_paused{false};
bool manual_restore_cover() {
    const auto until=manual_cover_until.load();
    return until && !manual_cover_paused.load() && !in_match.load() && GetTickCount64()<until;
}
#endif
static bool k3_film_loading(std::string& s) {
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
    if (!k3_film(s, "\t\t\tgMoviePaused   = (\"true\" == gRoot:GetTag(\"moviedata\"):GetData(\"moviepaused/text()\"))\r\n", "gLoadingDone")) return false;
    if (!manual_probe_installed) return true;
    const std::string start="\t\t\tgMenu:FadeUp(0.0)"+nl;
    const std::string changed="\t\t\tMovieDataChanged()"+nl;
    const std::string skip="if gLoadingDone and not gMovieHasError and ceTrace(\"PORTjskip\") == \"1\" then"+nl+
        "OnSkipLoadingDone()"+nl+"gPlayerParty:SetMovieSkipped(true)"+nl+"return"+nl+"end"+nl;
    // StopMovie may finish asynchronously or be ignored during startup.
    // Hand off to the native fallback exactly once, even on a synchronous end.
    const std::string ended="function OnMovieEnd()"+nl;
    const std::string guard="global gPortLeavingMovie = false"+nl+ended+
        "if gPortLeavingMovie then return end"+nl;
    const std::string early="if not gLoadingDone and not gMovieHasError and ceTrace(\"PORTjearly\") == \"1\" then"+nl+
        "gPortLeavingMovie = true"+nl+"OnSkipLoadingDone()"+nl+
        "gModule:ForceTransparent(false)"+nl+"gMenu:DoAction(\"open(file:///common/BasicLoading.gum)\")"+nl+
        "return"+nl+"end"+nl;
    return replace_once(s,ended,guard) && replace_once(s,start,start+early+skip) &&
        replace_once(s,changed,changed+"if gLoadingDone then gPortLeavingMovie = false end"+nl+skip);
#else
    return k3_film(s, "\t\t\tgMoviePaused   = (\"true\" == gRoot:GetTag(\"moviedata\"):GetData(\"moviepaused/text()\"))\r\n", "gLoadingDone");
#endif
}
static bool k3_film_scene(std::string& s) { return k3_film(s, "\t\t\t-- check for the movie being able to be skipped\r\n\t\t\tCheckForSkipability()\r\n", "gMovieCanBeSkipped"); }
// The films of the start: logo, story, intro. The game skips the last two on X, one after the other, and not at all the first time it is started; the logo never. Each page tells
// movie_pause.cpp when it is on; that offers SKIP, which presses X, and X leads from each of the three to the title screen, with what the intro's page does when it closes.
// The logo starts Menu_Music_1, which only the story's page stops: without StopMusic it went on at the title screen in place of Menu_Music_2 (issue 22).
static bool k3_intro(std::string& s, int which, const char* script) {
    const std::string n = std::to_string(which), leave = "gMenu:StopMusic()" + nl + "gMenu:PlayMusic(\"Menu_Music_2\")" + nl + "gPlayerProfile:SetFirstTimeBoot(false)" + nl + "gPlayerProfile:SavePlayerProfile()" + nl;
    const std::string skip = std::string("local gPortSkip = false") + nl + "function PortSkip()" + nl + "if not gPortSkip then" + nl + "gPortSkip = true" + nl + "gMenu:DoAction(\"open(file:///titlescreen.gum)\")" + nl + "end" + nl + "end" + nl;
    const std::string on = "function OnPageOn()" + nl, off = "function OnPageOff()" + nl, tell = "ceTrace(\"PORTO" + n + "\")" + nl, gone = std::string("ceTrace(\"PORTO0\")") + nl, call = std::string("onaccept=\"script(") + script + ", PortSkip)\"";
    if (which == 1) return replace_once(s, "<panel id=\"pnl_input\"/>", "<panel id=\"pnl_input\" " + call + "/>") && replace_once(s, on, skip + off + gone + "if gPortSkip then" + nl + leave + "end" + nl + "end" + nl + on + tell);
    if (!replace_once(s, std::string("onaccept=\"script(") + script + ", NextPage)\"", call)) return false;
    if (which == 3) return replace_once(s, on, skip + on + tell) && replace_once(s, off, off + gone);
    return replace_once(s, off + "\t\t\tgMenu:StopMusic()" + nl, skip + on + tell + "end" + nl + off + gone + "if gPortSkip then" + nl + leave + "else" + nl + "gMenu:StopMusic()" + nl + "end" + nl);
}
static bool k3_logo(std::string& s) { return k3_intro(s, 1, "scriptpreintro"); }
static bool k3_story(std::string& s) { return k3_intro(s, 2, "scriptintro"); }
static bool k3_first(std::string& s) { return k3_intro(s, 3, "scriptintro"); }
// The warning before them stands for 5 s, whatever is pressed: 2 s here, as in the port of Killzone 2. KZ_SLOW_START=1: 5 s
static bool k3_notice(std::string& s) { static const bool slow = [] { const char* e = getenv("KZ_SLOW_START"); return e && *e != '0'; }();
    // and it speaks of the PC, not of the PS3 (PORTW, warning_says_pc). A page whose script is not as expected keeps the game's words
    const std::string says = "local t = ceTrace(\"PORTW\" .. gRoot:GetTag(\"txt_test\"):GetValue())" + nl + "if t then" + nl + "gRoot:GetTag(\"txt_test\"):SetValue(t)" + nl + "end" + nl, on = "function OnPageOn()" + nl, end = "function OnTimerFinish()" + nl;
    if (s.find(on) != s.npos) replace_once(s, on, on + says); else replace_once(s, end, on + says + "end" + nl + end);
    return replace_once(s, "countdown=\"5000\"", slow ? "countdown=\"5000\"" : "countdown=\"2000\""); }
// The title screen: "Press Start", in each language, names the key or the button of what was used last (PORTE)
static bool k3_title(std::string& s) {
    const std::string on = "\t    function OnPageOn()" + nl, timer = "\t<timer id=\"timer_attraction\"";
    return replace_once(s, on, "global gPortStart = \"\"" + nl + "function PortStart()" + nl + "if gPortStart == \"\" then" + nl + "gPortStart = \"\" .. gRoot:GetTag(\"txt_start\"):GetValue()" + nl + "end" + nl + "local t = ceTrace(\"PORTE\" .. gPortStart)" + nl + "if t then" + nl + "gRoot:GetTag(\"txt_start\"):SetValue(t)" + nl + "end" + nl
            + "gRoot:GetTag(\"timer_port\"):Reset()" + nl + "end" + nl + on + "PortStart()" + nl)
        && replace_once(s, timer, "\t<timer id=\"timer_port\" reset-on-input=\"false\" countdown=\"250\" on-timer-end=\"script(scripttitle, PortStart)\"/>" + nl + timer);
}
// QUIT TO DESKTOP: the last entry of the main menu and of the two pause menus (campaign; BOTZONE and multiplayer). It asks with the game's own "Are you sure?" and then quits as closing the window does.
static const std::string k3_ask = "@include{file:///common/includes/dialogconfirm.gum}";
static std::string k3_quit_items(const char* script, const char* cls) { return k3_items("ltm_port_quit", "QUIT TO DESKTOP", (std::string("script(") + script + ", PortQuit)").c_str(), cls); }
static std::string k3_quit_script(const char* script) {
    return std::string("function PortQuit()") + nl + "gMenu:DoAction(\"dialog(dlg_confirm, " + script + ", PortQuitClose)\")" + nl + "end" + nl
        + "function PortQuitClose(e)" + nl + "e:SetHandled(true)" + nl + "if (e:GetSender():GetValue() == \"yes\") then" + nl + "ceTrace(\"PORTQ\")" + nl + "end" + nl + "end" + nl; }
static bool k3_quit(std::string& s, const char* script, const char* cls, const std::string& after, const std::string& data) { // after: the entry before ours; data: a line outside the panel, where the question goes unless the page has it
    const std::string on = "\t\tfunction OnPageOn()" + nl;
    return replace_once(s, after, after + k3_quit_items(script, cls)) && (s.find(k3_ask) != s.npos || replace_once(s, data, "\t" + k3_ask + nl + data))
        && replace_once(s, on, k3_lang_function() + k3_quit_script(script) + on + "PortShow(\"ltm_port_quit\", PortLang())" + nl);
}
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
// Menu requests survive unpausing. Hotkeys require uninterrupted gameplay.
static constexpr int menu_save_request = 1;
static constexpr int quick_load_request = 3;
static constexpr int quick_save_request = 4;
// The arriving request may wait another frame for the archive to settle.
// Keep checking the chosen snapshot until the native read is dispatched.
static constexpr int routed_load_request = 5;
static constexpr int stream_wait_request = 6;
static constexpr int stream_checked_request = 7;
static std::atomic<int> manual_probe_request{0};
static std::atomic<u32> manual_probe_world{0};
static std::atomic<u64> manual_probe_since{0};
static std::atomic<int> manual_probe_disk_pending{0};
static std::string probe_menu(PPUContext&,const char*);
static std::atomic<int> manual_selected_slot{0};
bool kz3_split(), kz3_cut_scene(), kz3_death_camera(), kz3_mouse_for_view(), kz3_in_game();
u32 kz3_player(), kz3_soldier();
u64 fs_archive_quiet_ms();
static u32 manual_probe_game() { return ld32(P(0x141C030)); }
static bool manual_player_ready() {
    // Player pointers survive level changes. Wait until this world has had
    // its own player update, even if the engine reused the world address.
    const u32 world = manual_probe_game();
    return world && manual_soldier_world.load() == world && kz3_player() && kz3_soldier();
}
// No slot I/O in an unknown world. The offline Campaign page and a routed
// campaign load can exist before the game creates a world or a mode object.
enum class ManualMode { Blocked, Transition, Solo };
static ManualMode manual_mode() {
    if (!manual_probe_installed || in_match || net_online()) return ManualMode::Blocked;
    const u32 session = ld32(P(0x15FCF80 + 0x78C));
    if (session && (!guest_mapped(session + 0x14) || ld32(P(session + 0x14))))
        return ManualMode::Blocked;
    const u32 profile = ld32(P(0x15FCF80 + 0x778));
    if (profile && (!guest_mapped(profile) || !guest_mapped(profile + 0x108) ||
        ld32(P(profile + 0x104)) != 0 || P(profile + 0x108)[0] || kz3_split()))
        return ManualMode::Blocked; // mode 0 alone also includes split-screen
    const u32 world = manual_probe_game();
    if (!world) return ManualMode::Transition;
    if (!guest_mapped(world) || !guest_mapped(world + 0x124) || ld32(P(world)) != 0x00F78B40)
        return ManualMode::Blocked;
    const u32 mode = ld32(P(world + 0x124));
    if (!mode) return ManualMode::Transition;
    if (!guest_mapped(mode)) return ManualMode::Blocked;
    const u32 table = ld32(P(mode));
    if (table != 0x00F7DFB0 || !guest_mapped(table + 0x14)) return ManualMode::Blocked;
    const u32 op = ld32(P(table + 0x14));
    if (op != 0x01389E80 || !guest_mapped(op + 4)) return ManualMode::Blocked;
    // Only the observed solo table and its specific constant -1 stub qualify.
    const u32 code = ld32(P(op));
    if (code != 0x00870E78 || code < kz_text_begin || code >= kz_text_end ||
        !kz_func_table[(code - kz_text_begin) / 4]) return ManualMode::Blocked;
    return profile ? ManualMode::Solo : ManualMode::Transition;
}
static bool manual_probe_solo(PPUContext&, bool gameplay = true) {
    return manual_mode() == ManualMode::Solo &&
        (!gameplay || (film_state == FILM_NONE && !kz3_film_on() && !kz3_cut_scene() && !kz3_death_camera()));
}
static void manual_leave_play(bool main_menu);
static void manual_cancel_unstarted(bool film);
static const std::string manual_dialogs=R"gum(<dialog id="dlg_slots" label="MANUAL SAVES (BETA)" cancelable="true">
    <dialogoption id="ms1" label="SLOT 1" value="slot1"/>
    <dialogoption id="ms2" label="SLOT 2" value="slot2"/>
    <dialogoption id="ms3" label="SLOT 3" value="slot3"/>
    <dialogoption id="ms4" label="SLOT 4" value="slot4"/>
    <dialogoption id="ms5" label="SLOT 5" value="slot5"/>
    <dialogoption id="ms6" label="QUICK SAVE" value="slot6" visible="false"/>
    <dialogoption id="ms_back" label="@key{menu_legend_back}" value="back"/>
</dialog>
<dialog id="dlg_slot_load" label="LOAD" default-focus="ms_load_yes" cancelable="true">
    <dialogoption id="ms_load_yes" label="LOAD" value="yes"/>
    <dialogoption id="ms_load_no" label="@key{menu_legend_back}" value="back"/>
</dialog>
<dialog id="dlg_slot_check" label="CONFIRM" default-focus="ms_no" cancelable="true">
    <dialogoption id="ms_yes" label="CONFIRM" value="yes"/>
    <dialogoption id="ms_no" label="@key{menu_legend_back}" value="back"/>
</dialog>
)gum";
static std::string manual_slot_script(bool campaign) {
    const std::string owner=campaign ? "campaignscript" : "optionsscript";
    std::string script = "global msOwner = \""+owner+"\""+nl+R"lua(global msAction = ""
global msIndex = ""
function PortAllowsQuickSlot(action)
    return action == "load" or action == "campaign" or action == "delete"
end
function PortSlotEnabled(action, state)
    return state == "V" or (action == "save" and (state == "E" or state == "X")) or (action == "delete" and state == "X")
end
function PortSlots(action)
    if ceTrace("PORTjopening") ~= "1" then return end
    msAction = action
    msIndex = ""
    local title = "LOAD MANUAL SAVE"
    if action == "save" then title = "SAVE GAME" end
    if action == "delete" then title = "DELETE MANUAL SAVE" end
    local dialog = gRoot:GetTag("dlg_slots")
    if not dialog then
        ceTrace("PORTjmissing")
        return
    end
    local heading = title.." (BETA)"
    if action == "save" then heading = "SAVE (BETA)  /  QUICK SAVE ["..ceTrace("PORTjsavekey").."]" end
    if action == "load" or action == "campaign" then heading = "LOAD (BETA)  /  QUICK LOAD ["..ceTrace("PORTjloadkey").."]" end
    dialog:SetAttribute("label",heading)
    ceTrace("PORTjtitled")
    local rowCommand = "PORTjrow"
    if action == "delete" then rowCommand = "PORTjdeleterow" end
    for i=1,5 do
        local row = gRoot:GetTag("ms"..i)
        if row then
            row:SetAttribute("label",ceTrace(rowCommand..i))
            local state = ceTrace("PORTjdisplay"..i)
            row:SetEnabled(PortSlotEnabled(action, state))
        else
            ceTrace("PORTjmissing"..i)
        end
    end
    local quick = gRoot:GetTag("ms6")
    if quick then
        local showQuick = PortAllowsQuickSlot(action)
        quick:SetVisible(showQuick)
        if showQuick then
            quick:SetAttribute("label",ceTrace(rowCommand.."6"))
        end
        quick:SetEnabled(showQuick and PortSlotEnabled(action, ceTrace("PORTjdisplay6")))
    end
    ceTrace("PORTjready")
    gMenu:DoAction("dialog(dlg_slots, "..msOwner..", PortSlotClose)")
end
function PortSlotRun()
    if msIndex == "" then return end
    local command = msAction..msIndex
    msIndex = ""
    if ceTrace("PORTj"..command) == "1" then
)lua"+(campaign ? "        PortLaunchManual()" : "        BackToGame()")+nl+R"lua(    end
end
function PortSlotClose(e)
    e:SetHandled(true)
    ceTrace("PORTjclosed")
    local value = e:GetSender():GetValue()
    msIndex = ""
    local index = ""
    for i=1,6 do
        if value == ("slot"..i) then index = ""..i end
    end
    if index == "" or (index == "6" and not PortAllowsQuickSlot(msAction)) then return end
    local stateCommand = "PORTjstate"
    if msAction == "delete" then stateCommand = "PORTjdeletestate" end
    local state = ceTrace(stateCommand..index)
    if not PortSlotEnabled(msAction, state) then return end
    msIndex = index
    if msAction == "campaign" or (msAction == "save" and state == "E") then
        PortSlotRun()
        return
    end
    local target = "SLOT "..msIndex
    if msIndex == "6" then target = "QUICK SAVE" end
    if msAction == "load" then
        gRoot:GetTag("dlg_slot_load"):SetAttribute("label","LOAD "..target.."? UNSAVED PROGRESS WILL BE LOST.")
        gMenu:DoAction("dialog(dlg_slot_load, "..msOwner..", PortSlotConfirm)")
        return
    end
    local msg = ""
    local verb = ""
    if msAction == "save" then
        msAction = "replace"
        msg = "REPLACE THE SAVE IN SLOT "..msIndex.."?"
        verb = "REPLACE"
    elseif msAction == "delete" then
        msg = "PERMANENTLY DELETE "..target.."? THIS CANNOT BE UNDONE."
        verb = "DELETE"
    else
        msIndex = ""
        return
    end
    gRoot:GetTag("dlg_slot_check"):SetAttribute("label",msg)
    gRoot:GetTag("ms_yes"):SetAttribute("label",verb)
    gMenu:DoAction("dialog(dlg_slot_check, "..msOwner..", PortSlotConfirm)")
end
function PortSlotConfirm(e)
    e:SetHandled(true)
    if e:GetSender():GetValue() == "yes" then PortSlotRun() else msIndex = "" end
end
)lua";
    if (campaign) {
        for (size_t i=0; (i=script.find("PORTj",i))!=script.npos; i+=6)
            script.insert(i+5,"@");
    }
    return script;
}
#endif
static bool k3_campaign_pause(std::string& s) { // The game quits when its fade is over (FadeDone). Closing the menu before that, with circle or START, left the game going with its sound faded: not while it fades
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
    const std::string quit = "<listitem class=\"campoptions\" label=\"@key{menu_quit}\" value=\"OnQuitClose\" onaccept=\"script(optionsscript,OpenDialog)\" />" + nl;
    const std::string back="function BackToGame()"+nl;
    std::string resume=back+"if (gCheckForFadeComplete) then"+nl+"return"+nl+"end"+nl;
    if (manual_probe_installed) resume+="ceTrace(\"PORTjresume\")"+nl;
    if (!(k3_quit(s, "optionsscript", "campoptions", quit, "")
        && replace_once(s, "oncancel=\"quit()\"", "oncancel=\"script(optionsscript, BackToGame)\"")
        && replace_once(s,back,resume))) return false;
    if (!manual_probe_installed) return true;
    const std::string on = "\t\tfunction OnPageOn()" + nl;
    const std::string items=R"gum(<listitem class="campoptions" id="ltm_port_manual" label="MANUAL SAVES (BETA)" visible="false" onaccept="script(optionsscript, PortManual)"/>
)gum";
    const std::string dialog=R"gum(<dialog id="dlg_port_manual" label="MANUAL SAVES (BETA)" default-focus="manual_save" cancelable="true">
    <dialogoption id="manual_save" label="SAVE GAME" value="save"/>
    <dialogoption id="manual_load" label="LOAD GAME" value="load"/>
    <dialogoption id="manual_delete" label="DELETE SAVE" value="delete"/>
    <dialogoption id="manual_back" label="@key{menu_legend_back}" value="back"/>
</dialog>
)gum";
    const std::string actions=R"lua(function PortManual()
    gRoot:GetTag("dlg_port_manual"):SetAttribute("label","BETA  /  QUICK SAVE ["..ceTrace("PORTjsavekey").."]   QUICK LOAD ["..ceTrace("PORTjloadkey").."]")
    gMenu:DoAction("dialog(dlg_port_manual, optionsscript, PortManualClose)")
end
function PortManualClose(e)
    e:SetHandled(true)
    local op = e:GetSender():GetValue()
    if op == "save" or op == "load" or op == "delete" then
        PortSlots(op)
    end
end
)lua";
    const std::string init=R"lua(local visible = ceTrace("PORTjvisible") == "1"
local waiting = ceTrace("PORTjwaiting") == "1"
gRoot:GetTag("ltm_port_manual"):SetVisible(visible and not waiting)
gRoot:GetTag("ltm_port_manual"):SetEnabled(ceTrace("PORTjallowed") == "1")
)lua";
    const bool added=replace_once(s,quit,items+quit) && replace_once(s,on,manual_slot_script(false)+actions+on+init)
        && replace_once(s,k3_ask,manual_dialogs+dialog+k3_ask);
    kz_log("manual saves: campaign pause page %s", added ? "patched" : "not patched");
    return added;
#else
    return k3_quit(s, "optionsscript", "campoptions", "<listitem class=\"campoptions\" label=\"@key{menu_quit}\" value=\"OnQuitClose\" onaccept=\"script(optionsscript,OpenDialog)\" />" + nl, "")
        && replace_once(s, "oncancel=\"quit()\"", "oncancel=\"script(optionsscript, BackToGame)\"") && replace_once(s, "function BackToGame()" + nl, "function BackToGame()" + nl + "if (gCheckForFadeComplete) then" + nl + "return" + nl + "end" + nl);
#endif
}
static bool k3_match_pause(std::string& s) { // PC SETTINGS above QUIT, as the game's own settings stand there
    const std::string quit = "<listitem class=\"wide\" label=\"@key{menu_quit}\" onaccept=\"script(dialogquitscript,Quit)\"/>" + nl;
    return k3_quit(s, "optionscript", "wide", quit, "\t<data id=\"squad\" src=\"object://playerparty\"/>" + nl)
        && replace_once(s, quit, k3_items("ltm_port_pc", "PC SETTINGS", (std::string("open(") + k3_pc_page + ")").c_str(), "wide") + quit)
        && replace_once(s, "\t\tfunction OnPageOn()" + nl, "\t\tfunction OnPageOn()" + nl + "ceTrace(\"PORTm1\")" + nl + "PortShow(\"ltm_port_pc\", PortLang())" + nl);
}
static bool k3_spawn(std::string& s) { return replace_once(s, "\t\tfunction OnPageOn()" + nl, "\t\tfunction OnPageOn()" + nl + "ceTrace(\"PORTm1\")" + nl); } // CAREER SELECTION, where every match begins
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
static bool k3_manual_lobby(std::string& s) {
    if (!manual_probe_installed) return true;
    const std::string focus="\t\t\tOnFocusChange()"+nl;
    // Follow campaignlevelselect, campaignmissionselect and campaigndifficulty.
    // A native Continue may reuse a different checkpoint in this same level.
    const std::string route=R"lua(function PortLaunchManual()
if ceTrace("PORTjlaunch") == "1" then
    local data = gRoot:GetTag("levels")
    local level = 0 + ceTrace("PORTjlevel")
    local node = 0 + ceTrace("PORTjnode")
    local code = 0 + ceTrace("PORTjdifficulty")
    local path = "campaign/chapter[1]/level"
    local count = 0 + data:GetData(path.."/count()")
    local first = 0
    for ix = 1, count do
        local row = path.."["..ix.."]"
        if (0 + data:GetData(row.."/id/text()") == level) then
            local nodes = 0 + data:GetData(row.."/node/count()")
            for j = 1, nodes do
                local item = row.."/node["..j.."]"
                if (0 + data:GetData(item.."/id/text()") == node and data:GetData(item.."/mode[1]/unlocked/text()") == "true") then
                    -- A streamed section is not a position in the chapter menu.
                    first = ix
                    break
                end
            end
            break
        end
    end
    if (first == 0 or code < 1 or code > 4) then
        ceTrace("PORTjfailed")
    else
        gGameState:ResetGame()
        for ix = first, count do
            gGameState:AddRound(0 + data:GetData(path.."["..ix.."]/id/text()"))
        end
        gGameState:SetStartNodeNumber(node)
        gGameState:SetDifficulty(code - 1)
        gGameState:ClearAllowedMissionTypes()
        gGameState:AddAllowedMissionType(31, 7 * 24 * 60 * 60, 0, 0, 0, 0, 0, 0, 0, 0)
        if (0 + gGameState:GetStartNodeNumber() == node and ceTrace("PORTjstarted") == "1") then
            gContinueCampaign = true
            gMenu:StartLoading("menu_continuing_campaign")
            gMenuLogin:Login(0, false, false)
        else
            ceTrace("PORTjfailed")
        end
    end
end
end
)lua";
    // Both a chosen slot and a pending cross-mission restore launch here.
    const std::string select="<listitem id=\"ltm_select\"";
    const std::string row="<listitem id=\"ltm_manual_load\" label=\"LOAD MANUAL SAVE (BETA)\" onaccept=\"script(campaignscript,PortManualLoad)\"/>"+nl;
    const std::string info=R"lua(elseif (selected_item == "ltm_manual_load") then
                gRoot:GetTag("txt_info_header"):SetValue("MANUAL SAVES (BETA)")
                gRoot:GetTag("txt_info"):SetValue("Load a solo campaign slot. Continue uses the normal checkpoint. Magazines may refill and bodies may disappear.")
            )lua";
    const std::string select_info="elseif (selected_item == \"ltm_select\") then";
    const std::string on="function OnPageOn()";
    const std::string init=R"lua(
local manual = ceTrace("PORTjlobby") == "1"
gRoot:GetTag("ltm_manual_load"):SetVisible(manual)
gRoot:GetTag("ltm_manual_load"):SetEnabled(manual)
)lua";
    const std::string script=route+manual_slot_script(true)+
        "function PortManualLoad()"+nl+"    PortSlots(\"campaign\")"+nl+"end"+nl;
    const std::string data="<data id=\"login\"";
    const bool ok=replace_once(s,select,row+select) &&
        replace_once(s,data,manual_dialogs+data) &&
        replace_once(s,select_info,info+select_info) &&
        replace_once(s,on,script+on+init) &&
        replace_once(s,focus,focus+"\t\t\tPortLaunchManual()"+nl);
    kz_log("manual saves: campaign slot menu %s",ok ? "patched" : "unchanged");
    return ok;
}
#endif
static bool k3_main(std::string& s) { // the main menu: PC SETTINGS and TROPHIES below OPTIONS
    const std::string opt = "<listitem label=\"@key{menu_options}\" onaccept=\"open(file:///common/mainsettings.gum)\"/>" + nl;
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
    if (manual_probe_installed) {
        const std::string enter="gMenu:DoAction(\"open(file:///campaign/campaignlobby.gum)\")";
        const std::string tail="gRoot:GetTag(\"dopt_control_ok_mc\"):SetEnabled(false)"+nl+"\t\t\tend"+nl;
        // Only handle the automatic return from a cross-mission pause load.
        const auto pos=s.find(tail,s.find("function OnPageOn()"));
        if (pos==s.npos || pos>=s.find("function Login(event)")) return false;
        s.insert(pos+tail.size(),"if ceTrace(\"PORTjreturn\") == \"1\" then "+enter+" end"+nl);
    }
#endif
    return replace_once(s, opt, opt + k3_items("ltm_port_pc", "PC SETTINGS", (std::string("open(") + k3_pc_page + ")").c_str(), "") + k3_items("ltm_port_tro", "TROPHIES", (std::string("open(") + k3_tro_page + ")").c_str(), ""))
        && k3_quit(s, "mainmenuscript", "", "<listitem label=\"@key{menu_credits}\" onaccept=\"open(file:///campaign/endcreditsmain.gum)\"/>" + nl, "\t<data id=\"login\" src=\"object://login\" ondatachanged=\"script(mainmenuscript, LoginCallback)\"/>" + nl)
        && replace_once(s, "\t\tfunction OnPageOn()" + nl, "\t\tfunction OnPageOn()" + nl + "ceTrace(\"PORTm0\")" + nl + "PortShow(\"ltm_port_pc\", PortLang())" + nl + "PortShow(\"ltm_port_tro\", PortLang())" + nl);
}
static bool k3_pause(std::string& s) { // OPTIONS of the pause menu: PC SETTINGS last
    const std::string last = "label=\"@key{menu_controller_move}\" onaccept=\"open(file:///common/movesettings.gum)\" enabled=\"@data{settings:controller/show_move_settings/text()}\" />" + nl;
    return replace_once(s, last, last + k3_items("ltm_port_pc", "PC SETTINGS", (std::string("open(") + k3_pc_page + ")").c_str(), "wide"))
        && replace_once(s, "\t<script id=\"settingscript\">" + nl + "<![CDATA[", "\t<script id=\"settingscript\">" + nl + "<![CDATA[" + nl + k3_lang_function() + "function OnPageOn()" + nl + "PortShow(\"ltm_port_pc\", PortLang())" + nl + "end" + nl);
}
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
static bool k3_manual_basic_loading(std::string& s) {
    if (!manual_probe_installed) return true;
    // A fast level may already be ready when the replacement page opens.
    // Read the current flag once as well as listening for subsequent changes.
    const std::string fade="\t\t\tgMenu:FadeUp(0.5)"+nl;
    return replace_once(s,fade,fade+"if ceTrace(\"PORTjbasic\") == \"1\" then LoadingDataChanged() end"+nl);
}
#endif
static const Page pages_kz3[] = {
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
    { "/COMMON/BASICLOADING.GUM", "/COMMON/BASICLOADING.GUM", "", k3_manual_basic_loading },
#endif
    { "/GUM/LOGO.GUM", "/GUM/LOGO.GUM", "", k3_logo }, { "/GUM/PREINTRO.GUM", "/GUM/PREINTRO.GUM", "", k3_story }, { "/GUM/INTRO.GUM", "/GUM/INTRO.GUM", "", k3_first }, { "/GUM/EPILEPSYWARNING.GUM", "/GUM/EPILEPSYWARNING.GUM", "", k3_notice }, { "/GUM/HEALTHWARNING.GUM", "/GUM/HEALTHWARNING.GUM", "", k3_notice }, { "/GUM/TITLESCREEN.GUM", "/GUM/TITLESCREEN.GUM", "", k3_title }, { "/COMMON/LOADING.GUM", "/COMMON/LOADING.GUM", "", k3_film_loading }, { "/COMMON/MOVIEMENU.GUM", "/COMMON/MOVIEMENU.GUM", "", k3_film_scene }, { "/COMMON/DEBUGOPTIONS.GUM", "/COMMON/DEBUGOPTIONS.GUM", "", k3_keys }, { "/GUM/MAINMENU.GUM", "/GUM/MAINMENU.GUM", "", k3_main },
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
    { "/GUM/CAMPAIGN/CAMPAIGNLOBBY.GUM", "/GUM/CAMPAIGN/CAMPAIGNLOBBY.GUM", "", k3_manual_lobby },
#endif
    { "/GUM/CAMPAIGN/CAMPAIGNOPTIONS.GUM", "/GUM/CAMPAIGN/CAMPAIGNOPTIONS.GUM", "", k3_campaign_pause }, { "/INGAME/OPTIONS.GUM", "/INGAME/OPTIONS.GUM", "", k3_match_pause }, { "/INGAME/SPAWNSELECT.GUM", "/INGAME/SPAWNSELECT.GUM", "", k3_spawn }, { "/CONNECT/NETWORKERROR.GUM", "/CONNECT/NETWORKERROR.GUM", "", k3_neterror }, { "/CAMPAIGN/CAMPAIGNSETTINGS.GUM", "/CAMPAIGN/CAMPAIGNSETTINGS.GUM", "", k3_pause },
    { "/COOP/OLD_CREATEGAME.GUM", "/COOP/OLD_CREATEGAME.GUM", "", k3_pc }, { "/COOP/OLD_JOINGAME.GUM", "/COOP/OLD_JOINGAME.GUM", "", k3_gfx }, { "/CAMPAIGN/CAMPAIGNTESTLEVELS.GUM", "/CAMPAIGN/CAMPAIGNTESTLEVELS.GUM", "", k3_pad }, { "/COMMON/3DSETTINGS.GUM", "/COMMON/3DSETTINGS.GUM", "", k3_3d }, { "/MULTIPLAYER/CHEATS.GUM", "/MULTIPLAYER/CHEATS.GUM", "", k3_disp }, { "/COMMON/DEBUGLOADINGHINTS.GUM", "/COMMON/DEBUGLOADINGHINTS.GUM", "", k3_cheats },
    { "/PREVIEW/COVERSCREEN.GUM", "/PREVIEW/COVERSCREEN.GUM", "", k3_trophies }, { "/PREVIEW/PLAYFOOTAGE.GUM", "/PREVIEW/PLAYFOOTAGE.GUM", "", k3_trophy_list }, { "/PREVIEW/TROPHYCHECK.GUM", "/PREVIEW/TROPHYCHECK.GUM", "", k3_trophy_options } };
// The package is a dump of objects: a table with the size of each, then the objects. A page is {size of what follows, text}, the text {FE, 16-bit length, bytes}.
static bool edit_package(std::vector<u8>& d, const Page& what, size_t blanks) {
    const std::string first = std::string("<SVML> <PAGEID name=\"") + what.id + "\""; std::string all((char*)d.data(), d.size()); size_t i = all.find(first); if (i == all.npos || i < 12 || all.find(first, i + 1) != all.npos) { kz_log("port menu: the page %s is not there exactly once", what.id); return false; }
    const bool wide = d[i - 5] == 0xFF && !d[i - 4]; const u32 turn = wide ? 0 : 2; /* we always write the long form */ u32 lb = wide ? 4 : 2, sb = lb + 1 + 4, len = (u32)be(&d[i - lb], lb), size = (u32)be(&d[i - sb], 4); // a length of 65535 or more takes {FF, 32 bits}
    if (d[i - lb - 1] != (wide ? 0xFF : 0xFE) || d[i - sb - 1] != 0x80 || size != len + lb + 1 || i + len > d.size()) { kz_log("port menu: unexpected package layout: %s", [&] { std::string h; for (int k = 10; k; k--) { char b[4]; snprintf(b, 4, "%02X ", d[i - k]); h += b; } return h; }().c_str()); return false; }
    std::string page = all.substr(i, len); size_t t = all.npos; u32 extra = 0, hits = 0; // the table counts a few bytes more: the page's name and flags
    for (extra = 8; extra < 64; extra++) { u8 key[11] = { 0x80, 0, 0, 0, 0, 0x10, 0x81, 0, 0xFF, 0xFF, 0xFF }; put(key + 1, 4, size + extra); size_t at = all.substr(0, 8192).find(std::string((char*)key, 11)); if (at != all.npos) { t = at; hits++; break; } }
    if (!hits) { kz_log("port menu: no table entry for a page of %X", size); return false; }
    if (static const bool log = getenv("KZ_MENU_LOG") != nullptr; log) kz_log("port menu: %s at %zX, %u bytes (head %u), table entry at %zX counts %u (+%u), package %zu bytes", what.id, i, len, wide ? 4u : 2u, t, size + extra, extra, d.size());
    if (!what.edit(page)) return false; page.append(blanks, ' '); while ((page.size() + turn - len) % 16) page += ' '; // compiled scripts further on are aligned
    const u32 now = (u32)page.size() + 5; put(&d[t + 1], 4, now + extra); u8 head[10] = { 0x80 }; put(head + 1, 4, now); head[5] = 0xFF; put(head + 6, 4, page.size()); d.erase(d.begin() + (i - sb - 1), d.begin() + i + len); std::vector<u8> in(head, head + 10); in.insert(in.end(), page.begin(), page.end()); d.insert(d.begin() + (i - sb - 1), in.begin(), in.end()); return true;
}


// ---- update 1.29: its binary patches (USRDIR/patch_data_ps3/*.pspatch, tools/versions/pspatch.py). A patch rewrites one entry of
// data_ps3.psarc and is named by the MD5 of "/DATA_PS3/<path>" in capitals. A package the port edits is patched here first, then
// edited, and its patch is hidden from the game (fs.cpp): otherwise the game would patch the edited bytes again, which breaks the page.
static std::mutex hidden_lock; static std::set<std::string> hidden;    // file names of patches, in capitals
static void k3_without_added_data();
bool port_menu_hides(const std::string& file) { if (KZ_GAME == 3) { static std::once_flag once; std::call_once(once, k3_without_added_data); } std::string u = file; for (char& c : u) c = (char)toupper((unsigned char)c); std::lock_guard g(hidden_lock); return hidden.count(u) != 0; }
static std::string patch_name(const std::string& entry) {
    std::string s = "/DATA_PS3/" + entry; for (char& c : s) c = (char)toupper((unsigned char)c);
#ifdef _WIN32
    BCRYPT_ALG_HANDLE alg = nullptr; BCRYPT_HASH_HANDLE h = nullptr; unsigned char d[16] = {};
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_MD5_ALGORITHM, nullptr, 0) == 0) { if (BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) == 0) { BCryptHashData(h, (PUCHAR)s.data(), (ULONG)s.size(), 0); BCryptFinishHash(h, d, 16, 0); BCryptDestroyHash(h); } BCryptCloseAlgorithmProvider(alg, 0); }
#else
    unsigned char d[16] = {}; md5(s.data(), s.size(), d);
#endif
    std::string r; char b[3]; for (unsigned char c : d) { snprintf(b, 3, "%02X", c); r += b; } return r + ".PSPATCH";
}
// Killzone 3, update 1.14: its patches of the multiplayer maps' descriptions add one thing, a dependency on the package
// assets_description.defaultmp_mp_patch_data, which is in the update's added_data_ps3.psarc.edat. That archive is encrypted and stays so.
// Without it the engine gives up the map's packages half way, finds no GameScript and reads address 1C (BOTZONE, 7CB238). So when the
// archive cannot be read, those patches are not shown to the game: it takes the disc's descriptions, which do not name the package.
static void k3_without_added_data() {
    if (!fs_updated()) return;
    if (!fs_added_data().empty()) return; // there and readable
    const std::filesystem::path dir = fs_update_root() / "USRDIR" / "patch_data_ps3_mp"; int n = 0;
    for (int map = 1; map <= 8; map++) for (const char* mode : { "warzone", "operations", "skirmish" }) {
        const std::string p = patch_name("LocalCachePS3/lumps/levels.multi_player.mp_0" + std::to_string(map) + ".leveldescription_" + mode + ".core");
        std::error_code ec; if (!std::filesystem::exists(dir / p, ec)) continue; // Windows ignores the case
        std::lock_guard g(hidden_lock); hidden.insert(p); n++;
    }
    kz_log("update: added_data_ps3.psarc.edat cannot be read, so %d multiplayer map descriptions come from the disc (the update's need a package in it)", n);
}
// {u32 head, u32 count, u32 size}, then runs {u32 at (bit 31: from the original), u32 from} up to 8 + head, then the new bytes
static bool patch_apply(std::vector<u8>& d, const std::vector<u8>& p) {
    if (p.empty()) return true;                                          // an empty patch: the update leaves the entry as it is
    if (p.size() < 12) return false; const u32 head = (u32)be(&p[0], 4), count = (u32)be(&p[4], 4), size = (u32)be(&p[8], 4), data = 8 + head;
    if ((u64)data + count != p.size() || data < 12 || (data - 12) % 8) return false;
    std::vector<u8> out(size); const u32 runs = (data - 12) / 8;
    for (u32 i = 0; i < runs; i++) {
        const u32 at = (u32)be(&p[12 + i * 8], 4), from = (u32)be(&p[16 + i * 8], 4), start = at & 0x7FFFFFFF, end = i + 1 < runs ? (u32)be(&p[12 + (i + 1) * 8], 4) & 0x7FFFFFFF : size;
        if (start > end || end > size) return false; const u32 n = end - start;
        if (at >> 31) { if ((u64)from + n > d.size()) return false; memcpy(out.data() + start, d.data() + from, n); }
        else { if ((u64)from + n > count) return false; memcpy(out.data() + start, p.data() + data + from, n); }
    }
    d.swap(out); return true;
}
// The entry as update 1.29 has it: patched when it has a patch, which the game is then not to see
static void as_updated(const std::string& entry, std::vector<u8>& d) {
    if (!fs_updated()) return;
    const std::string n = patch_name(entry); const std::filesystem::path dir = fs_update_root() / "USRDIR" / (KZ_GAME == 3 ? "patch_data_ps3_sp" : "patch_data_ps3");
    std::string lower = n; for (char& c : lower) c = (char)tolower((unsigned char)c); lower.replace(lower.size() - 8, 8, ".pspatch"); std::string mixed = n.substr(0, 32) + ".pspatch";
    std::filesystem::path f; for (auto* c : { &mixed, &lower }) if (std::filesystem::exists(dir / *c)) { f = dir / *c; break; }
    if (f.empty()) return;
    std::vector<u8> p; if (!read_file(f, p)) return;
    if (!patch_apply(d, p)) { kz_log("port menu: the update's patch of %s does not apply: the page stays the console's", entry.c_str()); return; }
    std::lock_guard g(hidden_lock); hidden.insert(n);
}

// ---- the archive
void ArchiveOverlay::apply(u64 at, u8* out, u64 n) const {
    if (at < head.size()) memcpy(out, head.data() + at, (size_t)std::min<u64>(n, head.size() - at));
    if (at + n > size) { u64 from = std::max(at, size), o = from - size; if (o < tail.size()) memcpy(out + (from - at), tail.data() + o, (size_t)std::min<u64>(at + n - from, tail.size() - o)); }
}
static std::unique_ptr<ArchiveOverlay> build(const std::filesystem::path& file) {
    FILE* f = _wfopen(file.c_str(), L"rb"); if (!f) return nullptr; std::unique_ptr<FILE, int (*)(FILE*)> close(f, fclose); u8 h[32]; _fseeki64(f, 0, SEEK_END); auto v = std::make_unique<ArchiveOverlay>(); v->size = (u64)_ftelli64(f); rewind(f);
    if (fread(h, 1, 32, f) != 32 || memcmp(h, "PSAR", 4) || memcmp(h + 8, "zlib", 4) || be(h + 16, 4) != 30 || be(h + 28, 4) & 4) return nullptr;
    u32 toc = (u32)be(h + 12, 4), count = (u32)be(h + 20, 4), block = (u32)be(h + 24, 4); if (block != 65536 || toc > 64 << 20 || 32 + (u64)count * 30 > toc) return nullptr; v->head.resize(toc); rewind(f); if (fread(v->head.data(), 1, toc, f) != toc) return nullptr;
    u8* e = v->head.data() + 32, * sizes = e + count * 30; u32 blocks = (toc - 32 - count * 30) / 2;
    auto load = [&](const u8* t, std::vector<u8>& out) {
        u32 b = (u32)be(t + 16, 4); u64 left = be(t + 20, 5), at = be(t + 25, 5); out.clear(); std::vector<u8> z; _fseeki64(f, (s64)at, SEEK_SET);
        for (; left; b++) { if (b >= blocks) return false; u32 want = (u32)std::min<u64>(left, block), n = (u32)be(sizes + b * 2, 2); if (!n) n = want; z.resize(n); if (fread(z.data(), 1, n, f) != n) return false; size_t had = out.size(); if (n > 1 && z[0] == 0x78) { if (!Inflate{ z.data(), z.data() + n, 0, 0, false, out }.run()) return false; } else out.insert(out.end(), z.begin(), z.end()); if (out.size() - had != want) return false; left -= want; }
        return true; };
    std::vector<u8> names, d; if (!load(e, names)) return nullptr; std::map<u32, std::vector<u8>> done; u32 changed = 0, skipped = 0, files = 0; std::vector<u16> added; // sizes of blocks that the table did not have
    auto store = [&](const u8* d, size_t size, auto&& block_size) { // whole blocks are stored as they are (size 0), the last one as a zlib stream without compression
        for (size_t o = 0; o < size; o += 65536) { size_t n = std::min<size_t>(65536, size - o); if (n == 65536) { v->tail.insert(v->tail.end(), d + o, d + o + n); block_size(0); continue; }
            u32 s1 = 1, s2 = 0; for (size_t k = 0; k < n; k++) { s1 = (s1 + d[o + k]) % 65521; s2 = (s2 + s1) % 65521; } u8 z[7] = { 0x78, 0x01, 1, (u8)n, (u8)(n >> 8), (u8)~n, (u8)(~n >> 8) }, sum[4]; put(sum, 4, s2 << 16 | s1); v->tail.insert(v->tail.end(), z, z + 7); v->tail.insert(v->tail.end(), d + o, d + o + n); v->tail.insert(v->tail.end(), sum, sum + 4); block_size((u32)n + 11); } };
    std::string all((char*)names.data(), names.size()); size_t p = 0;
    for (u32 i = 1; i < count && p < all.size(); i++) {
        size_t q = all.find('\n', p); if (q == all.npos) q = all.size(); std::string name = all.substr(p, q - p); p = q + 1; while (!name.empty() && (name.back() == '\r' || !name.back())) name.pop_back();
        auto ends = [&](const std::string& e) { return name.size() >= e.size() && !_stricmp(name.c_str() + name.size() - e.size(), e.c_str()); /* the archive has some files under two spellings; the engine takes either */ }; const Page* what = nullptr; bool plain = false; for (auto& q : pages) if (KZ_GAME == 2 && (ends(q.package) || ends(q.file))) { what = &q; plain = ends(q.file); } for (auto& q : pages_kz3) if (KZ_GAME == 3 && ends(q.file)) { what = &q; plain = true; } if (!what) continue; page_lang = text_lang_from(name);
        if (plain) { // the same page as a file of its own: the menu comes from there after it went online
            u8* t = e + i * 30; std::vector<u8> pd; if (!load(t, pd)) continue; as_updated(name, pd); std::string page((char*)pd.data(), pd.size()); if (!what->edit(page)) { kz_log("port menu: %s stays as it is", name.c_str()); skipped++; continue; } if (page.size() % 65536 > 65000) page.append(65536 - page.size() % 65536 + 256, ' '); put(t + 16, 4, blocks + added.size()); put(t + 20, 5, page.size()); put(t + 25, 5, v->size + v->tail.size()); store((const u8*)page.data(), page.size(), [&](u32 n) { added.push_back((u16)n); }); files++; continue; }
        u8* t = e + i * 30; u32 b = (u32)be(t + 16, 4); auto it = done.find(b); if (it != done.end()) { memcpy(t + 16, it->second.data(), 14); changed++; continue; } // the archive names the same data twice
        u64 size = be(t + 20, 5); if (!load(t, d)) { kz_log("port menu: cannot unpack %s", name.c_str()); skipped++; continue; } as_updated(name, d); const auto original = d; bool ok = edit_package(d, *what, 0);
        // The last block is stored with 11 bytes round it and has to stay below 64 KB. Otherwise blanks at the end of the page take it into another one.
        if (ok && d.size() % 65536 > 65000) { const size_t blanks = 65536 - d.size() % 65536 + 256; d = original; ok = edit_package(d, *what, blanks); }
        if (!ok) { kz_log("port menu: %s stays as it is", name.c_str()); skipped++; continue; }
        if (name.find("English") != name.npos) kz_log("port menu: %s %zu -> %zu bytes", name.c_str(), original.size(), d.size());
        // The sizes of its blocks take the place of the old ones, or new places at the end when there is one block more.
        const bool more = (d.size() + 65535) / 65536 != (size + 65535) / 65536; u32 to = b;
        u64 at = v->size + v->tail.size();
        if (more) put(t + 16, 4, blocks + added.size()); store(d.data(), d.size(), [&](u32 n) { if (more) added.push_back((u16)n); else put(sizes + to++ * 2, 2, n); });
        put(t + 20, 5, d.size()); put(t + 25, 5, at); done[b] = std::vector<u8>(t + 16, t + 30); changed++;
    }
    if (!added.empty()) { // the table grows over the beginning of the data, so the files there move behind the end
        const u32 now = toc + (u32)added.size() * 2; for (u32 i = 0; i < count; i++) { u8* t = e + i * 30; u64 at = be(t + 25, 5), left = be(t + 20, 5), size = 0; if (at >= now) continue; for (u32 b = (u32)be(t + 16, 4); left; b++) { u32 want = (u32)std::min<u64>(left, 65536), n = (u32)be(sizes + b * 2, 2); size += n ? n : want; left -= want; } std::vector<u8> z((size_t)size); _fseeki64(f, (s64)at, SEEK_SET); if (fread(z.data(), 1, z.size(), f) != z.size()) return nullptr; put(t + 25, 5, v->size + v->tail.size()); v->tail.insert(v->tail.end(), z.begin(), z.end()); }
        for (u16 n : added) { v->head.push_back((u8)(n >> 8)); v->head.push_back((u8)n); } put(v->head.data() + 12, 4, now); }
    kz_log("port menu: added to %u menu packages and %u pages, %u left alone", changed, files, skipped); if (!changed && !files) return nullptr; return v; // Killzone 3 has pages only
}
const ArchiveOverlay* port_menu_overlay(const std::filesystem::path& file) {
    if (file.filename() != "data_ps3.psarc") return nullptr;
    static const bool off = [] { const char* e = getenv("KZ_NO_PORT_MENU"); return e && *e == '1'; }(); if (off) return nullptr;
    static std::mutex m; static std::map<std::filesystem::path, std::unique_ptr<ArchiveOverlay>> known; std::lock_guard g(m); auto it = known.find(file); if (it == known.end()) it = known.emplace(file, build(file)).first; return it->second.get();
}

// ---- the script function. ceTrace does nothing in the retail game; here "PORTD" tells whether left or right was pressed, "PORTX" whether the cut scene warning is due, "PORTU" undoes UNLOCKED, "PORTG2" moves row 2 of the graphics page that way, "PORTT2" is its text and "PORTR" puts the angles back.
void movie_can_skip(); void movie_k3_page(int n); // movie_pause.cpp
bool pad_xbox_prompts(); int pad_prompt_mode(); // input.cpp
static const char* pc_page = "disp", * tro_page = nullptr; // which page of PC SETTINGS, and of TROPHIES, was opened last
static void trace_call(PPUContext& ctx, u8* base) { // "PORTK5": row 5 of the controls is pressed, "PORTV5": its value as text, "PORTC": did one change, "PORTS0.2" and "PORTs": mouse sensitivity
    // The script library's own functions: lua_tolstring, lua_pushstring, lua_pushboolean. Killzone 3's were read from its math and string helpers
    // (length and sub take a string through luaL_checklstring 0xAD0F0, which calls lua_tolstring; TypeIsNumber answers through lua_pushboolean).
    constexpr u32 to_string = KZ_GAME == 3 ? 0xAA06C : 0x3FCDD0, push_string = KZ_GAME == 3 ? 0xAA484 : 0x3FD220, push_bool = KZ_GAME == 3 ? 0xAA798 : 0x3FD650;
    auto call = [&](u32 f) { kz_func_table[(f - kz_text_begin) / 4](ctx, base); }; const u64 state = ctx.r[3]; ctx.r[4] = 1; ctx.r[5] = 0; call(to_string); // lua_tolstring(L, 1, nullptr)
    u32 s = (u32)ctx.r[3]; const char* t = s ? (const char*)P(s) : ""; if (strncmp(t, "PORT", 4)) { ctx.r[3] = 0; return; } std::string text;
    switch (t[4]) {
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
    case 'j':
        text=probe_menu(ctx,t+5);
        if (!strcmp(t+5,"keys")) manual_keys_visible = text == "1";
        break;
#endif
    case 'p': text = std::string("ltm_port_") + pc_page + "_"; pc_page = "disp"; break; // PC SETTINGS opens, or comes back: the entry of the page that was open
    case 'm': in_match = t[5] == '1';
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
        if (manual_probe_installed) manual_leave_play(!in_match);
#endif
        if (!in_match) trophy_rows_prepare(); /* the icons get ready behind the menu */ ctx.r[3] = 0; return; // the main menu, or the pages of a match (in_match, port_settings.h)
    case 'g': if (cheats_playing()) text = "1"; break; // CHEATS: is it opened from a level
    case 'Q': sysutil_request_exit(); ctx.r[3] = 0; return; // QUIT TO DESKTOP, as closing the window does
    case 'L': text_lang_set(atoi(t + 5)); ctx.r[3] = 0; return; // the page's language (says_lang)
    case 'F': movie_can_skip(); ctx.r[3] = 0; return;      // the intro's timer ran out: X skips it now (edit_intro)
    case 'K': kbm_row_press(atoi(t + 5)); ctx.r[3] = 0; return; case 'S': if (t[5] >= '0' && t[5] < '0' + SLIDE_COUNT) kbm_slider(t[5] - '0', (float)atof(t + 6)); ctx.r[3] = 0; return; case 'G': gfx_step(atoi(t + 5), kbm_menu_side(true)); ctx.r[3] = 0; return; case 'R': gfx_default(); sliders_moved = kbm_now(); ctx.r[3] = 0; return; case 'T': text = gfx_value(atoi(t + 5)); break;
    case 'P': text = kbm_active() ? "1" : pad_xbox_prompts() ? "2" : "0"; break; // used last: keyboard or mouse, an Xbox controller, any other
    case 'C': case 'D': case 'X': ctx.r[3] = state; ctx.r[4] = t[4] == 'C' ? (int)kbm_rows_changed() | (int)pad_rows_changed() : t[4] == 'X' ? gfx_cut_warning() : kbm_menu_side(false) != 0; call(push_bool); ctx.r[3] = 1; return; // X: CUTSCENE FRAME RATE became UNLOCKED
    case 'A': { const int r = atoi(t + 5); if (r == -2) pc_page = "pad"; if (r == -1) pc_page = "gfx"; if (r == -7) pc_page = "cheat"; if (r == -6) tro_page = "topt"; text = tr(r == -7 ? "CHEATS" : r == -6 ? "TROPHY OPTIONS" : r == -5 ? "DISPLAY" : r == -1 ? "GRAPHICS" : r == -2 ? "CONTROLLER" : r == -3 ? "SET FOV TO DEFAULT" : r == -4 ? k3_servers : gfx_label(r)); break; } case 'B': { const char* eq = strchr(t + 5, '='); if (eq) text = gfx_text(atoi(t + 5), atoi(eq + 1), -1); break; } // k3_settings: the words
    case 'b': { char b[16]; snprintf(b, 16, "%.6f", gfx_part(atoi(t + 5))); text = b; break; } case 'h': gfx_move(atoi(t + 5), strchr(t + 5, '-') ? -1 : 1); sliders_moved = kbm_now(); ctx.r[3] = 0; return; // an angle: where its bar stands, a step
    case 'U': gfx_cut_original(); ctx.r[3] = 0; return; // the warning was declined
    case 'M': { const int r = atoi(t + 5); if (r == -1) { text = tr("MOUSE AND KEYBOARD"); pc_page = "keys"; } else if (r >= 0 && r < ROW_COUNT) text = tr(kbm_row_label(r)); break; } case 'N': { const int r = t[5] - '0'; if (r >= 0 && r < SLIDE_COUNT) text = tr(kbm_slider_label(r)); break; } // Killzone 3's MOUSE AND KEYBOARD: the names of its rows and sliders
    case 'E': { // "PORTEPress Start": the text for the title screen, again and again
        std::string w = t + 5, u = w; for (char& c : u) c = (char)toupper((unsigned char)c); const size_t at = u.find("START"); if (at == u.npos) { if (static std::string said; said != w) { said = w; kz_log("port menu: the title screen's text \"%s\" has no START", w.c_str()); } ctx.r[3] = 0; return; }
        const int mode = kbm_active() ? 1 : pad_prompt_mode();
        const char* button = mode == 1 ? "ENTER" : mode == 3 ? "+" : "MENU";
        text = !mode ? w : w == "Press Start" ? std::string("Press ") + button + " to start" : w.replace(at, 5, button);
        if (static std::string said; said != text) { said = text; kz_log("start screen: %s", text.c_str()); } break; } // the user's wording; other languages keep their own sentence, a PS4 or PS5 controller the game's own text
    case 'W': { std::string w = t + 5; if (!warning_says_pc(w)) { kz_log("port menu: the warning keeps its words: %s", w.c_str()); ctx.r[3] = 0; return; } text = w; kz_log("port menu: the warning speaks of the PC: ..%s", w.c_str() + (w.size() > 90 ? w.size() - 90 : 0)); break; }
    case 'O': movie_k3_page(atoi(t + 5)); ctx.r[3] = 0; return; // a film of the start opened (1 logo, 2 story, 3 intro) or closed (0): k3_intro
    case 'f': { // k3_film
        const int n=atoi(t+5);
        if (!n) film_opened=0;
        else if (!film_opened) film_opened=kbm_now();
        if (film_state.exchange(n)!=n) {
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
            // The level script can stop ticking for the entire movie.
            if (n && manual_probe_installed) manual_cancel_unstarted(true);
#endif
            kz_log("film: %s%s", n == 0 ? "its page closed" : n == 1 ? "plays" : n == 2 ? "paused, still loading" : "paused, can be skipped", n && !kz3_film_on() ? " (the engine names no film)" : "");
        }
        ctx.r[3]=0;
        return;
    }
    case 'J': text = std::to_string(kbm_row_on(atoi(t + 5))); break; case 'I': { const int r = atoi(t + 5); const char* eq = strchr(t + 5, '='); if (eq && r < ROW_ACTIONS && atoi(eq + 1) != kbm_row_on(r)) kbm_row_press(r); ctx.r[3] = 0; return; } // "PORTI1=1": AIM becomes TOGGLE
    case 't': { TrophyLine l; const int i = t[5] ? atoi(t + 6) : 0; switch (t[5]) { // TROPHIES
        case 'F': text = std::string("ltm_port_") + (tro_page ? tro_page : trophy_count() ? "all" : "topt") + "_"; tro_page = nullptr; trophy_rows_prepare(); break;
        case 'T': trophy_rows_prepare(); /* some may have been completed since */ text = std::string(tr("TROPHIES")) + " " + std::to_string(trophy_done()) + " / " + std::to_string(trophy_count()); break;
        case 'N': case 'E': case 'M': if (trophy_line(i, l)) text = t[5] == 'N' ? l.name : t[5] == 'E' ? l.detail : trophy_state(l); if (text.empty()) text = " "; break;
        case 'h': case 'n': case 'e': case 'f': case 'm': text = std::to_string(trophy_line(i, l) ? trophy_place(t[5], l) : 0); break; } break; }
    case 'w': { if (!t[5]) { ctx.r[3] = 0; return; } const int r = atoi(t + 6); switch (t[5]) { // CUSTOM CONTROLS (k3_pad)
        case 'L': text = tr(pad_row_label(r)); break; case 'V': text = pad_row_value(r); break; case 'S': { char b[16]; snprintf(b, 16, "%.6f", pad_slider(r)); text = b; break; }
        case 'P': pad_row_press(r); sliders_moved = kbm_now(); break; case '+': case '-': pad_row_step(r, t[5] == '+' ? 1 : -1); sliders_moved = kbm_now(); break; } break; } // the bars look at their values again
    case 'H': if (t[5] >= '0' && t[5] < '0' + SLIDE_COUNT) kbm_slider_move(t[5] - '0', t[6] == '-' ? -1 : 1); ctx.r[3] = 0; return; // "PORTH0-": a step down
    case 'Y': text = std::to_string(gfx_get(atoi(t + 5))); break; // Killzone 3's GRAPHICS: the value of a row, as its select holds it
    case 'Z': { const char* eq = strchr(t + 5, '='); if (eq) gfx_set(atoi(t + 5), atoi(eq + 1)); ctx.r[3] = 0; return; } // "PORTZ3=60": row 3 takes 60
    case 'V': { int r = atoi(t + 5); text = r >= 0 && r < ROW_COUNT ? kbm_row_value(r) : " "; break; } case 's': case 'v': { const int r = t[5] - '0'; if (r < 0 || r >= SLIDE_COUNT) break; if (t[4] == 'v') { text = kbm_slider_value(r); break; } char b[16]; snprintf(b, 16, "%.6f", kbm_slider(r)); text = b; break; }
    default: ctx.r[3] = 0; return; }
    if (!text.empty()) { constexpr u32 ROOM = 2048; static const u32 at = svc_alloc(ROOM, 16); snprintf((char*)P(at), ROOM, "%s", text.c_str()); ctx.r[3] = state; ctx.r[4] = at; call(push_string); ctx.r[3] = 1; return; } // lua_pushstring
    ctx.r[3] = 0;
}
static void hook_trace(u32 entry, u32 name, u32 stub) { // entry: {name, descriptor} in the table of global script functions; stub: "li r3, 0; blr", which ceTrace is
    const u32 slot = stub + 4; if (ld32(P(entry)) != name || strcmp((char*)P(name), "ceTrace") || ld32(P(stub)) != 0x38600000 || ld32(P(slot)) != 0x4E800020 || kz_func_table[(slot - kz_text_begin) / 4]) { kz_log("port menu: not the expected executable, the menu cannot change settings"); return; }
    u32 toc = ld32(P(ld32(P(entry + 4)) + 4)); kz_func_table[(slot - kz_text_begin) / 4] = trace_call; st32(P(stub), slot); st32(P(stub + 4), toc); st32(P(entry + 4), stub); // the stub's own words, which nothing executes, serve as the descriptor
}
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
#include "manual_notice.h"
#include "manual_disk_probe.h"
// Use only the two fixed calls, on the level scripting thread, not the pause-menu Lua state.
// The existing development hook uses the same empty-stack sequence for calling Lua.
static constexpr bool manual_save_requested(int request) {
    return request==menu_save_request || request==quick_save_request;
}
// Archive traffic includes normal asset streaming. Prefer the existing lull,
// but cap the wait for it on writes. Manager, player, world, script stack
// and checkpoint checks are independent of this hint and remain mandatory.
static constexpr bool manual_archive_ready(int request,u64 elapsed,u64 quiet) {
    if (manual_save_requested(request)) return quiet>1000 || elapsed>=1000;
    if (request==quick_load_request || request==stream_checked_request)
        return quiet>=250 || elapsed>=1000;
    return quiet>1000;
}
static_assert(manual_archive_ready(quick_load_request,1000,0));
static_assert(manual_archive_ready(stream_checked_request,1000,0));
static_assert(!manual_archive_ready(stream_checked_request,999,249));
static_assert(!manual_archive_ready(quick_load_request,999,249));
static_assert(!manual_archive_ready(quick_save_request,999,1000));
static_assert(!manual_archive_ready(menu_save_request,999,1000));
static_assert(manual_archive_ready(quick_save_request,0,1001));
static_assert(manual_archive_ready(menu_save_request,0,1001));
static_assert(manual_archive_ready(quick_save_request,1000,0));
static_assert(manual_archive_ready(menu_save_request,1000,0));
static_assert(!manual_archive_ready(2,4999,999));
static_assert(!manual_archive_ready(routed_load_request,4999,999));
static_assert(!manual_archive_ready(stream_wait_request,29999,999));
static PPUFunc* manual_probe_time_orig;
static void manual_probe_time(PPUContext& ctx, u8* base) {
    static thread_local bool inside = false;
    // START can dismiss the pause page without calling BackToGame.
    if (manual_cover_paused.load() && kz3_mouse_for_view()) manual_cover_paused=false;
    if (inside || (!quick_edge.load() && !manual_probe_request.load() &&
        !manual_probe_disk_pending.load() && probe_route.load()==ManualRoute::Idle)) {
        manual_probe_time_orig(ctx,base);
        return;
    }
    const auto mode=manual_mode();
    if (mode!=ManualMode::Solo) {
        if (mode==ManualMode::Blocked || probe_stage_now()==ManualRoute::Idle) manual_leave_play(false);
        manual_probe_time_orig(ctx,base);
        return;
    }
    if (manual_probe_disk_pending.load() &&
        (GetTickCount64() - manual_probe_since.load() > 15000 || manual_probe_world.load() != manual_probe_game())) {
        const int expired=manual_probe_disk_pending.exchange(0);
        manual_cover_until=0;
        if (expired) rsx::show_manual_notice(expired==1 ? rsx::SaveFailed : rsx::LoadCancelled);
        kz_log("manual saves: operation %d expired or changed world",expired);
    }
    const u32 state = (u32)ctx.r[3], top = state + 8, bottom = state + 12;
    // A new level owns a new world and save manager. Only arm a restore
    // once play has started, with a complete native checkpoint to preserve.
    const bool waiting=probe_stage_now()==ManualRoute::Waiting;
    // Consume a press once, even if this frame rejects it. Never carry a
    // menu or cutscene press forward to the next playable section.
    if (quick_edge.load()) {
        const u64 edge=quick_edge.exchange(0);
        const int op=(int)(edge & 3);
        if (op && GetTickCount64()-(edge>>2)<250 && probe_route.load()==ManualRoute::Idle &&
            !manual_restore_cover() && !manual_probe_request.load() && !manual_probe_disk_pending.load() &&
            kz3_in_game() && kz3_mouse_for_view() && manual_probe_solo(ctx) && manual_player_ready()) {
            const u64 quiet=fs_archive_quiet_ms();
            if (op==2 && !probe_select_load(quick_slot)) {
                kz_log("manual saves: quick load rejected (missing or invalid quicksave)");
                rsx::show_manual_notice(rsx::NoQuickSave);
            } else {
                manual_selected_slot=quick_slot;
                manual_probe_world=manual_probe_game();
                manual_probe_since=GetTickCount64();
                // Leave gameplay visible until dispatch actually starts.
                rsx::show_manual_notice(op==1 ? rsx::SavingGame : rsx::QuickLoadQueued);
                manual_probe_request=op==2 ? quick_load_request : quick_save_request;
                kz_log("manual saves: quick %s requested, quiet_ms=%llu",op==1 ? "save":"load",(unsigned long long)quiet);
            }
        } else if (op==2) {
            kz_log("manual saves: quick load ignored (age_ms=%llu, route=%d, cover=%d, request=%d, pending=%d, play=%d, input=%d)",
                (unsigned long long)(GetTickCount64()-(edge>>2)),(int)probe_route.load(),(int)manual_restore_cover(),
                manual_probe_request.load(),manual_probe_disk_pending.load(),(int)kz3_in_game(),(int)kz3_mouse_for_view());
        }
    }
    if (waiting) {
        static thread_local u64 next_report=0;
        const u64 now=GetTickCount64();
        if (now>=next_report) {
            next_report=now+5000;
            const bool playing=kz3_in_game();
            const bool solo=playing && manual_probe_solo(ctx);
            const u32 m=solo ? manual_probe_game()+0x17c : 0;
            const bool ready=m && probe_disk_range(m,0x44) && ld32(P(m))==0x00F39640;
            kz_log("manual saves: waiting play=%d input=%d solo=%d player=%d soldier=%d quiet_ms=%llu stack=%d manager=%d bytes=%u",
                (int)playing,(int)(playing && kz3_mouse_for_view()),(int)solo,(int)(kz3_player()!=0),
                (int)(kz3_soldier()!=0),(unsigned long long)fs_archive_quiet_ms(),
                (int)(guest_mapped(top) && guest_mapped(bottom) && ld32(P(top))==ld32(P(bottom))),
                (int)ready,ready ? ld32(P(m+0x38)) : 0u);
        }
    }
    if (waiting && kz3_in_game() &&
        kz3_mouse_for_view() && manual_probe_solo(ctx) && manual_player_ready() &&
        fs_archive_quiet_ms()>1000 && guest_mapped(top) && guest_mapped(bottom) &&
        ld32(P(top))==ld32(P(bottom))) {
        const u32 world=manual_probe_game(), m=world+0x17c;
        if (probe_manager_idle(m) && probe_active_difficulty() &&
            probe_disk_range(ld32(P(m+0x34)),probe_disk_capacity) &&
            probe_disk_snapshot(P(ld32(P(m+0x34))),ld32(P(m+0x38)))) {
            auto expected=ManualRoute::Waiting;
            if (probe_route.compare_exchange_strong(expected,ManualRoute::Idle)) {
                manual_probe_world=world; manual_probe_since=GetTickCount64();
                manual_probe_request=routed_load_request;
            }
        }
    }
    int queued = manual_probe_request.load();
    if (queued) {
        const bool quick = queued==quick_load_request || queued==quick_save_request;
        const bool streaming=queued==stream_wait_request;
        const bool checked_stream=queued==stream_checked_request;
        const bool arriving=queued==routed_load_request || streaming || checked_stream;
        static thread_local u64 poll_stream_at=0;
        const int requested = manual_save_requested(queued) ? 1 : 2;
        const bool changed_world = manual_probe_world.load() != manual_probe_game();
        const u64 since=manual_probe_since.load();
        const u64 elapsed=GetTickCount64()-since;
        const u64 archive_quiet=fs_archive_quiet_ms();
        const bool expired = changed_world || elapsed > (streaming ? 30000u : 5000u);
        const bool playable = !expired && kz3_in_game() && kz3_mouse_for_view() &&
            manual_probe_solo(ctx) && manual_player_ready();
        // Keep the last actual wait reason. The timeout frame may be the
        // first script tick after a long pause, with every gate now clear.
        static thread_local u64 last_since=0, last_elapsed=0;
        static thread_local int last_request=0;
        static thread_local const char* last_wait=nullptr;
        if (expired || (quick && !playable)) {
            if (manual_probe_request.compare_exchange_strong(queued,0)) {
                const bool death = quick && !expired && kz3_death_camera();
                const char* reason = changed_world ? "world changed" : expired ? "timeout" :
                    death ? "death camera" : "gameplay interrupted";
                if (requested==2) manual_cover_until=0;
                if (queued==quick_load_request)
                    rsx::show_manual_notice(death ? rsx::QuickLoadDeath : expired && !changed_world ?
                        rsx::QuickLoadTimeout : rsx::QuickLoadCancelled);
                else rsx::show_manual_notice(queued==quick_save_request ? rsx::QuickSaveCancelled :
                    requested==1 ? rsx::SaveFailed : rsx::LoadCancelled);
                const bool observed=last_wait && last_since==since && last_request==queued;
                kz_log("manual saves: %s cancelled (%s) game=%d input=%d player=%d soldier=%d film=%d quiet_ms=%llu stack-empty=%d elapsed_ms=%llu last_wait=%s last_poll_ms=%llu",
                    quick ? (requested==1 ? "quick save" : "quick load") : requested==1 ? "save" : "load", reason,
                    (int)kz3_in_game(), (int)kz3_mouse_for_view(), (int)(kz3_player()!=0), (int)(kz3_soldier()!=0), (int)kz3_film_on(),
                    (unsigned long long)archive_quiet, (int)(guest_mapped(top) && guest_mapped(bottom) && ld32(P(top)) == ld32(P(bottom))),
                    (unsigned long long)elapsed, observed ? last_wait : "none", (unsigned long long)(observed ? last_elapsed : 0));
            }
        } else {
            const char* wait=nullptr;
            if (!playable) wait="gameplay";
            else if (streaming && GetTickCount64()<poll_stream_at) wait="section poll";
            else if (!manual_archive_ready(queued,elapsed,archive_quiet)) wait="archive";
            else {
                wait=probe_manager_blocker(manual_probe_game()+0x17C);
                if (!wait && (!guest_mapped(top) || !guest_mapped(bottom) || ld32(P(top))!=ld32(P(bottom))))
                    wait="script stack";
            }
            if (wait) {
                last_since=since;
                last_request=queued;
                last_elapsed=elapsed;
                last_wait=wait;
            } else if (manual_probe_request.compare_exchange_strong(queued,0)) {
                last_wait=nullptr;
                if (requested==2) rsx::show_manual_notice(rsx::ClearLoadNotice);
                if (quick || requested==1) kz_log("manual saves: %s dispatch after %llu ms, quiet_ms=%llu",
                    !quick ? "menu save" : requested==1 ? "quick save" : "quick load",
                    (unsigned long long)elapsed,(unsigned long long)archive_quiet);
                inside=true;
                auto script=[&](const char* source) {
                    PPUContext c = ctx;
                    GuestFrame frame(c, 0x200);
                    auto call = [&](u32 f) { kz_func_table[(f - kz_text_begin) / 4](c, base); };
                    static const u32 at = svc_alloc(1024, 16);
                    snprintf((char*)P(at), 1024, "%s", source);
                    c.r[3] = state; c.r[4] = at; call(0xAA484);
                    c.r[3] = state; call(0xBE63C); // loadstring
                    if ((u32)c.r[3] == 1) {
                        const u32 b = ld32(P(bottom)), t8 = ld32(P(top)) - 8;
                        st32(P(b), ld32(P(t8))); st32(P(b + 4), ld32(P(t8 + 4))); st32(P(top), b + 8);
                        c.r[3] = state; call(0xBF044); // pcall
                    }
                    c.r[3] = state; c.r[4] = (u64)(s64)-1; c.r[5] = 0; call(0xAA06C);
                    const u32 result = (u32)c.r[3];
                    std::string answer=result ? (const char*)P(result) : "";
                    st32(P(top), ld32(P(bottom)));
                    return answer;
                };
                // Contexts originate in saves, so accept only Section_ identifiers
                // composed of ASCII letters, digits and underscores. Other names
                // cannot reach either Lua call, even in a hand-edited slot.
                const auto section_call=[&](std::string_view target,bool load) -> std::string {
                    const auto name=probe_stream_section(target);
                    if (name.empty()) return "invalid section";
                    std::string command=load ? "gGame:LoadSection('" : "return gGame:IsActiveSection('";
                    command.append(name.data(),name.size());
                    command+=load ? "',nil,nil); return 'waiting'" : "') and 'yes' or 'no'";
                    return script(command.c_str());
                };
                const int index=manual_selected_slot.load();
                const u32 world=manual_probe_game(), manager=world+0x17C;
                if (probe_manager_idle(manager)) {
                    const auto context=script("return tostring(gGame:GetCurrentLevelID())..'|'..tostring(gGame:GetActiveSectionName())");
                    std::string saved;
                    probe_loaded.clear();
                    const u8 difficulty=probe_active_difficulty();
                    kz_log("manual saves: difficulty code %u (0 unknown, 1-4 Recruit to Elite)",(unsigned)difficulty);
                    kz_log("manual saves: current level and section %.160s",context.c_str());
                    if (manual_probe_world.load()!=manual_probe_game() || !manual_probe_solo(ctx)) {
                        manual_leave_play(false);
                    } else if (!probe_context_ok(context)) {
                        kz_log("manual saves: unavailable section identifier");
                        rsx::show_manual_notice(requested==1 ? rsx::SaveFailed : rsx::LoadCancelled);
                    } else if (!difficulty) {
                        kz_log("manual saves: active difficulty is unavailable");
                        rsx::show_manual_notice(requested==1 ? rsx::SaveFailed : rsx::LoadCancelled);
                    } else if (requested==1 && !probe_prepare_capture(manager)) {
                        kz_log("manual saves: no valid checkpoint to preserve");
                        rsx::show_manual_notice(requested==1 ? rsx::SaveFailed : rsx::LoadCancelled);
                    } else if (requested==2 && (!probe_disk_read(index,probe_loaded,saved) || probe_loaded!=probe_target)) {
                        rsx::show_manual_notice(rsx::LoadCancelled);
                    } else if (manual_probe_world.load()!=manual_probe_game() || !manual_probe_solo(ctx)) {
                        manual_leave_play(false);
                    } else if (arriving && !checked_stream && saved!=context &&
                               probe_same_stream_mission(context,saved) && difficulty==probe_loaded[61] &&
                               (streaming || probe_stream_pair(manager))) {
                        // Load just once after Mission Select launches the saved node.
                        // Further polls share the original deadline.
                        const auto result=streaming ? std::string("waiting") : section_call(saved,true);
                        if (!streaming) kz_log("manual saves: requesting streamed section %s -> %s: %.100s",
                            context.c_str(),saved.c_str(),result.c_str());
                        if (result=="waiting" && world==manual_probe_game() && manual_probe_solo(ctx,false)) {
                            if (!streaming) {
                                manual_probe_since=GetTickCount64();
                                manual_cover_until=GetTickCount64()+40000;
                            }
                            poll_stream_at=GetTickCount64()+250;
                            manual_probe_request=stream_wait_request;
                        } else rsx::show_manual_notice(rsx::LoadCancelled);
                    } else if (requested==2 && (saved!=context || (probe_loaded[61] && probe_loaded[61]!=difficulty))) {
                        kz_log("manual saves: slot needs %.128s difficulty code %u",saved.c_str(),(unsigned)probe_loaded[61]);
                        // The slot dialog confirmed leaving gameplay, or the
                        // player explicitly requested a quick load.
                        if (arriving && probe_manager_idle(manager)) {
                            const u32 addr=ld32(P(manager+0x34));
                            if (probe_disk_range(addr,probe_disk_capacity) && probe_disk_snapshot(P(addr),ld32(P(manager+0x38))))
                                kz_log("manual saves: arrival level %u node %u active %u section count %u first %u",
                                    unsigned(be(P(addr)+144,2)),unsigned(P(addr)[140]),unsigned(P(addr)[5]),
                                    unsigned(P(addr)[7]),unsigned(P(addr)[8]));
                        }
                        if (arriving || !probe_begin(index,ManualRoute::Returning)) {
                            rsx::show_manual_notice(rsx::LoadCancelled);
                        } else {
                            manual_cover_until=probe_until.load();
                            if (script("gGame:QuitGame(); return 'queued'")!="queued") {
                                manual_cover_until=0;
                                probe_route=ManualRoute::Idle;
                                rsx::show_manual_notice(rsx::LoadCancelled);
                            }
                        }
                    } else if ((streaming || checked_stream ||
                                (requested==2 && !probe_can_restore(manager) && probe_stream_pair(manager))) &&
                               (section_call(saved,false)!="yes" || world!=manual_probe_game() ||
                                !manual_probe_solo(ctx) || !probe_manager_idle(manager))) {
                        kz_log("manual saves: streaming destination not confirmed for %s",saved.c_str());
                        rsx::show_manual_notice(rsx::LoadCancelled);
                    } else if (requested==2 && !checked_stream && saved==context &&
                               !probe_can_restore(manager) && probe_stream_pair(manager) && probe_prepare_capture(manager)) {
                        // A same-section reload (including F8) can still have the
                        // original checkpoint. Recheck the live snapshot each time.
                        kz_log("manual saves: validating streamed section %s in memory",saved.c_str());
                        probe_index=stream_check_index;
                        manual_probe_since=GetTickCount64();
                        manual_cover_until=GetTickCount64()+25000;
                        manual_probe_disk_pending=1;
                        if (script("gGame:CreateSaveGame(); return 'queued'")=="queued")
                            probe_finish_capture(ctx,world,true);
                        else probe_fail_capture("stream validation script");
                    } else if (requested==2 && !(checked_stream ? probe_stream_seed_intact(world) : probe_can_restore(manager))) {
                        kz_log("manual saves: active checkpoint incompatible with slot %d",index);
                        rsx::show_manual_notice(requested==1 ? rsx::SaveFailed : rsx::LoadCancelled);
                    } else {
                        probe_difficulty_code=difficulty;
                        probe_context=context; probe_index=index;
                        if (requested==2) {
                            manual_cover_until=GetTickCount64()+15000;
                            kz_log("manual saves: covering slot %d restore",index);
                        }
                        manual_probe_since=GetTickCount64(); manual_probe_disk_pending=checked_stream ? verified_stream_read : requested;
                        const auto result=script(requested==1 ? "gGame:CreateSaveGame(); return 'queued'" :
                            "gGame:LoadSaveGame(); return 'queued'");
                        if (result!="queued") {
                            manual_probe_disk_pending=0;
                            rsx::show_manual_notice(requested==1 ? rsx::SaveFailed : rsx::LoadCancelled);
                            kz_log("manual saves: script failed %.160s",result.c_str());
                        } else if (requested==1) {
                            probe_finish_capture(ctx,world,true);
                        }
                    }
                } else {
                    kz_log("manual saves: native save manager busy");
                    rsx::show_manual_notice(requested==1 ? rsx::SaveFailed : rsx::LoadCancelled);
                }
                if (requested==2 && !manual_probe_request.load() && !manual_probe_disk_pending.load() && probe_route.load()==ManualRoute::Idle)
                    manual_cover_until=0;
                inside = false;
            }
        }
    }
    manual_probe_time_orig(ctx, base);
}
static void manual_probe_init() {
    // Check the method registrations, not just a version name. Never install on an unknown EBOOT.
    if (ld32(P(0x142B9D0 + 12)) != 0x1389B00 || ld32(P(0x1389B00)) != 0x869624 ||
        ld32(P(0x142BA00 + 12)) != 0x1389B10 || ld32(P(0x1389B10)) != 0x869688 ||
        ld32(P(0x142BDD8 + 12)) != 0x1389C28 || ld32(P(0x142BE50 + 12)) != 0x1389C68) {
        kz_log("manual saves: unsupported executable"); return;
    }
    for (u32 f : {0x873280u, 0xAA484u, 0xBE63Cu, 0xBF044u, 0xAA06Cu}) {
        if (f < kz_text_begin || f >= kz_text_end || !kz_func_table[(f - kz_text_begin) / 4]) {
            kz_log("manual saves: missing scripting function"); return;
        }
    }
    if (!probe_disk_init()) { kz_log("manual saves: disk loading unavailable for this executable"); return; }
    PPUFunc*& f = kz_func_table[(0x873280 - kz_text_begin) / 4];
    manual_probe_time_orig = f; f = manual_probe_time; manual_probe_installed = true;
    kz_log("manual saves: Beta enabled for solo campaign");
}
#endif
#ifndef K3XPC_GUI // not in the package's exe
// Tests only, KZ_LUA_LIVE=FILE: a line of script put into FILE runs inside the level's script (which asks GetGameTime every update), and the log gets what it returns. build/lua.py.
// Addresses of Killzone 3 1.14: the base library's table at E7E168 names loadstring and pcall, the one at ED614C GetGameTime.
u32 kz3_player(), kz3_soldier(); // kz3_input.cpp
static PPUFunc* game_time_orig;
static void game_time(PPUContext& ctx, u8* base) {
    static const char* file = getenv("KZ_LUA_LIVE"); static u64 looked; static bool inside; const u64 state = ctx.r[3]; const u32 L = (u32)state, top = L + 8, bottom = L + 12;
    if (const u64 t = GetTickCount64(); !inside && t - looked > 50 && ld32(P(top)) == ld32(P(bottom))) {
        looked = t; std::string text; if (FILE* f = fopen(file, "rb")) { char b[4000]; text.assign(b, fread(b, 1, sizeof b, f)); fclose(f); }
        if (text.size() > 1 && text.back() == '\n') { // whole; emptied so it runs once
            if (FILE* f = fopen(file, "wb")) fclose(f);
            float to[3]; if (sscanf(text.c_str(), "PUT %f %f %f", to, to + 1, to + 2) == 3) { // the player, where the game's own PlaceOnMarker (34D1A0) would put them: the entity's virtual function +3C with a turning and a place
                inside = true; const u32 who = kz3_player(); static const u32 m = svc_alloc(64, 16); float v[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, to[0], to[1], to[2], 1 }; for (int i = 0; i < 16; i++) { u32 w; memcpy(&w, v + i, 4); st32(P(m + 4 * i), w); }
                if (who) { const u32 f = ld32(P(ld32(P(who)) + 0x3C)); ctx.r[3] = who; ctx.r[4] = m; ctx.r[2] = ld32(P(f + 4)); kz_func_table[(ld32(P(f)) - kz_text_begin) / 4](ctx, base); } kz_log("lua: put %08X %08X pid %lu", who, kz3_soldier(), GetCurrentProcessId()); inside = false; ctx.r[3] = state; game_time_orig(ctx, base); return;
            }
            inside = true; auto call = [&](u32 f) { kz_func_table[(f - kz_text_begin) / 4](ctx, base); }; static const u32 at = svc_alloc(4096, 16); snprintf((char*)P(at), 4096, "%s", text.c_str());
            ctx.r[3] = state; ctx.r[4] = at; call(0xAA484); ctx.r[3] = state; call(0xBE63C); // lua_pushstring, loadstring
            if ((u32)ctx.r[3] == 1) { const u32 b = ld32(P(bottom)), t8 = ld32(P(top)) - 8; st32(P(b), ld32(P(t8))); st32(P(b + 4), ld32(P(t8 + 4))); st32(P(top), b + 8); ctx.r[3] = state; call(0xBF044); } // the function alone on the stack: pcall
            ctx.r[3] = state; ctx.r[4] = (u64)(s64)-1; ctx.r[5] = 0; call(0xAA06C); const u32 s = (u32)ctx.r[3]; kz_log("lua: %s", s ? (const char*)P(s) : "(nothing)"); st32(P(top), ld32(P(bottom))); inside = false;
        }
    }
    ctx.r[3] = state; game_time_orig(ctx, base);
}
#endif
void port_menu_init() {
#ifndef K3XPC_GUI
    if (getenv("KZ_LUA_LIVE")) { PPUFunc*& f = kz_func_table[(0x873280 - kz_text_begin) / 4]; game_time_orig = f; f = game_time; }
#endif
#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))
    manual_probe_init();
#endif
    port_menu_overlay(fs_disc_root() / "PS3_GAME" / "USRDIR" / "data_ps3.psarc"); // now: the patches it takes over are hidden before the game lists them
    if (KZ_GAME == 3) { hook_trace(0xE7DB60, 0xE7DA78, 0x9F6B4); return; } // 1.14: print and write share ceTrace's function; only ceTrace's entry gets the new descriptor
    // Japanese with English voices is a folder Japanese_English to the engine, as on the Asian discs. The European and American ones have the same thing as Japanese.
    if (constexpr u32 folder = 0xBD95F8; !strcmp((const char*)P(folder), "Japanese_English")) *(char*)P(folder + 8) = 0; else kz_log("port menu: the name of the Japanese folder is not where it should be");
    // v1.00: the table of global script functions has {"ceTrace", function} at BF1B2C, the function being "return 0" at 3E2630
    constexpr u32 entry = 0xC09134, name = 0xC09094, stub = 0x3EEA80, slot = stub + 4; if (ld32(P(entry)) != name || strcmp((char*)P(name), "ceTrace") || ld32(P(stub)) != 0x38600000 || ld32(P(slot)) != 0x4E800020 || kz_func_table[(slot - kz_text_begin) / 4]) { kz_log("port menu: not the expected executable, the menu cannot change settings"); return; }
    u32 toc = ld32(P(ld32(P(entry + 4)) + 4)); kz_func_table[(slot - kz_text_begin) / 4] = trace_call; st32(P(stub), slot); st32(P(stub + 4), toc); st32(P(entry + 4), stub); // the stub's own words, which nothing executes, serve as the descriptor
}
