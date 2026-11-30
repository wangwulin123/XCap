// 显示器枚举与虚拟桌面几何（实施计划 T1.1a）
#pragma once

#include <vector>

#include "geometry.h"
#include "session.h"

namespace xcap {

// 枚举当前所有显示器；返回顺序不保证，primary 标记可用
std::vector<MonitorInfo> EnumerateMonitors();

// 虚拟桌面（所有屏的并集，物理像素）
Rect VirtualDesktopBounds(const std::vector<MonitorInfo>& monitors);

// 锚定屏：与选区交集面积最大者；并列取 startIndex；无交集返回 startIndex
int AnchorMonitorIndex(const std::vector<MonitorInfo>& monitors, const Rect& selection, int startIndex);

// 按显示器 id 查找；找不到返回 nullptr
const MonitorInfo* FindMonitorById(const std::vector<MonitorInfo>& monitors, int id);

}  // namespace xcap
