// E2E 驱动：显式场景运行器（不进 ctest，由 scripts/e2e.ps1 调用）
//
// 用法：xcap_e2e --scenario=<名称>|all [--exe=path\to\XCap.exe] [--list]
// 输出：每条断言一行 [PASS]/[FAIL]，末尾汇总；有失败则进程退出码 1。
#include <windows.h>

#include <cstdio>
#include <string>

#include "TargetWindow.h"

namespace {

int g_failed = 0;
int g_passed = 0;

std::string ToNarrow(const std::wstring& text) {
  if (text.empty()) {
    return std::string();
  }
  const int length = ::WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                                           nullptr, 0, nullptr, nullptr);
  std::string out(static_cast<size_t>(length), '\0');
  ::WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), length,
                        nullptr, nullptr);
  return out;
}

void Check(bool condition, const char* name) {
  if (condition) {
    ++g_passed;
    std::printf("[PASS] %s\n", name);
  } else {
    ++g_failed;
    std::printf("[FAIL] %s\n", name);
  }
}

void SleepMs(int ms) { ::Sleep(static_cast<DWORD>(ms)); }

void PumpFor(int ms) {
  const DWORD deadline = ::GetTickCount() + static_cast<DWORD>(ms);
  MSG message{};
  while (::GetTickCount() < deadline) {
    while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
      ::TranslateMessage(&message);
      ::DispatchMessageW(&message);
    }
    SleepMs(5);
  }
}

void ScenarioTargetWindow() {
  xcap::TargetWindow target;
  xcap::TargetWindow::Options options;
  options.width = 640;
  options.height = 480;
  options.contentHeight = 2400;
  Check(target.Create(::GetModuleHandleW(nullptr), options, L"XCap E2E Target"), "目标窗口创建成功");
  PumpFor(120);
  Check(target.IsVisible(), "目标窗口可见");
  Check(target.scrollOffset() == 0, "初始滚动偏移为 0");

  ::PostMessageW(target.hwnd(), WM_MOUSEWHEEL, MAKEWPARAM(0, -WHEEL_DELTA), 0);
  PumpFor(60);
  Check(target.scrollOffset() == target.scrollStep(), "滚轮下滚后偏移 = 一个步长");

  ::PostMessageW(target.hwnd(), WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), 0);
  PumpFor(60);
  Check(target.scrollOffset() == 0, "滚轮上滚后回到 0");

  ::PostMessageW(target.hwnd(), WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA * 10), 0);
  PumpFor(60);
  Check(target.scrollOffset() == 0, "越界上滚被夹紧到 0");
}

struct Scenario {
  const wchar_t* name;
  void (*run)();
};

const Scenario kScenarios[] = {
    {L"target-window", ScenarioTargetWindow},
};

}  // namespace

int wmain(int argc, wchar_t** argv) {
  std::wstring scenario = L"all";
  for (int i = 1; i < argc; ++i) {
    const std::wstring argument = argv[i];
    if (argument.rfind(L"--scenario=", 0) == 0) {
      scenario = argument.substr(11);
    } else if (argument == L"--list") {
      for (const Scenario& item : kScenarios) {
        std::printf("%s\n", ToNarrow(item.name).c_str());
      }
      return 0;
    }
  }

  std::printf("== xcap_e2e scenario=%s ==\n", ToNarrow(scenario).c_str());
  for (const Scenario& item : kScenarios) {
    if (scenario != L"all" && scenario != item.name) {
      continue;
    }
    std::printf("-- %s\n", ToNarrow(item.name).c_str());
    item.run();
  }

  std::printf("== 通过 %d / 失败 %d ==\n", g_passed, g_failed);
  return g_failed == 0 ? 0 : 1;
}
