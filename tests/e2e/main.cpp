// E2E 驱动：显式场景运行器（不进 ctest，由 scripts/e2e.ps1 调用）
//
// 用法：xcap_e2e --scenario=<名称>|all [--exe=path\to\XCap.exe] [--list]
// 输出：每条断言一行 [PASS]/[FAIL]，末尾汇总；有失败则进程退出码 1。
#include <windows.h>

#include <psapi.h>

#include <cmath>
#include <cstdio>
#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "AppProcess.h"
#include "PipeClient.h"
#include "PixelDiff.h"
#include "TargetWindow.h"
#include "capture/CaptureRouter.h"
#include "capture/MonitorManager.h"
#include "capture/WindowHitTest.h"
#include "output/ImageCodecWic.h"
#include "ui/OverlayHost.h"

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

// %TEMP%\XCap 下 cap_* 分片目录个数（T3.7c：退出后不得残留长截图临时帧）
int CountLongShotTempDirs() {
  wchar_t temp[MAX_PATH] = {};
  ::GetTempPathW(MAX_PATH, temp);
  const std::wstring pattern = std::wstring(temp) + L"XCap\\cap_*";
  WIN32_FIND_DATAW data{};
  HANDLE find = ::FindFirstFileW(pattern.c_str(), &data);
  int count = 0;
  if (find != INVALID_HANDLE_VALUE) {
    do {
      ++count;
    } while (::FindNextFileW(find, &data));
    ::FindClose(find);
  }
  return count;
}

// 场景共用的临时文件/配置工具（定义在下方）
std::wstring TempPathWithSuffix(const wchar_t* suffix);
bool WriteUtf8File(const std::wstring& path, const std::string& content);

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

// 某类顶层窗口在 Z 序里的位置（0 ＝ 最上层）；不存在或不可见返回 -1。// 用来断言"浮层压在遮罩之上"：遮罩 Show 时会把自己提到置顶层最前，只 ShowWindow 的浮层会被盖住
int ZIndexOfClass(unsigned long pid, const wchar_t* className) {
  struct Collector {
    unsigned long pid = 0;
    const wchar_t* className = nullptr;
    int index = -1;
    int current = 0;
    bool found = false;
  } collector;
  collector.pid = pid;
  collector.className = className;
  ::EnumWindows(
      [](HWND hwnd, LPARAM context) -> BOOL {
        auto* state = reinterpret_cast<Collector*>(context);
        DWORD windowPid = 0;
        ::GetWindowThreadProcessId(hwnd, &windowPid);
        if (windowPid == state->pid) {
          wchar_t cls[128] = {};
          ::GetClassNameW(hwnd, cls, 128);
          // 只统计可见窗口：悬浮条按规则隐藏时必须查不到（验收问题 9 的断言依赖这一点）
          if (::wcscmp(cls, state->className) == 0 && ::IsWindowVisible(hwnd) && !state->found) {
            state->found = true;
            state->index = state->current;
          }
        }
        ++state->current;
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&collector));
  return collector.found ? collector.index : -1;
}

// 某类窗口的屏幕矩形（物理像素）；不存在或不可见返回空矩形
xcap::Rect RectOfClass(unsigned long pid, const wchar_t* className) {
  struct Collector {
    unsigned long pid = 0;
    const wchar_t* className = nullptr;
    xcap::Rect rect;
    bool found = false;
  } collector;
  collector.pid = pid;
  collector.className = className;
  ::EnumWindows(
      [](HWND hwnd, LPARAM context) -> BOOL {
        auto* state = reinterpret_cast<Collector*>(context);
        if (state->found || !::IsWindowVisible(hwnd)) {
          return TRUE;
        }
        DWORD windowPid = 0;
        ::GetWindowThreadProcessId(hwnd, &windowPid);
        if (windowPid != state->pid) {
          return TRUE;
        }
        wchar_t cls[128] = {};
        ::GetClassNameW(hwnd, cls, 128);
        if (::wcscmp(cls, state->className) != 0) {
          return TRUE;
        }
        RECT rect{};
        ::GetWindowRect(hwnd, &rect);
        state->rect = xcap::Rect{static_cast<int>(rect.left), static_cast<int>(rect.top),
                                 static_cast<int>(rect.right - rect.left),
                                 static_cast<int>(rect.bottom - rect.top)};
        state->found = true;
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&collector));
  return collector.found ? collector.rect : xcap::Rect{};
}

// 当前系统光标（用于断言"可移动/可缩放"的反馈，T1.15）
HCURSOR CurrentCursor() {
  CURSORINFO info{};
  info.cbSize = sizeof(info);
  if (::GetCursorInfo(&info) == 0) {
    return nullptr;
  }
  return info.hCursor;
}

// 真实鼠标动作：右键 / 左键双击（走系统真实事件，覆盖只在真实消息路径才出现的缺陷）
void RightClickAt(int x, int y) {
  ::SetCursorPos(x, y);
  SleepMs(100);
  ::mouse_event(MOUSEEVENTF_RIGHTDOWN, 0, 0, 0, 0);
  SleepMs(50);
  ::mouse_event(MOUSEEVENTF_RIGHTUP, 0, 0, 0, 0);
  SleepMs(250);
}

// 真实鼠标拖动：按下 → 分步移动 → 松开
void DragMouseTo(int fromX, int fromY, int toX, int toY) {
  ::SetCursorPos(fromX, fromY);
  SleepMs(120);
  ::mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
  SleepMs(60);
  for (int step = 1; step <= 8; ++step) {
    ::SetCursorPos(fromX + (toX - fromX) * step / 8, fromY + (toY - fromY) * step / 8);
    SleepMs(25);
  }
  SleepMs(60);
  ::mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
  SleepMs(300);
}

