#include "TestRunner.h"
#include "capture/MonitorManager.h"
#include "ui/FloatBar.h"

#include <string>

using xcap::FloatBarLayout;
using xcap::RectF;

TEST(float_bar_layout_is_horizontally_centered) {
  const RectF workArea{0.f, 0.f, 2293.f, 960.f};   // 150% 下的逻辑工作区
  const FloatBarLayout layout = xcap::SolveFloatBarLayout(workArea, 268.f, 40.f);
  EXPECT_NEAR(16.f, layout.y, 0.001f);             // 距顶部 16
  EXPECT_NEAR(40.f, layout.h, 0.001f);             // 高 40
  EXPECT_NEAR((2293.f - 268.f) / 2.f, layout.x, 0.001f);
}

TEST(float_bar_layout_respects_work_area_origin) {
  // 副屏在主屏左侧：工作区原点为负，居中必须基于该屏工作区
  const RectF workArea{-1920.f, -200.f, 1536.f, 864.f};
  const FloatBarLayout layout = xcap::SolveFloatBarLayout(workArea, 300.f, 40.f);
  EXPECT_NEAR(-1920.f + (1536.f - 300.f) / 2.f, layout.x, 0.001f);
  EXPECT_NEAR(-200.f + 16.f, layout.y, 0.001f);
}

TEST(float_bar_visible_window_matches_layout) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());

  xcap::FloatBar bar;
  ASSERT_TRUE(bar.Create(::GetModuleHandleW(nullptr), &renderer, L"Ctrl Shift A"));
  EXPECT_FALSE(bar.IsVisible());
  EXPECT_TRUE(bar.measuredWidthDip() > 100.f);

  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  bar.Show(monitor);
  EXPECT_TRUE(bar.IsVisible());

  const xcap::Rect rect = bar.physicalRect();
  // 顶部距工作区 16 DIP
  const int expectedTop = monitor.physicalWork.y +
                          static_cast<int>(16.f * monitor.scale + 0.5f);
  EXPECT_EQ(expectedTop, rect.y);
  // 高度 = 40 DIP
  EXPECT_EQ(static_cast<int>(40.f * monitor.scale + 0.5f), rect.h);
  // 水平居中（允许 1px 取整误差）
  const int workCenter = monitor.physicalWork.x + monitor.physicalWork.w / 2;
  const int barCenter = rect.x + rect.w / 2;
  EXPECT_TRUE(std::abs(workCenter - barCenter) <= 1);

  bar.Hide();
  EXPECT_FALSE(bar.IsVisible());
}

// 改了快捷键后悬浮条提示跟着换，并立刻按新文字宽重排（多一个键帽就变宽）
TEST(float_bar_hotkey_text_updates_layout) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());
  xcap::FloatBar bar;
  ASSERT_TRUE(bar.Create(::GetModuleHandleW(nullptr), &renderer, L"Ctrl Shift A"));
  const float before = bar.measuredWidthDip();

  bar.SetHotkeyText(L"Ctrl Alt Shift F8");
  EXPECT_TRUE(bar.hotkeyText() == L"Ctrl Alt Shift F8");
  EXPECT_TRUE(bar.measuredWidthDip() > before);
}

TEST(float_bar_hit_test_maps_left_and_right_buttons) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());
  xcap::FloatBar bar;
  ASSERT_TRUE(bar.Create(::GetModuleHandleW(nullptr), &renderer, L"Ctrl Shift A"));
  bar.Show(xcap::EnumerateMonitors().front());

  const xcap::Rect rect = bar.physicalRect();
  const float scale = bar.physicalRect().w / bar.measuredWidthDip();
  EXPECT_EQ(-1, bar.HitTest(xcap::Point{rect.x - 5, rect.y + 5}));  // 条外
  for (int i = 0; i < 2; ++i) {
    const xcap::FloatBarButton& button = bar.content().buttons[i];
    const xcap::Point center{
        rect.x + static_cast<int>((button.x + button.w / 2.f) * scale),
        rect.y + static_cast<int>((button.y + button.h / 2.f) * scale)};
    EXPECT_EQ(i, bar.HitTest(center));
  }
  bar.Hide();
}

TEST(float_bar_mode_change_keeps_visible) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());
  xcap::FloatBar bar;
  ASSERT_TRUE(bar.Create(::GetModuleHandleW(nullptr), &renderer, L"Ctrl Shift A"));
  bar.Show(xcap::EnumerateMonitors().front());
  EXPECT_TRUE(bar.mode() == xcap::FloatBarMode::Capture);
  bar.SetMode(xcap::FloatBarMode::LongShot);
  EXPECT_TRUE(bar.mode() == xcap::FloatBarMode::LongShot);
  EXPECT_TRUE(bar.IsVisible());
  bar.Hide();
}
