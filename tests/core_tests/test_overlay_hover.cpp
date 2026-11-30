// 悬停高亮：命中计算接线、16ms 节流、拖拽态不抢高亮、桌面回退（T1.2c/T1.2d）
#include "TestRunner.h"
#include "LayoutArbiter.h"
#include "capture/DpiHelper.h"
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

LPARAM ToClientLParam(const xcap::Rect& monitorBounds, xcap::Point physical) {
  return MAKELPARAM(static_cast<short>(physical.x - monitorBounds.x),
                    static_cast<short>(physical.y - monitorBounds.y));
}

// 反复投递移动消息直到悬停结果与期望一致：
// 桌面上的真实鼠标也会产生 WM_MOUSEMOVE 并占用 16ms 节流窗口，
// 单次投递可能刚好被节流掉（测试进程无真实交互，但光标抖动照旧存在）。
bool WaitForHover(xcap::OverlayHost& host, HWND window, const xcap::Rect& monitor,
                  xcap::Point physical, const xcap::Rect& expected) {
  for (int attempt = 0; attempt < 40; ++attempt) {
    ::PostMessageW(window, WM_MOUSEMOVE, 0, ToClientLParam(monitor, physical));
    PumpOnce();
    if (host.hover() == expected) {
      return true;
    }
    ::Sleep(10);
  }
  return false;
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

  EXPECT_TRUE(WaitForHover(host, window, monitor, xcap::Point{target.x + 10, target.y + 10},
                           target));
  EXPECT_TRUE(hits >= 1);
  EXPECT_TRUE(changes >= 1);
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

  // 背靠背两次移动：16ms 节流内最多重算一次（真实鼠标消息可能已占用节流窗口）
  const int hitsBefore = hits;
  ::PostMessageW(window, WM_MOUSEMOVE, 0, ToClientLParam(monitor, xcap::Point{100, 100}));
  ::PostMessageW(window, WM_MOUSEMOVE, 0, ToClientLParam(monitor, xcap::Point{101, 100}));
  PumpOnce();
  EXPECT_TRUE(hits - hitsBefore <= 1);

  // 越过节流窗口后再移动才会再次重算
  ::Sleep(25);
  ::PostMessageW(window, WM_MOUSEMOVE, 0, ToClientLParam(monitor, xcap::Point{102, 100}));
  PumpOnce();
  EXPECT_TRUE(hits > hitsBefore);

  host.Hide();
  host.Destroy();
}

TEST(hover_over_desktop_selects_whole_desktop) {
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

  EXPECT_TRUE(WaitForHover(host, window, monitor, xcap::Point{300, 300}, target));

  onDesktop = true;
  // 悬停桌面＝选中整个虚拟桌面（含任务栏），不是"没有高亮"
  EXPECT_TRUE(WaitForHover(host, window, monitor, xcap::Point{310, 300},
                           xcap::VirtualDesktopBounds(host.monitors())));
  EXPECT_EQ(xcap::VirtualDesktopBounds(host.monitors()), host.windowAt(0)->displayRect());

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

  EXPECT_TRUE(WaitForHover(host, window, monitor, xcap::Point{300, 300}, target));
  const int hitsBeforeDrag = hits;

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

  ASSERT_TRUE(WaitForHover(host, window, monitor, xcap::Point{120, 240}, hit));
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
  EXPECT_TRUE(WaitForHover(host, window, monitor, xcap::Point{420, 280}, hit));
  EXPECT_EQ(hit, host.hover());
  EXPECT_EQ(hit, host.windowAt(0)->displayRect());

  host.Hide();
  host.Destroy();
}

TEST(overlay_show_clears_previous_selection_and_hover) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.Show());

  const xcap::Rect monitor = host.monitors().front().physicalBounds;
  host.SetSelection(xcap::Rect{monitor.x + 100, monitor.y + 100, 300, 200});
  host.SetHover(xcap::Rect{monitor.x + 50, monitor.y + 50, 200, 150});
  host.Hide();

  // 再次唤起：不能沿用上次的框选与高亮（选中目标由唤起瞬间的鼠标命中决定）
  ASSERT_TRUE(host.Show());
  EXPECT_TRUE(host.selection().Empty());
  EXPECT_TRUE(host.hover().Empty());
  EXPECT_TRUE(host.windowAt(0)->displayRect().Empty());

  host.Hide();
  host.Destroy();
}

TEST(refresh_hover_ignores_throttle_and_uses_cursor) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.Show());

  const xcap::Rect monitor = host.monitors().front().physicalBounds;
  const xcap::Rect target{monitor.x + 100, monitor.y + 100, 320, 240};
  xcap::Point lastPoint{-1, -1};
  int hits = 0;
  host.SetHitTest([target, &lastPoint, &hits](xcap::Point point) {
    lastPoint = point;
    ++hits;
    return xcap::WindowHit{target, false};
  });

  // 背靠背两次强制刷新都必须真正重算（唤起瞬间不能被 16ms 节流吞掉）
  host.RefreshHoverAt(xcap::Point{monitor.x + 120, monitor.y + 120});
  host.RefreshHoverAt(xcap::Point{monitor.x + 140, monitor.y + 140});
  EXPECT_EQ(2, hits);
  EXPECT_EQ(target, host.hover());

  // 按光标刷新：注入点应等于光标位置
  ::SetCursorPos(monitor.x + 260, monitor.y + 180);
  ASSERT_TRUE(host.RefreshHoverFromCursor());
  EXPECT_EQ(monitor.x + 260, lastPoint.x);
  EXPECT_EQ(monitor.y + 180, lastPoint.y);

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
  // 真实光标消息可能先占掉 16ms 节流窗口，这里同样用重试保证重算真的发生过
  for (int attempt = 0; attempt < 40 && host.lastHitTestMs() < 2; ++attempt) {
    ::Sleep(10);
    ::PostMessageW(window, WM_MOUSEMOVE, 0, ToClientLParam(monitor, xcap::Point{50, 50}));
    PumpOnce();
  }
  std::printf("    悬停重算耗时 %d ms\n", host.lastHitTestMs());
  EXPECT_TRUE(host.lastHitTestMs() >= 2);

  host.Hide();
  host.Destroy();
}
