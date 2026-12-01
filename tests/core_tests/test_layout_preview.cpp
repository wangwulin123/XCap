// 长截图预览图几何（原型 2026-12 修订）：初始宽 = 采集区宽 × 1/3；
// 右 → 左 → 上 → 下 → 全屏内嵌；档位按首帧尺寸判定（左右看宽、上下看高，C-61），
// 左右档腰部垂直居中，撞边后锁高、等比收窄宽度。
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

TEST(layout_preview_right_uses_third_of_capture_width) {
  const LayoutInput in = BaseInput();
  const LayoutOutput out = xcap::Solve(in);

  // 右档：x = 1000 + 8；宽 = 600 × 1/3 = 200；高 = 400 × 1/3 ≈ 133
  EXPECT_EQ(LayoutOutput::PVPlace::Right, out.pvPlace);
  EXPECT_NEAR(1008.0, out.previewPos.x, kEps);
  EXPECT_NEAR(434.0, out.previewPos.y, kEps);  // 腰部 500 - 66.5
  EXPECT_NEAR(200.0, out.previewWidth, kEps);
  EXPECT_NEAR(133.0, out.previewHeight, kEps);
  EXPECT_NEAR(1.0 / 3.0, out.previewScale, 1e-6);
  EXPECT_NEAR(133.0, out.previewSelBox, kEps);  // 蓝框 = 采集区高 × 缩放比
}

TEST(layout_preview_grows_with_frames) {
  LayoutInput in = BaseInput();
  in.frameCount = 3;  // 4 屏内容，高 1600
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::PVPlace::Right, out.pvPlace);
  EXPECT_NEAR(200.0, out.previewWidth, kEps);
  EXPECT_NEAR(533.0, out.previewHeight, kEps);  // 1600 / 3 取整
  EXPECT_NEAR(234.0, out.previewPos.y, kEps);    // 腰部 500 - 533/2
}

TEST(layout_preview_prefers_real_content_height) {
  // 拼接会因重叠/粘性头短于「选区高×帧数」，真实累计高必须优先，否则缩略图会被纵向拉长
  LayoutInput in = BaseInput();
  in.frameCount = 5;         // 按帧数估算会是 400 × 6 = 2400
  in.contentHeight = 580.0;  // 实际只拼出 580
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::PVPlace::Right, out.pvPlace);
  EXPECT_NEAR(200.0, out.previewWidth, kEps);
  EXPECT_NEAR(193.0, out.previewHeight, kEps);  // 580 / 3 取整，而不是 2400 / 3
  EXPECT_NEAR(1.0 / 3.0, out.previewScale, 1e-6);
}

TEST(layout_preview_flips_left_when_right_side_too_narrow) {
  LayoutInput in = BaseInput();
  in.sel = RectD{1400.0, 300.0, 400.0, 400.0};  // 右侧只剩 108 < 133
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::PVPlace::Left, out.pvPlace);
  EXPECT_NEAR(1259.0, out.previewPos.x, kEps);  // 1400 - 8 - 133
}

TEST(layout_preview_goes_top_when_both_sides_full) {
  LayoutInput in = BaseInput();
  in.sel = RectD{100.0, 500.0, 1720.0, 300.0};
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::PVPlace::Top, out.pvPlace);
  EXPECT_NEAR(1247.0, out.previewPos.x, kEps);  // 右对齐采集区右缘
  EXPECT_NEAR(392.0, out.previewPos.y, kEps);   // 500 - 8 - 100
  EXPECT_NEAR(573.0, out.previewWidth, kEps);   // 1720 / 3 取整
}

TEST(layout_preview_goes_bottom_with_four_pixel_gap) {
  LayoutInput in = BaseInput();
  in.sel = RectD{100.0, 60.0, 1720.0, 500.0};  // 上方只剩 48 < 首帧高 167
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::PVPlace::Bottom, out.pvPlace);
  EXPECT_NEAR(1247.0, out.previewPos.x, kEps);
  EXPECT_NEAR(564.0, out.previewPos.y, kEps);  // 560 + 4
  EXPECT_NEAR(167.0, out.previewHeight, kEps);
}

TEST(layout_preview_uses_first_frame_height_for_top_fit) {
  // 上方 68 够旧口径的 60，但装不下首帧高 300（900 / 3）→ 不能去上方，只能内嵌
  LayoutInput in = BaseInput();
  in.sel = RectD{100.0, 80.0, 1720.0, 900.0};
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::PVPlace::Inside, out.pvPlace);
}

