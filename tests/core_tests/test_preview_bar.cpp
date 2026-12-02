// 长截图预览图（原型 2026-12 修订）：几何靠布局仲裁，这里验证窗口落位与真实缩略图绘制
#include "TestRunner.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "capture/MonitorManager.h"
#include "ui/D2DRenderer.h"
#include "ui/PreviewBar.h"

namespace {

xcap::MonitorInfo FirstMonitor() { return xcap::EnumerateMonitors().front(); }

}  // namespace

TEST(preview_bar_places_right_of_capture_area_when_space_allows) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  xcap::PreviewBar bar;
  ASSERT_TRUE(bar.Create(::GetModuleHandleW(nullptr), &renderer));

  const xcap::MonitorInfo monitor = FirstMonitor();
  const xcap::RectF work = xcap::PhysicalToDip(monitor.physicalWork, monitor);
  // 采集区靠左，右侧有足够空间放 1/3 宽的预览
  const xcap::Rect area{xcap::tok::RoundToPx(work.x, 96), xcap::tok::RoundToPx(work.y, 96),
                        xcap::tok::RoundToPx(work.w / 2.0f, 96),
                        xcap::tok::RoundToPx(work.h / 2.0f, 96)};
  bar.Show(monitor, area, 0, xcap::PreviewImage{}, 220.f, 44.f);
  EXPECT_TRUE(bar.IsVisible());
  EXPECT_TRUE(bar.place() == xcap::LayoutOutput::PVPlace::Right);
  const xcap::Rect rect = bar.physicalRect();
  EXPECT_TRUE(rect.y >= monitor.physicalWork.y);
  EXPECT_TRUE(rect.y + rect.h <= monitor.physicalWork.y + monitor.physicalWork.h);
  EXPECT_TRUE(rect.x >= monitor.physicalWork.x);
  EXPECT_TRUE(rect.x + rect.w <= monitor.physicalWork.x + monitor.physicalWork.w);
  // 宽 = 采集区宽 × 1/3（容 1px 取整）
  EXPECT_TRUE(std::abs(rect.w - area.w / 3) <= 2);

  bar.Hide();
  EXPECT_FALSE(bar.IsVisible());
}

TEST(preview_bar_draws_real_thumbnail_pixels) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  xcap::PreviewBar bar;
  ASSERT_TRUE(bar.Create(::GetModuleHandleW(nullptr), &renderer));

  const xcap::MonitorInfo monitor = FirstMonitor();
  const uint32_t dpi = static_cast<uint32_t>(monitor.scale * 96.0f + 0.5f);
  const xcap::Rect area{monitor.physicalWork.x + xcap::tok::RoundToPx(40.f, dpi),
                        monitor.physicalWork.y + xcap::tok::RoundToPx(80.f, dpi),
                        xcap::tok::RoundToPx(600.f, dpi), xcap::tok::RoundToPx(300.f, dpi)};

  // 纯绿色缩略图：2 屏内容 → 窗口底部不会被顶部蓝框盖住
  const int thumbW = 200;
  const int thumbH = 200;
  std::vector<uint32_t> pixels(static_cast<size_t>(thumbW) * thumbH, 0xFF00FF00u);
  const xcap::PreviewImage image{pixels.data(), thumbW, thumbH};
  bar.Show(monitor, area, 1, image, 220.f, 44.f);
  ASSERT_TRUE(bar.IsVisible());
  ASSERT_TRUE(bar.surfaceBitsForTest() != nullptr);
  const int w = bar.surfaceWidthForTest();
  const int h = bar.surfaceHeightForTest();
  ASSERT_TRUE(w > 4 && h > 4);
  // 底部中央：绕过顶部蓝框，必须是被拉伸后的缩略图原色
  const uint32_t pixel = bar.surfaceBitsForTest()[static_cast<size_t>(h - 10) * w + w / 2];
  // RGB 必须是缩略图原色；alpha 必须不透明——分层窗按逐像素 alpha 合成，
  // alpha=0 会让整块预览变成"透明玻璃"，后面的窗口直接透出来（验收反馈的预览透明）
  EXPECT_EQ(0x00FF00u, pixel & 0xFFFFFFu);
  EXPECT_EQ(0xFFu, (pixel >> 24) & 0xFFu);
  bar.Hide();
}

// 视口矩形始终对应「当前能看到的那一段」：滚动时上下移动，不是固定标首屏（C-74）
TEST(preview_bar_viewport_mask_follows_scroll) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_PREMULTIPLIED));
  xcap::PreviewBar bar;
  ASSERT_TRUE(bar.Create(::GetModuleHandleW(nullptr), &renderer));

  const xcap::MonitorInfo monitor = FirstMonitor();
  const uint32_t dpi = static_cast<uint32_t>(monitor.scale * 96.0f + 0.5f);
  const xcap::Rect area{monitor.physicalWork.x + xcap::tok::RoundToPx(40.f, dpi),
                        monitor.physicalWork.y + xcap::tok::RoundToPx(80.f, dpi),
                        xcap::tok::RoundToPx(600.f, dpi), xcap::tok::RoundToPx(300.f, dpi)};
  // 2:1 竖图：内容高是选区的两倍，会画视口矩形
  const int thumbW = 100;
  const int thumbH = 200;
  std::vector<uint32_t> pixels(static_cast<size_t>(thumbW) * thumbH, 0xFF00FF00u);
  const xcap::PreviewImage image{pixels.data(), thumbW, thumbH};

  const auto pixelAt = [&](int rowPercent) {
    const int w = bar.surfaceWidthForTest();
    const int h = bar.surfaceHeightForTest();
    return bar.surfaceBitsForTest()[static_cast<size_t>(h * rowPercent / 100) * w + w / 2];
  };

  // 视口在长图中间 50%~70%：上下都应是缩略图原色，中间被浅蓝盖住
  bar.Show(monitor, area, 1, image, 220.f, 44.f, 0.5f, 0.2f);
  ASSERT_TRUE(bar.surfaceBitsForTest() != nullptr);
  EXPECT_EQ(0x00FF00u, pixelAt(30) & 0xFFFFFFu);
  EXPECT_NE(0x00FF00u, pixelAt(55) & 0xFFFFFFu);
  EXPECT_EQ(0x00FF00u, pixelAt(80) & 0xFFFFFFu);
  EXPECT_EQ(0xFFu, (pixelAt(55) >> 24) & 0xFFu);

  // 滚到顶部：视口贴顶，下方恢复缩略图原色
  bar.Show(monitor, area, 1, image, 220.f, 44.f, 0.f, 0.2f);
  EXPECT_NE(0x00FF00u, pixelAt(10) & 0xFFFFFFu);
  EXPECT_EQ(0x00FF00u, pixelAt(55) & 0xFFFFFFu);

  // 滚到底部：视口贴底
  bar.Show(monitor, area, 1, image, 220.f, 44.f, 0.8f, 0.2f);
  EXPECT_EQ(0x00FF00u, pixelAt(30) & 0xFFFFFFu);
  EXPECT_NE(0x00FF00u, pixelAt(90) & 0xFFFFFFu);
  bar.Hide();
}
