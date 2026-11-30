// 悬停高亮：命中计算接线、16ms 节流、拖拽态不抢高亮、桌面回退（T1.2c/T1.2d）
#include "TestRunner.h"
#include "LayoutArbiter.h"
#include "capture/DpiHelper.h"
#include "ui/OverlayHost.h"

#include <windows.h>

namespace {

void PumpOnce() {
  MSG message{};
  while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
    ::TranslateMessage(&message);
    ::DispatchMessageW(&message);
  }
}

LPARAM ToClientLParam(const xcap::Rect& monitorBounds, xcap::Point physical) {
  return MAKELPARAM(static_cast<short>(physical.x - monitorBounds.x),
                    static_cast<short>(physical.y - monitorBounds.y));
}

}  // namespace

TEST(hover_highlights_window_under_cursor) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.Show());
  PumpOnce();

  const xcap::Rect monitor = host.monitors().front().physicalBounds;
  const HWND window = host.windowAt(0)->hwnd();
  const xcap::Rect target{monitor.x + 120, monitor.y + 100, 480, 320};
  int hits = 0;
  host.SetHitTest([target, &hits](xcap::Point) {
    ++hits;
    return xcap::WindowHit{target, false};
  });

  int changes = 0;
  xcap::Rect lastChanged;
  host.SetOnHoverChanged([&changes, &lastChanged](const xcap::Rect& rect) {
    ++changes;
    lastChanged = rect;
  });

  ::PostMessageW(window, WM_MOUSEMOVE, 0,
                 ToClientLParam(monitor, xcap::Point{target.x + 10, target.y + 10}));
  PumpOnce();

  EXPECT_EQ(1, hits);
  EXPECT_EQ(target, host.hover());
  EXPECT_EQ(1, changes);
  EXPECT_EQ(target, lastChanged);

  // 高亮必须同步到遮罩窗（挖洞+描边都读它）
  ASSERT_TRUE(host.windowAt(0) != nullptr);
  EXPECT_EQ(target, host.windowAt(0)->displayRect());

  host.Hide();
  host.Destroy();
}

TEST(hover_recompute_is_throttled) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.Show());
  PumpOnce();

  const xcap::Rect monitor = host.monitors().front().physicalBounds;
  const HWND window = host.windowAt(0)->hwnd();
  int hits = 0;
  host.SetHitTest([&hits](xcap::Point) {
    ++hits;
    return xcap::WindowHit{xcap::Rect{}, true};
  });

  // 背靠背两次移动：16ms 节流内只重算一次
  ::PostMessageW(window, WM_MOUSEMOVE, 0, ToClientLParam(monitor, xcap::Point{100, 100}));
  ::PostMessageW(window, WM_MOUSEMOVE, 0, ToClientLParam(monitor, xcap::Point{101, 100}));
  PumpOnce();
  EXPECT_EQ(1, hits);

  // 越过节流窗口后再移动才会再次重算
  ::Sleep(25);
  ::PostMessageW(window, WM_MOUSEMOVE, 0, ToClientLParam(monitor, xcap::Point{102, 100}));
  PumpOnce();
  EXPECT_EQ(2, hits);

  host.Hide();
  host.Destroy();
}

TEST(hover_over_desktop_clears_highlight) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.Show());
  PumpOnce();

  const xcap::Rect monitor = host.monitors().front().physicalBounds;
  const HWND window = host.windowAt(0)->hwnd();
  const xcap::Rect target{monitor.x + 200, monitor.y + 200, 300, 200};
  bool onDesktop = false;
  host.SetHitTest([target, &onDesktop](xcap::Point) {
    if (onDesktop) {
      return xcap::WindowHit{xcap::VirtualDesktopRect(), true};
    }
    return xcap::WindowHit{target, false};
  });

  ::PostMessageW(window, WM_MOUSEMOVE, 0, ToClientLParam(monitor, xcap::Point{300, 300}));
  PumpOnce();
  EXPECT_EQ(target, host.hover());

  onDesktop = true;
  ::Sleep(25);
  ::PostMessageW(window, WM_MOUSEMOVE, 0, ToClientLParam(monitor, xcap::Point{310, 300}));
  PumpOnce();
  // 悬停桌面＝没有高亮（整屏压暗），不能把桌面矩形当窗口框
  EXPECT_TRUE(host.hover().Empty());
  EXPECT_TRUE(host.windowAt(0)->displayRect().Empty());

  host.Hide();
  host.Destroy();
}

