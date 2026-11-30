// T1.4c 预览条四档定位与高度规则。
// 依据：原型 lfBoxHeight（docs/XCap-原型-v2-2026-11-29.html L1932-L1937）、
//       placeLFPreview（L1938-L1960）与 P11 组件规格 L1468/L1475：
//   高度 = 90 + 帧数 × 16（tok::kPreviewBase + kPreviewPerFrame × frameCount），上限＝采集区高；
//         竖向上每一档都夹进工作区 [顶+8, 底-8-高]（L1946）。
//   档 1 Right ：sel.right + 8 + 68 <= 工作区右 - 8（L1949）
//   档 2 Left  ：sel.left - 8 - 68 >= 工作区左 + 8（L1950）
//   档 3 Inside：采集区内右上内缩 8，left = sel.right - 68 - 8、top = sel.top + 8（L1952-L1954）
//   档 4 Mini  ：32×32 迷你徽标，采集区连"内嵌露出一条"都放不下时降级（P11 L1475）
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
  in.preview = SizeD{68.0, 0.0};  // 宽实测 68，高度由帧数推导
  in.sel = RectD{600.0, 300.0, 600.0, 400.0};
  in.frameCount = 0;
  in.longMode = true;
  return in;
}

}  // namespace

TEST(layout_preview_right_of_selection_by_default) {
  const LayoutInput in = BaseInput();
  const LayoutOutput out = xcap::Solve(in);

  // 1200 + 8 + 68 = 1276 <= 1912（工作区右 - 8）→ 档 1：left = 选区右 + 8
  EXPECT_EQ(LayoutOutput::PVPlace::Right, out.pvPlace);
  EXPECT_NEAR(1208.0, out.previewPos.x, 1e-9);
  // top = 选区顶 300，未触碰夹紧边界
  EXPECT_NEAR(300.0, out.previewPos.y, 1e-9);
  // 高度 = 90 + 0 × 16 = 90
  EXPECT_NEAR(90.0, out.previewHeight, 1e-9);
}

TEST(layout_preview_height_grows_per_frame) {
  LayoutInput in = BaseInput();
  in.frameCount = 3;
  const LayoutOutput out = xcap::Solve(in);

  // 90 + 3 × 16 = 138
  EXPECT_NEAR(138.0, out.previewHeight, 1e-9);
  EXPECT_EQ(LayoutOutput::PVPlace::Right, out.pvPlace);
}

TEST(layout_preview_height_capped_by_capture_area) {
  LayoutInput in = BaseInput();
  in.sel = RectD{600.0, 300.0, 600.0, 100.0};  // 采集区只有 100 高
  in.frameCount = 10;                          // 90 + 160 = 250 → 夹到采集区高 100
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_NEAR(100.0, out.previewHeight, 1e-9);
  EXPECT_EQ(LayoutOutput::PVPlace::Right, out.pvPlace);
}

TEST(layout_preview_right_fits_exactly_then_flips_left) {
  LayoutInput in = BaseInput();
  in.sel = RectD{1636.0, 300.0, 200.0, 400.0};  // sel.right = 1836 → 1836 + 76 = 1912 恰好等于工作区右 - 8
  LayoutOutput out = xcap::Solve(in);
  EXPECT_EQ(LayoutOutput::PVPlace::Right, out.pvPlace);
  EXPECT_NEAR(1844.0, out.previewPos.x, 1e-9);

  // 右移 1px：1913 > 1912 右侧放不下，且左侧足够 → 档 2 Left
  in.sel = RectD{1637.0, 300.0, 200.0, 400.0};
  out = xcap::Solve(in);
  EXPECT_EQ(LayoutOutput::PVPlace::Left, out.pvPlace);
  // left = 1637 - 8 - 68 = 1561
  EXPECT_NEAR(1561.0, out.previewPos.x, 1e-9);
}

TEST(layout_preview_inside_top_right_when_both_sides_full) {
  LayoutInput in = BaseInput();
  // 选区几乎横跨整屏：右侧 1910 + 76 = 1986 > 1912、左侧 60 - 76 = -16 < 8
  in.sel = RectD{60.0, 300.0, 1850.0, 400.0};
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::PVPlace::Inside, out.pvPlace);
  // 采集区内右上内缩 8：left = 1910 - 68 - 8 = 1834、top = 300 + 8 = 308
  EXPECT_NEAR(1834.0, out.previewPos.x, 1e-9);
  EXPECT_NEAR(308.0, out.previewPos.y, 1e-9);
  EXPECT_NEAR(90.0, out.previewHeight, 1e-9);
}

TEST(layout_preview_mini_badge_when_capture_area_too_short) {
  LayoutInput in = BaseInput();
  // 横跨整屏且只有 40 高：左右两档都不行，内嵌连"高度 + 顶部内缩 8"也放不下 → 迷你徽标
  in.sel = RectD{2.0, 500.0, 1916.0, 40.0};
  in.frameCount = 2;  // 90 + 32 = 122 → 夹到采集区高 40，40 仍容不下 40 + 8
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::PVPlace::Mini, out.pvPlace);
  EXPECT_NEAR(32.0, out.previewHeight, 1e-9);                    // 徽标固定 32×32
  EXPECT_NEAR(1878.0, out.previewPos.x, 1e-9);                   // 1918 - 32 - 8
  EXPECT_NEAR(508.0, out.previewPos.y, 1e-9);                    // 500 + 8
}

TEST(layout_preview_top_clamped_inside_work_area) {
  LayoutInput in = BaseInput();
  in.sel = RectD{600.0, 1000.0, 600.0, 300.0};  // 选区上边贴住工作区底，预览条必须上提
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::PVPlace::Right, out.pvPlace);
  // 顶夹到 工作区底 - 8 - 高 90 = 942，底边 1032 不压任务栏
  EXPECT_NEAR(942.0, out.previewPos.y, 1e-9);
}

TEST(layout_preview_respects_secondary_monitor_origin) {
  LayoutInput in;
  in.workArea = RectD{1920.0, 0.0, 1280.0, 720.0};
  in.preview = SizeD{68.0, 0.0};
  in.sel = RectD{1950.0, 100.0, 200.0, 600.0};
  in.longMode = true;
  const LayoutOutput out = xcap::Solve(in);

  // 右侧 2150 + 76 = 2226 <= 1920 + 1280 - 8 = 3192 → 档 1
  EXPECT_EQ(LayoutOutput::PVPlace::Right, out.pvPlace);
  EXPECT_NEAR(2158.0, out.previewPos.x, 1e-9);
  EXPECT_NEAR(100.0, out.previewPos.y, 1e-9);
}
