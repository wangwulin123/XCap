#include "TestRunner.h"
#include "capture/MonitorManager.h"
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

// 把虚拟桌面物理坐标转成某块遮罩窗的客户区坐标
LPARAM ToClientLParam(const xcap::Rect& monitorBounds, xcap::Point physical) {
  const int x = physical.x - monitorBounds.x;
  const int y = physical.y - monitorBounds.y;
  return MAKELPARAM(static_cast<short>(x), static_cast<short>(y));
}

}  // namespace

TEST(drag_creates_normalized_selection) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.Show());
  PumpOnce();

  const xcap::Rect monitor = host.monitors().front().physicalBounds;
  const HWND window = host.windowAt(0)->hwnd();

  const xcap::Point start{monitor.x + 200, monitor.y + 150};
  const xcap::Point end{monitor.x + 500, monitor.y + 400};

  ::PostMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, ToClientLParam(monitor, start));
  PumpOnce();
  // 拖拽期间必须抓住鼠标，否则移出窗口就收不到后续消息
  EXPECT_TRUE(::GetCapture() == window);

  ::PostMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, ToClientLParam(monitor, end));
  PumpOnce();
  EXPECT_EQ(start.x, host.selection().x);
  EXPECT_EQ(start.y, host.selection().y);
  EXPECT_EQ(300, host.selection().w);
  EXPECT_EQ(250, host.selection().h);

  ::PostMessageW(window, WM_LBUTTONUP, 0, ToClientLParam(monitor, end));
  PumpOnce();
  EXPECT_TRUE(host.dragPhase() == xcap::OverlayHost::DragPhase::Decided);
  EXPECT_EQ(300, host.selection().w);
  EXPECT_EQ(250, host.selection().h);

  host.Hide();
  host.Destroy();
}

TEST(drag_reverse_direction_is_normalized) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.Show());
  PumpOnce();

  const xcap::Rect monitor = host.monitors().front().physicalBounds;
  const HWND window = host.windowAt(0)->hwnd();
  const xcap::Point topLeft{monitor.x + 100, monitor.y + 100};
  const xcap::Point bottomRight{monitor.x + 400, monitor.y + 350};

  // 从右下往左上拖
  ::PostMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, ToClientLParam(monitor, bottomRight));
  ::PostMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, ToClientLParam(monitor, topLeft));
  ::PostMessageW(window, WM_LBUTTONUP, 0, ToClientLParam(monitor, topLeft));
  PumpOnce();

  EXPECT_EQ(topLeft.x, host.selection().x);
  EXPECT_EQ(topLeft.y, host.selection().y);
  EXPECT_EQ(300, host.selection().w);
  EXPECT_EQ(250, host.selection().h);

  host.Hide();
  host.Destroy();
}

TEST(drag_below_threshold_reverts_silently) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.Show());
  PumpOnce();

  const xcap::Rect monitor = host.monitors().front().physicalBounds;
  const HWND window = host.windowAt(0)->hwnd();
  const xcap::Point start{monitor.x + 300, monitor.y + 300};
  const xcap::Point tiny{monitor.x + 302, monitor.y + 301};  // 2px

  ::PostMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, ToClientLParam(monitor, start));
  ::PostMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, ToClientLParam(monitor, tiny));
  ::PostMessageW(window, WM_LBUTTONUP, 0, ToClientLParam(monitor, tiny));
  PumpOnce();

  // 误触：静默回到悬停态，没有选区、没有决策态
  EXPECT_TRUE(host.dragPhase() == xcap::OverlayHost::DragPhase::None);
  EXPECT_TRUE(host.selection().Empty());
  EXPECT_TRUE(host.IsVisible());

  host.Hide();
  host.Destroy();
}

TEST(drag_selection_is_clipped_to_virtual_desktop) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.Show());
  PumpOnce();

  const xcap::Rect monitor = host.monitors().front().physicalBounds;
  const HWND window = host.windowAt(0)->hwnd();

  // 起点在屏内，终点拖到屏幕外很远
  const xcap::Point start{monitor.x + 50, monitor.y + 50};
  const xcap::Point farOutside{monitor.x + monitor.w + 5000, monitor.y + monitor.h + 5000};

  ::PostMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, ToClientLParam(monitor, start));
  ::PostMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, ToClientLParam(monitor, farOutside));
  ::PostMessageW(window, WM_LBUTTONUP, 0, ToClientLParam(monitor, farOutside));
  PumpOnce();

  // 选区必须被裁到虚拟桌面以内
  EXPECT_TRUE(host.selection().x >= monitor.x);
  EXPECT_TRUE(host.selection().y >= monitor.y);
  EXPECT_TRUE(host.selection().Right() <= monitor.Right());
  EXPECT_TRUE(host.selection().Bottom() <= monitor.Bottom());

  host.Hide();
  host.Destroy();
}

