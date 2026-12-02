// 托盘图标点击语义（实施计划 C-69）：用户要求「再点一次托盘图标＝收起菜单」。
// 难点在于两个事件谁先到：真实点击时 Windows 先让菜单窗失去前台焦点（菜单自己收起），
// 再把图标点击消息送到消息窗口——若不做判定，菜单刚收起又被弹出来，用户看到的是
//「点几次都关不掉」。这里把判据抽成纯函数，消息路径只负责拿时间和可见性。
// 纯 C++，禁止包含任何 Windows 头。
#pragma once

namespace xcap {

// 菜单因失焦收起后仍算「同一次点击」的时间窗（毫秒）：失焦与图标消息通常相差几毫秒，
// 留出足够余量，同时短到用户真正想再打开时不会被吞
inline constexpr unsigned int kTrayToggleGuardMs = 400;

// 本次图标点击的净效果是不是「菜单不可见」。
// visible：点击消息到达时菜单是否仍可见（菜单先收起时这里是 false）；
// nowMs：当前单调毫秒；
// focusLossHideMs：菜单最近一次因失焦收起的时间（0＝从未因失焦收起）；
// guardMs：失焦收起后仍算同一次点击的时间窗。
// 时钟回拨（nowMs < focusLossHideMs）时不吞点击：宁可多弹一次，也不要点了没反应。
bool TrayClickHidesMenu(bool visible, unsigned long long nowMs, unsigned long long focusLossHideMs,
                        unsigned int guardMs);

}  // namespace xcap
