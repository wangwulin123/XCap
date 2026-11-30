// E2E 驱动：显式场景运行器（不进 ctest，由 scripts/e2e.ps1 调用）
//
// 用法：xcap_e2e --scenario=<名称>|all [--exe=path\to\XCap.exe] [--list]
// 输出：每条断言一行 [PASS]/[FAIL]，末尾汇总；有失败则进程退出码 1。
#include <windows.h>

#include <cmath>
#include <cstdio>
#include <string>

#include "AppProcess.h"
#include "PipeClient.h"
#include "PixelDiff.h"
#include "TargetWindow.h"
#include "capture/CaptureRouter.h"
#include "capture/MonitorManager.h"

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

// 抓屏：整屏尺寸＝物理分辨率、内容与目标窗口一致、单帧耗时 ≤60ms
void ScenarioCapture() {
  xcap::TargetWindow target;
  xcap::TargetWindow::Options options;
  options.width = 480;
  options.height = 360;
  options.contentHeight = 360;
  Check(target.Create(::GetModuleHandleW(nullptr), options, L"XCap Capture Target"),
        "抓屏目标窗口创建成功");
  // 抓屏抓的是屏幕真实内容，目标窗口必须在最前面且完成绘制
  ::SetWindowPos(target.hwnd(), HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
  ::SetForegroundWindow(target.hwnd());
  PumpFor(400);

  // 只抓客户区（避开标题栏与边框），这样首条色带就在顶部
  RECT clientRect{};
  ::GetClientRect(target.hwnd(), &clientRect);
  POINT origin{clientRect.left, clientRect.top};
  ::ClientToScreen(target.hwnd(), &origin);
  const xcap::Rect physicalRect{static_cast<int>(origin.x), static_cast<int>(origin.y),
                                static_cast<int>(clientRect.right - clientRect.left),
                                static_cast<int>(clientRect.bottom - clientRect.top)};

  xcap::CaptureRouter router;
  Check(std::string(router.backendName()) == "gdi", "默认抓屏后端为 GDI");

  const ULONGLONG start = ::GetTickCount64();
  const xcap::Result<xcap::CapturedScreen> captured = router.capture().CaptureRect(physicalRect);
  const ULONGLONG elapsed = ::GetTickCount64() - start;

  Check(captured.IsOk(), "抓取目标窗口区域成功");
  if (captured.IsOk()) {
    const xcap::CapturedScreen& screen = captured.value();
    Check(screen.bitmap.width == physicalRect.w && screen.bitmap.height == physicalRect.h,
          "抓屏尺寸等于请求的物理尺寸");
    Check(screen.physicalRect == physicalRect, "抓屏记录的区域与请求一致");

    // 目标窗口顶部第一条色带是固定红色 RGB(232,62,62) → 抓到的像素应与之吻合（容差 ±2）
    const uint32_t pixel = screen.bitmap.At(physicalRect.w / 2, 4);
    const int b = static_cast<int>(pixel & 0xFF);
    const int g = static_cast<int>((pixel >> 8) & 0xFF);
    const int r = static_cast<int>((pixel >> 16) & 0xFF);
    std::printf("    取样像素 RGB(%d,%d,%d) A=%d\n", r, g, b,
                static_cast<int>((pixel >> 24) & 0xFF));
    Check(std::abs(r - 232) <= 2 && std::abs(g - 62) <= 2 && std::abs(b - 62) <= 2,
          "抓屏像素与目标窗口内容一致");
    Check(((pixel >> 24) & 0xFF) == 0xFF, "抓屏像素为不透明");
  }

  std::printf("    单帧耗时 %llu ms\n", static_cast<unsigned long long>(elapsed));
  Check(elapsed <= 60, "单帧抓取耗时 ≤60ms");

  // 整屏抓取：尺寸必须等于该屏物理分辨率，且单帧耗时 ≤60ms（D2 止损门禁）
  const std::vector<xcap::MonitorInfo> monitors = xcap::EnumerateMonitors();
  if (!monitors.empty()) {
    const xcap::MonitorInfo& primary = monitors.front();
    // 连抓 3 次：首次含 DIB 分配开销，稳态值才是门禁依据
    ULONGLONG best = 0;
    xcap::Result<xcap::CapturedScreen> full = xcap::Err<xcap::CapturedScreen>(xcap::ErrorCode::Unknown);
    for (int i = 0; i < 3; ++i) {
      const ULONGLONG fullStart = ::GetTickCount64();
      full = router.capture().CaptureScreen(primary.physicalBounds);
      const ULONGLONG fullElapsed = ::GetTickCount64() - fullStart;
      if (i == 0 || fullElapsed < best) {
        best = fullElapsed;
      }
      std::printf("    整屏第 %d 次耗时 %llu ms\n", i + 1, static_cast<unsigned long long>(fullElapsed));
    }
    Check(full.IsOk(), "整屏抓取成功");
    if (full.IsOk()) {
      Check(full.value().bitmap.width == primary.physicalBounds.w &&
                full.value().bitmap.height == primary.physicalBounds.h,
            "整屏抓取尺寸等于物理分辨率");
    }
    std::printf("    整屏最快单帧 %llu ms（%dx%d）\n", static_cast<unsigned long long>(best),
                primary.physicalBounds.w, primary.physicalBounds.h);
    Check(best <= 60, "整屏单帧抓取耗时 ≤60ms");
  } else {
    Check(false, "至少枚举到一块显示器");
  }
}

const Scenario kScenarios[] = {
    {L"target-window", ScenarioTargetWindow},
    {L"app-smoke", ScenarioAppSmoke},
    {L"pixel-diff", ScenarioPixelDiff},
    {L"capture", ScenarioCapture},
};
}  // namespace

int wmain(int argc, wchar_t** argv) {
  // E2E 驱动必须与产品同为 PerMonitorV2，否则 150% 下窗口/抓屏坐标会被系统虚拟化
  ::SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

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

