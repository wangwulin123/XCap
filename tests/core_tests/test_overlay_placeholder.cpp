#include "TestRunner.h"
#include "ui/OverlayWindow.h"

#include <windows.h>

namespace {

void PumpOnce() {
  MSG message{};
  while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
    ::TranslateMessage(&message);
    ::DispatchMessageW(&message);
  }
}

}  // namespace

TEST(overlay_placeholder_created_hidden) {
  xcap::OverlayWindow overlay;
  ASSERT_TRUE(overlay.Create(::GetModuleHandleW(nullptr)));
  EXPECT_TRUE(overlay.hwnd() != nullptr);
  EXPECT_FALSE(overlay.IsVisible());
}

TEST(overlay_placeholder_covers_virtual_desktop) {
  xcap::OverlayWindow overlay;
  ASSERT_TRUE(overlay.Create(::GetModuleHandleW(nullptr)));
  overlay.Show();
  PumpOnce();
  EXPECT_TRUE(overlay.IsVisible());

  RECT bounds{};
  ::GetWindowRect(overlay.hwnd(), &bounds);
  EXPECT_EQ(::GetSystemMetrics(SM_XVIRTUALSCREEN), (int)bounds.left);
  EXPECT_EQ(::GetSystemMetrics(SM_YVIRTUALSCREEN), (int)bounds.top);
  EXPECT_EQ(::GetSystemMetrics(SM_CXVIRTUALSCREEN), (int)(bounds.right - bounds.left));
  EXPECT_EQ(::GetSystemMetrics(SM_CYVIRTUALSCREEN), (int)(bounds.bottom - bounds.top));

  overlay.Hide();
}

TEST(overlay_placeholder_escape_dismisses) {
  xcap::OverlayWindow overlay;
  ASSERT_TRUE(overlay.Create(::GetModuleHandleW(nullptr)));
  int dismissed = 0;
  overlay.SetOnDismiss([&dismissed]() { ++dismissed; });
  overlay.Show();
  PumpOnce();

  ::PostMessageW(overlay.hwnd(), WM_KEYDOWN, VK_ESCAPE, 0);
  PumpOnce();
  EXPECT_FALSE(overlay.IsVisible());
  EXPECT_EQ(1, dismissed);
}

TEST(overlay_placeholder_hide_is_idempotent) {
  xcap::OverlayWindow overlay;
  ASSERT_TRUE(overlay.Create(::GetModuleHandleW(nullptr)));
  overlay.Hide();
  EXPECT_FALSE(overlay.IsVisible());
  overlay.Show();
  PumpOnce();
  overlay.Hide();
  overlay.Hide();
  EXPECT_FALSE(overlay.IsVisible());
}
