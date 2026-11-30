#include "capture/WindowHitTest.h"

#include <dwmapi.h>

#include <cwchar>
#include <iterator>

#include "capture/MonitorManager.h"

namespace xcap {
namespace {

BOOL CALLBACK CollectTopLevelWindowProc(HWND hwnd, LPARAM context) {
  auto* windows = reinterpret_cast<std::vector<HWND>*>(context);
  windows->push_back(hwnd);
  // EnumWindows 自带 Z 序（顶层在前），按枚举顺序累积即可
  return TRUE;
}

// DWM 隐身：虚拟桌面切换后残留的窗口、被挂起的 UWP 等看不见却仍占 Z 序
bool IsCloaked(HWND hwnd) {
  DWORD cloaked = 0;
  if (FAILED(::DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)))) {
    return false;
  }
  return cloaked != 0;
}

// 任务栏：主屏 Shell_TrayWnd、副屏 Shell_SecondaryTrayWnd。两者都带 WS_EX_TOOLWINDOW，
// 会被工具窗软排除规则让位给桌面层，必须按类名单独认出来（悬停任务栏只选任务栏）
bool IsTaskbar(HWND hwnd) {
  wchar_t className[64] = {};
  if (::GetClassNameW(hwnd, className, static_cast<int>(std::size(className))) == 0) {
    return false;
  }
  return wcscmp(className, L"Shell_TrayWnd") == 0 || wcscmp(className, L"Shell_SecondaryTrayWnd") == 0;
}

}  // namespace

Rect WindowFrameRect(HWND hwnd) {
  if (hwnd == nullptr) {
    return Rect{};
  }

  // 首选 DWM 扩展边框：物理像素，并去掉了 Win10/11 不可见的拖拽边框
  RECT dwm{};
  if (SUCCEEDED(::DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &dwm, sizeof(dwm)))) {
    const Rect frame{dwm.left, dwm.top, dwm.right - dwm.left, dwm.bottom - dwm.top};
    if (!frame.Empty()) {
      return frame;
    }
  }

  // 回退：DWM 关闭、窗口尚未被 DWM 接管等情况
  RECT native{};
  if (!::GetWindowRect(hwnd, &native)) {
    return Rect{};
  }
  return Rect{native.left, native.top, native.right - native.left, native.bottom - native.top};
}

Rect VirtualDesktopRect() {
  const Rect bounds = VirtualDesktopBounds(EnumerateMonitors());
  if (!bounds.Empty()) {
    return bounds;
  }
  return Rect{::GetSystemMetrics(SM_XVIRTUALSCREEN), ::GetSystemMetrics(SM_YVIRTUALSCREEN),
              ::GetSystemMetrics(SM_CXVIRTUALSCREEN), ::GetSystemMetrics(SM_CYVIRTUALSCREEN)};
}

std::vector<WindowCandidate> CollectWindowCandidates(const std::vector<HWND>& windows,
                                                     DWORD ownProcessId) {
  std::vector<WindowCandidate> candidates;
  candidates.reserve(windows.size());

  const int topZOrder = static_cast<int>(windows.size());
  for (size_t i = 0; i < windows.size(); ++i) {
    WindowCandidate candidate;
    candidate.zOrder = topZOrder - static_cast<int>(i);

    HWND hwnd = windows[i];
    if (hwnd != nullptr) {
      candidate.rect = WindowFrameRect(hwnd);
      candidate.visible = ::IsWindowVisible(hwnd) != FALSE;
      candidate.minimized = ::IsIconic(hwnd) != FALSE;
      candidate.cloaked = IsCloaked(hwnd);

      const LONG_PTR exStyle = ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
      candidate.toolWindow = (exStyle & WS_EX_TOOLWINDOW) != 0;
      candidate.topmost = (exStyle & WS_EX_TOPMOST) != 0;
      candidate.taskbar = IsTaskbar(hwnd);
      candidate.noActivate = (exStyle & WS_EX_NOACTIVATE) != 0;
      candidate.clickThrough = (exStyle & WS_EX_TRANSPARENT) != 0;

      DWORD processId = 0;
      ::GetWindowThreadProcessId(hwnd, &processId);
      candidate.ownWindow = ownProcessId != 0 && processId == ownProcessId;
    }
    // 空句柄或取不到矩形的窗口保持零面积，交给过滤规则排除

    candidates.push_back(candidate);
  }
  return candidates;
}

WindowHit ResolveHit(const std::vector<WindowCandidate>& candidates, Point physicalPoint,
                     const Rect& virtualDesktop) {
  const int index = PickWindowCandidate(candidates, physicalPoint);
  if (index < 0) {
    return WindowHit{virtualDesktop, true};
  }

  const Rect& rect = candidates[static_cast<size_t>(index)].rect;
  // 覆盖整个虚拟桌面的窗口（壁纸/桌面层）对用户等价于"没命中窗口"
  const bool coversDesktop = !virtualDesktop.Empty() && rect.x <= virtualDesktop.x &&
                             rect.y <= virtualDesktop.y && rect.Right() >= virtualDesktop.Right() &&
                             rect.Bottom() >= virtualDesktop.Bottom();
  return WindowHit{rect, coversDesktop};
}

WindowHit HitTestAt(Point physicalPoint) {
  const Rect virtualDesktop = VirtualDesktopRect();

  std::vector<HWND> windows;
  ::EnumWindows(CollectTopLevelWindowProc, reinterpret_cast<LPARAM>(&windows));

  const std::vector<WindowCandidate> candidates =
      CollectWindowCandidates(windows, ::GetCurrentProcessId());
  return ResolveHit(candidates, physicalPoint, virtualDesktop);
}

HWND TargetWindowAt(Point physicalPoint) {
  // 优先取光标下最深的窗口（滚轮消息通常要发给子控件才生效）；
  // 遮罩挖洞后该点已经露给目标窗口，WindowFromPoint 能直接命中它
  POINT point{physicalPoint.x, physicalPoint.y};
  HWND direct = ::WindowFromPoint(point);
  if (direct != nullptr) {
    DWORD pid = 0;
    ::GetWindowThreadProcessId(direct, &pid);
    if (pid != ::GetCurrentProcessId()) {
      return direct;
    }
  }
  // 回退：用候选规则找「点下方最上层的别人家窗口」（遮罩还没挖洞等情况）
  std::vector<HWND> windows;
  ::EnumWindows(CollectTopLevelWindowProc, reinterpret_cast<LPARAM>(&windows));
  const std::vector<WindowCandidate> candidates =
      CollectWindowCandidates(windows, ::GetCurrentProcessId());
  const int index = PickWindowCandidate(candidates, physicalPoint);
  if (index < 0 || index >= static_cast<int>(windows.size())) {
    return ::GetDesktopWindow();
  }
  return windows[static_cast<size_t>(index)];
}

}  // namespace xcap
