// 托盘图标点击语义（实施计划 C-69 / C-71）：用户要求「再点一次托盘图标＝收起菜单」。
// 真实点击会带来两个麻烦，必须一起处理，否则菜单不是关不掉就是刚弹出就闪没：
//   1. 同一次物理点击可能被外壳拆成多条回调（NIN_SELECT + WM_CONTEXTMENU，或 legacy 的按键上抬），
//      这些回调只隔几毫秒，当成两次点击就会「弹出→立刻收起」（验收反馈的闪烁消失）；
//   2. 菜单刚弹出时，外壳的激活序列可能把前台焦点抢回去，菜单自己收到失焦就收起；
//      这段极短时间内的失焦不算「用户点到别处」（由 TrayMenuWindow 的安定期处理）。
// 纯 C++，禁止包含任何 Windows 头。
#pragma once

namespace xcap {

// 菜单因失焦收起后仍算「同一次点击」的时间窗（毫秒）
inline constexpr unsigned int kTrayToggleGuardMs = 400;
// 判定「同一次点击的多条回调」的时间窗（毫秒）：远大于回调间隔，又短于正常两次点击
inline constexpr unsigned int kTrayClickDebounceMs = 250;
// 菜单刚弹出的「激活安定期」（毫秒）：这段时间内的失焦不收起菜单
inline constexpr unsigned int kTrayMenuSettleMs = 350;

enum class TrayClickAction {
  Ignore,  // 同一次点击的重复回调，或这一下已经用来关菜单了
  Show,    // 弹出菜单
  Hide,    // 收起菜单
};

// visible：当前菜单是否可见；nowMs：当前单调毫秒；
// lastHandledMs：上一次处理过的图标点击时间（0＝没有过）；
// focusLossHideMs：菜单最近一次因失焦收起的时间（0＝没发生过）。
// 时钟回拨（时间戳在未来）时不吞点击：宁可多弹一次，也不要点了没反应。
TrayClickAction DecideTrayClick(bool visible, unsigned long long nowMs,
                                unsigned long long lastHandledMs,
                                unsigned long long focusLossHideMs);

}  // namespace xcap
