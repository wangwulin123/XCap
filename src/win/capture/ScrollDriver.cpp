#include "capture/ScrollDriver.h"

#include "infra/Log.h"

namespace xcap {
namespace {

// WH_MOUSE_LL 回调是 C 风格、拿不到 this：本进程只允许一个驱动实例
ScrollDriver* g_driver = nullptr;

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
      // 注入的转发器（测试或特殊框架）：结果如实上报，不再走 SendInput 回退
      lastForwardOk_ = forwarder_(target_, delta, screenPoint);
    } else {
      lastForwardOk_ = ForwardByPost(target_, delta, screenPoint);
      if (!lastForwardOk_) {
        // 少数自绘框架不响应 PostMessage：回退真实滚轮注入（指针已在区内）
        lastForwardOk_ = ForwardBySendInput(delta);
        if (lastForwardOk_) {
          SPDLOG_INFO("滚轮转发回退到 SendInput（目标不响应 PostMessage）");
        }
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

bool ScrollDriver::ForwardBySendInput(int delta) {
  INPUT input{};
  input.type = INPUT_MOUSE;
  input.mi.dwFlags = MOUSEEVENTF_WHEEL;
  input.mi.mouseData = static_cast<DWORD>(delta);
  return ::SendInput(1, &input, sizeof(input)) == 1;
}

LRESULT CALLBACK ScrollDriver::HookProc(int code, WPARAM wParam, LPARAM lParam) {
  if (code == HC_ACTION && wParam == WM_MOUSEWHEEL && g_driver != nullptr) {
    const auto* info = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
    const int delta = static_cast<short>(HIWORD(info->mouseData));
    if (g_driver->HandleWheel(delta, Point{info->pt.x, info->pt.y})) {
      return 1;  // 拦截：不再传给前台窗口
    }
  }
  return ::CallNextHookEx(nullptr, code, wParam, lParam);
}

}  // namespace xcap
