#include "TestRunner.h"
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
