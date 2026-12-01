// 遮罩窗（每屏一个）：显示冻结的桌面快照，Esc/右键退出（实施计划 T1.1c，绘制细化见 T1.1d）
#pragma once

#include <windows.h>

#include <functional>

#include "IScreenCapture.h"
#include "geometry.h"
#include "session.h"
#include "ui/D2DRenderer.h"

namespace xcap {

class OverlayWindow {
 public:
  OverlayWindow() = default;
  ~OverlayWindow();

  OverlayWindow(const OverlayWindow&) = delete;
  OverlayWindow& operator=(const OverlayWindow&) = delete;

  bool Create(HINSTANCE instance, const MonitorInfo& monitor);
  void Destroy();

  // 绘制器（alpha IGNORE，直接画到不透明快照上）；由宿主注入，T1.3c 用
  void SetRenderer(D2DRenderer* renderer) { renderer_ = renderer; }

  // 冻结快照：与显示器物理尺寸一致，绘制时 1:1 不缩放
  void SetSnapshot(CapturedBitmap snapshot);
  // 压暗强度（0 = 不压暗，1 = 全黑）；T1.1d 使用
  // 长截图态挖洞（T2.4/T2.7）：采集区从遮罩里扣掉，屏幕上露出目标窗口的实时内容，
  // GDI 抓屏才能抓到滚动的画面而不是冻结的快照。传空矩形取消挖洞。
  void SetHoleRect(const Rect& holePhysical);

  void SetDimAlpha(float alpha) { dimAlpha_ = alpha; }
  // 选区（虚拟桌面物理坐标）；空表示无选区
  void SetSelection(const Rect& selection);
  const Rect& selection() const { return selection_; }
  // 悬停高亮（T1.2c）：光标所在窗口矩形，选区为空时用它挖洞并画描边
  void SetHover(const Rect& hover);
  // 实际展示的框：选区优先，其次悬停高亮
  const Rect& displayRect() const { return selection_.Empty() ? hover_ : selection_; }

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
  // 只标脏不立即绘制：悬停高亮每帧都可能变，交给消息循环合并重绘
  void Invalidate();

  // 冻结快照（Show 时抓的整屏），决策动作合成选区图像时读取
  const CapturedBitmap& snapshot() const { return snapshot_; }

  // 键盘事件（Enter / Ctrl+S 等）；Esc 仍由窗内 Dismiss 处理
  void SetOnKey(std::function<void(UINT virtualKey, bool ctrl)> callback) {
    onKey_ = std::move(callback);
  }

  // 光标形状（T1.15）：宿主按"当前点落在选区的哪个部位"返回光标，nullptr＝默认箭头
  void SetOnCursor(std::function<HCURSOR()> callback) { onCursor_ = std::move(callback); }

 private:
  static LRESULT CALLBACK WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  LRESULT HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  void EnsureBackBuffer(HDC targetDc);
  // 压暗用的纯色底（与后备位图同尺寸，缓存复用）
  bool EnsureDimSurface();
  void Paint(HDC dc);
  void PaintDim();
  // 选区描边（1px 蓝线 + 4px 淡环 + 24px 蓝辉）、角标、尺寸标签
  void PaintSelectionChrome();
  Point ToPhysical(LPARAM lParam) const;
  void Dismiss();

  HWND hwnd_ = nullptr;
  HINSTANCE instance_ = nullptr;
  MonitorInfo monitor_;
  CapturedBitmap snapshot_;
  D2DRenderer* renderer_ = nullptr;
  HDC backDc_ = nullptr;
  HBITMAP backBitmap_ = nullptr;
  HGDIOBJ backOld_ = nullptr;
  void* backBits_ = nullptr;
  int backWidth_ = 0;
  int backHeight_ = 0;
  HDC dimDc_ = nullptr;
  HBITMAP dimBitmap_ = nullptr;
  HGDIOBJ dimOld_ = nullptr;
  int dimWidth_ = 0;
  int dimHeight_ = 0;
  float dimAlpha_ = 0.0f;
  Rect selection_;
  Rect hover_;
  Rect holeClient_;  // 长截图挖洞（窗口客户区坐标，已外扩并裁剪）；空＝未挖洞
  bool visible_ = false;
  std::function<void()> onDismiss_;
  std::function<void(UINT, WPARAM, Point)> onPointer_;
  std::function<void(UINT, bool)> onKey_;
  std::function<HCURSOR()> onCursor_;
};

}  // namespace xcap
