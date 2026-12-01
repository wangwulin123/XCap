#include "capture/ScrollDriver.h"

#include "infra/Log.h"

namespace xcap {
namespace {

// WH_MOUSE_LL 回调是 C 风格、拿不到 this：本进程只允许一个驱动实例
ScrollDriver* g_driver = nullptr;

// 自己注入的滚轮打这个标记（dwExtraInfo），钩子据此跳过，避免自拦截回环；
// 自动化测试等第三方注入没有这个标记，仍按真实输入处理
constexpr ULONG_PTR kForwardTag = 0x58434150u;  // 'XCAP'

}  // namespace

ScrollDriver::~ScrollDriver() { Uninstall(); }

bool ScrollDriver::Install() {
  if (hook_ != nullptr) {
    return true;
  }
  if (g_driver != nullptr && g_driver != this) {
    SPDLOG_WARN("已有滚轮驱动持有钩子，拒绝重复安装");
    return false;
  }
  hook_ = ::SetWindowsHookExW(WH_MOUSE_LL, &ScrollDriver::HookProc, ::GetModuleHandleW(nullptr), 0);
  if (hook_ == nullptr) {
    SPDLOG_ERROR("安装滚轮钩子失败：{}", ::GetLastError());
    return false;
  }
  g_driver = this;
  SPDLOG_INFO("滚轮钩子已安装（长截图采集期）");
  return true;
}

void ScrollDriver::Uninstall() {
  if (hook_ != nullptr) {
    ::UnhookWindowsHookEx(hook_);
    hook_ = nullptr;
    SPDLOG_INFO("滚轮钩子已卸载");
  }
  if (g_driver == this) {
    g_driver = nullptr;
  }
}

bool ScrollDriver::PostWheel(int delta, Point screenPoint) {
  if (sink_ == nullptr || sinkMessage_ == 0) {
    return false;
  }
  // 屏幕坐标可能为负（主屏左侧/上方的副屏）：按有符号 16 位打包，接收侧同样还原
  const LPARAM position =
      MAKELPARAM(static_cast<short>(screenPoint.x), static_cast<short>(screenPoint.y));
  return ::PostMessageW(sink_, sinkMessage_, static_cast<WPARAM>(delta), position) != FALSE;
}

bool ScrollDriver::HandleWheel(int delta, Point screenPoint) {
  lastForwardOk_ = false;
  const bool inside = !area_.Empty() && area_.Contains(screenPoint);
  if (!inside) {
    // 区外放行：由会话层提示「请在采集区内滚动」
    if (onWheel_) {
      onWheel_(delta, screenPoint, false);
    }
    return false;
  }
  if (target_ != nullptr && delta != 0) {
    if (forwarder_) {
      // 注入的转发器（测试或特殊框架）：结果如实上报，不再走额外回退
      lastForwardOk_ = forwarder_(target_, delta, screenPoint);
    } else if (useInjection_) {
      // 真机：光标已在采集区内（目标窗口上），注入真实滚轮兼容性最好；
      // 钩子回调会跳过注入事件，不会自我拦截
      lastForwardOk_ = ForwardBySendInput(target_, delta);
      if (!lastForwardOk_) {
        lastForwardOk_ = ForwardByPost(target_, delta, screenPoint);
      }
    } else {
      // 测试模式：只发消息，不动真实输入
      lastForwardOk_ = ForwardByPost(target_, delta, screenPoint);
      if (!lastForwardOk_) {
        lastForwardOk_ = ForwardBySendInput(target_, delta);
      }
    }
  }
  if (onWheel_) {
    onWheel_(delta, screenPoint, true);
  }
  return true;
}

bool ScrollDriver::ForwardByPost(HWND target, int delta, Point screenPoint) {
  // WM_MOUSEWHEEL 的 lParam 是屏幕坐标（与 WM_MOUSEMOVE 不同）
  const LPARAM position = MAKELPARAM(screenPoint.x, screenPoint.y);
  return ::PostMessageW(target, WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(delta)), position) !=
         FALSE;
}

bool ScrollDriver::ForwardBySendInput(HWND target, int delta) {
  // 系统把 WM_MOUSEWHEEL 发给「焦点窗口」而不是光标下窗口：注入前把目标临时提到前台，
  // 注入后立刻把前台还给原窗口（本进程此刻就是前台，切换不会被系统拒绝）
  HWND previous = ::GetForegroundWindow();
  HWND root = target != nullptr ? ::GetAncestor(target, GA_ROOT) : nullptr;
  if (root == nullptr || root == previous) {
    root = target;
  }
  if (root != nullptr && root != previous) {
    ::SetForegroundWindow(root);
  }
  INPUT input{};
  input.type = INPUT_MOUSE;
  input.mi.dwFlags = MOUSEEVENTF_WHEEL;
  input.mi.mouseData = static_cast<DWORD>(delta);
  // 打上自己的标记：钩子只跳过本驱动注入的滚轮，第三方注入（自动化测试）仍按真实输入处理
  input.mi.dwExtraInfo = kForwardTag;
  const bool ok = ::SendInput(1, &input, sizeof(input)) == 1;
  if (previous != nullptr && ::GetForegroundWindow() != previous) {
    ::SetForegroundWindow(previous);
  }
  return ok;
}

LRESULT CALLBACK ScrollDriver::HookProc(int code, WPARAM wParam, LPARAM lParam) {
  if (code == HC_ACTION && wParam == WM_MOUSEWHEEL && g_driver != nullptr) {
    const auto* info = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
    // 只跳过本驱动注入的滚轮（带标记），否则会被再次拦截形成回环
    if (info->dwExtraInfo == kForwardTag) {
      return ::CallNextHookEx(nullptr, code, wParam, lParam);
    }
    const int delta = static_cast<short>(HIWORD(info->mouseData));
    const Point point{info->pt.x, info->pt.y};
    const bool inside = !g_driver->area_.Empty() && g_driver->area_.Contains(point);
    // 回调里只投递、立刻返回：真机实测在钩子里同步 SendInput/切前台会让本线程
    // 卡死在 NtUserSendInput，钩子永不返回、消息循环停摆（2026-12-01 dump 结论）
    g_driver->PostWheel(delta, point);
    if (inside) {
      return 1;  // 拦截：等 UI 线程转发给目标窗口
    }
  }
  return ::CallNextHookEx(nullptr, code, wParam, lParam);
}

}  // namespace xcap
