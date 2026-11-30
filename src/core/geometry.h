// 几何基础类型：坐标一律为「物理像素虚拟桌面坐标」（实施计划 D5）
// 仅纯 C++，禁止包含任何 Windows 头。
#pragma once

#include <cstdint>

namespace xcap {

struct Point {
  int x = 0;
  int y = 0;

  bool operator==(const Point&) const = default;
};

struct Size {
  int w = 0;
  int h = 0;

  bool operator==(const Size&) const = default;
};

struct Rect {
  int x = 0;
  int y = 0;
  int w = 0;
  int h = 0;

  // 任意两点 → 归一矩形（反向拖拽自动翻正）
  static Rect FromPoints(Point a, Point b);

  int Right() const { return x + w; }
  int Bottom() const { return y + h; }

  bool operator==(const Rect&) const = default;
};

}  // namespace xcap