TEST(drag_deepens_dim_and_hides_float_bar) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.InitializeFloatBar(L"Ctrl Shift A"));
  ASSERT_TRUE(host.Show());
  PumpOnce();

  const xcap::Rect monitor = host.monitors().front().physicalBounds;
  const HWND window = host.windowAt(0)->hwnd();
  ASSERT_TRUE(host.floatBar() != nullptr);
  // 悬浮条不再由 Show 无条件显示：显隐由"悬停是否命中具体窗口"决定（验收问题 9）
  EXPECT_FALSE(host.floatBar()->IsVisible());

  // 悬停整块桌面（P01 默认态）→ 显示
  host.SetHitTest([](xcap::Point) {
    xcap::WindowHit hit;
    hit.isDesktop = true;
    return hit;
  });
  host.RefreshHoverAt(xcap::Point{monitor.x + 10, monitor.y + 10});
  PumpOnce();
  EXPECT_TRUE(host.floatBar()->IsVisible());

  // 悬停命中具体窗口（P02）→ 隐藏
  host.SetHitTest([monitor](xcap::Point) {
    xcap::WindowHit hit;
    hit.physicalRect = xcap::Rect{monitor.x + 600, monitor.y + 600, 300, 200};
    return hit;
  });
  host.RefreshHoverAt(xcap::Point{monitor.x + 650, monitor.y + 650});
  PumpOnce();
  EXPECT_FALSE(host.floatBar()->IsVisible());

  // 回到桌面悬停，再进拖拽态
  host.SetHitTest([](xcap::Point) {
    xcap::WindowHit hit;
    hit.isDesktop = true;
    return hit;
  });
  host.RefreshHoverAt(xcap::Point{monitor.x + 10, monitor.y + 10});
  PumpOnce();
  EXPECT_TRUE(host.floatBar()->IsVisible());

  ::PostMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON,
                 ToClientLParam(monitor, xcap::Point{monitor.x + 100, monitor.y + 100}));
  PumpOnce();
  EXPECT_NEAR(0.62f, host.dimAlpha(), 0.001f);       // 拖拽态加深
  EXPECT_FALSE(host.floatBar()->IsVisible());        // 拖拽时隐藏悬浮条

  ::PostMessageW(window, WM_MOUSEMOVE, MK_LBUTTON,
                 ToClientLParam(monitor, xcap::Point{monitor.x + 400, monitor.y + 350}));
  ::PostMessageW(window, WM_LBUTTONUP, 0,
                 ToClientLParam(monitor, xcap::Point{monitor.x + 400, monitor.y + 350}));
  PumpOnce();

  host.Hide();
  host.Destroy();
}

TEST(drag_reports_selection_changes) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.Show());
  PumpOnce();

  int updates = 0;
  xcap::Rect last;
  host.SetOnSelectionChanged([&updates, &last](const xcap::Rect& rect) {
    ++updates;
    last = rect;
  });

  const xcap::Rect monitor = host.monitors().front().physicalBounds;
  const HWND window = host.windowAt(0)->hwnd();
  const xcap::Point start{monitor.x + 120, monitor.y + 120};
  const xcap::Point mid{monitor.x + 220, monitor.y + 220};
  const xcap::Point end{monitor.x + 420, monitor.y + 320};

  ::PostMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, ToClientLParam(monitor, start));
  ::PostMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, ToClientLParam(monitor, mid));
  ::PostMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, ToClientLParam(monitor, end));
  ::PostMessageW(window, WM_LBUTTONUP, 0, ToClientLParam(monitor, end));
  PumpOnce();

  EXPECT_TRUE(updates >= 2);
  EXPECT_EQ(300, last.w);
  EXPECT_EQ(200, last.h);

  host.Hide();
  host.Destroy();
}

// 跨屏拖拽：起始屏接管后坐标连续（允许负客户区坐标），并裁在虚拟桌面内
TEST(drag_keeps_coordinates_continuous_when_leaving_start_monitor) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.Show());
  PumpOnce();

  const xcap::Rect monitor = host.monitors().front().physicalBounds;
  const HWND window = host.windowAt(0)->hwnd();
  const xcap::Point start{monitor.x + 100, monitor.y + 100};
  // 客户区负坐标＝指针移到起始屏左侧/上方（真实跨屏拖拽就是这样拿到消息的）
  const xcap::Point outside{monitor.x - 60, monitor.y - 40};

  ::PostMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, ToClientLParam(monitor, start));
  PumpOnce();
  EXPECT_TRUE(::GetCapture() == window);

  ::PostMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, ToClientLParam(monitor, outside));
  PumpOnce();

  // 期望＝两点归一后与虚拟桌面求交，坐标必须连续（不能因为负坐标而翻转/丢失）
  const xcap::Rect expected =
      xcap::Rect::FromPoints(start, outside).Intersect(xcap::VirtualDesktopBounds(host.monitors()));
  EXPECT_EQ(expected.x, host.selection().x);
  EXPECT_EQ(expected.y, host.selection().y);
  EXPECT_EQ(expected.w, host.selection().w);
  EXPECT_EQ(expected.h, host.selection().h);
  // 起始屏仍是锚定屏（单屏时必然如此；双屏切换由 AnchorMonitorIndex 单测覆盖）
  EXPECT_EQ(0, host.anchorMonitorIndex());
  ASSERT_TRUE(host.anchorMonitor() != nullptr);
  EXPECT_EQ(host.monitors().front().id, host.anchorMonitor()->id);

  ::PostMessageW(window, WM_LBUTTONUP, 0, ToClientLParam(monitor, outside));
  PumpOnce();
  EXPECT_TRUE(host.dragPhase() == xcap::OverlayHost::DragPhase::Decided);

  host.Hide();
  host.Destroy();
}
