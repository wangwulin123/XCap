// 决策态选区命中区与拉伸（T1.15）：纯几何，不依赖 Windows
#include "TestRunner.h"
#include "SelectionEditing.h"

using xcap::Point;
using xcap::Rect;
using xcap::ResizeSelection;
using xcap::SelectionZone;
using xcap::SelectionZoneAt;

namespace {

// 100×80 的选区，边框容差 6px；虚拟桌面足够大
constexpr Rect kSel{100, 100, 100, 80};
constexpr Rect kBounds{0, 0, 4000, 2000};
constexpr int kTol = 6;
constexpr int kMin = 8;

bool Same(const Rect& a, const Rect& b) { return a == b; }

}  // namespace

TEST(zone_inside_center) {
  EXPECT_TRUE(SelectionZoneAt(kSel, Point{150, 140}, kTol) == SelectionZone::Inside);
}

TEST(zone_outside_far) {
  EXPECT_TRUE(SelectionZoneAt(kSel, Point{50, 140}, kTol) == SelectionZone::Outside);
  EXPECT_TRUE(SelectionZoneAt(kSel, Point{150, 40}, kTol) == SelectionZone::Outside);
  EXPECT_TRUE(SelectionZoneAt(kSel, Point{260, 140}, kTol) == SelectionZone::Outside);
}

TEST(zone_edges_with_tolerance_band) {
  // 左右边：边框上以及容差带内的外侧都算"边框"
  EXPECT_TRUE(SelectionZoneAt(kSel, Point{100, 140}, kTol) == SelectionZone::Left);
  EXPECT_TRUE(SelectionZoneAt(kSel, Point{96, 140}, kTol) == SelectionZone::Left);
  EXPECT_TRUE(SelectionZoneAt(kSel, Point{199, 140}, kTol) == SelectionZone::Right);
  EXPECT_TRUE(SelectionZoneAt(kSel, Point{204, 140}, kTol) == SelectionZone::Right);
  // 上下边
  EXPECT_TRUE(SelectionZoneAt(kSel, Point{150, 100}, kTol) == SelectionZone::Top);
  EXPECT_TRUE(SelectionZoneAt(kSel, Point{150, 179}, kTol) == SelectionZone::Bottom);
  // 带外一点点就回到内侧/外侧
  EXPECT_TRUE(SelectionZoneAt(kSel, Point{108, 140}, kTol) == SelectionZone::Inside);
  EXPECT_TRUE(SelectionZoneAt(kSel, Point{90, 140}, kTol) == SelectionZone::Outside);
}

TEST(zone_corners_win_over_edges) {
  EXPECT_TRUE(SelectionZoneAt(kSel, Point{100, 100}, kTol) == SelectionZone::TopLeft);
  EXPECT_TRUE(SelectionZoneAt(kSel, Point{199, 100}, kTol) == SelectionZone::TopRight);
  EXPECT_TRUE(SelectionZoneAt(kSel, Point{100, 179}, kTol) == SelectionZone::BottomLeft);
  EXPECT_TRUE(SelectionZoneAt(kSel, Point{199, 179}, kTol) == SelectionZone::BottomRight);
}

TEST(zone_empty_selection_is_outside) {
  EXPECT_TRUE(SelectionZoneAt(Rect{}, Point{150, 140}, kTol) == SelectionZone::Outside);
}

TEST(resize_right_edge_keeps_left_and_vertical) {
  const Rect out = ResizeSelection(kSel, SelectionZone::Right, Point{260, 500}, kBounds, kMin);
  EXPECT_TRUE(Same(out, Rect{100, 100, 160, 80}));
}

TEST(resize_left_edge_moves_origin) {
  const Rect out = ResizeSelection(kSel, SelectionZone::Left, Point{60, 500}, kBounds, kMin);
  EXPECT_TRUE(Same(out, Rect{60, 100, 140, 80}));
}

TEST(resize_bottom_right_corner) {
  const Rect out =
      ResizeSelection(kSel, SelectionZone::BottomRight, Point{260, 220}, kBounds, kMin);
  EXPECT_TRUE(Same(out, Rect{100, 100, 160, 120}));
}

TEST(resize_inside_zone_returns_original) {
  EXPECT_TRUE(Same(ResizeSelection(kSel, SelectionZone::Inside, Point{260, 220}, kBounds, kMin),
                   kSel));
  EXPECT_TRUE(Same(ResizeSelection(kSel, SelectionZone::Outside, Point{260, 220}, kBounds, kMin),
                   kSel));
}

TEST(resize_respects_min_size_without_flip) {
  // 左边缘拖过右边缘：宽度停在最小尺寸，原点不回退到反方向
  const Rect leftCross = ResizeSelection(kSel, SelectionZone::Left, Point{600, 140}, kBounds, kMin);
  EXPECT_TRUE(Same(leftCross, Rect{192, 100, kMin, 80}));
  const Rect topCross = ResizeSelection(kSel, SelectionZone::Top, Point{150, 900}, kBounds, kMin);
  EXPECT_TRUE(Same(topCross, Rect{100, 172, 100, kMin}));
}

TEST(resize_clamped_by_bounds) {
  // 右边缘拖到桌面外：停在桌面右边界
  const Rect out = ResizeSelection(kSel, SelectionZone::Right, Point{9999, 140}, kBounds, kMin);
  EXPECT_TRUE(out.Right() == kBounds.Right());
  EXPECT_TRUE(out.y == kSel.y && out.h == kSel.h);
  // 左上角拖到桌面外：原点被夹在 (0,0)
  const Rect corner =
      ResizeSelection(kSel, SelectionZone::TopLeft, Point{-50, -50}, kBounds, kMin);
  EXPECT_TRUE(Same(corner, Rect{0, 0, 200, 180}));
}

TEST(resize_preserves_other_axis) {
  // 拖右边不应改变 y/h；拖下边不应改变 x/w
  const Rect right = ResizeSelection(kSel, SelectionZone::Right, Point{300, -999}, kBounds, kMin);
  EXPECT_TRUE(right.y == 100 && right.h == 80);
  const Rect bottom = ResizeSelection(kSel, SelectionZone::Bottom, Point{-999, 300}, kBounds, kMin);
  EXPECT_TRUE(bottom.x == 100 && bottom.w == 100);
}
