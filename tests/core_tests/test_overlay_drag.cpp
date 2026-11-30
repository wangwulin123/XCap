#include "TestRunner.h"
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
