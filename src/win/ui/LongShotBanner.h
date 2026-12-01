// 长截图横幅（原型 .lf-banner，2026-12 修订）：贴在采集区内部顶部居中。
// 引导文案与异常告警共用一条横幅；滚动第一帧即收起，之后本次会话不再出现。
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>

#include "DesignTokens.h"
#include "capture/DpiHelper.h"
#include "session.h"
#include "ui/D2DRenderer.h"

namespace xcap {

enum class BannerKind { Hint = 0, Warn };

class LongShotBanner {
 public:
  LongShotBanner() = default;
  ~LongShotBanner();

  LongShotBanner(const LongShotBanner&) = delete;
  LongShotBanner& operator=(const LongShotBanner&) = delete;

  bool Create(HINSTANCE instance, D2DRenderer* renderer);
  // text 为空即收起
  void Show(const MonitorInfo& anchorMonitor, const Rect& capturePhysical, const std::wstring& text,
            BannerKind kind = BannerKind::Hint);
  void Hide();
  bool IsVisible() const { return visible_; }
  const std::wstring& text() const { return text_; }
  BannerKind kind() const { return kind_; }
  HWND hwnd() const { return hwnd_; }
  const Rect& physicalRect() const { return windowRect_; }

  // 测试：最近一次提交前的预乘 DIB（BGRA）
  const uint32_t* surfaceBitsForTest() const { return bits_; }
  int surfaceWidthForTest() const { return surfaceWidth_; }
  int surfaceHeightForTest() const { return surfaceHeight_; }

 private:
  static LRESULT CALLBACK WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);
  void Paint();
  bool EnsureSurface(int width, int height);

  HWND hwnd_ = nullptr;
  D2DRenderer* renderer_ = nullptr;
  MonitorInfo monitor_;
  Rect windowRect_;
  std::wstring text_;
  BannerKind kind_ = BannerKind::Hint;
  bool visible_ = false;

  HDC dc_ = nullptr;
  HBITMAP bitmap_ = nullptr;
  HGDIOBJ oldBitmap_ = nullptr;
  uint32_t* bits_ = nullptr;
  int surfaceWidth_ = 0;
  int surfaceHeight_ = 0;
};

}  // namespace xcap
