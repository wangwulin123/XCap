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

// 试注册成功：换组合后旧组合被释放，新组合立即生效
TEST(hotkey_try_register_switches_on_success) {
  HWND hostA = CreateHostWindow();
  HWND hostB = CreateHostWindow();
  ASSERT_TRUE(hostA != nullptr);
  ASSERT_TRUE(hostB != nullptr);

  xcap::HotkeyService first;
  ASSERT_TRUE(first.Initialize(hostA, 108));
  ASSERT_TRUE(first.Register(xcap::kModControl | xcap::kModAlt, static_cast<UINT>('N')).IsOk());

  xcap::HotkeyService other;
  ASSERT_TRUE(other.Initialize(hostB, 109));

  const xcap::Result<void> switched =
      first.TryRegister(xcap::kModControl | xcap::kModAlt, static_cast<UINT>('P'));
  EXPECT_TRUE(switched.IsOk());
  EXPECT_TRUE(first.IsRegistered());
  EXPECT_EQ(static_cast<UINT>('P'), first.virtualKey());

  // 旧组合 N 已经交出去，别的实例能拿到
  EXPECT_TRUE(other.Register(xcap::kModControl | xcap::kModAlt, static_cast<UINT>('N')).IsOk());
  other.Unregister();
  first.Unregister();
  ::DestroyWindow(hostA);
  ::DestroyWindow(hostB);
}

// 试注册失败：回滚到旧组合，旧组合仍被本实例占着
TEST(hotkey_try_register_rolls_back_on_conflict) {
  HWND hostA = CreateHostWindow();
  HWND hostB = CreateHostWindow();
  HWND hostC = CreateHostWindow();
  ASSERT_TRUE(hostA != nullptr && hostB != nullptr && hostC != nullptr);

  xcap::HotkeyService first;
  ASSERT_TRUE(first.Initialize(hostA, 110));
  ASSERT_TRUE(first.Register(xcap::kModControl | xcap::kModAlt, static_cast<UINT>('Q')).IsOk());

  xcap::HotkeyService blocker;
  ASSERT_TRUE(blocker.Initialize(hostB, 111));
  ASSERT_TRUE(blocker.Register(xcap::kModControl | xcap::kModAlt, static_cast<UINT>('R')).IsOk());

  const xcap::Result<void> attempt =
      first.TryRegister(xcap::kModControl | xcap::kModAlt, static_cast<UINT>('R'));
  EXPECT_TRUE(attempt.IsErr());
  EXPECT_TRUE(attempt.error() == xcap::ErrorCode::HotkeyConflict);
  EXPECT_TRUE(first.IsRegistered());
  EXPECT_EQ(static_cast<UINT>('Q'), first.virtualKey());

  // 旧组合仍在 first 手里：第三个实例抢不到
  xcap::HotkeyService third;
  ASSERT_TRUE(third.Initialize(hostC, 112));
  EXPECT_TRUE(third.Register(xcap::kModControl | xcap::kModAlt, static_cast<UINT>('Q')).IsErr());

  blocker.Unregister();
  first.Unregister();
  ::DestroyWindow(hostA);
  ::DestroyWindow(hostB);
  ::DestroyWindow(hostC);
}

TEST(hotkey_initialize_requires_window) {
  xcap::HotkeyService hotkey;
  EXPECT_FALSE(hotkey.Initialize(nullptr, 107));
}
