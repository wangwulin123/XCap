#include "TestRunner.h"
#include "TrayToggle.h"
#include "app/AppController.h"
#include "app/AppMessages.h"
#include "infra/EventLoopWin.h"

#include <windows.h>

TEST(event_loop_pump_without_messages_keeps_running) {
  xcap::EventLoop loop;
  EXPECT_TRUE(loop.Pump());
}

TEST(event_loop_quit_stops_pump) {
  xcap::EventLoop loop;
  ::PostThreadMessageW(::GetCurrentThreadId(), WM_QUIT, 0, 0);
  EXPECT_FALSE(loop.Pump());
}

TEST(event_loop_wait_returns_event_reason) {
  xcap::EventLoop loop;
  HANDLE event = ::CreateEventW(nullptr, FALSE, FALSE, nullptr);
  ASSERT_TRUE(event != nullptr);

  EXPECT_TRUE(loop.Wait(event, 0) == xcap::WakeReason::Timeout);

  ::SetEvent(event);
  EXPECT_TRUE(loop.Wait(event, 1000) == xcap::WakeReason::Event);

  ::CloseHandle(event);
}

TEST(event_loop_wait_returns_message_reason) {
  xcap::EventLoop loop;
  HANDLE event = ::CreateEventW(nullptr, FALSE, FALSE, nullptr);
  ::PostThreadMessageW(::GetCurrentThreadId(), WM_APP + 99, 0, 0);
  EXPECT_TRUE(loop.Wait(event, 1000) == xcap::WakeReason::Message);
  loop.Pump();
  ::CloseHandle(event);
}

TEST(app_controller_creates_hidden_message_window) {
  xcap::AppController app;
  ASSERT_TRUE(app.Initialize(::GetModuleHandleW(nullptr), L""));
  const HWND window = ::FindWindowW(xcap::kMessageWindowClass, xcap::kAppWindowTitle);
  EXPECT_TRUE(window != nullptr);
  EXPECT_TRUE(::IsWindowVisible(window) == FALSE);

  app.Quit();
  EXPECT_EQ(0, app.Run());
  EXPECT_TRUE(::FindWindowW(xcap::kMessageWindowClass, xcap::kAppWindowTitle) == nullptr);
}

TEST(app_controller_quit_is_idempotent) {
  xcap::AppController app;
  ASSERT_TRUE(app.Initialize(::GetModuleHandleW(nullptr), L""));
  app.Quit();
  app.Quit();
  EXPECT_EQ(0, app.Run());
}

// 托盘图标点击（C-69/C-71）：走真实消息路径。
// 一次物理点击会送来多条回调 → 连发两条只算一次；隔开时间再点才收起
TEST(app_controller_tray_icon_click_toggles_menu) {
  xcap::AppController app;
  // --test-mode：启动即进遮罩的行为关掉，测试只关心托盘消息路径
  ASSERT_TRUE(app.Initialize(::GetModuleHandleW(nullptr), L"--test-mode"));
  const HWND window = app.messageWindow();
  ASSERT_TRUE(window != nullptr);
  EXPECT_FALSE(app.trayMenuVisible());

  // 左键/右键/溢出区在 NOTIFYICON_VERSION_4 下都会落到这几个回调值上，这里用 WM_CONTEXTMENU
  const LPARAM callback = MAKELPARAM(WM_CONTEXTMENU, 0);
  ::SendMessageW(window, xcap::kTrayIcon, xcap::kTrayIconId, callback);
  EXPECT_TRUE(app.trayMenuVisible());
  // 同一次点击的重复回调：不能把刚弹出来的菜单又收起来（验收反馈的"闪一下就没了"）
  ::SendMessageW(window, xcap::kTrayIcon, xcap::kTrayIconId, callback);
  EXPECT_TRUE(app.trayMenuVisible());

  // 隔开去重窗再点：真正的第二次点击 → 收起
  ::Sleep(xcap::kTrayClickDebounceMs + 60);
  ::SendMessageW(window, xcap::kTrayIcon, xcap::kTrayIconId, callback);
  EXPECT_FALSE(app.trayMenuVisible());

  // 再隔开一段时间：重新弹出
  ::Sleep(xcap::kTrayToggleGuardMs + 60);
  ::SendMessageW(window, xcap::kTrayIcon, xcap::kTrayIconId, callback);
  EXPECT_TRUE(app.trayMenuVisible());

  app.Quit();
  EXPECT_EQ(0, app.Run());
}
