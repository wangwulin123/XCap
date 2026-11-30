// 长截图预览条（T2.4a/T2.4b）：高度公式、四档定位、窗口不越工作区
#include "TestRunner.h"

#include <windows.h>

#include <cmath>

#include "capture/MonitorManager.h"
#include "ui/D2DRenderer.h"
#include "ui/PreviewBar.h"

namespace {

xcap::MonitorInfo FirstMonitor() { return xcap::EnumerateMonitors().front(); }

}  // namespace

TEST(preview_bar_height_follows_frame_count) {
  // 90 + 帧数 × 16，采集区足够高时不夹紧
  const xcap::PreviewBarSize zero = xcap::SolvePreviewBarSize(0, 2000.0f);
  EXPECT_TRUE(std::abs(zero.thumbDip - 90.0f) < 0.01f);
  EXPECT_TRUE(std::abs(zero.totalDip - 126.0f) < 0.01f);
  const xcap::PreviewBarSize five = xcap::SolvePreviewBarSize(5, 2000.0f);
  EXPECT_TRUE(std::abs(five.thumbDip - 170.0f) < 0.01f);
  EXPECT_TRUE(std::abs(five.totalDip - 206.0f) < 0.01f);
}

TEST(preview_bar_height_clamped_by_capture_area) {
  // 采集区矮时缩略图不超过「采集区高 − 头部 36 − 上下安全 16」，且不低于 80
  const xcap::PreviewBarSize narrow = xcap::SolvePreviewBarSize(20, 200.0f);
  EXPECT_TRUE(narrow.thumbDip <= 200.0f - 36.0f - 16.0f + 0.01f);
  EXPECT_TRUE(narrow.thumbDip >= 80.0f);
  const xcap::PreviewBarSize tiny = xcap::SolvePreviewBarSize(20, 100.0f);
  EXPECT_TRUE(std::abs(tiny.thumbDip - 80.0f) < 0.01f);
}

TEST(preview_bar_places_right_of_capture_area_when_space_allows) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  xcap::PreviewBar bar;
  ASSERT_TRUE(bar.Create(::GetModuleHandleW(nullptr), &renderer));

  const xcap::MonitorInfo monitor = FirstMonitor();
  const xcap::RectF work = xcap::PhysicalToDip(monitor.physicalWork, monitor);
  // 采集区靠左，右侧有足够空间放 68 宽预览条
  const xcap::Rect area{xcap::tok::RoundToPx(work.x, 96), xcap::tok::RoundToPx(work.y, 96),
                        xcap::tok::RoundToPx(work.w / 2.0f, 96),
                        xcap::tok::RoundToPx(work.h / 2.0f, 96)};
  bar.Show(monitor, area, 0);
  EXPECT_TRUE(bar.IsVisible());
  EXPECT_TRUE(bar.place() == xcap::LayoutOutput::PVPlace::Right);
  const xcap::Rect rect = bar.physicalRect();
  // 整窗（含头部）落在工作区内
  EXPECT_TRUE(rect.y >= monitor.physicalWork.y);
  EXPECT_TRUE(rect.y + rect.h <= monitor.physicalWork.y + monitor.physicalWork.h);
  EXPECT_TRUE(rect.x >= monitor.physicalWork.x);
  EXPECT_TRUE(rect.x + rect.w <= monitor.physicalWork.x + monitor.physicalWork.w);
  // 宽 68 DIP
  const uint32_t dpi = static_cast<uint32_t>(monitor.scale * 96.0f + 0.5f);
  EXPECT_EQ(xcap::tok::RoundToPx(xcap::tok::kPreviewW, dpi), rect.w);

  bar.Hide();
  EXPECT_FALSE(bar.IsVisible());
}

TEST(preview_bar_degrades_to_mini_badge) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  xcap::PreviewBar bar;
  ASSERT_TRUE(bar.Create(::GetModuleHandleW(nullptr), &renderer));

  const xcap::MonitorInfo monitor = FirstMonitor();
  // 采集区铺满工作区宽度（左右都没有空间）且很矮（内部也放不下）→ 迷你徽标
  const uint32_t dpi = static_cast<uint32_t>(monitor.scale * 96.0f + 0.5f);
  const xcap::Rect area{monitor.physicalWork.x, monitor.physicalWork.y, monitor.physicalWork.w,
                        xcap::tok::RoundToPx(100.0f, dpi)};
  bar.Show(monitor, area, 6);
  EXPECT_TRUE(bar.place() == xcap::LayoutOutput::PVPlace::Mini);
  EXPECT_EQ(xcap::tok::RoundToPx(xcap::tok::kPreviewMiniBadge, dpi), bar.physicalRect().w);
  EXPECT_EQ(xcap::tok::RoundToPx(xcap::tok::kPreviewMiniBadge, dpi), bar.physicalRect().h);
  bar.Hide();
}
