// T1.4b 尺寸标签避让定位。
// 依据：原型 paintMask（docs/XCap-原型-v2-2026-11-29.html L1681-L1692）与 P11 组件规格 L1467：
//   height:24; 默认 left = rect.x、top = rect.y - 30（= 距选区上边 6 + 高 24，L1689）
//   贴顶时（top < 屏顶）改画在选区内部：top = rect.y + 8（L1689）
//   整屏选中（w > 0.9W 且 h > 0.9H）移入内部：top = rect.y + 10、left = rect.x + 78（L1688）
//   规格表口径为"移入内部、左移 76"（tok::kSizeTagInsideShift），实现取 76，差 2px 来自原型屏幕 2px 内边距。
#include "LayoutArbiter.h"
#include "TestRunner.h"

using xcap::LayoutInput;
using xcap::LayoutOutput;
using xcap::RectD;
using xcap::SizeD;

namespace {

LayoutInput BaseInput() {
  LayoutInput in;
  in.workArea = RectD{0.0, 0.0, 1920.0, 1040.0};
  in.decisionBar = SizeD{220.0, 44.0};
  in.sizeTag = SizeD{120.0, 24.0};
  in.sel = RectD{400.0, 300.0, 600.0, 400.0};
  return in;
}

}  // namespace

TEST(layout_size_tag_default_sits_above_selection_left_edge) {
  const LayoutInput in = BaseInput();
  const LayoutOutput out = xcap::Solve(in);

  // left = 选区左边 400；top = 300 - 6 - 24 = 270
  EXPECT_NEAR(400.0, out.sizeTagPos.x, 1e-9);
  EXPECT_NEAR(270.0, out.sizeTagPos.y, 1e-9);
}

TEST(layout_size_tag_moves_inside_when_touching_top) {
  LayoutInput in = BaseInput();
  in.sel = RectD{400.0, 20.0, 600.0, 400.0};  // 默认 top = -10 < 工作区顶 0 → 改到内部
  LayoutOutput out = xcap::Solve(in);
  EXPECT_NEAR(400.0, out.sizeTagPos.x, 1e-9);
  EXPECT_NEAR(28.0, out.sizeTagPos.y, 1e-9);  // 20 + 8

  // 边界：选区上边 30 → 默认 top = 0 恰好贴住工作区顶，不必内移（原型判定的是 top < 屏顶）
  in.sel = RectD{400.0, 30.0, 600.0, 400.0};
  out = xcap::Solve(in);
  EXPECT_NEAR(0.0, out.sizeTagPos.y, 1e-9);
}

TEST(layout_size_tag_full_screen_moves_inside_and_shifts_left) {
  LayoutInput in = BaseInput();
  in.sel = RectD{2.0, 2.0, 1916.0, 1036.0};  // 整屏选中
  in.selectionIsFullScreen = true;
  const LayoutOutput out = xcap::Solve(in);

  // 移入内部并左移 76，避开左上桌面图标：left = 2 + 76 = 78，top = 2 + 10 = 12
  EXPECT_NEAR(78.0, out.sizeTagPos.x, 1e-9);
  EXPECT_NEAR(12.0, out.sizeTagPos.y, 1e-9);
}

TEST(layout_size_tag_clamps_right_edge) {
  LayoutInput in = BaseInput();
  in.sel = RectD{1800.0, 300.0, 120.0, 200.0};
  in.sizeTag = SizeD{300.0, 24.0};  // 宽标签贴着屏右
  const LayoutOutput out = xcap::Solve(in);

  // left 会被夹到 1920 - 300 = 1620，标签右边缘正好贴住工作区右
  EXPECT_NEAR(1620.0, out.sizeTagPos.x, 1e-9);
  EXPECT_NEAR(270.0, out.sizeTagPos.y, 1e-9);
}

TEST(layout_size_tag_respects_secondary_monitor_origin) {
  // 副屏工作区 {1920, 0, 1280, 720}：贴顶判定与水平夹紧都要用工作区左上为基准
  LayoutInput in;
  in.workArea = RectD{1920.0, 0.0, 1280.0, 720.0};
  in.sizeTag = SizeD{120.0, 24.0};
  in.sel = RectD{3000.0, 10.0, 100.0, 200.0};  // 默认 top = 10 - 30 = -20 < 工作区顶 0 → 内移
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_NEAR(3000.0, out.sizeTagPos.x, 1e-9);
  EXPECT_NEAR(18.0, out.sizeTagPos.y, 1e-9);
}
