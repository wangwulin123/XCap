#include "TestRunner.h"
#include "capture/MonitorManager.h"
#include "ui/Toast.h"

#include <windows.h>

#include <cmath>

using xcap::RectF;
using xcap::ToastKind;

namespace {

uint32_t DpiOf(const xcap::MonitorInfo& monitor) {
  return static_cast<uint32_t>(monitor.scale * 96.f + 0.5f);
}

}  // namespace

TEST(toast_layout_anchors_to_work_area_bottom_right) {
  const RectF workArea{0.f, 0.f, 1280.f, 720.f};
  const xcap::ToastLayout layout = xcap::SolveToastLayout(workArea, 300.f, 60.f);

  EXPECT_NEAR(1280.f - 16.f - 300.f, layout.x, 0.001f);  // 距右 16
  EXPECT_NEAR(720.f - 52.f - 60.f, layout.y, 0.001f);    // 距下 52
  EXPECT_NEAR(300.f, layout.w, 0.001f);
  EXPECT_NEAR(60.f, layout.h, 0.001f);
}

TEST(toast_layout_respects_work_area_origin) {
  // 副屏在主屏左侧：工作区原点为负，贴右下必须基于该屏工作区
  const RectF workArea{-1920.f, -200.f, 1536.f, 864.f};
  const xcap::ToastLayout layout = xcap::SolveToastLayout(workArea, 268.f, 50.f);

  EXPECT_NEAR(-1920.f + 1536.f - 16.f - 268.f, layout.x, 0.001f);
  EXPECT_NEAR(-200.f + 864.f - 52.f - 50.f, layout.y, 0.001f);
}

TEST(toast_success_window_anchored_bottom_right) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());

  xcap::Toast toast;
  ASSERT_TRUE(toast.Create(::GetModuleHandleW(nullptr), &renderer));
  EXPECT_FALSE(toast.IsVisible());

  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  toast.Show(monitor, ToastKind::Success, L"已复制", L"1920 × 1080");
  EXPECT_TRUE(toast.IsVisible());
  EXPECT_TRUE(::IsWindowVisible(toast.hwnd()) != FALSE);

  const xcap::Rect rect = toast.physicalRect();
  const uint32_t dpi = DpiOf(monitor);
  const int rightMargin = monitor.physicalWork.Right() - (rect.x + rect.w);
  const int bottomMargin = monitor.physicalWork.Bottom() - (rect.y + rect.h);
  EXPECT_TRUE(std::abs(rightMargin - xcap::tok::RoundToPx(xcap::tok::kToastRight, dpi)) <= 1);
  EXPECT_TRUE(std::abs(bottomMargin - xcap::tok::RoundToPx(xcap::tok::kToastBottom, dpi)) <= 1);

  toast.Hide();
}

TEST(toast_enforces_minimum_width) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());

  xcap::Toast toast;
  ASSERT_TRUE(toast.Create(::GetModuleHandleW(nullptr), &renderer));
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();

  // 极短文案仍按最小宽 268 DIP 显示
  toast.Show(monitor, ToastKind::Success, L"已复制", L"");
  EXPECT_NEAR(xcap::tok::kToastMinW, toast.widthDip(), 0.001f);
  EXPECT_TRUE(toast.physicalRect().w >=
              xcap::tok::RoundToPx(xcap::tok::kToastMinW, DpiOf(monitor)) - 1);
  toast.Hide();
}

TEST(toast_height_adapts_to_subtitle) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());

  xcap::Toast toast;
  ASSERT_TRUE(toast.Create(::GetModuleHandleW(nullptr), &renderer));
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();

  toast.Show(monitor, ToastKind::Success, L"已复制", L"");
  const float titleOnly = toast.heightDip();
  EXPECT_NEAR(xcap::tok::kToastPadY * 2.f + xcap::tok::kToastIcon, titleOnly, 0.001f);

  toast.Show(monitor, ToastKind::Success, L"已复制", L"1920 × 1080");
  EXPECT_TRUE(toast.heightDip() > titleOnly);

  const float oneLine = toast.heightDip();
  // 远超任意屏 78% 上限的长副文 → 折行，但最多两行
  const std::wstring longText(400, L'宽');
  toast.Show(monitor, ToastKind::Failed, L"复制失败", longText);
  const float twoLines = toast.heightDip();
  EXPECT_TRUE(twoLines > oneLine);                                    // 副文折行后变高
  EXPECT_TRUE(twoLines - oneLine <= xcap::tok::kFontToastSub * 2.f);  // 只多一行的高度
  toast.Hide();
}

TEST(toast_icon_colors_differ_by_kind) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());

  xcap::Toast toast;
  ASSERT_TRUE(toast.Create(::GetModuleHandleW(nullptr), &renderer));
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();

  toast.Show(monitor, ToastKind::Success, L"已复制", L"1920 × 1080");
  EXPECT_TRUE(toast.iconColor() == xcap::tok::kOk);
  EXPECT_TRUE(toast.kind() == ToastKind::Success);

  toast.Show(monitor, ToastKind::Failed, L"复制失败", L"剪贴板被占用");
  EXPECT_TRUE(toast.iconColor() == xcap::tok::kDanger);
  EXPECT_TRUE(toast.kind() == ToastKind::Failed);
  EXPECT_TRUE(toast.IsVisible());
  EXPECT_TRUE(::IsWindowVisible(toast.hwnd()) != FALSE);
  toast.Hide();
}

