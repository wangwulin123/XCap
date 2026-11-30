// 长截图预览条（实施计划 T2.4a/T2.4b）：宽 68、头部「预览 / N 屏」、缩略图、底部 3px 进度。
// 位置与高度全部来自 LayoutArbiter::Solve（四档：右 → 左 → 采集区内 → 迷你徽标）。
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>

#include "DesignTokens.h"
#include "LayoutArbiter.h"
#include "capture/DpiHelper.h"
#include "session.h"
#include "ui/D2DRenderer.h"

namespace xcap {

// 纯函数：缩略图高度 = min(max(80, 采集区高 − 头部 36 − 安全 16), 90 + 帧数 × 16)
// 头部固定 36（原型 LFP_LABEL），窗口总高 = 缩略图 + 头部
struct PreviewBarSize {
  float widthDip = tok::kPreviewW;
  float thumbDip = 0.f;
  float totalDip = 0.f;
  bool mini = false;
};
PreviewBarSize SolvePreviewBarSize(int frameCount, float captureAreaHeightDip);

class PreviewBar {
 public:
  PreviewBar() = default;
  ~PreviewBar();

  PreviewBar(const PreviewBar&) = delete;
  PreviewBar& operator=(const PreviewBar&) = delete;

  bool Create(HINSTANCE instance, D2DRenderer* renderer);

  // 摆位并显示：capturePhysical 为采集区（虚拟桌面物理像素），frameCount 决定高度
  void Show(const MonitorInfo& anchorMonitor, const Rect& capturePhysical, int frameCount);
  void Hide();
  bool IsVisible() const { return visible_; }
  HWND hwnd() const { return hwnd_; }

  const Rect& physicalRect() const { return windowRect_; }
  LayoutOutput::PVPlace place() const { return place_; }
  const PreviewBarSize& size() const { return size_; }
  int frameCount() const { return frameCount_; }

  // 测试：最近一次提交前的预乘 DIB（BGRA）
  const uint32_t* surfaceBitsForTest() const { return surfaceBits_; }
  int surfaceWidthForTest() const { return surfaceWidth_; }
  int surfaceHeightForTest() const { return surfaceHeight_; }

 private:
  static LRESULT CALLBACK WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);
  void EnsureSurface();
  void Paint();

  HWND hwnd_ = nullptr;
  HINSTANCE instance_ = nullptr;
  D2DRenderer* renderer_ = nullptr;
  bool visible_ = false;
  MonitorInfo monitor_;
  Rect windowRect_;
  LayoutOutput::PVPlace place_ = LayoutOutput::PVPlace::Right;
  PreviewBarSize size_;
  int frameCount_ = 0;

  HDC memoryDc_ = nullptr;
  HBITMAP bitmap_ = nullptr;
  HGDIOBJ oldBitmap_ = nullptr;
  uint32_t* surfaceBits_ = nullptr;
  int surfaceWidth_ = 0;
  int surfaceHeight_ = 0;
};

}  // namespace xcap
