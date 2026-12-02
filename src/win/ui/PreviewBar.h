// 长截图预览图（原型 2026-12 修订）：真实拼接图的等比缩小版。
// 初始宽 = 采集区宽 × 1/3；右 → 左 → 上 → 下 → 全屏内嵌五档定位；
// 撞到工作区边缘 4px 后锁高、等比收窄宽度；内嵌档吸顶采集区右上角、初始宽 × 1/4，
// 拼接高到采集区高 1/2 后宽高等比缩小；外框五档统一与「初始位置矩形」同蓝，
// 初始区域的浅蓝遮罩只在长图超出首屏后出现（首帧时不蒙整张预览）。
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

// 缩略图像素（调用期间有效，PreviewBar 内部只读不持有）
struct PreviewImage {
  const uint32_t* pixels = nullptr;
  int width = 0;
  int height = 0;
};

class PreviewBar {
 public:
  PreviewBar() = default;
  ~PreviewBar();

  PreviewBar(const PreviewBar&) = delete;
  PreviewBar& operator=(const PreviewBar&) = delete;

  bool Create(HINSTANCE instance, D2DRenderer* renderer);

  // 摆位并显示：capturePhysical 为采集区（虚拟桌面物理像素），frameCount 不含首帧；
  // decisionSizeDip 用于内嵌档给决策条预留高度；
  // viewportTopRatio / viewportHeightRatio ＝「当前视口」在长图中的起止比例（0~1），
  // 预览按它画跟随滚动的视口矩形；heightRatio ≤ 0 时退回按选区高度画（兼容旧调用）
  void Show(const MonitorInfo& anchorMonitor, const Rect& capturePhysical, int frameCount,
            const PreviewImage& image, float decisionWidthDip, float decisionHeightDip,
            float viewportTopRatio = 0.f, float viewportHeightRatio = 0.f);
  void Hide();
  bool IsVisible() const { return visible_; }
  HWND hwnd() const { return hwnd_; }

  const Rect& physicalRect() const { return windowRect_; }
  LayoutOutput::PVPlace place() const { return place_; }
  int frameCount() const { return frameCount_; }
  float scale() const { return scale_; }

  // 测试：最近一次提交前的预乘 DIB（BGRA）
  const uint32_t* surfaceBitsForTest() const { return surfaceBits_; }
  int surfaceWidthForTest() const { return surfaceWidth_; }
  int surfaceHeightForTest() const { return surfaceHeight_; }

 private:
  static LRESULT CALLBACK WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);
  void EnsureSurface();
  void Paint(const PreviewImage& image);

  HWND hwnd_ = nullptr;
  HINSTANCE instance_ = nullptr;
  D2DRenderer* renderer_ = nullptr;
  bool visible_ = false;
  MonitorInfo monitor_;
  Rect windowRect_;
  LayoutOutput::PVPlace place_ = LayoutOutput::PVPlace::Right;
  int frameCount_ = 0;
  float scale_ = 0.f;
  float selBoxDip_ = 0.f;
  float viewportTopRatio_ = 0.f;     // 当前视口在长图中的起点比例（随滚动实时变化）
  float viewportHeightRatio_ = 0.f;  // 当前视口高度比例（0＝退回按选区高度画）
  bool showSelMask_ = false;  // 长图超出首屏后才标视口，避免首帧整张预览蒙蓝

  HDC memoryDc_ = nullptr;
  HBITMAP bitmap_ = nullptr;
  HGDIOBJ oldBitmap_ = nullptr;
  uint32_t* surfaceBits_ = nullptr;
  int surfaceWidth_ = 0;
  int surfaceHeight_ = 0;
};

}  // namespace xcap
