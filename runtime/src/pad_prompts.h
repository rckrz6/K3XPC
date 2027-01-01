#pragma once

// The HUD has a shared button sheet and room for one extra set of pictures.
// Keep PlayStation's native artwork on the sheet when present. Otherwise
// draw player one's layout there and redirect only player two's icons.
struct SplitPadPrompts {
    int base = 0, extra = 0, extra_player = -1;
    constexpr bool mixed() const { return extra_player >= 0; }
    constexpr int mode(int player) const { return player == extra_player ? extra : base; }
    constexpr bool redirect(int player, int shown) const {
        return mixed() && player == extra_player && shown == extra;
    }
};
constexpr SplitPadPrompts split_pad_prompts(int first, int second) {
    if (first < 0 || second < 0 || first == second) return {};
    return second == 0 ? SplitPadPrompts{0, first, 0} : SplitPadPrompts{first, second, 1};
}

SplitPadPrompts pad_prompt_pair();
bool pad_motion_prompts(int port = -1);
