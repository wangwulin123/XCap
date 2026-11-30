// 窗口候选过滤：按 Z 序挑出鼠标点命中的窗口（实施计划 T1.2a）
// 纯 C++，禁止包含任何 Windows 头；所有几何量均为物理像素虚拟桌面坐标。
//
// 设计取向：win 层只负责"采集描述"（EnumWindows / GetWindowRect / DWM），
// 本层只负责"规则判断"，因此可以用假数据穷举矩阵断言，也不受桌面环境影响。
#pragma once

#include <vector>

#include "geometry.h"

namespace xcap {

// 一个顶层窗口的候选描述
struct WindowCandidate {
  Rect rect;                   // 窗口矩形（物理像素；win 层已按 DWM 扩展边框修正）
  int zOrder = 0;              // Z 序：数值越大越靠前（顶层在前）
  bool visible = true;         // IsWindowVisible
  bool minimized = false;      // IsIconic
  bool cloaked = false;        // DWMWA_CLOAKED：DWM 隐身（虚拟桌面残留、被挂起的 UWP）
  bool toolWindow = false;     // WS_EX_TOOLWINDOW：任务栏、浮动工具条等辅助窗口
  bool taskbar = false;        // 任务栏（Shell_TrayWnd / Shell_SecondaryTrayWnd）：可单独选中
  bool topmost = false;        // WS_EX_TOPMOST：置顶层（任务栏、全屏播放器、悬浮工具）
  bool ownWindow = false;      // 属于本程序（遮罩、悬浮条、设置窗）
  bool noActivate = false;     // WS_EX_NOACTIVATE：无激活层（HUD、提示层）
  bool clickThrough = false;   // WS_EX_TRANSPARENT：透明穿透层
};

// 挑出点命中的窗口下标（下标与 candidates 一致）；无命中返回 -1。
//
// 规则（顺序即优先级）：
//   1. 硬排除：零/负面积、不可见、最小化、cloaked、本程序自有、无激活层、透明穿透；
//   2. 命中判定：点必须落在 rect 内，左上含、右下不含（与 Rect::Contains 一致）；
//   3. 先按"置顶层/普通层"分层（WS_EX_TOPMOST），层内取 Z 序最大者，Z 序并列时取靠前下标
//      （枚举顺序本身就是 Z 序，只作兜底）。分层是必需的：遮罩这类全屏置顶窗出现时，系统会把
//      任务栏降到普通窗口之下（实测枚举顺序从第 12 位掉到第 231 位），只看 Z 序会让任务栏被一块
//      恰好延伸到屏幕外的普通窗口抢走；
//   4. 工具窗是软排除：仅当命中窗口里除工具窗以外没有其它候选、且命中的工具窗唯一时，
//      才兜底返回该工具窗；多个工具窗同时命中无法判定用户意图，视为未命中；
//      任务栏（taskbar＝true）例外：产品要求悬停任务栏即只选中任务栏，因此它按普通候选
//      参与比较（否则会被覆盖整屏的桌面层抢走而退化成"选中整个桌面"）；
//   5. 覆盖整屏的桌面窗口 Z 序最低，因此只在没有更上层窗口覆盖该点时命中。
int PickWindowCandidate(const std::vector<WindowCandidate>& candidates, Point point);

}  // namespace xcap
