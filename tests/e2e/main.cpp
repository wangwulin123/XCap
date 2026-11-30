// E2E 驱动：显式场景运行器（不进 ctest，由 scripts/e2e.ps1 调用）
//
// 用法：xcap_e2e --scenario=<名称>|all [--exe=path\to\XCap.exe] [--list]
// 输出：每条断言一行 [PASS]/[FAIL]，末尾汇总；有失败则进程退出码 1。
#include <windows.h>

#include <cstdio>
#include <string>

#include "AppProcess.h"
#include "PipeClient.h"
#include "PixelDiff.h"
#include "TargetWindow.h"

namespace {

int g_failed = 0;
int g_passed = 0;
std::wstring g_exePath;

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

// 应用冒烟：连续启动/退出 3 次，验证控制通道、退出码与无残留进程
void ScenarioAppSmoke() {  for (int round = 1; round <= 3; ++round) {
    xcap_e2e::AppProcess app;
    Check(app.Launch(g_exePath), "应用启动成功");
    Check(xcap_e2e::PipeClient::WaitUntilReady(5000), "控制通道就绪");
    Check(xcap_e2e::PipeClient::Send("ping") == "pong\n", "ping 返回 pong");
    const std::string state = xcap_e2e::PipeClient::Send("state");
    Check(state.rfind("state=", 0) == 0, "state 返回状态文本");
    Check(xcap_e2e::PipeClient::Send("quit") == "ok\n", "quit 被接受");
    const int exitCode = app.WaitForExit(5000);
    Check(exitCode == 0, "进程正常退出（退出码 0）");
    Check(!app.IsRunning(), "进程已结束，无残留");
    if (round < 3) {
      Check(xcap_e2e::PipeClient::Send("ping", 300).empty(), "上轮退出后通道已释放");
    }
  }
}

// 像素比对工具自检：相同图 0 差异、改 1 像素能检出、尺寸不一致能报错、差异图可存档
void ScenarioPixelDiff() {
  xcap_e2e::Bitmap left(64, 32, 0xFF204060u);
  xcap_e2e::Bitmap right = left;
  xcap_e2e::DiffResult same = xcap_e2e::Compare(left, right);
  Check(!same.sizeMismatch, "同尺寸不报尺寸不一致");
  Check(same.identical, "相同位图判定为 0 差异");
  Check(same.differingPixels == 0, "相同位图差异像素数为 0");

  right.Set(17, 9, 0xFF112233u);
  xcap_e2e::DiffResult changed = xcap_e2e::Compare(left, right);
  Check(!changed.identical, "改 1 像素后判定为有差异");
  Check(changed.differingPixels == 1, "差异像素数恰为 1");
  Check(changed.firstDiffX == 17 && changed.firstDiffY == 9, "差异坐标定位正确");

  xcap_e2e::Bitmap narrower(32, 32, 0xFF000000u);
  xcap_e2e::DiffResult mismatch = xcap_e2e::Compare(left, narrower);
  Check(mismatch.sizeMismatch, "尺寸不一致被识别");

  wchar_t tempPath[MAX_PATH] = {};
  ::GetTempPathW(MAX_PATH, tempPath);
  const std::wstring diffPath = std::wstring(tempPath) + L"xcap-e2e-diff.bmp";
  Check(xcap_e2e::SaveBmp(diffPath, changed.diffImage), "差异图可写入 BMP");
  ::DeleteFileW(diffPath.c_str());
}

const Scenario kScenarios[] = {
    {L"target-window", ScenarioTargetWindow},
    {L"app-smoke", ScenarioAppSmoke},
    {L"pixel-diff", ScenarioPixelDiff},
};

}  // namespace

int wmain(int argc, wchar_t** argv) {
  std::wstring scenario = L"all";
  for (int i = 1; i < argc; ++i) {
    const std::wstring argument = argv[i];
    if (argument.rfind(L"--scenario=", 0) == 0) {
      scenario = argument.substr(11);
    } else if (argument.rfind(L"--exe=", 0) == 0) {
      g_exePath = argument.substr(6);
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
