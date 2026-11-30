// 占位遮罩窗：黑色 50% 覆盖虚拟桌面，Esc 退出（实施计划 T0.7e）
// T1.1 会用"快照 + 四向压暗 + 选区挖洞"的真实遮罩替换本文件。
#pragma once

#include <windows.h>

#include <functional>

namespace xcap {

class OverlayWindow {
 public:
  OverlayWindow() = default;
  ~OverlayWindow();

  OverlayWindow(const OverlayWindow&) = delete;
  OverlayWindow& operator=(const OverlayWindow&) = delete;

  bool Create(HINSTANCE instance);
  void Show();
  void Hide();
  bool IsVisible() const { return visible_; }
  HWND hwnd() const { return hwnd_; }

  // Esc / 右键等"取消"动作触发
  void SetOnDismiss(std::function<void()> callback) { onDismiss_ = std::move(callback); }

 private:
  static LRESULT CALLBACK WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  LRESULT HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  void Dismiss();

  HWND hwnd_ = nullptr;
  bool visible_ = false;
  std::function<void()> onDismiss_;
};

}  // namespace xcap
