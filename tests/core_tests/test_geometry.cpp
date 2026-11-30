#include "TestRunner.h"
#include "geometry.h"

using xcap::Point;
using xcap::Rect;

// 反向拖拽：从右下拖到左上，结果必须与正向拖拽完全一致
TEST(geometry_from_points_normalizes_reverse_drag) {
  const Rect forward = Rect::FromPoints(Point{10, 20}, Point{110, 220});
  const Rect backward = Rect::FromPoints(Point{110, 220}, Point{10, 20});
  EXPECT_EQ(forward.x, backward.x);
  EXPECT_EQ(forward.y, backward.y);
  EXPECT_EQ(forward.w, backward.w);
  EXPECT_EQ(forward.h, backward.h);

  // 横向反向、纵向正向的混合拖拽也要归一
  const Rect mixed = Rect::FromPoints(Point{110, 20}, Point{10, 220});
  EXPECT_EQ(10, mixed.x);
  EXPECT_EQ(20, mixed.y);
  EXPECT_EQ(100, mixed.w);
  EXPECT_EQ(200, mixed.h);
}

TEST(geometry_from_points_single_point_is_empty_rect) {
  const Rect rect = Rect::FromPoints(Point{42, 43}, Point{42, 43});
  EXPECT_EQ(0, rect.w);
  EXPECT_EQ(0, rect.h);
  EXPECT_EQ(42, rect.x);
  EXPECT_EQ(43, rect.y);
}

TEST(geometry_right_bottom) {
  const Rect rect{5, 7, 30, 40};
  EXPECT_EQ(35, rect.Right());
  EXPECT_EQ(47, rect.Bottom());
}

TEST(geometry_supports_huge_coordinates) {
  // 虚拟桌面坐标可达 ±1e6（多屏 + 高 DPI），不得溢出
  const Rect rect = Rect::FromPoints(Point{-1000000, -1000000}, Point{1000000, 1000000});
  EXPECT_EQ(-1000000, rect.x);
  EXPECT_EQ(-1000000, rect.y);
  EXPECT_EQ(2000000, rect.w);
  EXPECT_EQ(2000000, rect.h);
  EXPECT_EQ(1000000, rect.Right());
  EXPECT_EQ(1000000, rect.Bottom());
}

TEST(geometry_equality) {
  const Rect a{1, 2, 3, 4};
  const Rect b{1, 2, 3, 4};
  const Rect c{1, 2, 3, 5};
  EXPECT_TRUE(a == b);
  EXPECT_FALSE(a == c);
  const Point p{1, 2};
  const Point q{1, 3};
  EXPECT_TRUE(p != q);
}
