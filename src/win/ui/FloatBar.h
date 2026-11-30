// 顶部悬浮条：热键提示 + 截图/长截图两个入口（实施计划 T1.1e，交互在 T1.3/T1.5）
//
// 视觉基准是产品原型 docs/XCap-原型-v2-2026-11-29.html 的 .floatbar（L319-L342）：
// top 16 / 高 40 / 圆角 12 / 内边距 5 / 元素间距 2；
// 热键提示 mono 10.5 白 50%（左右内边距 6/8）、分隔线 1×18（左右外边距 3）、
// 按钮高 30 / 左右内边距 12 / 圆角 8 / 图标 17 / 图文间距 7 / 文案 12.5。
#pragma once

#include <windows.h>

#include <cstdint>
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

// 悬浮条按钮的文案（原型 .fb-btn 文本，逐字一致）
const wchar_t* FloatBarLabel(FloatBarMode mode);

// 单个按钮的几何（DIP，相对悬浮条左上）
struct FloatBarButton {
  float x = 0.f;
  float y = 0.f;
  float w = 0.f;
  float h = 0.f;
  float iconX = 0.f;
  float iconY = 0.f;
  float iconSize = 0.f;
  float labelX = 0.f;
  float labelWidth = 0.f;
};

// 悬浮条横排结果（DIP）：提示 / 两条分隔线 / 两个按钮
struct FloatBarContent {
  float width = 0.f;
  float tipX = 0.f;
  float tipWidth = 0.f;
  float sepX[2] = {0.f, 0.f};
  float sepH = 0.f;
  FloatBarButton buttons[2];
};

// 纯函数：按实测文本宽推出整条横排（浮层尺寸全部实测，不写死）
FloatBarContent SolveFloatBarContent(float hotkeyWidthDip, float captureLabelWidthDip,
                                     float longShotLabelWidthDip);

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

  // 快捷键改了之后更新左侧提示（按新文字重新实测宽度；显示中会立即重排重绘）
  void SetHotkeyText(const std::wstring& hotkeyText);

  // 实测尺寸（DIP）
  float measuredWidthDip() const { return barWidthDip_; }
  float heightDip() const { return tok::kFloatBarH; }
  // 当前窗口矩形（物理像素）
  const Rect& physicalRect() const { return physicalRect_; }
  // 当前横排（DIP）
  const FloatBarContent& content() const { return content_; }
  const std::wstring& hotkeyText() const { return hotkeyText_; }

  // 命中测试（虚拟桌面物理坐标）：返回命中的按钮，未命中返回 -1
  int HitTest(Point physical) const;
  void SetOnButton(std::function<void(int index)> callback) { onButton_ = std::move(callback); }

  int hoverIndex() const { return hoverIndex_; }
  // 悬停态注入点：真实鼠标消息与测试共用同一条重绘路径
  void SetHoverIndexForTest(int index);

  // 分层窗内容无法用 BitBlt 回读，测试直接取提交前的预乘 DIB 像素（BGRA）
  const uint32_t* surfaceBitsForTest() const { return surfaceBits_; }
  int surfaceWidthForTest() const { return surfaceWidth_; }
  int surfaceHeightForTest() const { return surfaceHeight_; }

 private:
  static LRESULT CALLBACK WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  LRESULT HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  void MeasureContent();
  void EnsureSurface();
  void Paint();
  void UpdateHover(int index);

  HWND hwnd_ = nullptr;
  HINSTANCE instance_ = nullptr;
  D2DRenderer* renderer_ = nullptr;
  std::wstring hotkeyText_;
  FloatBarMode mode_ = FloatBarMode::Capture;
  bool visible_ = false;
  MonitorInfo monitor_;
  Rect physicalRect_;
  float barWidthDip_ = 0.f;
  FloatBarContent content_;
  int hoverIndex_ = -1;

  HDC memoryDc_ = nullptr;
  HBITMAP bitmap_ = nullptr;
  HGDIOBJ oldBitmap_ = nullptr;
  uint32_t* surfaceBits_ = nullptr;
  int surfaceWidth_ = 0;
  int surfaceHeight_ = 0;

  std::function<void(int)> onButton_;
};

}  // namespace xcap
