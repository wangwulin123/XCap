// 遮罩窗（每屏一个）：显示冻结的桌面快照，Esc/右键退出（实施计划 T1.1c，绘制细化见 T1.1d）
#pragma once

#include <windows.h>

#include <functional>

#include "IScreenCapture.h"
#include "geometry.h"
#include "session.h"

namespace xcap {

class OverlayWindow {
 public:
  OverlayWindow() = default;
  ~OverlayWindow();

  OverlayWindow(const OverlayWindow&) = delete;
  OverlayWindow& operator=(const OverlayWindow&) = delete;

  bool Create(HINSTANCE instance, const MonitorInfo& monitor);
  void Destroy();

  // 冻结快照：与显示器物理尺寸一致，绘制时 1:1 不缩放
  void SetSnapshot(CapturedBitmap snapshot);
  // 压暗强度（0 = 不压暗，1 = 全黑）；T1.1d 使用
  void SetDimAlpha(float alpha) { dimAlpha_ = alpha; }
  // 选区（虚拟桌面物理坐标）；空表示无选区
  void SetSelection(const Rect& selection);
  const Rect& selection() const { return selection_; }

  void Show();
  void Hide();
  bool IsVisible() const { return visible_; }

  HWND hwnd() const { return hwnd_; }
  const MonitorInfo& monitor() const { return monitor_; }

  void SetOnDismiss(std::function<void()> callback) { onDismiss_ = std::move(callback); }
  // 鼠标/键盘事件回调（参数为虚拟桌面物理坐标），T1.2/T1.3 接线
  void SetOnPointer(std::function<void(UINT message, WPARAM wParam, Point physical)> callback) {
    onPointer_ = std::move(callback);
  }

  void Repaint();

 private:
  static LRESULT CALLBACK WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  LRESULT HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  void EnsureBackBuffer(HDC targetDc);
  void Paint(HDC dc);
  Point ToPhysical(LPARAM lParam) const;
  void Dismiss();

  HWND hwnd_ = nullptr;
  HINSTANCE instance_ = nullptr;
  MonitorInfo monitor_;
  CapturedBitmap snapshot_;
  HDC backDc_ = nullptr;
  HBITMAP backBitmap_ = nullptr;
  HGDIOBJ backOld_ = nullptr;
  int backWidth_ = 0;
  int backHeight_ = 0;
  float dimAlpha_ = 0.0f;
  Rect selection_;
  bool visible_ = false;
  std::function<void()> onDismiss_;
  std::function<void(UINT, WPARAM, Point)> onPointer_;
};

}  // namespace xcap