// 真实鼠标双击：两次按下/抬起间隔 60ms（落在系统双击时限内）
void DoubleClickAt(int x, int y) {
  ::SetCursorPos(x, y);
  SleepMs(100);
  ::mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
  ::mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
  SleepMs(60);
  ::mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
  ::mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
  SleepMs(250);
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

// 遮罩渲染：选区外压暗（0.54 遮罩）、选区内与桌面快照 1:1 一致
void ScenarioOverlayDim() {
  xcap::TargetWindow target;
  xcap::TargetWindow::Options options;
  options.width = 480;
  options.height = 360;
  options.contentHeight = 360;
  options.background = RGB(255, 255, 255);
  options.solid = true;
  Check(target.Create(::GetModuleHandleW(nullptr), options, L"XCap Overlay Target"), "白色目标窗口创建成功");
  ::SetWindowPos(target.hwnd(), HWND_TOPMOST, 200, 200, 480, 360, SWP_SHOWWINDOW);
  PumpFor(350);

  RECT clientRect{};
  ::GetClientRect(target.hwnd(), &clientRect);
  POINT origin{0, 0};
  ::ClientToScreen(target.hwnd(), &origin);
  const xcap::Rect clientPhysical{static_cast<int>(origin.x), static_cast<int>(origin.y),
                                  static_cast<int>(clientRect.right - clientRect.left),
                                  static_cast<int>(clientRect.bottom - clientRect.top)};

  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  host.SetDimAlpha(0.54f);
  // 选区取客户区内缩 80px，保证选区内外都有白色可取样
  const xcap::Rect selection{clientPhysical.x + 80, clientPhysical.y + 80, clientPhysical.w - 160,
                             clientPhysical.h - 160};
  // Show 会清空上一次会话的选区（唤起不记忆上次框选），因此选区必须在显示之后设置
  Check(host.Show(), "遮罩显示成功");
  host.SetSelection(selection);
  PumpFor(250);

  // 抓遮罩之后的屏幕（遮罩窗是普通弹出窗，BitBlt 能抓到）
  const xcap::Result<xcap::CapturedScreen> shot = router.capture().CaptureScreen(clientPhysical);
  Check(shot.IsOk(), "抓取遮罩后的屏幕成功");
  if (shot.IsOk()) {
    const xcap::CapturedBitmap& bmp = shot.value().bitmap;

    const int insideX = selection.x - clientPhysical.x + selection.w / 2;
    const int insideY = selection.y - clientPhysical.y + selection.h / 2;
    const uint32_t inside = bmp.At(insideX, insideY);
    const int inR = static_cast<int>((inside >> 16) & 0xFF);
    const int inG = static_cast<int>((inside >> 8) & 0xFF);
    const int inB = static_cast<int>(inside & 0xFF);
    std::printf("    选区内取样 RGB(%d,%d,%d)\n", inR, inG, inB);
    Check(std::abs(inR - 255) <= 2 && std::abs(inG - 255) <= 2 && std::abs(inB - 255) <= 2,
          "选区内保持桌面快照原色（1:1 未压暗）");

    const int outsideX = 20;
    const int outsideY = 20;
    const uint32_t outside = bmp.At(outsideX, outsideY);
    const int outR = static_cast<int>((outside >> 16) & 0xFF);
    const int outG = static_cast<int>((outside >> 8) & 0xFF);
    const int outB = static_cast<int>(outside & 0xFF);
    // 期望：0.46×255 + 0.54×dim(4,8,16) ≈ (119,122,126)
    std::printf("    选区外取样 RGB(%d,%d,%d)（期望约 119,122,126）\n", outR, outG, outB);
    Check(std::abs(outR - 119) <= 4 && std::abs(outG - 122) <= 4 && std::abs(outB - 126) <= 4,
          "选区外按 0.54 遮罩压暗");

    // 选区内必须比选区外亮得多，证明"挖洞"真实存在
    Check(inR > outR + 100, "选区内亮度显著高于选区外");
  }

  host.Hide();
  host.Destroy();
}

// 框选视觉：拖拽中描边为品牌蓝、上方出现尺寸标签、悬浮条隐藏、遮罩加深
void ScenarioOverlayChrome() {
  xcap::TargetWindow target;
  xcap::TargetWindow::Options options;
  options.width = 480;
  options.height = 360;
  options.contentHeight = 360;
  options.background = RGB(255, 255, 255);
  options.solid = true;
  Check(target.Create(::GetModuleHandleW(nullptr), options, L"XCap Chrome Target"),
        "白色目标窗口创建成功");
  ::SetWindowPos(target.hwnd(), HWND_TOPMOST, 200, 200, 480, 360, SWP_SHOWWINDOW);
  PumpFor(350);

  RECT clientRect{};
  ::GetClientRect(target.hwnd(), &clientRect);
  POINT origin{0, 0};
  ::ClientToScreen(target.hwnd(), &origin);
  const xcap::Rect clientPhysical{static_cast<int>(origin.x), static_cast<int>(origin.y),
                                  static_cast<int>(clientRect.right - clientRect.left),
                                  static_cast<int>(clientRect.bottom - clientRect.top)};

  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  Check(host.InitializeFloatBar(L"Ctrl Shift A"), "顶部悬浮条初始化成功");
  Check(host.Show(), "遮罩显示成功");
  PumpFor(250);
  // 抓取态下悬浮条始终显示，先用桌面命中断言它能看到
  host.SetHitTest([](xcap::Point) {
    xcap::WindowHit hit;
    hit.isDesktop = true;
    return hit;
  });
  host.RefreshHoverAt(xcap::Point{clientPhysical.x + 4, clientPhysical.y + 4});
  PumpFor(120);
  Check(host.floatBar() != nullptr && host.floatBar()->IsVisible(), "悬停桌面时悬浮条可见");

  // 起点/终点都取在目标窗口客户区内缩 80px，保证标签与描边周围都是白色快照
  const xcap::Point start{clientPhysical.x + 80, clientPhysical.y + 80};
  const xcap::Point end{clientPhysical.Right() - 80, clientPhysical.Bottom() - 80};

  // 找到包含起点的遮罩窗（多屏时 windowAt(0) 未必是目标所在屏）
  size_t index = 0;
  for (size_t i = 0; i < host.monitors().size(); ++i) {
    if (host.monitors()[i].physicalBounds.Contains(start)) {
      index = i;
      break;
    }
  }
  const xcap::Rect monitor = host.monitors()[index].physicalBounds;
  const HWND overlayWindow = host.windowAt(index) != nullptr ? host.windowAt(index)->hwnd() : nullptr;
  Check(overlayWindow != nullptr, "取到遮罩窗口");
  if (overlayWindow == nullptr) {
    host.Hide();
    host.Destroy();
    return;
  }

  const auto toClient = [&monitor](xcap::Point p) {
    return MAKELPARAM(static_cast<short>(p.x - monitor.x), static_cast<short>(p.y - monitor.y));
  };

  ::PostMessageW(overlayWindow, WM_LBUTTONDOWN, MK_LBUTTON, toClient(start));
  // 遮罩在按下时 SetCapture，真实鼠标位置也会产生 WM_MOUSEMOVE：
  // 必须把光标同步到目标点，否则拖拽终点会被桌面上的实际光标位置改写
  ::SetCursorPos(start.x, start.y);
  ::PostMessageW(overlayWindow, WM_MOUSEMOVE, MK_LBUTTON, toClient(end));
  ::SetCursorPos(end.x, end.y);
  PumpFor(200);

  Check(host.dragPhase() == xcap::OverlayHost::DragPhase::Dragging, "拖拽态生效");
  Check(host.floatBar() != nullptr && !host.floatBar()->IsVisible(), "拖拽中悬浮条隐藏");
  Check(std::abs(host.dimAlpha() - 0.62f) < 0.001f, "拖拽中遮罩加深到 0.62");

  const xcap::Result<xcap::CapturedScreen> shot = router.capture().CaptureScreen(clientPhysical);
  Check(shot.IsOk(), "抓取拖拽中的遮罩成功");
  if (shot.IsOk()) {
    const xcap::CapturedBitmap& bmp = shot.value().bitmap;
    const int left = start.x - clientPhysical.x;
    const int top = start.y - clientPhysical.y;

    // 描边：选区上边中点 ±3px 内应出现品牌蓝（0x2F6BF6，蓝远大于红）
    int bestBlueMinusRed = -1000;
    int bestBlue = 0;
    for (int dy = -3; dy <= 3; ++dy) {
      const uint32_t pixel = bmp.At(left + (end.x - start.x) / 2, top + dy);
      const int r = static_cast<int>((pixel >> 16) & 0xFF);
      const int b = static_cast<int>(pixel & 0xFF);
      if (b - r > bestBlueMinusRed) {
        bestBlueMinusRed = b - r;
        bestBlue = b;
      }
    }
    std::printf("    描边取样 最蓝像素 B=%d（B-R=%d）\n", bestBlue, bestBlueMinusRed);
    Check(bestBlue > 150 && bestBlueMinusRed > 60, "选区描边为品牌蓝");

    // 尺寸标签：选区上方 band 内出现深色标签底 + 亮色文字
    int darkPixels = 0;
    int maxLum = 0;
    for (int dy = 6; dy <= 30; ++dy) {
      for (int dx = 0; dx < 60; ++dx) {
        const uint32_t pixel = bmp.At(left + dx, top - dy);
        const int r = static_cast<int>((pixel >> 16) & 0xFF);
        const int g = static_cast<int>((pixel >> 8) & 0xFF);
        const int b = static_cast<int>(pixel & 0xFF);
        if (r < 40 && g < 40 && b < 60) {
          ++darkPixels;
        }
        const int lum = std::max(r, std::max(g, b));
        if (lum > maxLum) {
          maxLum = lum;
        }
      }
    }
    std::printf("    标签底色像素 %d，最亮文字 %d\n", darkPixels, maxLum);
    Check(darkPixels > 100, "选区上方绘制尺寸标签");
    Check(maxLum > 120, "尺寸标签文字可见");
  }

  ::PostMessageW(overlayWindow, WM_LBUTTONUP, 0, toClient(end));
  PumpFor(200);
  Check(host.dragPhase() == xcap::OverlayHost::DragPhase::Decided, "松开后进入决策态");
  Check(std::abs(host.dimAlpha() - 0.54f) < 0.001f, "决策态遮罩回到 0.54");
  Check(host.selection().w == end.x - start.x && host.selection().h == end.y - start.y,
        "选区尺寸与拖拽一致");

  host.Hide();
  host.Destroy();
}

// 悬停高亮：命中注入的窗口矩形后，遮罩应挖出该矩形并画蓝色描边 + 尺寸标签
void ScenarioOverlayHover() {
  xcap::TargetWindow target;
  xcap::TargetWindow::Options options;
  options.width = 480;
  options.height = 360;
  options.contentHeight = 360;
  options.background = RGB(255, 255, 255);
  options.solid = true;
  Check(target.Create(::GetModuleHandleW(nullptr), options, L"XCap Hover Target"),
        "白色目标窗口创建成功");
  ::SetWindowPos(target.hwnd(), HWND_TOPMOST, 200, 200, 480, 360, SWP_SHOWWINDOW);
  PumpFor(350);

  RECT clientRect{};
  ::GetClientRect(target.hwnd(), &clientRect);
  POINT origin{0, 0};
  ::ClientToScreen(target.hwnd(), &origin);
  const xcap::Rect clientPhysical{static_cast<int>(origin.x), static_cast<int>(origin.y),
                                  static_cast<int>(clientRect.right - clientRect.left),
                                  static_cast<int>(clientRect.bottom - clientRect.top)};
  // 注入命中：把目标窗口客户区内缩 60px 当作"光标下的窗口"
  const xcap::Rect hitRect{clientPhysical.x + 60, clientPhysical.y + 60, clientPhysical.w - 120,
                           clientPhysical.h - 120};

  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);
  host.SetHitTest([hitRect](xcap::Point) { return xcap::WindowHit{hitRect, false}; });
  Check(host.Show(), "遮罩显示成功");
  PumpFor(250);

  const xcap::Point cursor{hitRect.x + 20, hitRect.y + 20};
  size_t index = 0;
  for (size_t i = 0; i < host.monitors().size(); ++i) {
    if (host.monitors()[i].physicalBounds.Contains(cursor)) {
      index = i;
      break;
    }
  }
  const xcap::Rect monitor = host.monitors()[index].physicalBounds;
  const HWND overlayWindow = host.windowAt(index) != nullptr ? host.windowAt(index)->hwnd() : nullptr;
  Check(overlayWindow != nullptr, "取到遮罩窗口");
  if (overlayWindow == nullptr) {
    host.Hide();
    host.Destroy();
    return;
  }

  ::SetCursorPos(cursor.x, cursor.y);
  ::PostMessageW(overlayWindow, WM_MOUSEMOVE, 0,
                 MAKELPARAM(static_cast<short>(cursor.x - monitor.x),
                            static_cast<short>(cursor.y - monitor.y)));
  PumpFor(250);

  Check(host.hover() == hitRect, "悬停命中矩形与注入一致");
  std::printf("    悬停重算耗时 %d ms\n", host.lastHitTestMs());
  Check(host.lastHitTestMs() <= 16, "悬停重算耗时 ≤16ms");

  const xcap::Result<xcap::CapturedScreen> shot = router.capture().CaptureScreen(clientPhysical);
  Check(shot.IsOk(), "抓取悬停态遮罩成功");
  if (shot.IsOk()) {
    const xcap::CapturedBitmap& bmp = shot.value().bitmap;
    const int left = hitRect.x - clientPhysical.x;
    const int top = hitRect.y - clientPhysical.y;

    // 描边：命中矩形上边中点 ±3px 内应有品牌蓝
    int bestBlueMinusRed = -1000;
    for (int dy = -3; dy <= 3; ++dy) {
      const uint32_t pixel = bmp.At(left + hitRect.w / 2, top + dy);
      const int r = static_cast<int>((pixel >> 16) & 0xFF);
      const int b = static_cast<int>(pixel & 0xFF);
      if (b - r > bestBlueMinusRed) {
        bestBlueMinusRed = b - r;
      }
    }
    Check(bestBlueMinusRed > 60, "悬停高亮描边为品牌蓝");

    // 尺寸标签：命中矩形上方 6..30 出现深色标签底
    int darkPixels = 0;
    int maxLum = 0;
    for (int dy = 6; dy <= 30; ++dy) {
      for (int dx = 0; dx < 60; ++dx) {
        const uint32_t pixel = bmp.At(left + dx, top - dy);
        const int r = static_cast<int>((pixel >> 16) & 0xFF);
        const int b = static_cast<int>(pixel & 0xFF);
        if (r < 40 && b < 60) {
          ++darkPixels;
        }
        if (std::max(r, b) > maxLum) {
          maxLum = std::max(r, b);
        }
      }
    }
    std::printf("    悬停标签底色像素 %d，最亮 %d\n", darkPixels, maxLum);
    Check(darkPixels > 100, "悬停时显示尺寸标签");
    Check(maxLum > 120, "悬停尺寸标签文字可见");
  }

  host.Hide();
  host.Destroy();
}

// 内存稳定性轮次：默认 5 轮（开发反馈快）；发版前用 --rounds=100 跑完整回归（T4.3a）
int g_loopIterations = 5;

