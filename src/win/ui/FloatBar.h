// 顶部悬浮条：热键提示 + 截图/长截图两个入口（实施计划 T1.1e，交互在 T1.3/T1.5）
#pragma once

#include <windows.h>

#include <functional>
#include <string>

#include "DesignTokens.h"
#include "capture/DpiHelper.h"
#include "session.h"
#include "ui/D2DRenderer.h"

namespace xcap {

struct FloatBarLayout {
  float x = 0.f;  // 锚定屏工作区 DIP 坐标
  float y = 0.f;
  float w = 0.f;  // 实测内容宽
  float h = 0.f;
};

// 纯函数：水平居中、距工作区顶部 kFloatBarTop
FloatBarLayout SolveFloatBarLayout(const RectF& workAreaDip, float barWidthDip, float barHeightDip);

enum class FloatBarMode {
  Capture = 0,  // 「截图」
  LongShot = 1, // 「长截图」
};

class FloatBar {
 public:
  FloatBar() = default;
  ~FloatBar();

  FloatBar(const FloatBar&) = delete;
  FloatBar& operator=(const FloatBar&) = delete;

  bool Create(HINSTANCE instance, D2DRenderer* renderer, const std::wstring& hotkeyText);
  void Show(const MonitorInfo& anchorMonitor);
  void Hide();
  bool IsVisible() const { return visible_; }
  HWND hwnd() const { return hwnd_; }

  void SetMode(FloatBarMode mode);
  FloatBarMode mode() const { return mode_; }

  // 实测尺寸（DIP）
  float measuredWidthDip() const { return barWidthDip_; }
  float heightDip() const { return tok::kFloatBarH; }
  // 当前窗口矩形（物理像素）
  const Rect& physicalRect() const { return physicalRect_; }

  // 命中测试（虚拟桌面物理坐标）：返回命中的按钮，未命中返回 -1
  int HitTest(Point physical) const;
  void SetOnButton(std::function<void(int index)> callback) { onButton_ = std::move(callback); }

 private:
  static LRESULT CALLBACK WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  LRESULT HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  void MeasureContent();
  void EnsureSurface();
  void Paint();

  HWND hwnd_ = nullptr;
  HINSTANCE instance_ = nullptr;
  D2DRenderer* renderer_ = nullptr;
  std::wstring hotkeyText_;
  FloatBarMode mode_ = FloatBarMode::Capture;
  bool visible_ = false;
  MonitorInfo monitor_;
  Rect physicalRect_;
  float barWidthDip_ = 0.f;

  HDC memoryDc_ = nullptr;
  HBITMAP bitmap_ = nullptr;
  HGDIOBJ oldBitmap_ = nullptr;
  int surfaceWidth_ = 0;
  int surfaceHeight_ = 0;

  std::function<void(int)> onButton_;
};

}  // namespace xcap
