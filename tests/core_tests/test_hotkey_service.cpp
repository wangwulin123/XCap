#include "TestRunner.h"
#include "shell/HotkeyService.h"

#include <windows.h>

namespace {

ATOM EnsureHotkeyHostClass() {
  static ATOM atom = 0;
  if (atom == 0) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = ::DefWindowProcW;
    wc.hInstance = ::GetModuleHandleW(nullptr);
    wc.lpszClassName = L"XCap.Test.HotkeyHost";
    atom = ::RegisterClassExW(&wc);
  }
  return atom;
}

HWND CreateHostWindow() {
  EnsureHotkeyHostClass();
  return ::CreateWindowExW(0, L"XCap.Test.HotkeyHost", L"hotkey-host", WS_POPUP, 0, 0, 0, 0, nullptr,
                           nullptr, ::GetModuleHandleW(nullptr), nullptr);
}

}  // namespace

TEST(hotkey_register_and_unregister) {
  HWND host = CreateHostWindow();
  ASSERT_TRUE(host != nullptr);

  xcap::HotkeyService hotkey;
  ASSERT_TRUE(hotkey.Initialize(host, 101));
  EXPECT_FALSE(hotkey.IsRegistered());

  const xcap::Result<void> result =
      hotkey.Register(xcap::kModControl | xcap::kModShift, static_cast<UINT>('K'));
  EXPECT_TRUE(result.IsOk());
  EXPECT_TRUE(hotkey.IsRegistered());

  hotkey.Unregister();
  EXPECT_FALSE(hotkey.IsRegistered());

  ::DestroyWindow(host);
}

TEST(hotkey_conflict_reports_specific_error) {
  HWND hostA = CreateHostWindow();
  HWND hostB = CreateHostWindow();
  ASSERT_TRUE(hostA != nullptr);
  ASSERT_TRUE(hostB != nullptr);

  xcap::HotkeyService first;
  ASSERT_TRUE(first.Initialize(hostA, 102));
  ASSERT_TRUE(first.Register(xcap::kModControl | xcap::kModAlt, static_cast<UINT>('J')).IsOk());

  xcap::HotkeyService second;
  ASSERT_TRUE(second.Initialize(hostB, 103));
  const xcap::Result<void> conflict =
      second.Register(xcap::kModControl | xcap::kModAlt, static_cast<UINT>('J'));
  EXPECT_TRUE(conflict.IsErr());
  EXPECT_TRUE(conflict.error() == xcap::ErrorCode::HotkeyConflict);
  EXPECT_FALSE(second.IsRegistered());

  first.Unregister();
  ::DestroyWindow(hostA);
  ::DestroyWindow(hostB);
}

TEST(hotkey_released_after_unregister_allows_other_owner) {
  HWND hostA = CreateHostWindow();
  HWND hostB = CreateHostWindow();
  ASSERT_TRUE(hostA != nullptr);
  ASSERT_TRUE(hostB != nullptr);

  xcap::HotkeyService first;
  ASSERT_TRUE(first.Initialize(hostA, 104));
  ASSERT_TRUE(first.Register(xcap::kModControl | xcap::kModShift, static_cast<UINT>('L')).IsOk());

  xcap::HotkeyService second;
  ASSERT_TRUE(second.Initialize(hostB, 105));
  EXPECT_TRUE(second.Register(xcap::kModControl | xcap::kModShift, static_cast<UINT>('L')).IsErr());

  first.Unregister();
  EXPECT_TRUE(second.Register(xcap::kModControl | xcap::kModShift, static_cast<UINT>('L')).IsOk());
  second.Unregister();

  ::DestroyWindow(hostA);
  ::DestroyWindow(hostB);
}

TEST(hotkey_dispatch_raises_callback) {
  HWND host = CreateHostWindow();
  ASSERT_TRUE(host != nullptr);

  xcap::HotkeyService hotkey;
  ASSERT_TRUE(hotkey.Initialize(host, 106));
  int pressed = 0;
  hotkey.SetOnPressed([&pressed]() { ++pressed; });

  ASSERT_TRUE(hotkey.Register(xcap::kModControl | xcap::kModShift, static_cast<UINT>('M')).IsOk());
  EXPECT_TRUE(hotkey.HandleMessage(WM_HOTKEY, 106));
  EXPECT_EQ(1, pressed);
  EXPECT_FALSE(hotkey.HandleMessage(WM_HOTKEY, 999));
  EXPECT_EQ(1, pressed);

  hotkey.Unregister();
  ::DestroyWindow(host);
}

TEST(hotkey_initialize_requires_window) {
  xcap::HotkeyService hotkey;
  EXPECT_FALSE(hotkey.Initialize(nullptr, 107));
}
