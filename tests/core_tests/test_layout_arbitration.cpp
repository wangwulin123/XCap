// 浮层仲裁（原型 2026-12 修订）：决策条 下方 8 → 上方 8 → 选区内右下内缩 10；
// 长截图预览占住采集区上/下某一侧时，决策条只能去另一侧，对侧放不下才落入选区内。
#include "LayoutArbiter.h"
#include "TestRunner.h"

using xcap::LayoutInput;
using xcap::LayoutOutput;
using xcap::RectD;
using xcap::SizeD;

namespace {

constexpr double kEps = 1e-9;

LayoutInput BaseInput() {
  LayoutInput in;
  in.workArea = RectD{0.0, 0.0, 1920.0, 1040.0};
  in.decisionBar = SizeD{220.0, 44.0};
  in.sizeTag = SizeD{120.0, 24.0};
  in.sel = RectD{400.0, 300.0, 600.0, 400.0};
  in.frameCount = 0;
  in.longMode = true;
  return in;
}

}  // namespace

TEST(layout_decision_below_by_default) {
  const LayoutInput in = BaseInput();
  const LayoutOutput out = xcap::Solve(in);

  // below = 700 + 8 = 708，708 + 44 <= 1040 → Below；左对齐 1000 - 220 = 780
  EXPECT_EQ(LayoutOutput::DBPlace::Below, out.dbPlace);
  EXPECT_NEAR(780.0, out.decisionPos.x, kEps);
  EXPECT_NEAR(708.0, out.decisionPos.y, kEps);
  // 尺寸标签：选区上方 6、高 24
  EXPECT_NEAR(400.0, out.sizeTagPos.x, kEps);
  EXPECT_NEAR(270.0, out.sizeTagPos.y, kEps);
}

TEST(layout_decision_flips_above_when_bottom_full) {
  LayoutInput in = BaseInput();
  in.sel = RectD{400.0, 600.0, 600.0, 430.0};  // 底 1030：下方放不下
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::DBPlace::Above, out.dbPlace);
  EXPECT_NEAR(548.0, out.decisionPos.y, kEps);
}

TEST(layout_decision_inside_when_both_sides_full) {
  LayoutInput in = BaseInput();
  in.sel = RectD{0.0, 0.0, 1920.0, 1040.0};
  in.selectionIsFullScreen = true;
  in.frameCount = 4;
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::DBPlace::Inside, out.dbPlace);
  EXPECT_NEAR(1690.0, out.decisionPos.x, kEps);
  EXPECT_NEAR(986.0, out.decisionPos.y, kEps);
  // 整屏选中：尺寸标签移入内部并左移 76
  EXPECT_NEAR(76.0, out.sizeTagPos.x, kEps);
  EXPECT_NEAR(10.0, out.sizeTagPos.y, kEps);
}

TEST(layout_decision_below_when_preview_on_top) {
  // 左右都放不下 1/3 宽、上方够 60 → 预览在采集区上方；决策条只能去下方
  LayoutInput in = BaseInput();
  in.sel = RectD{100.0, 500.0, 1720.0, 300.0};
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::PVPlace::Top, out.pvPlace);
  EXPECT_EQ(LayoutOutput::DBPlace::Below, out.dbPlace);
  EXPECT_NEAR(1600.0, out.decisionPos.x, kEps);  // 1820 - 220
  EXPECT_NEAR(808.0, out.decisionPos.y, kEps);   // 800 + 8
}

TEST(layout_decision_above_when_preview_on_bottom) {
  // 上方只剩 48（< 60）、下方足够 → 预览翻到采集区下方，决策条被强制到上方
  LayoutInput in = BaseInput();
  in.sel = RectD{100.0, 60.0, 1720.0, 500.0};
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::PVPlace::Bottom, out.pvPlace);
  EXPECT_EQ(LayoutOutput::DBPlace::Above, out.dbPlace);
  EXPECT_NEAR(8.0, out.decisionPos.y, kEps);  // 60 - 8 - 44
}

TEST(layout_decision_inside_when_opposite_side_of_preview_full) {
  // 预览在上方，但下方也放不下 → 决策条只能落入选区内右下
  LayoutInput in = BaseInput();
  in.sel = RectD{100.0, 100.0, 1720.0, 900.0};
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::PVPlace::Top, out.pvPlace);
  EXPECT_EQ(LayoutOutput::DBPlace::Inside, out.dbPlace);
  EXPECT_NEAR(946.0, out.decisionPos.y, kEps);  // 1000 - 44 - 10
}

TEST(layout_decision_respects_secondary_monitor_origin) {
  LayoutInput in;
  in.workArea = RectD{1920.0, 0.0, 1280.0, 720.0};
  in.decisionBar = SizeD{220.0, 44.0};
  in.sizeTag = SizeD{120.0, 24.0};
  in.sel = RectD{1950.0, 100.0, 200.0, 600.0};
  in.longMode = true;
  const LayoutOutput out = xcap::Solve(in);

  // 工作区底 720 放不下下方 → 翻上方：100 - 8 - 44 = 48
  EXPECT_EQ(LayoutOutput::DBPlace::Above, out.dbPlace);
  EXPECT_NEAR(1930.0, out.decisionPos.x, kEps);  // 2150 - 220
  EXPECT_NEAR(48.0, out.decisionPos.y, kEps);
}

TEST(layout_preview_absent_outside_long_mode) {
  LayoutInput in = BaseInput();
  in.longMode = false;
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_NEAR(0.0, out.previewWidth, kEps);
  EXPECT_NEAR(0.0, out.previewHeight, kEps);
}
