// 窗口命中：EnumWindows + DWM 扩展边框收集候选，套用 core 过滤规则（实施计划 T1.2b）
//
// 坐标一律为「物理像素虚拟桌面坐标」，因此本模块有效的前提是进程为 PerMonitorV2
// （与产品清单一致），否则 GetWindowRect 会被系统按 DPI 虚拟化。
#pragma once

#include <windows.h>

#include <vector>

#include "WindowCandidates.h"
#include "geometry.h"

namespace xcap {

// 命中结果：物理像素矩形 + 是否退化为"虚拟桌面"（没有窗口 or 命中的是覆盖整屏的桌面层）
struct WindowHit {
  Rect physicalRect;
  bool isDesktop = false;
};

// 窗口矩形：优先 DWM 扩展边框（DWMWA_EXTENDED_FRAME_BOUNDS，物理像素、不含不可见拖拽边框），
// 取不到时回退 GetWindowRect；句柄为空或取矩形失败返回空矩形。
Rect WindowFrameRect(HWND hwnd);

// 虚拟桌面矩形（所有屏幕并集，物理像素）
Rect VirtualDesktopRect();

// 把 HWND 列表转成候选，入参顺序即 Z 序（首元素最上层）。
// ownProcessId 用于标记"本程序自有窗口"；传 0 表示不排除任何进程
// （测试注入点：让本进程创建的探针窗模拟"别人的窗口"）。
std::vector<WindowCandidate> CollectWindowCandidates(const std::vector<HWND>& windows,
                                                     DWORD ownProcessId);

// 命中计算（纯逻辑，便于用假数据注入）：无命中或命中窗口覆盖整个虚拟桌面时按桌面返回。
WindowHit ResolveHit(const std::vector<WindowCandidate>& candidates, Point physicalPoint,
                     const Rect& virtualDesktop);

// 真实入口：枚举顶层窗口 → 收集候选 → 套用过滤规则（本进程自有窗口不参与命中）
WindowHit HitTestAt(Point physicalPoint);

// 长截图滚轮转发的目标窗口：屏幕上该点所属的顶层窗口（穿透本进程窗口）；
// 命中桌面/任务栏时返回桌面窗口，调用方决定是否提示「不支持滚动」。
HWND TargetWindowAt(Point physicalPoint);

}  // namespace xcap