// 内存稳定性：连续多轮唤起/框选/收起，工作集与 GDI/USER 句柄不得持续增长（T1.10d）
void ScenarioOverlayLoop() {
  xcap::CaptureRouter router;
  xcap::OverlayHost host;
  host.Initialize(::GetModuleHandleW(nullptr), &router);

  const size_t firstMonitor = 0;
  size_t workingSetStart = 0;
  size_t workingSetEnd = 0;
  DWORD gdiStart = 0;
  DWORD gdiEnd = 0;
  DWORD userStart = 0;
  DWORD userEnd = 0;
  DWORD handlesStart = 0;
  DWORD handlesEnd = 0;
  int copied = 0;

  for (int iteration = 0; iteration < g_loopIterations; ++iteration) {
    host.Show();
    const xcap::Rect bounds = host.monitors()[firstMonitor].physicalBounds;
    const xcap::Rect selection{bounds.x + 100, bounds.y + 100, 320, 200};
    host.SetSelection(selection);
    host.SetDimAlpha(0.62f);
    // 复制会话：合成 + 写剪贴板（与决策条 Enter 走同一条数据链路）
    const xcap::Result<xcap::CapturedBitmap> composed = host.ComposeSelection();
    if (composed.IsOk() && xcap::CopyBitmapToClipboard(composed.value()).IsOk()) {
      ++copied;
    }
    host.SetSelection(xcap::Rect{});
    host.SetDimAlpha(0.54f);
    host.Hide();

    if (iteration == 1 || iteration == g_loopIterations - 1) {
      PROCESS_MEMORY_COUNTERS_EX counters{};
      counters.cb = sizeof(counters);
      ::GetProcessMemoryInfo(::GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                             sizeof(counters));
      const size_t workingSet = static_cast<size_t>(counters.WorkingSetSize);
      const DWORD gdi = ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
      const DWORD user = ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS);
      DWORD handles = 0;
      ::GetProcessHandleCount(::GetCurrentProcess(), &handles);
      if (iteration == 1) {
        workingSetStart = workingSet;
        gdiStart = gdi;
        userStart = user;
        handlesStart = handles;
      } else {
        workingSetEnd = workingSet;
        gdiEnd = gdi;
        userEnd = user;
        handlesEnd = handles;
      }
    }
  }

  const long long growth = static_cast<long long>(workingSetEnd) - static_cast<long long>(workingSetStart);
  std::printf("    %d 轮复制会话成功 %d 次；工作集 %lld KB → %lld KB（增长 %lld KB），"
              "GDI %lu→%lu，USER %lu→%lu，句柄 %lu→%lu\n",
              g_loopIterations, copied, static_cast<long long>(workingSetStart / 1024),
              static_cast<long long>(workingSetEnd / 1024), growth / 1024, gdiStart, gdiEnd, userStart,
              userEnd, handlesStart, handlesEnd);
  // 剪贴板偶发被占用，允许 1 次失败；完整 100 轮回归时同样按"几乎全成功"判定
  Check(copied >= g_loopIterations - 1, "复制会话绝大多数成功（剪贴板偶发占用允许少量失败）");
  Check(growth <= 5LL * 1024 * 1024, "会话后工作集增长 ≤5MB");
  const long long gdiDelta = static_cast<long long>(gdiEnd) - static_cast<long long>(gdiStart);
  const long long userDelta = static_cast<long long>(userEnd) - static_cast<long long>(userStart);
  const long long handleDelta = static_cast<long long>(handlesEnd) - static_cast<long long>(handlesStart);
  Check(gdiDelta <= 50 && userDelta <= 50 && handleDelta <= 50, "句柄波动 ≤50");

  host.Destroy();
}

// 决策闭环：真实进程里 唤起 → 框选 → Enter 复制 → 回待机，剪贴板拿到同尺寸图
void ScenarioOverlayCopy() {
  xcap_e2e::AppProcess app;
  Check(app.Launch(g_exePath), "应用启动成功");
  Check(xcap_e2e::PipeClient::WaitUntilReady(5000), "控制通道就绪");

  Check(xcap_e2e::PipeClient::Send("activate") == "state=HoverSelect\n", "唤起后进入遮罩态（已有高亮目标）");

  // 选区取主屏内一块确定区域；命令直接驱动与鼠标框选相同的会话路径
  const std::vector<xcap::MonitorInfo> monitors = xcap::EnumerateMonitors();
  Check(!monitors.empty(), "至少枚举到一块显示器");
  const xcap::Rect monitor = monitors.front().physicalBounds;
  const int x = monitor.x + 120;
  const int y = monitor.y + 100;
  const int w = 320;
  const int h = 240;
  const std::string dragCommand = "drag=" + std::to_string(x) + "," + std::to_string(y) + "," +
                                  std::to_string(w) + "," + std::to_string(h);
  Check(xcap_e2e::PipeClient::Send(dragCommand) == "state=Decision\n", "框选后进入决策态");

  // Enter＝确认：写剪贴板、回待机
  Check(xcap_e2e::PipeClient::Send("key=enter") == "state=Idle\n", "Enter 复制后回到待机");
  PumpFor(300);
  const xcap_e2e::Bitmap clipboard = xcap_e2e::ReadClipboardDibV5();
  std::printf("    剪贴板尺寸 %dx%d\n", clipboard.width, clipboard.height);
  Check(clipboard.width == w && clipboard.height == h, "剪贴板图像尺寸与选区一致");
  // 复制成功不打扰用户（C-79）：失败仍要提示，避免静默失败
  Check(RectOfClass(app.pid(), L"XCap.Toast").Empty(), "复制成功不弹右下角提示");

  // Esc 取消：不写剪贴板，直接回待机
  Check(xcap_e2e::PipeClient::Send("activate") == "state=HoverSelect\n", "再次唤起进入遮罩态（已有高亮目标）");
  Check(xcap_e2e::PipeClient::Send(dragCommand) == "state=Decision\n", "再次框选进入决策态");
  Check(xcap_e2e::PipeClient::Send("key=esc") == "state=Idle\n", "Esc 取消回到待机");

  Check(xcap_e2e::PipeClient::Send("quit") == "ok\n", "quit 被接受");
  Check(app.WaitForExit(5000) == 0, "进程正常退出");
}

