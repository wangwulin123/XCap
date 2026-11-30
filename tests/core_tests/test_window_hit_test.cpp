#include "TestRunner.h"
#include "capture/WindowHitTest.h"

#include <windows.h>

#include <cwchar>
#include <vector>

using xcap::Point;
using xcap::Rect;
using xcap::WindowCandidate;
using xcap::WindowHit;

namespace {

// 测试进程必须与产品一致使用 PerMonitorV2：否则 150% 缩放下 GetWindowRect 会被系统虚拟化，
// 而 DWM 扩展边框始终是物理像素，两者无法直比，悬停坐标也会整体错位。
// 静态初始化早于任何 HWND 创建，避免 SetProcessDpiAwarenessContext 返回 ERROR_ACCESS_DENIED。
struct DpiAwarenessGuard {
  DpiAwarenessGuard() {
    ::SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  }
};
[[maybe_unused]] const DpiAwarenessGuard kDpiAwarenessGuard;

// 自注册探针窗口类：无边框、无系统菜单，保证窗口矩形与 DWM 扩展边框重合
constexpr wchar_t kProbeClass[] = L"XCapWindowHitTestProbe";

HWND CreateProbeWindow(HINSTANCE instance, const Rect& rect, DWORD exStyle = 0) {
  static bool registered = false;
  if (!registered) {
    WNDCLASSEXW cls{};
    cls.cbSize = sizeof(cls);
    cls.lpfnWndProc = ::DefWindowProcW;
    cls.hInstance = instance;
    cls.lpszClassName = kProbeClass;
    cls.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    registered = ::RegisterClassExW(&cls) != 0 || ::GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
  }

  HWND hwnd = ::CreateWindowExW(exStyle, kProbeClass, L"xcap-hit-test", WS_POPUP, rect.x, rect.y,
                               rect.w, rect.h, nullptr, nullptr, instance, nullptr);
  if (hwnd == nullptr) {
    return nullptr;
  }
  // 不抢焦点，只摆到目标位置并置顶（非 topmost，避免跨越别人的置顶窗）
  ::SetWindowPos(hwnd, HWND_TOP, rect.x, rect.y, rect.w, rect.h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
  return hwnd;
}

int AbsDiff(int a, int b) { return a > b ? a - b : b - a; }

Point CenterOf(const Rect& rect) { return Point{rect.x + rect.w / 2, rect.y + rect.h / 2}; }

}  // namespace

// WindowFrameRect 优先取 DWM 扩展边框（物理像素、去掉不可见拖拽边框），无边框窗与 GetWindowRect 一致
TEST(window_frame_rect_prefers_dwm_extended_bounds) {
  const Rect desktop = xcap::VirtualDesktopRect();
  ASSERT_TRUE(desktop.w > 0 && desktop.h > 0);

  HINSTANCE instance = ::GetModuleHandleW(nullptr);
  HWND a = CreateProbeWindow(instance, Rect{desktop.x + 120, desktop.y + 120, 420, 300});
  HWND b = CreateProbeWindow(instance, Rect{desktop.x + 640, desktop.y + 460, 320, 240});
  ASSERT_TRUE(a != nullptr);
  ASSERT_TRUE(b != nullptr);

  RECT native{};
  ASSERT_TRUE(::GetWindowRect(a, &native) != FALSE);
  const Rect frame = xcap::WindowFrameRect(a);
  EXPECT_TRUE(AbsDiff(frame.x, native.left) <= 1);
  EXPECT_TRUE(AbsDiff(frame.y, native.top) <= 1);
  EXPECT_TRUE(AbsDiff(frame.w, native.right - native.left) <= 1);
  EXPECT_TRUE(AbsDiff(frame.h, native.bottom - native.top) <= 1);
  // DWM 边框永远不会比窗口矩形更大（不可见拖拽边框不属于选区）
  EXPECT_TRUE(frame.w <= native.right - native.left);
  EXPECT_TRUE(frame.h <= native.bottom - native.top);
  // 非法句柄不崩溃，返回空矩形
  EXPECT_TRUE(xcap::WindowFrameRect(nullptr).Empty());

  ::DestroyWindow(b);
  ::DestroyWindow(a);
}

// 真实 HWND → 候选 → 命中 的完整链路：窗口中心必须命中该窗口，候选矩形来自 DWM 边框
TEST(window_hit_test_picks_window_under_point) {
  const Rect desktop = xcap::VirtualDesktopRect();
  ASSERT_TRUE(desktop.w > 0 && desktop.h > 0);

  HINSTANCE instance = ::GetModuleHandleW(nullptr);
  HWND a = CreateProbeWindow(instance, Rect{desktop.x + 120, desktop.y + 120, 420, 300});
  HWND b = CreateProbeWindow(instance, Rect{desktop.x + 640, desktop.y + 460, 320, 240});
  ASSERT_TRUE(a != nullptr);
  ASSERT_TRUE(b != nullptr);

  // ownProcessId 传 0：把本进程探针窗当作"第三方窗口"，才能验证命中链路
  const std::vector<WindowCandidate> candidates = xcap::CollectWindowCandidates({a, b}, 0);
  ASSERT_EQ(2u, candidates.size());

  const Rect frameA = xcap::WindowFrameRect(a);
  const Rect frameB = xcap::WindowFrameRect(b);
  EXPECT_TRUE(candidates[0].rect == frameA);
  EXPECT_TRUE(candidates[1].rect == frameB);
  EXPECT_TRUE(candidates[0].visible);
  EXPECT_FALSE(candidates[0].minimized);
  EXPECT_FALSE(candidates[0].toolWindow);
  EXPECT_FALSE(candidates[0].ownWindow);
  // 入参顺序即 Z 序：首元素最上层
  EXPECT_TRUE(candidates[0].zOrder > candidates[1].zOrder);

  const Point centerA = CenterOf(frameA);
  const Point centerB = CenterOf(frameB);
  EXPECT_EQ(0, xcap::PickWindowCandidate(candidates, centerA));
  EXPECT_EQ(1, xcap::PickWindowCandidate(candidates, centerB));

  const WindowHit hitA = xcap::ResolveHit(candidates, centerA, desktop);
  EXPECT_FALSE(hitA.isDesktop);
  EXPECT_TRUE(hitA.physicalRect == frameA);
  const WindowHit hitB = xcap::ResolveHit(candidates, centerB, desktop);
  EXPECT_TRUE(hitB.physicalRect == frameB);

  ::DestroyWindow(b);
  ::DestroyWindow(a);
}

// 空白处退化为虚拟桌面：无窗口覆盖时 isDesktop=true 且矩形等于虚拟桌面
TEST(window_hit_test_falls_back_to_virtual_desktop) {
  const Rect desktop = xcap::VirtualDesktopRect();
  ASSERT_TRUE(desktop.w > 0 && desktop.h > 0);

  // 虚拟桌面之外不可能有窗口覆盖 → 必走桌面回退
  const WindowHit outside = xcap::HitTestAt(Point{desktop.x - 4000, desktop.y - 4000});
  EXPECT_TRUE(outside.isDesktop);
  EXPECT_TRUE(outside.physicalRect == desktop);

  // 当前桌面若真露出一块壁纸，那一点也必须报桌面而不是某个窗口
  bool found = false;
  for (int y = desktop.y; y < desktop.Bottom() && !found; y += 64) {
    for (int x = desktop.x; x < desktop.Right(); x += 64) {
      const POINT probe{x, y};
      HWND root = ::GetAncestor(::WindowFromPoint(probe), GA_ROOT);
      if (root == nullptr) {
        continue;
      }
      wchar_t className[64] = {};
      ::GetClassNameW(root, className, 64);
      if (::wcscmp(className, L"Progman") != 0 && ::wcscmp(className, L"WorkerW") != 0) {
        continue;
      }
      const WindowHit desktopHit = xcap::HitTestAt(Point{x, y});
      EXPECT_TRUE(desktopHit.isDesktop);
      EXPECT_TRUE(desktopHit.physicalRect == desktop);
      found = true;
      break;
    }
  }
  // 整屏被窗口占满时找不到裸露桌面，此时不做判定（避免测试绑定当前桌面布局）
}

// 任务栏：悬停任务栏只选中任务栏矩形，不能退化成整个虚拟桌面
TEST(window_hit_test_selects_taskbar_not_desktop) {
  const Rect desktop = xcap::VirtualDesktopRect();
  ASSERT_TRUE(desktop.w > 0 && desktop.h > 0);

  HWND tray = ::FindWindowW(L"Shell_TrayWnd", nullptr);
  // 资源管理器未运行（无任务栏）时不做判定，避免测试绑定当前桌面环境
  if (tray == nullptr) {
    return;
  }

  const Rect trayFrame = xcap::WindowFrameRect(tray);
  ASSERT_TRUE(!trayFrame.Empty());

  const std::vector<WindowCandidate> own = xcap::CollectWindowCandidates({tray}, 0);
  ASSERT_EQ(1u, own.size());
  EXPECT_TRUE(own[0].taskbar);
  EXPECT_TRUE(own[0].rect == trayFrame);

  // 任务栏中心（避开左侧"显示桌面"与图标区）：命中的必须是任务栏范围内的矩形，绝不是整个桌面
  const Point probe{trayFrame.x + trayFrame.w / 2, trayFrame.y + trayFrame.h / 2};
  const WindowHit hit = xcap::HitTestAt(probe);
  EXPECT_FALSE(hit.isDesktop);
  EXPECT_TRUE(hit.physicalRect.Contains(probe));
  // 命中矩形完整落在任务栏内（=任务栏本身，或压在任务栏上的任务栏子层）
  EXPECT_TRUE(hit.physicalRect == hit.physicalRect.Intersect(trayFrame));
}

// 本程序自有窗口（遮罩/悬浮条/设置窗）不参与命中：中心点不会命中自己
TEST(window_hit_test_never_hits_own_windows) {
  const Rect desktop = xcap::VirtualDesktopRect();
  ASSERT_TRUE(desktop.w > 0 && desktop.h > 0);

  HINSTANCE instance = ::GetModuleHandleW(nullptr);
  HWND own = CreateProbeWindow(instance, Rect{desktop.x + 200, desktop.y + 200, 400, 300});
  ASSERT_TRUE(own != nullptr);

  const Rect frame = xcap::WindowFrameRect(own);
  const Point center = CenterOf(frame);
  const WindowHit hit = xcap::HitTestAt(center);
  EXPECT_FALSE(hit.physicalRect == frame);
  // 结果要么是桌面，要么是真正覆盖该点的第三方窗口
  EXPECT_TRUE(hit.isDesktop || hit.physicalRect.Contains(center));

  ::DestroyWindow(own);
}

// 注入假候选：覆盖整个虚拟桌面的窗口按桌面返回，其上的普通窗口优先命中
TEST(window_hit_test_treats_full_screen_window_as_desktop) {
  const Rect desktop = xcap::VirtualDesktopRect();
  ASSERT_TRUE(desktop.w > 0 && desktop.h > 0);

  WindowCandidate background;
  background.rect = desktop;
  background.zOrder = 1;
  const Point emptyArea{desktop.x + 10, desktop.y + 10};
  const WindowHit backgroundHit = xcap::ResolveHit({background}, emptyArea, desktop);
  EXPECT_TRUE(backgroundHit.isDesktop);
  EXPECT_TRUE(backgroundHit.physicalRect == desktop);

  WindowCandidate app;
  app.rect = Rect{desktop.x + 100, desktop.y + 100, 200, 200};
  app.zOrder = 2;
  const WindowHit appHit = xcap::ResolveHit({background, app}, CenterOf(app.rect), desktop);
  EXPECT_FALSE(appHit.isDesktop);
  EXPECT_TRUE(appHit.physicalRect == app.rect);

  // 空候选列表同样退化为桌面
  const WindowHit none = xcap::ResolveHit({}, emptyArea, desktop);
  EXPECT_TRUE(none.isDesktop);
  EXPECT_TRUE(none.physicalRect == desktop);
}

// Win32 状态 → 候选标志：WS_EX_TOOLWINDOW / 可见性
TEST(window_candidate_flags_reflect_win32_state) {
  const Rect desktop = xcap::VirtualDesktopRect();
  ASSERT_TRUE(desktop.w > 0 && desktop.h > 0);

  HINSTANCE instance = ::GetModuleHandleW(nullptr);
  HWND tool = CreateProbeWindow(instance, Rect{desktop.x + 300, desktop.y + 700, 200, 160},
                                WS_EX_TOOLWINDOW);
  ASSERT_TRUE(tool != nullptr);

  const std::vector<WindowCandidate> toolCandidates = xcap::CollectWindowCandidates({tool}, 0);
  ASSERT_EQ(1u, toolCandidates.size());
  EXPECT_TRUE(toolCandidates[0].toolWindow);
  EXPECT_TRUE(toolCandidates[0].visible);

  ::ShowWindow(tool, SW_HIDE);
  const std::vector<WindowCandidate> hiddenCandidates = xcap::CollectWindowCandidates({tool}, 0);
  ASSERT_EQ(1u, hiddenCandidates.size());
  EXPECT_FALSE(hiddenCandidates[0].visible);

  ::DestroyWindow(tool);
}
