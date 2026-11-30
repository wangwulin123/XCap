#include "TestRunner.h"
#include "ui/OverlayHost.h"

#include <windows.h>

#include <vector>

namespace {

void PumpOnce() {
  MSG message{};
  while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
    ::TranslateMessage(&message);
    ::DispatchMessageW(&message);
  }
}

bool AnyOverlayVisible(const std::vector<HWND>& handles) {
  for (HWND handle : handles) {
    if (::IsWindowVisible(handle)) {
      return true;
    }
  }
  return false;
}

}  // namespace

TEST(overlay_host_creates_one_window_per_monitor) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);

  EXPECT_EQ(host.monitors().size(), host.windowCount());
  EXPECT_TRUE(host.windowCount() >= 1);
  EXPECT_FALSE(host.IsVisible());

  for (size_t i = 0; i < host.windowCount(); ++i) {
    EXPECT_TRUE(host.windowAt(i) != nullptr);
    EXPECT_TRUE(host.windowAt(i)->hwnd() != nullptr);
  }
  host.Destroy();
}

TEST(overlay_host_show_covers_each_monitor) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);

  const ULONGLONG start = ::GetTickCount64();
  EXPECT_TRUE(host.Show());
  const ULONGLONG elapsed = ::GetTickCount64() - start;
  PumpOnce();
  EXPECT_TRUE(host.IsVisible());
  EXPECT_TRUE(elapsed <= 300);  // 唤起 ≤300ms

  for (size_t i = 0; i < host.windowCount(); ++i) {
    const xcap::OverlayWindow* window = host.windowAt(i);
    ASSERT_TRUE(window != nullptr);
    EXPECT_TRUE(::IsWindowVisible(window->hwnd()));

    RECT bounds{};
    ::GetWindowRect(window->hwnd(), &bounds);
    EXPECT_EQ(window->monitor().physicalBounds.x, static_cast<int>(bounds.left));
    EXPECT_EQ(window->monitor().physicalBounds.y, static_cast<int>(bounds.top));
    EXPECT_EQ(window->monitor().physicalBounds.w, static_cast<int>(bounds.right - bounds.left));
    EXPECT_EQ(window->monitor().physicalBounds.h, static_cast<int>(bounds.bottom - bounds.top));
  }

  host.Hide();
  PumpOnce();
  EXPECT_FALSE(host.IsVisible());
}

TEST(overlay_host_escape_dismisses_every_window) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  int dismissed = 0;
  host.SetOnDismiss([&dismissed]() { ++dismissed; });

  ASSERT_TRUE(host.Show());
  PumpOnce();

  std::vector<HWND> handles;
  for (size_t i = 0; i < host.windowCount(); ++i) {
    handles.push_back(host.windowAt(i)->hwnd());
  }

  ::PostMessageW(handles.front(), WM_KEYDOWN, VK_ESCAPE, 0);
  PumpOnce();
  EXPECT_EQ(1, dismissed);
  EXPECT_FALSE(host.IsVisible());
  EXPECT_FALSE(AnyOverlayVisible(handles));
}

TEST(overlay_host_rebuild_recreates_windows) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  const size_t before = host.windowCount();
  const HWND firstBefore = host.windowAt(0) != nullptr ? host.windowAt(0)->hwnd() : nullptr;

  host.Rebuild();
  EXPECT_EQ(before, host.windowCount());
  const HWND firstAfter = host.windowAt(0) != nullptr ? host.windowAt(0)->hwnd() : nullptr;
  EXPECT_TRUE(firstBefore != firstAfter);  // 旧窗销毁、新窗建立
  host.Destroy();
}

TEST(overlay_host_destroy_releases_windows) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  ASSERT_TRUE(host.Show());
  PumpOnce();

  std::vector<HWND> handles;
  for (size_t i = 0; i < host.windowCount(); ++i) {
    handles.push_back(host.windowAt(i)->hwnd());
  }

  host.Destroy();
  EXPECT_EQ((size_t)0, host.windowCount());
  EXPECT_FALSE(host.IsVisible());
  for (HWND handle : handles) {
    EXPECT_TRUE(::IsWindow(handle) == FALSE);
  }
}

TEST(overlay_host_selection_broadcasts_to_windows) {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);

  const xcap::Rect selection{100, 100, 200, 150};
  host.SetSelection(selection);
  for (size_t i = 0; i < host.windowCount(); ++i) {
    EXPECT_EQ(selection, host.windowAt(i)->selection());
  }
  host.Destroy();
}