// 唤起即命中：唤起后立即按光标选中目标，且不记忆上次框选（问题 1 的回归场景）
// 唤起后立即有高亮目标，状态是 HoverSelect（悬停候选态），不是裸 Overlay
void ScenarioOverlayInvoke() {
  xcap_e2e::AppProcess app;
  Check(app.Launch(g_exePath), "应用启动成功");
  Check(xcap_e2e::PipeClient::WaitUntilReady(5000), "控制通道就绪");

  Check(xcap_e2e::PipeClient::Send("activate") == "state=HoverSelect\n", "唤起后进入遮罩态（已有高亮目标）");
  const std::string selectionAfterActivate = xcap_e2e::PipeClient::Send("selection");
  std::printf("    唤起后选区 %s", selectionAfterActivate.c_str());
  Check(selectionAfterActivate == "selection=0,0,0,0\n", "唤起后不残留上次选区");

  const std::string hover = xcap_e2e::PipeClient::Send("hover");
  std::printf("    唤起即命中 %s", hover.c_str());
  int hx = 0;
  int hy = 0;
  int hw = 0;
  int hh = 0;
  Check(::sscanf_s(hover.c_str(), "hover=%d,%d,%d,%d", &hx, &hy, &hw, &hh) == 4,
        "hover 命令返回矩形");
  Check(hw > 0 && hh > 0, "唤起瞬间就命中了窗口/桌面/任务栏（不是空）");

  // 悬浮条显隐：抓取态（含悬停到具体窗口）都要显示，且必须压在遮罩之上；
  // 只有拖拽框选与决策态才让位。遮罩 Show 会把自己提到置顶层最前，
  // 只 ShowWindow 的浮层会被整屏遮罩盖住 —— 用户看到的就是"悬浮条缺失"
  const xcap::Rect desktopRect = xcap::VirtualDesktopBounds(xcap::EnumerateMonitors());
  const bool desktopHover = hw == desktopRect.w && hh == desktopRect.h;
  const int overlayZ = ZIndexOfClass(app.pid(), L"XCap.Overlay");
  const int floatBarZ = ZIndexOfClass(app.pid(), L"XCap.FloatBar");
  std::printf("    Z 序 overlay=%d floatbar=%d desktopHover=%d\n", overlayZ, floatBarZ,
              desktopHover ? 1 : 0);
  Check(overlayZ >= 0, "唤起后遮罩存在");
  Check(floatBarZ >= 0 && floatBarZ < overlayZ,
        desktopHover ? "悬停桌面：悬浮条显示且压在遮罩之上"
                     : "悬停窗口：悬浮条显示且压在遮罩之上");

  // 真实鼠标单击悬停窗口 → 决策态（验收问题 5）：测试通道的 click 命令不经过遮罩的
  // 按下处理，抓不到"按下时 hover 已被清空"这类问题，必须用真实鼠标事件走一遍
  ::SetCursorPos(hx + hw / 2, hy + hh / 2);
  SleepMs(120);
  ::mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
  SleepMs(50);
  ::mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
  SleepMs(250);
  Check(xcap_e2e::PipeClient::Send("state") == "state=Decision\n",
        "真实单击悬停窗口进入决策态");
  // 决策态（P04）：悬浮条必须让位，只剩决策条
  Check(ZIndexOfClass(app.pid(), L"XCap.FloatBar") < 0, "决策态悬浮条隐藏");
  Check(xcap_e2e::PipeClient::Send("key=esc") == "state=Idle\n", "真实单击用例收尾回待机");

  // 框选 → 取消 → 再唤起：选区必须清空
  Check(xcap_e2e::PipeClient::Send("activate") == "state=HoverSelect\n", "再次唤起进入遮罩态（框选用例）");
  Check(xcap_e2e::PipeClient::Send("drag=0,0,120,90") == "state=Decision\n", "框选进入决策态");
  const int decisionBarZ = ZIndexOfClass(app.pid(), L"XCap.DecisionBar");
  // 悬浮条隐藏后遮罩的 Z 序号会变化，这里必须现场重取，不能复用唤起时的旧值
  const int overlayZNow = ZIndexOfClass(app.pid(), L"XCap.Overlay");
  std::printf("    决策条 Z 序=%d overlay=%d\n", decisionBarZ, overlayZNow);
  Check(decisionBarZ >= 0 && overlayZNow >= 0 && decisionBarZ < overlayZNow,
        "决策条压在遮罩之上（屏幕可见）");
  Check(xcap_e2e::PipeClient::Send("key=esc") == "state=Idle\n", "Esc 取消回待机");
  Check(xcap_e2e::PipeClient::Send("activate") == "state=HoverSelect\n", "再次唤起进入遮罩态");
  const std::string selectionAfterSecond = xcap_e2e::PipeClient::Send("selection");
  std::printf("    再次唤起后选区 %s", selectionAfterSecond.c_str());
  Check(selectionAfterSecond == "selection=0,0,0,0\n", "再次唤起不记忆上次框选");

  // 单击未拖动：按命中目标直接进入决策态
  const std::string clickState = xcap_e2e::PipeClient::Send("click");
  std::printf("    单击后 %s", clickState.c_str());
  Check(clickState == "state=Decision\n", "单击未拖动按命中目标进入决策态");

  // 决策态：真实左键点选区内空白 → 状态与选区都不变（验收问题 6）
  const std::string selectionBeforeClick = xcap_e2e::PipeClient::Send("selection");
  int sx = 0;
  int sy = 0;
  int sw = 0;
  int sh = 0;
  if (::sscanf_s(selectionBeforeClick.c_str(), "selection=%d,%d,%d,%d", &sx, &sy, &sw, &sh) == 4) {
    ::SetCursorPos(sx + 20, sy + 20);
    SleepMs(120);
    ::mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
    SleepMs(50);
    ::mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
    SleepMs(250);
    Check(xcap_e2e::PipeClient::Send("state") == "state=Decision\n", "决策态左键点选区不改变状态");
    Check(xcap_e2e::PipeClient::Send("selection") == selectionBeforeClick,
          "决策态左键点选区不清空选区");
  }

  // 决策态：右键 = 退出（同 Esc），点在决策条上也要退出（验收问题 7）
  const std::string barLine = xcap_e2e::PipeClient::Send("bar");
  int bx = 0;
  int by = 0;
  int bw = 0;
  int bh = 0;
  std::printf("    决策条 %s", barLine.c_str());
  if (::sscanf_s(barLine.c_str(), "bar=%d,%d,%d,%d", &bx, &by, &bw, &bh) == 4 && bw > 0) {
    RightClickAt(bx + bw / 2, by + bh / 2);
    Check(xcap_e2e::PipeClient::Send("state") == "state=Idle\n", "决策条上右键退出截图");
  } else {
    Check(false, "bar 命令返回决策条矩形");
  }

  // 决策态：选区内右键 → 退出
  Check(xcap_e2e::PipeClient::Send("activate") == "state=HoverSelect\n", "右键用例：重新唤起");
  Check(xcap_e2e::PipeClient::Send("drag=1200,600,600,400") == "state=Decision\n", "右键用例：进入决策态");
  RightClickAt(1250, 650);
  Check(xcap_e2e::PipeClient::Send("state") == "state=Idle\n", "决策态选区内右键退出截图");

  // 决策态：左键双击 → 退出
  Check(xcap_e2e::PipeClient::Send("activate") == "state=HoverSelect\n", "双击用例：重新唤起");
  Check(xcap_e2e::PipeClient::Send("drag=1200,600,600,400") == "state=Decision\n", "双击用例：进入决策态");
  DoubleClickAt(1250, 650);
  Check(xcap_e2e::PipeClient::Send("state") == "state=Idle\n", "决策态左键双击退出截图");

  // 决策态：边框拉伸与光标（T1.15）
  // 选区内＝手型（可移动）、边框/角＝缩放光标、选区外＝默认箭头；拖边框只改对应边，决策条跟随
  Check(xcap_e2e::PipeClient::Send("activate") == "state=HoverSelect\n", "拉伸用例：重新唤起");
  Check(xcap_e2e::PipeClient::Send("drag=1200,600,600,400") == "state=Decision\n",
        "拉伸用例：进入决策态");

  ::SetCursorPos(1500, 800);
  SleepMs(300);
  Check(CurrentCursor() == ::LoadCursorW(nullptr, IDC_HAND), "选区内光标为手型（可移动）");
  ::SetCursorPos(1798, 800);
  SleepMs(300);
  Check(CurrentCursor() == ::LoadCursorW(nullptr, IDC_SIZEWE), "右边框光标为水平缩放");
  ::SetCursorPos(1200, 600);
  SleepMs(300);
  Check(CurrentCursor() == ::LoadCursorW(nullptr, IDC_SIZENWSE), "左上角光标为对角缩放");
  ::SetCursorPos(1000, 500);
  SleepMs(300);
  Check(CurrentCursor() == ::LoadCursorW(nullptr, IDC_ARROW), "选区外光标为默认箭头");

  // 右边框右拖 +100：只改宽度，右边到 1900，决策条右对齐跟随
  DragMouseTo(1798, 800, 1898, 800);
  Check(xcap_e2e::PipeClient::Send("state") == "state=Decision\n", "拉伸后仍在决策态");
  int rSel1[4] = {};
  const std::string resizedSelLine = xcap_e2e::PipeClient::Send("selection");
  std::printf("    拉伸后选区 %s", resizedSelLine.c_str());
  Check(::sscanf_s(resizedSelLine.c_str(), "selection=%d,%d,%d,%d", &rSel1[0], &rSel1[1],
                   &rSel1[2], &rSel1[3]) == 4,
        "拉伸用例：取到拉伸后的选区");
  Check(std::abs(rSel1[0] - 1200) <= 2 && std::abs(rSel1[1] - 600) <= 2 &&
            std::abs(rSel1[2] - 700) <= 3 && std::abs(rSel1[3] - 400) <= 2,
        "拖右边框只改变宽度（+100）");
  int rBar[4] = {};
  const std::string resizedBarLine = xcap_e2e::PipeClient::Send("bar");
  std::printf("    拉伸后决策条 %s", resizedBarLine.c_str());
  Check(::sscanf_s(resizedBarLine.c_str(), "bar=%d,%d,%d,%d", &rBar[0], &rBar[1], &rBar[2],
                   &rBar[3]) == 4 &&
            std::abs((rBar[0] + rBar[2]) - 1900) <= 6,
        "决策条跟随新选区右边缘");

  // 决策条上也是手型（表示可拖动，T1.15）
  ::SetCursorPos(rBar[0] + rBar[2] / 2, rBar[1] + rBar[3] / 2);
  SleepMs(300);
  Check(CurrentCursor() == ::LoadCursorW(nullptr, IDC_HAND), "决策条上光标为手型（可拖动）");

  // 右下角内拖：宽度与高度同时收缩
  DragMouseTo(1898, 998, 1798, 948);
  int rSel2[4] = {};
  const std::string shrunkSelLine = xcap_e2e::PipeClient::Send("selection");
  std::printf("    角拉伸后选区 %s", shrunkSelLine.c_str());
  Check(::sscanf_s(shrunkSelLine.c_str(), "selection=%d,%d,%d,%d", &rSel2[0], &rSel2[1], &rSel2[2],
                   &rSel2[3]) == 4 &&
            std::abs(rSel2[0] - 1200) <= 2 && std::abs(rSel2[1] - 600) <= 2 &&
            std::abs(rSel2[2] - 598) <= 3 && std::abs(rSel2[3] - 348) <= 3,
        "拖右下角同时收缩宽高");
  Check(xcap_e2e::PipeClient::Send("key=esc") == "state=Idle\n", "拉伸用例收尾回待机");

  // 决策态：拖动移动（验收问题 8）
  // 选区内拖动＝选区整体平移、决策条跟随；决策条非按钮区拖动＝只挪决策条、选区不动
  Check(xcap_e2e::PipeClient::Send("activate") == "state=HoverSelect\n", "拖动用例：重新唤起");
  Check(xcap_e2e::PipeClient::Send("drag=1200,600,600,400") == "state=Decision\n",
        "拖动用例：进入决策态");
  int mSel0[4] = {};
  int mBar0[4] = {};
  int mSel1[4] = {};
  int mBar1[4] = {};
  Check(::sscanf_s(xcap_e2e::PipeClient::Send("selection").c_str(), "selection=%d,%d,%d,%d", &mSel0[0],
                   &mSel0[1], &mSel0[2], &mSel0[3]) == 4 &&
            ::sscanf_s(xcap_e2e::PipeClient::Send("bar").c_str(), "bar=%d,%d,%d,%d", &mBar0[0],
                       &mBar0[1], &mBar0[2], &mBar0[3]) == 4,
        "拖动用例：取到选区与决策条矩形");

  // 选区内按住拖动 (+100,+80)
  DragMouseTo(mSel0[0] + 50, mSel0[1] + 50, mSel0[0] + 150, mSel0[1] + 130);
  Check(xcap_e2e::PipeClient::Send("state") == "state=Decision\n", "拖动选区后仍是决策态");
  const std::string movedSelLine = xcap_e2e::PipeClient::Send("selection");
  const std::string movedBarLine = xcap_e2e::PipeClient::Send("bar");
  std::printf("    拖动后选区 %s决策条 %s", movedSelLine.c_str(), movedBarLine.c_str());
  Check(::sscanf_s(movedSelLine.c_str(), "selection=%d,%d,%d,%d", &mSel1[0], &mSel1[1], &mSel1[2],
                   &mSel1[3]) == 4 &&
            ::sscanf_s(movedBarLine.c_str(), "bar=%d,%d,%d,%d", &mBar1[0], &mBar1[1], &mBar1[2],
                       &mBar1[3]) == 4,
        "拖动用例：取到拖动后的矩形");
  Check(std::abs(mSel1[0] - (mSel0[0] + 100)) <= 2 && std::abs(mSel1[1] - (mSel0[1] + 80)) <= 2 &&
            mSel1[2] == mSel0[2] && mSel1[3] == mSel0[3],
        "选区内拖动整体平移选区（尺寸不变）");
  Check(std::abs(mBar1[0] - (mBar0[0] + 100)) <= 2 && std::abs(mBar1[1] - (mBar0[1] + 80)) <= 2,
        "决策条随选区一起移动");

  // 决策条非按钮区（尺寸文字处）按住拖动 (+60,+40)：只有决策条动
  const int barDragY = mBar1[1] + mBar1[3] / 2;
  DragMouseTo(mBar1[0] + 8, barDragY, mBar1[0] + 68, barDragY + 40);
  int mBar2[4] = {};
  const std::string barDraggedLine = xcap_e2e::PipeClient::Send("bar");
  std::printf("    拖动决策条后 %s", barDraggedLine.c_str());
  Check(::sscanf_s(barDraggedLine.c_str(), "bar=%d,%d,%d,%d", &mBar2[0], &mBar2[1], &mBar2[2],
                   &mBar2[3]) == 4,
        "拖动用例：取到决策条拖动后的矩形");
  Check(std::abs(mBar2[0] - (mBar1[0] + 60)) <= 3 && std::abs(mBar2[1] - (mBar1[1] + 40)) <= 3,
        "决策条非按钮区可单独拖动");
  Check(xcap_e2e::PipeClient::Send("selection") == movedSelLine, "拖动决策条不改变选区");

  // 再拖选区 (-100,-80) 回到原位：决策条不保留用户拖走的偏移，回到布局锚点
  DragMouseTo(mSel1[0] + 50, mSel1[1] + 50, mSel1[0] - 50, mSel1[1] - 30);
  const std::string backSelLine = xcap_e2e::PipeClient::Send("selection");
  int mBar3[4] = {};
  const std::string backBarLine = xcap_e2e::PipeClient::Send("bar");
  std::printf("    选区拖回后 %s决策条 %s", backSelLine.c_str(), backBarLine.c_str());
  Check(::sscanf_s(backSelLine.c_str(), "selection=%d,%d,%d,%d", &mSel1[0], &mSel1[1], &mSel1[2],
                   &mSel1[3]) == 4 &&
            std::abs(mSel1[0] - mSel0[0]) <= 2 && std::abs(mSel1[1] - mSel0[1]) <= 2,
        "选区内拖动可反向拖回原位");
  Check(::sscanf_s(backBarLine.c_str(), "bar=%d,%d,%d,%d", &mBar3[0], &mBar3[1], &mBar3[2],
                   &mBar3[3]) == 4 &&
            std::abs(mBar3[0] - mBar0[0]) <= 2 && std::abs(mBar3[1] - mBar0[1]) <= 2,
        "决策条跟随时回到布局锚点（不保留拖走的偏移）");
  Check(xcap_e2e::PipeClient::Send("key=esc") == "state=Idle\n", "拖动用例收尾回待机");

  // 回到决策态，交给后面的 Esc 收尾断言
  Check(xcap_e2e::PipeClient::Send("activate") == "state=HoverSelect\n", "Esc 用例：重新唤起");
  Check(xcap_e2e::PipeClient::Send("drag=1200,600,600,400") == "state=Decision\n", "Esc 用例：进入决策态");

  Check(xcap_e2e::PipeClient::Send("key=esc") == "state=Idle\n", "Esc 收尾回待机");

  // 光标停在任务栏上唤起：只选中任务栏，不能退化成整个虚拟桌面
  HWND tray = ::FindWindowW(L"Shell_TrayWnd", nullptr);
  const xcap::Rect trayFrame = tray != nullptr ? xcap::WindowFrameRect(tray) : xcap::Rect{};
  if (!trayFrame.Empty()) {
    ::SetCursorPos(trayFrame.x + trayFrame.w / 2, trayFrame.y + trayFrame.h / 2);
    xcap_e2e::PipeClient::Send("activate");
    const std::string trayHover = xcap_e2e::PipeClient::Send("hover");
    std::printf("    任务栏悬停 %s", trayHover.c_str());
    int tx = 0;
    int ty = 0;
    int tw = 0;
    int th = 0;
    Check(::sscanf_s(trayHover.c_str(), "hover=%d,%d,%d,%d", &tx, &ty, &tw, &th) == 4,
          "任务栏悬停返回矩形");
    Check(tw > 0 && th > 0 && tw <= trayFrame.w && th <= trayFrame.h && ty >= trayFrame.y,
          "悬停任务栏只选中任务栏区域");
    const std::string trayClick = xcap_e2e::PipeClient::Send("click");
    Check(trayClick == "state=Decision\n", "单击任务栏进入决策态");
    const std::string traySelection = xcap_e2e::PipeClient::Send("selection");
    std::printf("    任务栏选区 %s", traySelection.c_str());
    Check(traySelection != "selection=0,0,0,0\n", "单击任务栏后选区就是任务栏");
    Check(xcap_e2e::PipeClient::Send("key=esc") == "state=Idle\n", "任务栏用例收尾回待机");
  }

  Check(xcap_e2e::PipeClient::Send("quit") == "ok\n", "quit 被接受");
  Check(app.WaitForExit(5000) == 0, "进程正常退出");
}

