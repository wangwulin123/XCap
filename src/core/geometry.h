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

  // 空：宽或高不为正（含 0 宽、负宽）
  bool Empty() const { return w <= 0 || h <= 0; }

  // 交集；无交集或仅共边时返回空矩形
  Rect Intersect(const Rect& other) const;

  // 并集；空矩形视为单位元（与任意矩形并在空时得到另一矩形）
  Rect Union(const Rect& other) const;

  // 包含判定：左上含、右下不含（半开区间），避免相邻矩形边界重复命中
  bool Contains(Point p) const;

  // 面积：空矩形为 0；用 64 位累计避免超大矩形溢出
  int64_t Area() const;

  int Right() const { return x + w; }
  int Bottom() const { return y + h; }

  bool operator==(const Rect&) const = default;
};

}  // namespace xcap
