// 滚轮驱动（T2.1a/T2.1b）：区内拦截转发、区外放行、安装/卸载
#include "capture/ScrollDriver.h"
#include "app/AppMessages.h"
#include "TestRunner.h"

#include <windows.h>

#include <vector>

namespace {

// 目标窗口：记录收到的 WM_MOUSEWHEEL 次数与增量；同时兼做钩子投递的接收窗口
struct WheelSink {
  HWND hwnd = nullptr;
  int count = 0;
  int delta = 0;
  int posted = 0;      // 收到 kMsgLongShotWheel 的次数
  int postedDelta = 0;
  POINT postedPoint{};
};

std::vector<WheelSink*> g_sinks;

LRESULT CALLBACK SinkProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
  if (message == WM_MOUSEWHEEL) {
    for (WheelSink* sink : g_sinks) {
      if (sink != nullptr && sink->hwnd == hwnd) {
        ++sink->count;
        sink->delta += GET_WHEEL_DELTA_WPARAM(wParam);
      }
    }
    return 0;
  }
  if (message == xcap::kMsgLongShotWheel) {
    for (WheelSink* sink : g_sinks) {
      if (sink != nullptr && sink->hwnd == hwnd) {
        ++sink->posted;
        sink->postedDelta = static_cast<int>(static_cast<INT_PTR>(wParam));
        sink->postedPoint.x = static_cast<short>(LOWORD(lParam));
        sink->postedPoint.y = static_cast<short>(HIWORD(lParam));
      }
    }
    return 0;
  }
  return ::DefWindowProcW(hwnd, message, wParam, lParam);
}

// 建一个只收消息的离屏窗口（不需要可见）
HWND CreateSinkWindow(WheelSink* sink) {
  static bool registered = false;
  if (!registered) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &SinkProc;
    wc.hInstance = ::GetModuleHandleW(nullptr);
    wc.lpszClassName = L"XCap.TestWheelSink";
    ::RegisterClassExW(&wc);
    registered = true;
  }
  HWND hwnd = ::CreateWindowExW(0, L"XCap.TestWheelSink", L"sink", WS_POPUP, 0, 0, 10, 10,
                                nullptr, nullptr, ::GetModuleHandleW(nullptr), nullptr);
  sink->hwnd = hwnd;
  g_sinks.push_back(sink);
  return hwnd;
}

void PumpMessages(int rounds) {
  // PostMessage 是异步的：同线程窗口要抽一次消息队列才收到
  for (int i = 0; i < rounds; ++i) {
    MSG msg{};
    while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      ::TranslateMessage(&msg);
      ::DispatchMessageW(&msg);
    }
    ::Sleep(1);
  }
}

}  // namespace

TEST(scroll_driver_installs_and_uninstalls_hook) {
  xcap::ScrollDriver driver;
  EXPECT_FALSE(driver.installed());
  ASSERT_TRUE(driver.Install());
  EXPECT_TRUE(driver.installed());
  driver.Uninstall();
  EXPECT_FALSE(driver.installed());
}

TEST(scroll_driver_forwards_wheel_inside_capture_area) {
  WheelSink sink;
  HWND target = CreateSinkWindow(&sink);
  ASSERT_TRUE(target != nullptr);

  xcap::ScrollDriver driver;
  driver.SetCaptureArea(xcap::Rect{100, 100, 400, 300});
  driver.SetTargetWindow(target);
  bool inside = false;
  int reportedDelta = 0;
  driver.SetOnWheel([&](int delta, xcap::Point, bool inArea) {
    inside = inArea;
    reportedDelta = delta;
  });

  // 区内（200,200）：拦截 + 转发给目标窗
  EXPECT_TRUE(driver.HandleWheel(120, xcap::Point{200, 200}));
  EXPECT_TRUE(inside);
  EXPECT_EQ(120, reportedDelta);
  PumpMessages(5);
  EXPECT_EQ(1, sink.count);
  EXPECT_EQ(120, sink.delta);

  // 区外（50,50）：放行，不转发
  EXPECT_FALSE(driver.HandleWheel(120, xcap::Point{50, 50}));
  EXPECT_FALSE(inside);
  PumpMessages(5);
  EXPECT_EQ(1, sink.count);

  ::DestroyWindow(target);
  g_sinks.clear();
}

TEST(scroll_driver_posts_wheel_to_sink) {
  // 钩子回调只投递：验证 delta 与屏幕坐标（含负坐标）能原样交给 UI 线程
  WheelSink sink;
  HWND sinkWindow = CreateSinkWindow(&sink);
  ASSERT_TRUE(sinkWindow != nullptr);

  xcap::ScrollDriver driver;
  driver.SetWheelSink(sinkWindow, xcap::kMsgLongShotWheel);
  EXPECT_TRUE(driver.PostWheel(-120, xcap::Point{-1234, 567}));
  PumpMessages(5);
  EXPECT_EQ(1, sink.posted);
  EXPECT_EQ(-120, sink.postedDelta);
  EXPECT_EQ(-1234, sink.postedPoint.x);
  EXPECT_EQ(567, sink.postedPoint.y);

  // 没配置接收窗口时投递失败，回调据此按区外放行
  xcap::ScrollDriver bare;
  EXPECT_FALSE(bare.PostWheel(120, xcap::Point{0, 0}));

  ::DestroyWindow(sinkWindow);
  g_sinks.clear();
}

TEST(scroll_driver_does_not_forward_without_target) {
  xcap::ScrollDriver driver;
  driver.SetCaptureArea(xcap::Rect{0, 0, 100, 100});
  bool inside = false;
  driver.SetOnWheel([&](int, xcap::Point, bool inArea) { inside = inArea; });
  // 区内但没有目标窗口：仍然拦截（由会话层提示不支持），只是不转发
  EXPECT_TRUE(driver.HandleWheel(120, xcap::Point{50, 50}));
  EXPECT_TRUE(inside);
}

TEST(scroll_driver_uses_injectable_forwarder) {
  // 转发失败时的回退路径由调用方注入；这里验证失败会被如实上报且不影响拦截
  xcap::ScrollDriver driver;
  driver.SetCaptureArea(xcap::Rect{0, 0, 100, 100});
  driver.SetForwarder([](HWND, int, xcap::Point) { return false; });
  driver.SetTargetWindow(reinterpret_cast<HWND>(1));
  EXPECT_TRUE(driver.HandleWheel(-120, xcap::Point{10, 10}));
  EXPECT_FALSE(driver.lastForwardOk());
  driver.SetForwarder([](HWND, int, xcap::Point) { return true; });
  EXPECT_TRUE(driver.HandleWheel(-120, xcap::Point{10, 10}));
  EXPECT_TRUE(driver.lastForwardOk());
}