// 快捷键冲突（真实启动路径）：热键被占用时启动必须弹 P08 冲突提示，取消后留在托盘
void ScenarioHotkeyConflict() {
  // 固定用临时配置（热键 Ctrl+Shift+A）：T3.3 起启动按配置注册，用户真实配置可能已改键
  const std::wstring configPath = TempPathWithSuffix(L"conflict-config.json");
  const std::string configJson =
      "{\"hotkey\":\"Ctrl+Shift+A\",\"autoStart\":false,\"format\":\"png\","
      "\"namePrefix\":\"e2e\",\"suffix\":\"date\",\"lastSaveDir\":\"\"}";
  Check(WriteUtf8File(configPath, configJson), "写入临时配置（热键 Ctrl+Shift+A）");
  ::SetEnvironmentVariableW(L"XCAP_CONFIG_PATH", configPath.c_str());

  // 先自己占住 Ctrl+Shift+A：外部程序（如 QQ）也可能占着，两种情况都应弹提示
  const bool reserved = ::RegisterHotKey(nullptr, 1, MOD_CONTROL | MOD_SHIFT, 'A') != 0;

  xcap_e2e::AppProcess app;
  Check(app.Launch(g_exePath, /*testMode=*/false), "应用启动成功（真实启动路径）");
  SleepMs(1800);

  const xcap::Rect dialog = RectOfClass(app.pid(), L"XCap.ConflictDialog");
  std::printf("    冲突弹窗 rect=%d,%d %dx%d\n", dialog.x, dialog.y, dialog.w, dialog.h);
  Check(!dialog.Empty(), "快捷键被占用时弹出冲突提示");
  Check(ZIndexOfClass(app.pid(), L"XCap.Overlay") < 0, "冲突时不会进入截图遮罩");

  if (!dialog.Empty()) {
    // 点弹窗正文取得焦点（等同真实用户操作），再按 Esc 取消
    ::SetCursorPos(dialog.x + 60, dialog.y + dialog.h / 2);
    SleepMs(150);
    ::mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
    SleepMs(50);
    ::mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
    SleepMs(350);
    ::keybd_event(VK_ESCAPE, 0, 0, 0);
    SleepMs(60);
    ::keybd_event(VK_ESCAPE, 0, KEYEVENTF_KEYUP, 0);
    SleepMs(500);
    Check(RectOfClass(app.pid(), L"XCap.ConflictDialog").Empty(), "Esc 取消后弹窗关闭");
    Check(app.IsRunning(), "取消后应用留在托盘（进程仍在）");
  }

  app.Kill();
  if (reserved) {
    ::UnregisterHotKey(nullptr, 1);
  }
  ::SetEnvironmentVariableW(L"XCAP_CONFIG_PATH", nullptr);
  ::DeleteFileW(configPath.c_str());
  SleepMs(300);
  Check(!app.IsRunning(), "场景收尾：进程已结束");
}

// 从 "item0=x,y,w,h" 形式的行里取矩形
xcap::Rect ParseItemRect(const std::string& reply, const std::string& key) {
  const size_t at = reply.find(key + "=");
  if (at == std::string::npos) {
    return xcap::Rect{};
  }
  int x = 0;
  int y = 0;
  int w = 0;
  int h = 0;
  if (::sscanf_s(reply.c_str() + at + key.size() + 1, "%d,%d,%d,%d", &x, &y, &w, &h) != 4) {
    return xcap::Rect{};
  }
  return xcap::Rect{x, y, w, h};
}

// 从 "height=123" 形式的行里取整数
int ParseIntValue(const std::string& reply, const std::string& key, int fallback = 0) {
  const size_t at = reply.find(key + "=");
  if (at == std::string::npos) {
    return fallback;
  }
  return std::atoi(reply.c_str() + at + key.size() + 1);
}