TEST(toast_hide_makes_window_invisible) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());

  xcap::Toast toast;
  ASSERT_TRUE(toast.Create(::GetModuleHandleW(nullptr), &renderer));
  toast.Show(xcap::EnumerateMonitors().front(), ToastKind::Failed, L"保存失败", L"磁盘空间不足");
  EXPECT_TRUE(::IsWindowVisible(toast.hwnd()) != FALSE);

  toast.Hide();
  EXPECT_FALSE(toast.IsVisible());
  EXPECT_TRUE(!::IsWindowVisible(toast.hwnd()));
}

TEST(toast_stays_visible_until_duration_elapsed) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());

  ULONGLONG now = 1000;
  xcap::Toast toast;
  ASSERT_TRUE(toast.Create(::GetModuleHandleW(nullptr), &renderer));
  toast.SetClockForTest([&now]() { return now; });

  toast.Show(xcap::EnumerateMonitors().front(), ToastKind::Success, L"已复制", L"1920 × 1080");

  now += 2999;  // 差 1ms 未到点
  toast.Update();
  EXPECT_TRUE(toast.IsVisible());
  EXPECT_TRUE(::IsWindowVisible(toast.hwnd()) != FALSE);

  now += 1;  // 正好 3000ms
  toast.Update();
  EXPECT_FALSE(toast.IsVisible());
  EXPECT_TRUE(!::IsWindowVisible(toast.hwnd()));
}

TEST(toast_hover_does_not_pause_countdown) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());

  ULONGLONG now = 0;
  xcap::Toast toast;
  ASSERT_TRUE(toast.Create(::GetModuleHandleW(nullptr), &renderer));
  toast.SetClockForTest([&now]() { return now; });
  toast.Show(xcap::EnumerateMonitors().front(), ToastKind::Failed, L"复制失败", L"剪贴板被占用");

  // 纯通知：鼠标移入不移入都不影响计时
  ::SendMessageW(toast.hwnd(), WM_MOUSEMOVE, 0, MAKELPARAM(10, 10));
  ::SendMessageW(toast.hwnd(), WM_MOUSEHOVER, 0, MAKELPARAM(10, 10));
  now += xcap::tok::kToastDurationMs - 1;
  toast.Update();
  EXPECT_TRUE(toast.IsVisible());

  now += 1;
  toast.Update();
  EXPECT_FALSE(toast.IsVisible());
}

TEST(toast_new_show_replaces_previous) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());

  ULONGLONG now = 0;
  xcap::Toast toast;
  ASSERT_TRUE(toast.Create(::GetModuleHandleW(nullptr), &renderer));
  toast.SetClockForTest([&now]() { return now; });
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();

  toast.Show(monitor, ToastKind::Success, L"已复制", L"1920 × 1080");
  const HWND first = toast.hwnd();
  now += 2000;
  toast.Update();
  EXPECT_TRUE(toast.ProgressRatio() < 0.5f);

  // 第二条提示替换第一条：只保留最新文案，并重新计时
  toast.Show(monitor, ToastKind::Failed, L"保存失败", L"D:\\Pictures 不可写");
  EXPECT_EQ(first, toast.hwnd());  // 只有一条提示窗
  EXPECT_TRUE(toast.title() == L"保存失败");
  EXPECT_TRUE(toast.subtitle() == L"D:\\Pictures 不可写");
  EXPECT_TRUE(toast.kind() == ToastKind::Failed);
  EXPECT_NEAR(1.0, toast.ProgressRatio(), 0.001);

  now += 2999;  // 重新计时后仍是完整的 3s
  toast.Update();
  EXPECT_TRUE(toast.IsVisible());

  now += 1;
  toast.Update();
  EXPECT_FALSE(toast.IsVisible());
}

TEST(toast_progress_shrinks_with_elapsed_time) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());

  ULONGLONG now = 500;
  xcap::Toast toast;
  ASSERT_TRUE(toast.Create(::GetModuleHandleW(nullptr), &renderer));
  toast.SetClockForTest([&now]() { return now; });
  toast.Show(xcap::EnumerateMonitors().front(), ToastKind::Success, L"已复制", L"1920 × 1080");
  EXPECT_NEAR(1.0, toast.ProgressRatio(), 0.001);

  now += 1500;  // 走过一半
  toast.Update();
  EXPECT_NEAR(0.5, toast.ProgressRatio(), 0.01);

  now += 1000;  // 走过 2500/3000
  toast.Update();
  EXPECT_NEAR(1.0 / 6.0, toast.ProgressRatio(), 0.01);

  now += 500;
  toast.Update();
  EXPECT_NEAR(0.0, toast.ProgressRatio(), 0.001);
  EXPECT_FALSE(toast.IsVisible());
}
