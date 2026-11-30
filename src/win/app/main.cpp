#include <windows.h>

#include <string>

#include "app/AppController.h"
#include "app/SingleInstance.h"
#include "infra/Log.h"
#include "infra/PathsWin.h"

namespace {

// 解析命令行：--test-mode 供 E2E 使用（T0.8 接入控制通道）
bool HasFlag(const std::wstring& commandLine, const wchar_t* flag) {
  return commandLine.find(flag) != std::wstring::npos;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR commandLineRaw, int) {
  const std::wstring commandLine = commandLineRaw != nullptr ? commandLineRaw : L"";

  // 日志最先起来：启动阶段任何一步失败都要能在文件里留下痕迹（T0.9）
  const std::wstring logDir = xcap::EnsureLogsDirectory();
  const bool loggingReady = xcap::InitializeLogging(logDir);
#ifdef NDEBUG
  constexpr const char* kBuild = "Release";
#else
  constexpr const char* kBuild = "Debug";
#endif
  SPDLOG_INFO("XCap 启动 pid={} 配置={} 命令行={}", ::GetCurrentProcessId(), kBuild,
              xcap::ToUtf8(commandLine));
  if (loggingReady) {
    SPDLOG_INFO("日志文件 {}", xcap::ToUtf8(xcap::LogFilePath()));
  } else {
    SPDLOG_WARN("日志文件不可用，日志目录={}", xcap::ToUtf8(logDir));
  }

  xcap::SingleInstance single;
  if (!single.Acquire()) {
    // 已有实例：唤醒它并安静退出
    SPDLOG_INFO("已有实例在运行，唤醒后退出");
    single.SignalPrimary();
    xcap::ShutdownLogging();
    return 0;
  }

  xcap::AppController app;
  if (!app.Initialize(instance, commandLine)) {
    SPDLOG_ERROR("初始化失败，进程退出");
    xcap::ShutdownLogging();
    return 1;
  }
  (void)HasFlag(commandLine, L"--test-mode");
  SPDLOG_INFO("进入消息循环");
  const int exitCode = app.Run();
  SPDLOG_INFO("XCap 退出 code={}", exitCode);
  xcap::ShutdownLogging();
  return exitCode;
}