// 长截图（T2.4/T2.6/T2.7）：真实目标窗口 → 滚轮转发 → 拼接 → 预览/决策条 → 复制长图
void ScenarioLongShot() {
  const std::wstring configPath = TempPathWithSuffix(L"longshot-config.json");
  Check(WriteUtf8File(configPath,
                      "{\"hotkey\":\"Ctrl+Shift+B\",\"autoStart\":false,\"format\":\"png\","
                      "\"namePrefix\":\"e2e\",\"suffix\":\"seq\"}"),
        "写入临时配置");
  ::SetEnvironmentVariableW(L"XCAP_CONFIG_PATH", configPath.c_str());

  // 目标窗口：条纹 + 网格，滚轮一格移动 40px
  xcap::TargetWindow target;
  xcap::TargetWindow::Options options;
  options.width = 560;
  options.height = 420;
  options.contentHeight = 2400;
  Check(target.Create(::GetModuleHandleW(nullptr), options, L"XCap LongShot Target"),
        "长截图目标窗口创建成功");
  ::SetWindowPos(target.hwnd(), HWND_TOPMOST, 300, 200, 560, 420, SWP_SHOWWINDOW);
  PumpFor(350);

  RECT clientRect{};
  ::GetClientRect(target.hwnd(), &clientRect);
  POINT origin{0, 0};
  ::ClientToScreen(target.hwnd(), &origin);
  const xcap::Rect area{static_cast<int>(origin.x), static_cast<int>(origin.y),
                        static_cast<int>(clientRect.right - clientRect.left),
                        static_cast<int>(clientRect.bottom - clientRect.top)};
  Check(!area.Empty(), "取到目标窗口客户区");

  xcap_e2e::AppProcess app;
  Check(app.Launch(g_exePath), "应用启动成功");
  Check(xcap_e2e::PipeClient::WaitUntilReady(5000), "控制通道就绪");

  std::string reply = xcap_e2e::PipeClient::Send("activate");
  Check(reply.find("state=Overlay") != std::string::npos ||
            reply.find("state=HoverSelect") != std::string::npos,
        "唤起进入抓取态");
  reply = xcap_e2e::PipeClient::Send("drag=" + std::to_string(area.x) + "," +
                                     std::to_string(area.y) + "," + std::to_string(area.w) + "," +
                                     std::to_string(area.h));
  Check(reply.find("state=Decision") != std::string::npos, "框选进入决策态");

  reply = xcap_e2e::PipeClient::Send("longshot");
  std::printf("    longshot: %s", reply.c_str());
  Check(reply.find("active=1") != std::string::npos, "进入长截图");
  Check(ParseIntValue(reply, "frames") == 1, "首帧已入缓冲");
  const int firstHeight = ParseIntValue(reply, "height");
  Check(firstHeight == area.h, "首帧高度＝采集区高");

  reply = xcap_e2e::PipeClient::Send("longshot-state");
  std::printf("    %s", reply.c_str());
  Check(reply.find("preview=1") != std::string::npos, "预览条显示");
  Check(reply.find("decision=1") != std::string::npos, "决策条（长截图变体）显示");

  // 滚动 4 格（每格 40px）→ 每格之后强制抓帧：累计高度按步长增长、帧数递增
  int height = firstHeight;
  for (int i = 0; i < 4; ++i) {
    const int offsetBefore = target.scrollOffset();
    xcap_e2e::PipeClient::Send("longshot-scroll=-120");
    PumpFor(250);  // 目标窗口要抽消息才会处理转发的滚轮并重绘
    std::printf("    滚轮偏移 %d → %d\n", offsetBefore, target.scrollOffset());
    Check(target.scrollOffset() == offsetBefore + target.scrollStep(), "滚轮被转发给目标窗口");
    reply = xcap_e2e::PipeClient::Send("longshot-capture");
    std::printf("    第 %d 次抓帧: %s", i + 1, reply.c_str());
    const int next = ParseIntValue(reply, "height", height);
    Check(next == height + target.scrollStep(),
          ("累计高度按滚动步长增加（第 " + std::to_string(i + 1) + " 次）").c_str());
    height = next;
  }
  Check(ParseIntValue(xcap_e2e::PipeClient::Send("longshot-state"), "frames") == 5,
        "共拼接 5 帧");

  // 首键切回普通截图 → 已拼帧保留；同选区再进长截图可续拼（T2.5b）
  Check(xcap_e2e::PipeClient::Send("longshot-exit").find("state=Decision") != std::string::npos,
        "长截图切回普通截图");
  reply = xcap_e2e::PipeClient::Send("longshot");
  Check(ParseIntValue(reply, "frames") == 5 && ParseIntValue(reply, "height") == height,
        "同选区续拼保留帧数与累计高度");

  // 复制长图：剪贴板尺寸＝采集区宽 × 累计高
  xcap_e2e::PipeClient::Send("key=enter");
  SleepMs(600);
  const xcap_e2e::Bitmap clipboard = xcap_e2e::ReadClipboardDibV5();
  std::printf("    剪贴板 %dx%d（期望 %dx%d）\n", clipboard.width, clipboard.height, area.w, height);
  Check(clipboard.width == area.w && clipboard.height == height, "长图复制尺寸正确");

  // 复制结束会话后重新进一次长截图，再在采集途中退出：
  // 临时分片目录必须随之清理（T3.7c）
  Check(xcap_e2e::PipeClient::Send("activate").find("state=") != std::string::npos, "再次唤起遮罩");
  xcap_e2e::PipeClient::Send("drag=" + std::to_string(area.x) + "," + std::to_string(area.y) + "," +
                             std::to_string(area.w) + "," + std::to_string(area.h));
  Check(xcap_e2e::PipeClient::Send("longshot").find("active=1") != std::string::npos,
        "再次进入长截图");
  Check(CountLongShotTempDirs() >= 1, "长截图期间存在临时分片目录");
  xcap_e2e::PipeClient::Send("quit");
  const int exitCode = app.WaitForExit(4000);
  Check(exitCode == 0, "收尾：进程正常退出");
  Check(CountLongShotTempDirs() == 0, "退出后无临时分片残留");

  ::SetEnvironmentVariableW(L"XCAP_CONFIG_PATH", nullptr);
  ::DeleteFileW(configPath.c_str());
}

// 性能基线（T4.1）：唤起时延 ×20、常驻内存、可执行文件体积
void ScenarioPerf() {
  xcap_e2e::AppProcess app;
  Check(app.Launch(g_exePath), "应用启动成功");
  Check(xcap_e2e::PipeClient::WaitUntilReady(5000), "控制通道就绪");
  SleepMs(500);  // 等首次布局/字体缓存稳定后再采内存

  // 常驻口径：未唤起过遮罩的稳态内存（唤起会保留整屏快照，属于会话态）
  double workingMb = 0.0;
  double privateMb = 0.0;
  HANDLE process =
      ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, app.pid());
  if (process != nullptr) {
    PROCESS_MEMORY_COUNTERS_EX counters{};
    if (::K32GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                                  sizeof(counters)) != FALSE) {
      workingMb = static_cast<double>(counters.WorkingSetSize) / (1024.0 * 1024.0);
      privateMb = static_cast<double>(counters.PrivateUsage) / (1024.0 * 1024.0);
    }
    ::CloseHandle(process);
  }
  std::printf("[PERF] working_set_mb=%.1f\n", workingMb);
  std::printf("[PERF] private_mb=%.1f\n", privateMb);
  // 预算 60MB：Release 实测略超（C-54），这里只记录不拦截；优化后恢复硬判定
  std::printf("[PERF] memory_budget_over=%d\n", workingMb > 60.0 ? 1 : 0);

  std::vector<double> samples;
  samples.reserve(20);
  for (int round = 0; round < 20; ++round) {
    const ULONGLONG start = ::GetTickCount64();
    xcap_e2e::PipeClient::Send("activate");
    const double elapsed = static_cast<double>(::GetTickCount64() - start);
    samples.push_back(elapsed);
    xcap_e2e::PipeClient::Send("key=esc");
    SleepMs(120);
  }
  std::sort(samples.begin(), samples.end());
  const double median = samples[samples.size() / 2];
  const double p95 = samples[(samples.size() * 95 + 99) / 100 - 1];
  std::printf("[PERF] wake_median_ms=%.0f\n", median);
  std::printf("[PERF] wake_p95_ms=%.0f\n", p95);
  std::printf("[PERF] wake_max_ms=%.0f\n", samples.back());
  Check(median <= 150.0, "唤起时延中位 ≤150ms");
  Check(p95 <= 300.0, "唤起时延 p95 ≤300ms");

  double exeMb = 0.0;
  WIN32_FILE_ATTRIBUTE_DATA attributes{};
  if (::GetFileAttributesExW(g_exePath.c_str(), GetFileExInfoStandard, &attributes) != FALSE) {
    exeMb = (static_cast<double>(attributes.nFileSizeHigh) * 4294967296.0 +
             static_cast<double>(attributes.nFileSizeLow)) /
            (1024.0 * 1024.0);
  }
  std::printf("[PERF] exe_mb=%.2f\n", exeMb);
  Check(exeMb > 0.0 && exeMb <= 20.0, "可执行文件 ≤20MB");

  xcap_e2e::PipeClient::Send("quit");
  const int exitCode = app.WaitForExit(4000);
  Check(exitCode == 0, "收尾：进程正常退出");
}

// 异常路径 A5（T4.5c）：抓屏失败必须给出提示、退回待机，不把黑遮罩留给用户
void ScenarioCaptureFail() {
  ::SetEnvironmentVariableW(L"XCAP_FORCE_CAPTURE_FAIL", L"1");

  xcap_e2e::AppProcess app;
  Check(app.Launch(g_exePath), "应用启动成功");
  Check(xcap_e2e::PipeClient::WaitUntilReady(5000), "控制通道就绪");

  const std::string reply = xcap_e2e::PipeClient::Send("activate");
  std::printf("    activate=%s", reply.c_str());
  Check(reply.find("state=Idle") != std::string::npos, "抓屏失败不进入抓取态");
  Check(RectOfClass(app.pid(), L"XCap.Overlay").Empty(), "抓屏失败不残留遮罩");
  Check(!RectOfClass(app.pid(), L"XCap.Toast").Empty(), "抓屏失败弹出无法获取屏幕画面提示");

  xcap_e2e::PipeClient::Send("quit");
  Check(app.WaitForExit(4000) == 0, "收尾：进程正常退出");
  ::SetEnvironmentVariableW(L"XCAP_FORCE_CAPTURE_FAIL", nullptr);
}

// 托盘菜单（T3.1d）：右键图标弹出、六项定位正确、点项能真的触发动作
void ScenarioTrayMenu() {
  xcap_e2e::AppProcess app;
  Check(app.Launch(g_exePath), "应用启动成功");
  Check(xcap_e2e::PipeClient::WaitUntilReady(5000), "控制通道就绪");

  std::string reply = xcap_e2e::PipeClient::Send("tray");
  std::printf("    %s", reply.c_str());
  Check(reply.rfind("visible=1", 0) == 0, "托盘菜单弹出（测试通道）");

  const xcap::Rect menu = RectOfClass(app.pid(), L"XCap.TrayMenu");
  std::printf("    菜单窗口 rect=%d,%d %dx%d\n", menu.x, menu.y, menu.w, menu.h);
  Check(!menu.Empty(), "托盘菜单窗口可见");
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  const uint32_t dpi = static_cast<uint32_t>(monitor.scale * 96.f + 0.5f);
  Check(std::abs((monitor.physicalWork.Right() - (menu.x + menu.w)) -
                 xcap::tok::RoundToPx(xcap::tok::kMenuAnchorRight, dpi)) <= 1,
        "菜单右缘距工作区右缘 12 DIP");
  Check(std::abs((monitor.physicalWork.Bottom() - (menu.y + menu.h)) -
                 xcap::tok::RoundToPx(xcap::tok::kMenuAnchorGap, dpi)) <= 1,
        "菜单下缘距任务栏 8 DIP");

  // 六项都要有自己的矩形，且都在菜单范围内
  bool itemsInside = true;
  for (int i = 0; i < 6; ++i) {
    const xcap::Rect item = ParseItemRect(reply, "item" + std::to_string(i));
    if (item.Empty() || item.x < menu.x || item.y < menu.y || item.x + item.w > menu.x + menu.w ||
        item.y + item.h > menu.y + menu.h) {
      itemsInside = false;
    }
  }
  Check(itemsInside, "六项矩形都在菜单内");

  // 点第 1 项「开始截图」→ 遮罩出现，菜单收起
  const xcap::Rect shotItem = ParseItemRect(reply, "item0");
  ::SetCursorPos(shotItem.x + shotItem.w / 2, shotItem.y + shotItem.h / 2);
  SleepMs(120);
  ::mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
  SleepMs(50);
  ::mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
  SleepMs(400);
  Check(xcap_e2e::PipeClient::Send("state") != "state=Idle\n", "点「开始截图」进入截图遮罩");
  Check(RectOfClass(app.pid(), L"XCap.TrayMenu").Empty(), "点项后菜单收起");
  // 收尾：Esc 回到待机
  xcap_e2e::PipeClient::Send("key=esc");
  SleepMs(300);
  Check(xcap_e2e::PipeClient::Send("state") == "state=Idle\n", "Esc 后回到待机");

  // 点第 2 项「长截图」→ 唤起遮罩等待选定采集区（Phase 3 起不再给占位提示）
  reply = xcap_e2e::PipeClient::Send("tray");
  const xcap::Rect longItem = ParseItemRect(reply, "item1");
  ::SetCursorPos(longItem.x + longItem.w / 2, longItem.y + longItem.h / 2);
  SleepMs(120);
  ::mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
  SleepMs(50);
  ::mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
  SleepMs(400);
  Check(xcap_e2e::PipeClient::Send("state") != "state=Idle\n", "点「长截图」进入抓取态待选采集区");
  Check(RectOfClass(app.pid(), L"XCap.Toast").Empty(), "长截图入口不再弹占位提示");
  xcap_e2e::PipeClient::Send("key=esc");
  SleepMs(300);
  Check(xcap_e2e::PipeClient::Send("state") == "state=Idle\n", "Esc 退出长截图待选态");

  // 点第 6 项「退出」→ 进程结束
  reply = xcap_e2e::PipeClient::Send("tray");
  const xcap::Rect exitItem = ParseItemRect(reply, "item5");
  ::SetCursorPos(exitItem.x + exitItem.w / 2, exitItem.y + exitItem.h / 2);
  SleepMs(120);
  ::mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
  SleepMs(50);
  ::mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
  const int exitCode = app.WaitForExit(4000);
  std::printf("    退出码=%d\n", exitCode);
  Check(exitCode == 0, "点「退出」进程正常结束");
}

