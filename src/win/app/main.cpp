#include <windows.h>

#include <string>

#include "app/AppController.h"
#include "app/SingleInstance.h"

namespace {

// 解析命令行：--test-mode 供 E2E 使用（T0.8 接入控制通道）
bool HasFlag(const std::wstring& commandLine, const wchar_t* flag) {
  return commandLine.find(flag) != std::wstring::npos;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR commandLineRaw, int) {
  const std::wstring commandLine = commandLineRaw != nullptr ? commandLineRaw : L"";

  xcap::SingleInstance single;
  if (!single.Acquire()) {
    // 已有实例：唤醒它并安静退出
    single.SignalPrimary();
    return 0;
  }

  xcap::AppController app;
  if (!app.Initialize(instance, commandLine)) {
    return 1;
  }
  (void)HasFlag(commandLine, L"--test-mode");
  return app.Run();
}
