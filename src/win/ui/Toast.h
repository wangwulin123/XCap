// 右下角结果轻提示：成功/失败图标 + 标题 + 副文 + 底部 2px 进度条（实施计划 T1.9）
// 分层窗 + UpdateLayeredWindow，与 FloatBar 同一套绘制/提交方式。
#pragma once

#include <windows.h>

#include <functional>
#include <string>

#include "DesignTokens.h"
#include "capture/DpiHelper.h"
#include "session.h"
#include "ui/D2DRenderer.h"

namespace xcap {

enum class ToastKind {
  Success = 0,  // 勾
  Failed = 1,   // 叉
  Info = 2,     // 品牌色圆点：中性说明（如"功能未开放"），既不报失败也不宣称成功
};

struct ToastLayout {
  float x = 0.f;  // 锚定屏工作区 DIP 坐标
  float y = 0.f;
  float w = 0.f;
  float h = 0.f;
};

// 纯函数：贴工作区右下角（距右 kToastRight、距下 kToastBottom）
ToastLayout SolveToastLayout(const RectF& workAreaDip, float toastWidthDip, float toastHeightDip);

class Toast {
 public:
  // 可注入时钟：默认 GetTickCount64，测试里换成假时钟驱动 3s 计时
  using Clock = std::function<ULONGLONG()>;

  Toast() = default;
  ~Toast();

  Toast(const Toast&) = delete;
  Toast& operator=(const Toast&) = delete;

  bool Create(HINSTANCE instance, D2DRenderer* renderer);
  // subtitle 可为空；高度随标题/副文自适应
  void Show(const MonitorInfo& monitor, ToastKind kind, const std::wstring& title,
            const std::wstring& subtitle = std::wstring());
  void Hide();
  bool IsVisible() const { return visible_; }
  HWND hwnd() const { return hwnd_; }

  // 由外部（消息循环/定时器/测试）驱动：到点自动消失，否则按剩余时间重绘进度条
  void Update();
  // 剩余时间比例：1 = 刚开始，0 = 已到点（未显示时为 0）
  float ProgressRatio() const;
  void SetClockForTest(Clock clock) { clock_ = std::move(clock); }

  ToastKind kind() const { return kind_; }
  tok::Color iconColor() const;
  const std::wstring& title() const { return title_; }
  const std::wstring& subtitle() const { return subtitle_; }

  // 实测尺寸（DIP，已含最小宽下限）
  float widthDip() const { return widthDip_; }
  float heightDip() const { return heightDip_; }
  // 当前窗口矩形（物理像素，虚拟桌面坐标）
  const Rect& physicalRect() const { return physicalRect_; }

 private:
  static LRESULT CALLBACK WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  LRESULT HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  void MeasureContent();
  void EnsureSurface();
  void Paint();
  void ReleaseSurface();
  ULONGLONG Now() const;

  HWND hwnd_ = nullptr;
  HINSTANCE instance_ = nullptr;
  D2DRenderer* renderer_ = nullptr;
  Clock clock_;
  ULONGLONG shownAtMs_ = 0;
  ToastKind kind_ = ToastKind::Success;
  std::wstring title_;
  std::wstring subtitle_;
  bool visible_ = false;
  MonitorInfo monitor_;
  RectF workAreaDip_;
  Rect physicalRect_;
  float widthDip_ = 0.f;
  float heightDip_ = 0.f;
  int subtitleLines_ = 0;

  HDC memoryDc_ = nullptr;
  HBITMAP bitmap_ = nullptr;
  HGDIOBJ oldBitmap_ = nullptr;
  void* bits_ = nullptr;
  int surfaceWidth_ = 0;
  int surfaceHeight_ = 0;
};

}  // namespace xcap