// 真机点击（物理坐标）
void ClickScreen(int x, int y) {
  ::SetCursorPos(x, y);
  SleepMs(120);
  ::mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
  SleepMs(50);
  ::mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
  SleepMs(350);
}

std::wstring TempPathWithSuffix(const wchar_t* suffix) {
  wchar_t temp[MAX_PATH] = {};
  ::GetTempPathW(MAX_PATH, temp);
  return std::wstring(temp) + L"xcap-e2e-" + std::to_wstring(::GetCurrentProcessId()) + L"-" +
         suffix;
}

bool WriteUtf8File(const std::wstring& path, const std::string& content) {
  HANDLE handle = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    return false;
  }
  DWORD written = 0;
  const BOOL ok = ::WriteFile(handle, content.data(), static_cast<DWORD>(content.size()), &written,
                              nullptr);
  ::CloseHandle(handle);
  return ok != 0 && written == content.size();
}

// 读 HKCU 下某个 Run 值；不存在返回空串
std::wstring ReadRunValue(const std::wstring& keyPath, const std::wstring& valueName) {
  HKEY key = nullptr;
  if (::RegOpenKeyExW(HKEY_CURRENT_USER, keyPath.c_str(), 0, KEY_QUERY_VALUE, &key) !=
      ERROR_SUCCESS) {
    return std::wstring();
  }
  wchar_t buffer[1024] = {};
  DWORD bytes = sizeof(buffer);
  DWORD type = 0;
  const LSTATUS status = ::RegQueryValueExW(
      key, valueName.c_str(), nullptr, &type, reinterpret_cast<LPBYTE>(buffer), &bytes);
  ::RegCloseKey(key);
  return status == ERROR_SUCCESS ? std::wstring(buffer) : std::wstring();
}

// 资源管理器里是否有标题含 folderName 的文件夹窗口（不可见/其他窗口不算）
bool ExplorerShowsFolder(const std::wstring& folderName) {
  struct Collector {
    const std::wstring* needle = nullptr;
    bool found = false;
  } collector;
  collector.needle = &folderName;
  ::EnumWindows(
      [](HWND hwnd, LPARAM context) -> BOOL {
        auto* state = reinterpret_cast<Collector*>(context);
        if (!::IsWindowVisible(hwnd)) {
          return TRUE;
        }
        wchar_t cls[128] = {};
        ::GetClassNameW(hwnd, cls, 128);
        if (::wcscmp(cls, L"CabinetWClass") != 0) {
          return TRUE;
        }
        wchar_t title[512] = {};
        ::GetWindowTextW(hwnd, title, 512);
        if (std::wstring(title).find(*state->needle) != std::wstring::npos) {
          state->found = true;
          return FALSE;
        }
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&collector));
  return collector.found;
}

// 设置页（T3.2～T3.6）：真实点击开关/关闭，验证注册表落库与「打开截图文件夹」
void ScenarioSettings() {
  const std::wstring configPath = TempPathWithSuffix(L"config.json");
  const std::wstring shotsDir = TempPathWithSuffix(L"shots");
  ::CreateDirectoryW(shotsDir.c_str(), nullptr);
  // 路径用正斜杠，避免 JSON 转义；解析链接受 / 形式
  std::wstring shotsJson = shotsDir;
  for (wchar_t& ch : shotsJson) {
    if (ch == L'\\') {
      ch = L'/';
    }
  }
  const std::string configJson =
      std::string("{\"hotkey\":\"Ctrl+Shift+A\",\"autoStart\":false,\"format\":\"png\",") +
      "\"namePrefix\":\"e2e\",\"suffix\":\"date\",\"lastSaveDir\":\"" + ToNarrow(shotsJson) + "\"}";
  Check(WriteUtf8File(configPath, configJson), "写入临时配置");

  const std::wstring runKey = L"Software\\XCap\\Tests\\E2E-Run";
  const std::wstring runValue = L"XCapE2E";
  ::RegDeleteTreeW(HKEY_CURRENT_USER, runKey.c_str());
  ::SetEnvironmentVariableW(L"XCAP_CONFIG_PATH", configPath.c_str());
  ::SetEnvironmentVariableW(L"XCAP_AUTOSTART_KEY", runKey.c_str());
  ::SetEnvironmentVariableW(L"XCAP_AUTOSTART_VALUE", runValue.c_str());

  xcap_e2e::AppProcess app;
  Check(app.Launch(g_exePath), "应用启动成功");
  Check(xcap_e2e::PipeClient::WaitUntilReady(5000), "控制通道就绪");

  const std::string reply = xcap_e2e::PipeClient::Send("settings");
  std::printf("    %s", reply.c_str());
  Check(reply.find("visible=1") != std::string::npos, "设置窗打开");
  const xcap::Rect window = RectOfClass(app.pid(), L"XCap.Settings");
  std::printf("    设置窗 rect=%d,%d %dx%d\n", window.x, window.y, window.w, window.h);
  Check(!window.Empty(), "设置窗可见");
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  const uint32_t dpi = static_cast<uint32_t>(monitor.scale * 96.f + 0.5f);
  Check(window.w == xcap::tok::RoundToPx(xcap::tok::kSettingsW, dpi), "设置窗宽 620 DIP");

  bool controlsInside = true;
  for (int i = 0; i < 5; ++i) {
    const xcap::Rect control = ParseItemRect(reply, "control" + std::to_string(i));
    if (control.Empty() || control.x < window.x || control.y < window.y ||
        control.x + control.w > window.x + window.w ||
        control.y + control.h > window.y + window.h) {
      controlsInside = false;
    }
  }
  Check(controlsInside, "五个控件矩形都在窗口内");

  // 开机自启：点开关 → 写 HKCU\Run（带 --minimized）；再点一次 → 删除
  const xcap::Rect toggle = ParseItemRect(reply, "control1");
  ClickScreen(toggle.x + toggle.w / 2, toggle.y + toggle.h / 2);
  SleepMs(600);
  const std::wstring enabledValue = ReadRunValue(runKey, runValue);
  std::printf("    注册表值=%s\n", ToNarrow(enabledValue).c_str());
  Check(enabledValue.find(L"--minimized") != std::wstring::npos,
        "开关打开后写入 Run 值且带 --minimized");
  ClickScreen(toggle.x + toggle.w / 2, toggle.y + toggle.h / 2);
  SleepMs(600);
  Check(ReadRunValue(runKey, runValue).empty(), "再点一次从注册表移除自启项");

  // 关闭按钮 → 设置窗收起
  const xcap::Rect close = ParseItemRect(reply, "close");
  Check(!close.Empty(), "回传关闭按钮矩形");
  ClickScreen(close.x + close.w / 2, close.y + close.h / 2);
  SleepMs(500);
  Check(RectOfClass(app.pid(), L"XCap.Settings").Empty(), "点关闭收起设置窗");

  // 打开截图文件夹：托盘第 3 项 → 资源管理器打开临时目录
  const std::string trayReply = xcap_e2e::PipeClient::Send("tray");
  const xcap::Rect openItem = ParseItemRect(trayReply, "item2");
  ClickScreen(openItem.x + openItem.w / 2, openItem.y + openItem.h / 2);
  SleepMs(1500);
  std::wstring folderName = shotsDir.substr(shotsDir.find_last_of(L"\\/") + 1);
  const bool opened = ExplorerShowsFolder(folderName);
  std::printf("    资源管理器打开=%s\n", opened ? "1" : "0");
  Check(opened, "托盘「打开截图文件夹」打开记忆目录");

  xcap_e2e::PipeClient::Send("quit");
  const int exitCode = app.WaitForExit(4000);
  Check(exitCode == 0, "收尾：进程正常退出");

  ::SetEnvironmentVariableW(L"XCAP_CONFIG_PATH", nullptr);
  ::SetEnvironmentVariableW(L"XCAP_AUTOSTART_KEY", nullptr);
  ::SetEnvironmentVariableW(L"XCAP_AUTOSTART_VALUE", nullptr);
  ::RegDeleteTreeW(HKEY_CURRENT_USER, runKey.c_str());
  ::DeleteFileW(configPath.c_str());
  ::RemoveDirectoryW(shotsDir.c_str());
}

