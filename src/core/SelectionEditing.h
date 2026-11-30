// 决策态选区命中区与拉伸（T1.15）：纯几何，禁止包含任何 Windows 头
#pragma once

#include "geometry.h"

namespace xcap {

// 决策态下鼠标落在选区的哪个部位：决定光标形状与左键行为
enum class SelectionZone {
  Outside,  // 选区外（既不是内部也不在边框容差带内）
  Inside,   // 选区内部：按住可整体移动
  Left,
  Right,
  Top,
  Bottom,
  TopLeft,
  TopRight,
  BottomLeft,
  BottomRight,
};

// 命中判定：距任一边不超过 tolerancePx 视为边框（外侧同样算，方便抓到边）；
// 两个方向同时命中 → 角；空选区一律 Outside
SelectionZone SelectionZoneAt(const Rect& selection, Point position, int tolerancePx);

// 拉伸：original 是按下瞬间的选区，zone 决定哪几条边跟随 current；
// 结果夹在 bounds 内，宽高不小于 minSizePx（不翻转、不越界）；
// zone 为 Inside/Outside 时原样返回
Rect ResizeSelection(const Rect& original, SelectionZone zone, Point current, const Rect& bounds,
                     int minSizePx);

}  // namespace xcap