TEST(layout_preview_place_is_stable_as_content_grows) {
  // 档位只看首帧尺寸：内容越拼越长不能把预览从上方挤到别的档
  LayoutInput in = BaseInput();
  in.sel = RectD{100.0, 500.0, 1720.0, 300.0};
  for (int frames : {0, 3, 40}) {
    in.frameCount = frames;
    const LayoutOutput out = xcap::Solve(in);
    EXPECT_EQ(LayoutOutput::PVPlace::Top, out.pvPlace);
  }
}

TEST(layout_preview_inside_when_all_four_sides_full) {
  // 四向都放不下：吸顶采集区右上角，初始宽 = 采集区宽 × 1/4
  LayoutInput in = BaseInput();
  in.sel = RectD{2.0, 30.0, 1916.0, 1000.0};
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::PVPlace::Inside, out.pvPlace);
  EXPECT_NEAR(1431.0, out.previewPos.x, kEps);  // 1918 - 479 - 8，贴右边
  EXPECT_NEAR(38.0, out.previewPos.y, kEps);    // 30 + 8，吸顶
  EXPECT_NEAR(479.0, out.previewWidth, kEps);   // 1916 / 4
  EXPECT_NEAR(250.0, out.previewHeight, kEps);  // 1000 × 1/4
  EXPECT_NEAR(0.25, out.previewScale, 1e-6);
  EXPECT_NEAR(250.0, out.previewSelBox, kEps);
}

TEST(layout_preview_inside_caps_height_at_half_capture_area) {
  LayoutInput in = BaseInput();
  in.sel = RectD{2.0, 30.0, 1916.0, 1000.0};

  // 未到采集区高 1/2：宽度锁在 1/4，高度随拼接增长
  in.contentHeight = 1500.0;
  LayoutOutput out = xcap::Solve(in);
  EXPECT_EQ(LayoutOutput::PVPlace::Inside, out.pvPlace);
  EXPECT_NEAR(479.0, out.previewWidth, kEps);
  EXPECT_NEAR(375.0, out.previewHeight, kEps);  // 1500 × 1/4
  EXPECT_NEAR(38.0, out.previewPos.y, kEps);

  // 到 1/2 采集区高（500）后锁高，宽高按同一比例收窄，仍贴右边、吸顶
  in.contentHeight = 3000.0;
  out = xcap::Solve(in);
  EXPECT_EQ(LayoutOutput::PVPlace::Inside, out.pvPlace);
  EXPECT_NEAR(500.0, out.previewHeight, kEps);
  EXPECT_NEAR(319.0, out.previewWidth, kEps);   // round(1916 × 500 / 3000)
  EXPECT_NEAR(1591.0, out.previewPos.x, kEps);  // 1918 - 319 - 8
  EXPECT_NEAR(38.0, out.previewPos.y, kEps);
  EXPECT_NEAR(167.0, out.previewSelBox, kEps);  // 1000 × 500 / 3000
}

TEST(layout_preview_locks_height_and_narrows_width) {
  LayoutInput in = BaseInput();
  in.frameCount = 40;  // 41 屏内容：撞满可用高后只收宽度
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::PVPlace::Right, out.pvPlace);
  EXPECT_NEAR(1032.0, out.previewHeight, kEps);  // 工作区高 - 上下各 4
  EXPECT_NEAR(38.0, out.previewWidth, kEps);     // 600 × 1032 / 16400
  EXPECT_NEAR(25.0, out.previewSelBox, kEps);    // 400 × 同一缩放比
  EXPECT_NEAR(4.0, out.previewPos.y, kEps);      // 锁高后顶到上边沿
}

TEST(layout_preview_clamped_at_work_area_bottom) {
  LayoutInput in = BaseInput();
  in.sel = RectD{400.0, 1000.0, 600.0, 300.0};  // 采集区贴住工作区底
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::PVPlace::Right, out.pvPlace);
  EXPECT_NEAR(936.0, out.previewPos.y, kEps);  // 1036 - 100
}

TEST(layout_preview_respects_secondary_monitor_origin) {
  LayoutInput in;
  in.workArea = RectD{1920.0, 0.0, 1280.0, 720.0};
  in.decisionBar = SizeD{220.0, 44.0};
  in.sizeTag = SizeD{120.0, 24.0};
  in.sel = RectD{1950.0, 100.0, 200.0, 600.0};
  in.longMode = true;
  const LayoutOutput out = xcap::Solve(in);

  EXPECT_EQ(LayoutOutput::PVPlace::Right, out.pvPlace);
  EXPECT_NEAR(2158.0, out.previewPos.x, kEps);
  EXPECT_NEAR(300.0, out.previewPos.y, kEps);  // 腰部 400 - 200/2
  EXPECT_NEAR(67.0, out.previewWidth, kEps);   // 200 / 3 取整
}