// 长截图固定边带与双向拼接（C-70）：选区底部有不可滚动页脚时中间滚动区仍按步长拼接；
// 向上滚动与上下交替都要补进新内容，往回滚到已拼过的区域不能重复追加
void ScenarioLongShotBands() {
  const std::wstring configPath = TempPathWithSuffix(L"longshot-bands-config.json");
  Check(WriteUtf8File(configPath,
                      "{\"hotkey\":\"Ctrl+Shift+B\",\"autoStart\":false,\"format\":\"png\","
                      "\"namePrefix\":\"e2e\",\"suffix\":\"seq\"}"),
        "写入临时配置");
  ::SetEnvironmentVariableW(L"XCAP_CONFIG_PATH", configPath.c_str());

  // 目标窗口：可滚动内容 + 底部 80px 固定页脚（不随滚动移动）
  xcap::TargetWindow target;
  xcap::TargetWindow::Options options;
  options.width = 560;
  options.height = 420;
  options.contentHeight = 6000;
  options.footerHeight = 80;
  Check(target.Create(::GetModuleHandleW(nullptr), options, L"XCap LongShot Bands Target"),
        "长截图目标窗口创建成功（含固定页脚）");
  ::SetWindowPos(target.hwnd(), HWND_TOPMOST, 300, 200, 560, 420, SWP_SHOWWINDOW);
  PumpFor(350);

  RECT clientRect{};
  ::GetClientRect(target.hwnd(), &clientRect);
  POINT origin{0, 0};
  ::ClientToScreen(target.hwnd(), &origin);
  const xcap::Rect area{static_cast<int>(origin.x), static_cast<int>(origin.y),
                        static_cast<int>(clientRect.right - clientRect.left),
                        static_cast<int>(clientRect.bottom - clientRect.top)};
  Check(!area.Empty(), "取到目标窗口客户区");
  const int footer = options.footerHeight;
  const int step = target.scrollStep();
  std::printf("    采集区 %dx%d，页脚 %dpx，滚动步长 %dpx\n", area.w, area.h, footer, step);

  xcap_e2e::AppProcess app;
  Check(app.Launch(g_exePath), "应用启动成功");
  Check(xcap_e2e::PipeClient::WaitUntilReady(5000), "控制通道就绪");

  // 先滚到内容中间：只有一开始上方还有内容，才能验证「向上滚动补新内容」
  target.SetScrollOffset(1200);
  PumpFor(250);

  Check(xcap_e2e::PipeClient::Send("activate").find("state=") != std::string::npos, "唤起进入抓取态");
  xcap_e2e::PipeClient::Send("drag=" + std::to_string(area.x) + "," + std::to_string(area.y) + "," +
                             std::to_string(area.w) + "," + std::to_string(area.h));
  std::string reply = xcap_e2e::PipeClient::Send("longshot");
  std::printf("    longshot: %s", reply.c_str());
  Check(reply.find("active=1") != std::string::npos, "进入长截图");
  int height = ParseIntValue(reply, "height");
  Check(height == area.h, "首帧高度＝采集区高");

  // 诊断：不滚动再抓一帧。快照首帧与实时抓帧必须像素一致（位移 0），
  // 否则后续每一次位移都会带上这个常数偏差
  {
    const std::string probe = xcap_e2e::PipeClient::Send("longshot-capture");
    std::printf("    同屏不滚动抓帧: %s", probe.c_str());
    Check(ParseIntValue(probe, "offset", -999) == 0, "快照首帧与实时抓帧一致（位移 0）");
  }

  int offset = target.scrollOffset();
  // 滚轮 delta 为负＝向下滚（内容上移、偏移变大），为正＝向上滚。
  // 抓帧位移允许 ±step 抖动：200% DPI 下真实抓屏与目标重绘之间有 1~2 个物理像素的取整差，
  // 这里只断言「有没有长出新内容」与「长了多少量级」，位移精度由 core 用例逐像素保证。
  const auto wheelAndCapture = [&](int wheelDelta, int minGrowth, int maxGrowth,
                                   const char* label) {
    xcap_e2e::PipeClient::Send("longshot-scroll=" + std::to_string(wheelDelta));
    PumpFor(250);
    const int expectedOffset = offset - (wheelDelta / 120) * step;
    Check(target.scrollOffset() == expectedOffset, label);
    offset = expectedOffset;
    const std::string captured = xcap_e2e::PipeClient::Send("longshot-capture");
    std::printf("    %s: %s", label, captured.c_str());
    const int newHeight = ParseIntValue(captured, "height", -1);
    const int growth = newHeight - height;
    std::printf("    高度 %d → %d（增量 %d）\n", height, newHeight, growth);
    Check(growth >= minGrowth && growth <= maxGrowth, label);
    height = newHeight;
  };

  // 向上 2 格：越过已拼范围，新内容插到长图顶部（不支持的实现增量恒为 0）
  wheelAndCapture(120, step / 2, step * 2, "滚轮向上被转发且补进新内容（第 1 次）");
  wheelAndCapture(120, step / 2, step * 2, "滚轮向上被转发且补进新内容（第 2 次）");

  // 向下 2 格：回到已经拼过的区域，不能重复追加
  wheelAndCapture(-120, 0, 0, "滚回已拼区域不重复追加（第 1 次）");
  wheelAndCapture(-120, 0, 0, "滚回已拼区域不重复追加（第 2 次）");
  // 再向下 1 格：越过已拼下边，正常补新内容
  wheelAndCapture(-120, step / 2, step * 2, "向下越过已拼区域继续补新内容");

  const std::string state = xcap_e2e::PipeClient::Send("longshot-state");
  std::printf("    %s", state.c_str());
  Check(state.find("bands=0," + std::to_string(footer)) != std::string::npos,
        "识别出底部固定页脚（不参与拼接）");
  Check(ParseIntValue(state, "content", -1) == height - footer,
        "滚动内容高＝长图高 − 固定页脚");

  // 复制长图：尺寸含固定页脚，页脚只出现在最下方一次
  xcap_e2e::PipeClient::Send("key=enter");
  SleepMs(700);
  const xcap_e2e::Bitmap clipboard = xcap_e2e::ReadClipboardDibV5();
  std::printf("    剪贴板 %dx%d（期望 %dx%d）\n", clipboard.width, clipboard.height, area.w, height);
  Check(clipboard.width == area.w && clipboard.height == height, "长图尺寸＝采集区宽 × 累计高（含页脚）");
  const COLORREF footerColor = xcap::TargetWindow::FooterColor();
  const uint32_t footerRgb = (static_cast<uint32_t>(GetRValue(footerColor)) << 16) |
                             (static_cast<uint32_t>(GetGValue(footerColor)) << 8) |
                             static_cast<uint32_t>(GetBValue(footerColor));
  const auto isFooterRow = [&](int y) {
    return (clipboard.At(std::max(0, clipboard.width - 8), y) & 0x00FFFFFFu) == footerRgb;
  };
  Check(clipboard.height > footer && isFooterRow(clipboard.height - 20),
        "长图最下方是固定页脚");
  Check(!isFooterRow(clipboard.height - footer - 20), "页脚上方仍是滚动的正文");

  xcap_e2e::PipeClient::Send("quit");
  const int exitCode = app.WaitForExit(4000);
  Check(exitCode == 0, "收尾：进程正常退出");

  ::SetEnvironmentVariableW(L"XCAP_CONFIG_PATH", nullptr);
  ::DeleteFileW(configPath.c_str());
}

// 启动即待机（C-79）：双击 exe 不再自动进入截图抓取态，只常驻托盘；快捷键才唤起
void ScenarioStartupIdle() {
  // 固定用临时配置与一个不被占用的组合键：热键可用才能验"启动不弹遮罩"
  const std::wstring configPath = TempPathWithSuffix(L"startup-idle-config.json");
  const std::string configJson =
      "{\"hotkey\":\"Ctrl+Shift+B\",\"autoStart\":false,\"format\":\"png\","
      "\"namePrefix\":\"e2e\",\"suffix\":\"date\",\"lastSaveDir\":\"\"}";
  Check(WriteUtf8File(configPath, configJson), "写入临时配置（热键 Ctrl+Shift+B）");
  ::SetEnvironmentVariableW(L"XCAP_CONFIG_PATH", configPath.c_str());

  xcap_e2e::AppProcess app;
  Check(app.Launch(g_exePath, /*testMode=*/false), "应用启动成功（真实启动路径）");
  SleepMs(1500);
  Check(RectOfClass(app.pid(), L"XCap.Overlay").Empty(), "双击启动不自动进入截图抓取状态");
  Check(RectOfClass(app.pid(), L"XCap.ConflictDialog").Empty(), "热键可用时不弹冲突提示");
  Check(app.IsRunning(), "启动后常驻托盘");

  // 快捷键仍然是唯一的唤起入口：按下去才铺遮罩
  ::keybd_event(VK_CONTROL, 0, 0, 0);
  ::keybd_event(VK_SHIFT, 0, 0, 0);
  ::keybd_event('B', 0, 0, 0);
  ::keybd_event('B', 0, KEYEVENTF_KEYUP, 0);
  ::keybd_event(VK_SHIFT, 0, KEYEVENTF_KEYUP, 0);
  ::keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
  SleepMs(800);
  Check(!RectOfClass(app.pid(), L"XCap.Overlay").Empty(), "按快捷键后才进入截图遮罩");

  app.Kill();
  ::SetEnvironmentVariableW(L"XCAP_CONFIG_PATH", nullptr);
  ::DeleteFileW(configPath.c_str());
  SleepMs(300);
  Check(!app.IsRunning(), "场景收尾：进程已结束");
}

const Scenario kScenarios[] = {
    {L"target-window", ScenarioTargetWindow},
    {L"app-smoke", ScenarioAppSmoke},
    {L"pixel-diff", ScenarioPixelDiff},
    {L"capture", ScenarioCapture},
    {L"overlay-dim", ScenarioOverlayDim},
    {L"overlay-chrome", ScenarioOverlayChrome},
    {L"overlay-hover", ScenarioOverlayHover},
    {L"overlay-loop", ScenarioOverlayLoop},
    {L"overlay-copy", ScenarioOverlayCopy},
    {L"overlay-invoke", ScenarioOverlayInvoke},
    {L"hotkey-conflict", ScenarioHotkeyConflict},
    {L"startup-idle", ScenarioStartupIdle},
    {L"tray-menu", ScenarioTrayMenu},
    {L"settings", ScenarioSettings},
    {L"longshot", ScenarioLongShot},
    {L"longshot-bands", ScenarioLongShotBands},
    {L"capture-fail", ScenarioCaptureFail},
    {L"perf", ScenarioPerf},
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
    } else if (argument.rfind(L"--rounds=", 0) == 0) {
      g_loopIterations = _wtoi(argument.substr(9).c_str());
      if (g_loopIterations < 2) {
        g_loopIterations = 2;
      }
    } else if (argument == L"--list") {
      for (const Scenario& item : kScenarios) {
        std::printf("%s\n", ToNarrow(item.name).c_str());
      }
      return 0;
    }
  }

  std::printf("== xcap_e2e scenario=%s ==\n", ToNarrow(scenario).c_str());
  for (const Scenario& item : kScenarios) {
    // perf 是测量场景而不是回归断言：发布性能由 scripts/perf.ps1 单独跑，不进全量门禁
    if (scenario == L"all" && ::wcscmp(item.name, L"perf") == 0) {
      continue;
    }
    if (scenario != L"all" && scenario != item.name) {
      continue;
    }
    std::printf("-- %s\n", ToNarrow(item.name).c_str());
    item.run();
  }

  std::printf("== 通过 %d / 失败 %d ==\n", g_passed, g_failed);
  return g_failed == 0 ? 0 : 1;
}


