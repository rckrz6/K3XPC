#pragma once

#if KZ_GAME == 3 && (defined(_WIN32) || defined(K2XPC_LINUX))

// Shared by the campaign script and the renderer. Slots 1..5 are save successes.
namespace rsx {
enum ManualNotice : int {
    ClearManualNotices = -2, ClearLoadNotice = -1, NoManualNotice = 0,
    SlotDeleted = 6, SaveFailed, LoadCancelled, QuickSaveComplete, NoQuickSave,
    SavingGame, QuickSaveCancelled, QuickLoadQueued, QuickLoadCancelled,
    QuickLoadDeath, QuickLoadTimeout, DeleteFailed, QuickKeyConflict
};
constexpr bool is_load_notice(int id) {
    return id == LoadCancelled || id == NoQuickSave ||
        (id >= QuickLoadQueued && id <= QuickLoadTimeout);
}
constexpr int next_manual_notice(int active, int request) {
    if (request == ClearManualNotices) return NoManualNotice;
    if (request == ClearLoadNotice) return is_load_notice(active) ? NoManualNotice : active;
    return request == NoManualNotice ? active : request;
}
static_assert(next_manual_notice(SavingGame, ClearManualNotices) == NoManualNotice);
static_assert(next_manual_notice(QuickLoadDeath, QuickLoadQueued) == QuickLoadQueued);
static_assert(next_manual_notice(QuickLoadQueued, ClearLoadNotice) == NoManualNotice);
static_assert(next_manual_notice(QuickSaveComplete, ClearLoadNotice) == QuickSaveComplete);
void show_manual_notice(int id);
}
#endif
