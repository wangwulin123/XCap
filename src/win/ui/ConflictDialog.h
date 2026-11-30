// 快捷键冲突弹窗（原型 P08，实施计划 T1.16）：启动时热键被占用，引导改键或取消后走托盘
#pragma once

#include <windows.h>

#include <functional>
#include <string>

#include "DesignTokens.h"
#include "capture/MonitorManager.h"
#include "geometry.h"
#include "ui/D2DRenderer.h"

namespace xcap {

class ConflictDialog {
 public:
  ConflictDialog() = default;
  ~ConflictDialog();

  ConflictDialog(const ConflictDialog&) = delete;
  ConflictDialog& operator=(const ConflictDialog&) = delete;

  bool Create(HINSTANCE instance, D2DRenderer* renderer);
  // 在锚定屏工作区居中显示；hotkeyText 形如「Ctrl+Shift+A」
  void Show(const MonitorInfo& anchorMonitor, const std::wstring& hotkeyText);
  void Hide();
  bool IsVisible() const { return visible_; }
  const Rect& physicalRect() const { return windowRect_; }

  // 取消 / 右上角关闭 / Esc：收进托盘（不阻断使用托盘截图）
  void SetOnCancel(std::function<void()> callback) { onCancel_ = std::move(callback); }
  // 修改快捷键（当前阶段设置页未交付，由上层决定落点）
  void SetOnModify(std::function<void()> callback) { onModify_ = std::move(callback); }

  // 测试与 E2E：按钮命中区（物理像素），index 0＝取消、1＝修改、2＝关闭
  Rect ButtonRectForTest(int index) const;

 private:
  static LRESULT CALLBACK WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  LRESULT HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);

  void MeasureContent();
  void EnsureSurface();
  void Paint();
  int HitTest(Point physical) const;
  void ApplyHover(int index);
  void ReleaseSurface();

  HINSTANCE instance_ = nullptr;
  D2DRenderer* renderer_ = nullptr;
  HWND hwnd_ = nullptr;
  MonitorInfo monitor_;
  std::wstring hotkeyText_ = L"Ctrl+Shift+A";
  std::wstring keycaps_[3] = {L"Ctrl", L"Shift", L"A"};
  Rect windowRect_;  // 物理像素
  Rect cancelRect_;  // 物理像素
  Rect modifyRect_;
  Rect closeRect_;
  bool visible_ = false;
  int hoverIndex_ = -1;

  HDC memoryDc_ = nullptr;
  HBITMAP bitmap_ = nullptr;
  HGDIOBJ oldBitmap_ = nullptr;
  uint32_t* surfaceBits_ = nullptr;
  int surfaceWidth_ = 0;
  int surfaceHeight_ = 0;

  std::function<void()> onCancel_;
  std::function<void()> onModify_;
};

}  // namespace xcap