TEST(hover_is_suspended_while_dragging) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.Show());
  PumpOnce();

  const xcap::Rect monitor = host.monitors().front().physicalBounds;
  const HWND window = host.windowAt(0)->hwnd();
  const xcap::Rect target{monitor.x + 200, monitor.y + 200, 300, 200};
  int hits = 0;
  host.SetHitTest([target, &hits](xcap::Point) {
    ++hits;
    return xcap::WindowHit{target, false};
  });

  ::PostMessageW(window, WM_MOUSEMOVE, 0, ToClientLParam(monitor, xcap::Point{300, 300}));
  PumpOnce();
  const int hitsBeforeDrag = hits;
  EXPECT_EQ(target, host.hover());

  ::PostMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, ToClientLParam(monitor, xcap::Point{300, 300}));
  PumpOnce();
  // 按下即清空窗口高亮，改用实时框选区
  EXPECT_TRUE(host.hover().Empty());
  EXPECT_TRUE(::GetCapture() == window);

  ::Sleep(25);
  ::PostMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, ToClientLParam(monitor, xcap::Point{400, 350}));
  PumpOnce();
  // 拖拽中不做窗口命中重算
  EXPECT_EQ(hitsBeforeDrag, hits);
  EXPECT_FALSE(host.selection().Empty());

  ::PostMessageW(window, WM_LBUTTONUP, 0, ToClientLParam(monitor, xcap::Point{400, 350}));
  PumpOnce();
  host.Hide();
  host.Destroy();
}

TEST(hover_size_tag_follows_hit_rect) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.Show());
  PumpOnce();

  const xcap::Rect monitor = host.monitors().front().physicalBounds;
  const HWND window = host.windowAt(0)->hwnd();
  xcap::Rect hit{monitor.x + 100, monitor.y + 220, 320, 180};
  host.SetHitTest([&hit](xcap::Point) { return xcap::WindowHit{hit, false}; });

  ::PostMessageW(window, WM_MOUSEMOVE, 0, ToClientLParam(monitor, xcap::Point{120, 240}));
  PumpOnce();
  ASSERT_TRUE(host.windowAt(0)->displayRect() == hit);
  // 标签内容用物理像素数值，位置由布局仲裁按命中矩形求解（上方 6px、贴顶内移）
  const xcap::RectF selDip = xcap::PhysicalToDip(hit, host.monitors().front());
  xcap::LayoutInput in;
  in.sel = xcap::RectD{selDip.x, selDip.y, selDip.w, selDip.h};
  in.workArea = xcap::RectD{0.0, 0.0,
                            static_cast<double>(host.monitors().front().physicalWork.w),
                            static_cast<double>(host.monitors().front().physicalWork.h)};
  in.sizeTag = xcap::SizeD{96.0, xcap::tok::kSizeTagH};
  const xcap::LayoutOutput layout = xcap::Solve(in);
  EXPECT_NEAR(selDip.x, layout.sizeTagPos.x, 0.001);
  EXPECT_NEAR(selDip.y - xcap::tok::kSizeTagGap - xcap::tok::kSizeTagH, layout.sizeTagPos.y, 0.001);

  // 命中矩形变化后高亮与标签一起跟随
  hit = xcap::Rect{monitor.x + 400, monitor.y + 260, 280, 200};
  ::Sleep(25);
  ::PostMessageW(window, WM_MOUSEMOVE, 0, ToClientLParam(monitor, xcap::Point{420, 280}));
  PumpOnce();
  EXPECT_EQ(hit, host.hover());
  EXPECT_EQ(hit, host.windowAt(0)->displayRect());

  host.Hide();
  host.Destroy();
}

TEST(hover_reports_recompute_elapsed) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.Show());
  PumpOnce();

  const xcap::Rect monitor = host.monitors().front().physicalBounds;
  const HWND window = host.windowAt(0)->hwnd();
  host.SetHitTest([](xcap::Point) {
    ::Sleep(3);
    return xcap::WindowHit{xcap::Rect{0, 0, 100, 100}, false};
  });

  ::PostMessageW(window, WM_MOUSEMOVE, 0, ToClientLParam(monitor, xcap::Point{50, 50}));
  PumpOnce();
  std::printf("    悬停重算耗时 %d ms\n", host.lastHitTestMs());
  EXPECT_TRUE(host.lastHitTestMs() >= 2);

  host.Hide();
  host.Destroy();
}
