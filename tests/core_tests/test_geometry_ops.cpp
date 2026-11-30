#include "TestRunner.h"
#include "geometry.h"

using xcap::Point;
using xcap::Rect;

TEST(rect_empty) {
  EXPECT_TRUE((Rect{0, 0, 0, 0}).Empty());
  EXPECT_TRUE((Rect{10, 10, -5, 20}).Empty());
  EXPECT_FALSE((Rect{0, 0, 1, 1}).Empty());
}

TEST(rect_intersect_no_overlap_returns_empty) {
  const Rect a{0, 0, 10, 10};
  const Rect b{20, 20, 10, 10};
  EXPECT_TRUE(a.Intersect(b).Empty());
  EXPECT_TRUE(b.Intersect(a).Empty());
}

TEST(rect_intersect_overlap) {
  const Rect a{0, 0, 100, 100};
  const Rect b{50, 40, 100, 100};
  const Rect hit = a.Intersect(b);
  EXPECT_EQ(50, hit.x);
  EXPECT_EQ(40, hit.y);
  EXPECT_EQ(50, hit.w);
  EXPECT_EQ(60, hit.h);
}

TEST(rect_intersect_touching_edges_is_empty) {
  // 仅共享一条边 → 面积 0，视为不相交
  const Rect a{0, 0, 10, 10};
  const Rect b{10, 0, 10, 10};
  EXPECT_TRUE(a.Intersect(b).Empty());
}

TEST(rect_union) {
  const Rect a{0, 0, 10, 10};
  const Rect b{20, 20, 10, 10};
  const Rect merged = a.Union(b);
  EXPECT_EQ(0, merged.x);
  EXPECT_EQ(0, merged.y);
  EXPECT_EQ(30, merged.w);
  EXPECT_EQ(30, merged.h);
}

TEST(rect_union_with_empty_is_identity) {
  const Rect a{5, 6, 7, 8};
  const Rect empty{0, 0, 0, 0};
  EXPECT_EQ(a, a.Union(empty));
  EXPECT_EQ(a, empty.Union(a));
}

TEST(rect_contains_boundary) {
  const Rect rect{10, 10, 20, 20};
  EXPECT_TRUE(rect.Contains(Point{10, 10}));   // 左上含
  EXPECT_TRUE(rect.Contains(Point{29, 29}));   // 右下内侧含
  EXPECT_FALSE(rect.Contains(Point{30, 30}));  // 右下边界不含（半开区间）
  EXPECT_FALSE(rect.Contains(Point{9, 15}));
}

TEST(rect_area) {
  EXPECT_EQ(0, (int)(Rect{0, 0, 0, 0}).Area());
  EXPECT_EQ(200, (int)(Rect{5, 5, 20, 10}).Area());
  // 空矩形面积为 0，不出现负面积
  EXPECT_EQ(0, (int)(Rect{0, 0, -5, 10}).Area());
  // 超大矩形用 64 位累计，不溢出
  const Rect huge{-1000000, -1000000, 2000000, 2000000};
  EXPECT_TRUE(huge.Area() == 4000000000000LL);
}
