// T1.4a 决策条三档自适应定位。
// 依据：原型 placeDecision（docs/XCap-原型-v2-2026-11-29.html L1899-L1926）
//   档 1 Below  ：top = 选区底 + 8，要求 top + 条高 <= 工作区底（L1913 用的是 `<=`，含恰好放下）
//   档 2 Above  ：top = 选区顶 - 8 - 条高，要求 top >= 工作区顶 + 4（L1914 的 DB_SAFE）
//   档 3 Inside ：top = max(选区顶 + 10, 选区底 - 条高 - 10)，left 再多内缩 10（L1916-L1920）
//   水平一律右对齐选区：left = 选区右 - 条宽，再夹进 [工作区左+4, 工作区右-4-条宽]（L1906-L1908）
#include "LayoutArbiter.h"
#include "TestRunner.h"

using xcap::LayoutInput;
using xcap::LayoutOutput;
using xcap::RectD;
using xcap::SizeD;

namespace {

// 1920×1080 屏、任务栏 40 → 工作区 1920×1040（工作区已扣任务栏，见 LayoutInput 契约）
LayoutInput BaseInput() {
  LayoutInput in;
  in.workArea = RectD{0.0, 0.0, 1920.0, 1040.0};
  in.decisionBar = SizeD{220.0, 44.0};
  in.sel = RectD{400.0, 300.0, 600.0, 400.0};
  return in;
}

}  // namespace

TEST(layout_decision_below_when_exactly_fits) {
  LayoutInput in = BaseInput();
  in.sel = RectD{400.0, 588.0, 600.0, 400.0};  // 选区底 = 988
  const LayoutOutput out = xcap::Solve(in);

  // below = 988 + 8 = 996；996 + 44 = 1040 == 工作区底 → 恰好放下
  EXPECT_EQ(LayoutOutput::DBPlace::Below, out.dbPlace);
  EXPECT_NEAR(996.0, out.decisionPos.y, 1e-9);
  // 水平右对齐：left = 选区右 1000 - 条宽 220 = 780，未触碰夹紧边界
  EXPECT_NEAR(780.0, out.decisionPos.x, 1e-9);
}

TEST(layout_decision_above_when_one_pixel_short) {
  LayoutInput in = BaseInput();
  in.sel = RectD{400.0, 589.0, 600.0, 400.0};  // 选区底 = 989，below = 997
  const LayoutOutput out = xcap::Solve(in);

  // 997 + 44 = 1041 > 1040，差 1px 放不下 → 翻到上方：537 = 589 - 8 - 44
  EXPECT_EQ(LayoutOutput::DBPlace::Above, out.dbPlace);
  EXPECT_NEAR(537.0, out.decisionPos.y, 1e-9);
  EXPECT_NEAR(780.0, out.decisionPos.x, 1e-9);
}

TEST(layout_decision_above_needs_top_safe_margin) {
  LayoutInput in = BaseInput();
  in.sel = RectD{400.0, 56.0, 600.0, 1000.0};  // 底 1056 超出工作区底
  // above = 56 - 8 - 44 = 4，正好等于工作区顶 + kSafe(4) → 仍选上方
  LayoutOutput out = xcap::Solve(in);
  EXPECT_EQ(LayoutOutput::DBPlace::Above, out.dbPlace);
  EXPECT_NEAR(4.0, out.decisionPos.y, 1e-9);

  // 再上移 1px：above = 3 < 4 → 上方不可用，落入选区内部
  in.sel = RectD{400.0, 55.0, 600.0, 1000.0};
  out = xcap::Solve(in);
  EXPECT_EQ(LayoutOutput::DBPlace::Inside, out.dbPlace);
  // top = max(55 + 10, 1055 - 44 - 10 = 1001) = 1001，但超出工作区底 → 夹到 1040 - 44 = 996
  EXPECT_NEAR(996.0, out.decisionPos.y, 1e-9);
  // left = 选区右 1000 - 条宽 220 - 内缩 10 = 770，右边缘 990 未越出选区
  EXPECT_NEAR(770.0, out.decisionPos.x, 1e-9);
}

TEST(layout_decision_inside_prefers_bottom_right_inset) {
  LayoutInput in = BaseInput();
  in.sel = RectD{400.0, 0.0, 600.0, 1040.0};  // 整列屏高：下 1048、上 -52 两档都不行
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::DBPlace::Inside, out.dbPlace);
  // top = max(0 + 10, 1040 - 44 - 10 = 986) = 986（右下优先，仍在工作区内）
  EXPECT_NEAR(986.0, out.decisionPos.y, 1e-9);
  // left = 1000 - 220 - 10 = 770
  EXPECT_NEAR(770.0, out.decisionPos.x, 1e-9);
}

TEST(layout_decision_clamps_right_edge) {
  LayoutInput in = BaseInput();
  in.sel = RectD{1700.0, 300.0, 219.0, 300.0};  // 选区右 = 1919，几乎贴到屏右
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::DBPlace::Below, out.dbPlace);
  // left 若纯右对齐 = 1699，但工作区右 - 4 - 220 = 1696 → 夹到 1696，右边缘 1916 不越界
  EXPECT_NEAR(1696.0, out.decisionPos.x, 1e-9);
  EXPECT_NEAR(608.0, out.decisionPos.y, 1e-9);
}

TEST(layout_decision_clamps_left_edge) {
  LayoutInput in = BaseInput();
  in.sel = RectD{0.0, 300.0, 100.0, 200.0};  // 选区右 = 100，右对齐会跑到屏外
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::DBPlace::Below, out.dbPlace);
  // left = 100 - 220 = -120 → 夹到工作区左 + kSafe = 4
  EXPECT_NEAR(4.0, out.decisionPos.x, 1e-9);
  EXPECT_NEAR(508.0, out.decisionPos.y, 1e-9);
}

TEST(layout_decision_respects_secondary_monitor_origin) {
  // 副屏工作区原点不在 (0,0)：所有夹紧与降级都必须以工作区左上为基准
  LayoutInput in;
  in.workArea = RectD{1920.0, 0.0, 1280.0, 720.0};
  in.decisionBar = SizeD{220.0, 44.0};
  in.sel = RectD{1950.0, 100.0, 200.0, 600.0};  // 底 700 → below 708 + 44 = 752 > 720
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::DBPlace::Above, out.dbPlace);
  // above = 100 - 8 - 44 = 48 >= 0 + 4
  EXPECT_NEAR(48.0, out.decisionPos.y, 1e-9);
  // left = 2150 - 220 = 1930 >= 1920 + 4，未被夹紧
  EXPECT_NEAR(1930.0, out.decisionPos.x, 1e-9);
}
