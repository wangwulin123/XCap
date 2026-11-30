#include "TestRunner.h"
#include "app/AppMessages.h"
#include "shell/TrayService.h"

#include <windows.h>

namespace {

HINSTANCE TestInstance() { return ::GetModuleHandleW(nullptr); }

ATOM EnsureTestWindowClass() {
  static ATOM atom = 0;
  if (atom == 0) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = ::DefWindowProcW;
    wc.hInstance = TestInstance();
    wc.lpszClassName = L"XCap.Test.TrayHost";
    atom = ::RegisterClassExW(&wc);
  }
  return atom;
}

HWND CreateTestWindow() {
  EnsureTestWindowClass();
  return ::CreateWindowExW(0, L"XCap.Test.TrayHost", L"tray-host", WS_POPUP, 0, 0, 0, 0, nullptr,
                           nullptr, TestInstance(), nullptr);
}

}  // namespace

TEST(tray_service_create_and_remove) {
  HWND host = CreateTestWindow();
  ASSERT_TRUE(host != nullptr);

  xcap::TrayService tray;
  EXPECT_FALSE(tray.IsCreated());
  EXPECT_TRUE(tray.Create(host, xcap::kTrayIcon, xcap::kTrayIconId));
  EXPECT_TRUE(tray.IsCreated());

  tray.SetTooltip(L"XCap 截图");
  tray.Destroy();
  EXPECT_FALSE(tray.IsCreated());

  ::DestroyWindow(host);
}

TEST(tray_service_create_is_idempotent) {
  HWND host = CreateTestWindow();
  ASSERT_TRUE(host != nullptr);

  xcap::TrayService tray;
  ASSERT_TRUE(tray.Create(host, xcap::kTrayIcon, xcap::kTrayIconId));
  // 重复创建不应产生两个图标，也不应失败
  EXPECT_TRUE(tray.Create(host, xcap::kTrayIcon, xcap::kTrayIconId));
  tray.Destroy();

  ::DestroyWindow(host);
}

TEST(tray_service_broadcasts_taskbar_created) {
  // 资源管理器重启后必须能重新添加图标
  const UINT message = xcap::TrayService::TaskbarCreatedMessage();
  EXPECT_TRUE(message != 0);

  HWND host = CreateTestWindow();
  ASSERT_TRUE(host != nullptr);
  xcap::TrayService tray;
  ASSERT_TRUE(tray.Create(host, xcap::kTrayIcon, xcap::kTrayIconId));

  // 模拟资源管理器重启：先删除图标，再收到 TaskbarCreated 广播
  tray.Destroy();
  EXPECT_FALSE(tray.IsCreated());
  tray.RestoreAfterExplorerRestart();
  EXPECT_TRUE(tray.IsCreated());

  tray.Destroy();
  ::DestroyWindow(host);
}

TEST(tray_service_destroy_without_create_is_safe) {
  xcap::TrayService tray;
  tray.Destroy();
  tray.SetTooltip(L"x");
  EXPECT_FALSE(tray.IsCreated());
}
