// 长截图滚轮驱动（实施计划 T2.1a/T2.1b）：本进程会话期间装低级鼠标钩子，
// 指针在采集区内时拦截滚轮并转发给目标窗口，区外放行。
// 不用注入 DLL、不用驱动（技术方案 §7.1）：钩子只在本进程存续，退出即卸载。
#pragma once

#include <windows.h>

#include <functional>

#include "geometry.h"

namespace xcap {

class ScrollDriver {
 public:
  // delta 与 WM_MOUSEWHEEL 同单位（一格 120）；inside 表示指针是否在采集区内
  using WheelHandler = std::function<void(int delta, Point screenPoint, bool inside)>;
  using Forwarder = std::function<bool(HWND target, int delta, Point screenPoint)>;

  ScrollDriver() = default;
  ~ScrollDriver();

  ScrollDriver(const ScrollDriver&) = delete;
  ScrollDriver& operator=(const ScrollDriver&) = delete;

  // 安装 WH_MOUSE_LL。必须在有消息循环的线程里调用（钩子回调靠该线程派发）
  bool Install();
  void Uninstall();
  bool installed() const { return hook_ != nullptr; }

  // 钩子回调的唯一出口：把滚轮 Post 给该窗口，回调立刻返回。
  // 转发（PostMessage/SendInput/切前台）必须由 UI 线程接到消息后再做
  void SetWheelSink(HWND sink, UINT message) {
    sink_ = sink;
    sinkMessage_ = message;
  }
  // 只投递、不阻塞：仅允许在钩子回调里调用
  bool PostWheel(int delta, Point screenPoint);

  void SetCaptureArea(const Rect& area) { area_ = area; }
  const Rect& captureArea() const { return area_; }
  void SetTargetWindow(HWND target) { target_ = target; }
  HWND targetWindow() const { return target_; }
  void SetOnWheel(WheelHandler handler) { onWheel_ = std::move(handler); }
  // 测试 / 极少数自绘框架的回退路径：返回 false 视为转发失败
  void SetForwarder(Forwarder forwarder) { forwarder_ = std::move(forwarder); }
  // 真机优先用 SendInput 注入真实滚轮（光标在采集区内＝目标窗口上，兼容性最好）；
  // --test-mode 关闭它，改用 PostMessage，避免测试期间动真实输入
  void SetUseInjection(bool use) { useInjection_ = use; }
  bool useInjection() const { return useInjection_; }
  bool lastForwardOk() const { return lastForwardOk_; }

  // UI 线程与测试共用：区内拦截并转发。绝不能从钩子回调里调用——
  // SendInput/切前台会让本线程与系统输入路径互等，UI 线程会永久卡死
  bool HandleWheel(int delta, Point screenPoint);

  // 默认转发：PostMessage(WM_MOUSEWHEEL)（坐标为屏幕坐标）；失败回退 SendInput
  static bool ForwardByPost(HWND target, int delta, Point screenPoint);
  // 注入真实滚轮前会把目标窗口临时提到前台（系统按焦点窗口投递滚轮），随后还原前台
  static bool ForwardBySendInput(HWND target, int delta);

 private:
  static LRESULT CALLBACK HookProc(int code, WPARAM wParam, LPARAM lParam);

  HHOOK hook_ = nullptr;
  // 钩子回调把滚轮投递到这里（消息窗口），由 UI 线程接管
  HWND sink_ = nullptr;
  UINT sinkMessage_ = 0;
  Rect area_;
  HWND target_ = nullptr;
  WheelHandler onWheel_;
  Forwarder forwarder_;
  // 默认沿用 PostMessage（测试安全）；真机由会话层打开注入优先
  bool useInjection_ = false;
  bool lastForwardOk_ = false;
};

}  // namespace xcap
