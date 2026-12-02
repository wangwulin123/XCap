// E2E 进程管理：以 --test-mode 启动 XCap.exe，等待控制通道就绪，退出时确认已结束（实施计划 T0.8c）
#pragma once

#include <windows.h>

#include <string>

namespace xcap_e2e {

class AppProcess {
 public:
  AppProcess() = default;
  ~AppProcess();

  AppProcess(const AppProcess&) = delete;
  AppProcess& operator=(const AppProcess&) = delete;

  // 启动应用；exePath 为空时使用与 xcap_e2e 同目录的 XCap.exe
  // testMode=false 用于验证"真实启动路径"（启动不自动进遮罩、快捷键冲突弹窗），此时没有控制通道
  bool Launch(const std::wstring& exePath = std::wstring(), bool testMode = true);
  bool IsRunning() const;
  // 被测进程 id（用于按进程枚举窗口/Z 序断言）；未启动返回 0
  unsigned long pid() const;
  // 等待进程退出并返回退出码；超时返回 -1
  int WaitForExit(int timeoutMs);
  void Kill();

  static std::wstring DefaultExePath();

 private:
  PROCESS_INFORMATION process_{};
};

}  // namespace xcap_e2e
