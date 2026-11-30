// 应用控制器：启动序列、消息窗口、退出清理（实施计划 T0.7b，后续任务在此挂服务）
#pragma once

#include <windows.h>

#include <string>

#include "app/SingleInstance.h"
#include "app/TestChannel.h"
#include "capture/CaptureRouter.h"
#include "SessionController.h"
#include "infra/EventLoopWin.h"
#include "shell/HotkeyService.h"
#include "shell/TrayService.h"
#include "ui/OverlayHost.h"

namespace xcap {

class AppController {
 public:
  AppController() = default;
  ~AppController();

  AppController(const AppController&) = delete;
  AppController& operator=(const AppController&) = delete;

  // 创建隐藏消息窗口并完成基础初始化；返回 false 表示初始化失败
  bool Initialize(HINSTANCE instance, const std::wstring& commandLine);

  // 进入消息循环，退出码 0 表示正常退出
  int Run();

  // 请求退出（可从任意线程调用）
  void Quit();

  HWND messageWindow() const { return messageWindow_; }

 private:
  static LRESULT CALLBACK WindowProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);

  bool RegisterWindowClass();
  void DestroyMessageWindow();
  std::string HandleTestCommand(const std::string& command);

  HINSTANCE instance_ = nullptr;
  HWND messageWindow_ = nullptr;
  EventLoop loop_;
  TrayService tray_;
  HotkeyService hotkey_;
  CaptureRouter captureRouter_;
  OverlayHost overlayHost_;
  // 会话状态机：遮罩/悬停/框选/决策的迁移都走它，窗口层不再各自维护状态（T1.10）
  SessionController session_;
  bool pointerDown_ = false;
  TestChannel testChannel_;
  bool testMode_ = false;
  bool quitRequested_ = false;
};

}  // namespace xcap

