// 遮罩宿主：每块显示器一个遮罩窗，负责抓快照、显示/隐藏、显示器热插拔重建（实施计划 T1.1c）
#pragma once

#include <windows.h>

#include <functional>
#include <memory>
#include <vector>

#include "capture/CaptureRouter.h"
#include "capture/WindowHitTest.h"
#include "SelectionEditing.h"
#include "session.h"
#include "ui/D2DRenderer.h"
#include "ui/FloatBar.h"
#include "ui/OverlayWindow.h"

namespace xcap {

class OverlayHost {
 public:
  // 框选交互阶段（T1.3）：悬停 / 拖拽中 / 已确定选区
  enum class DragPhase { None, Dragging, Decided };

  OverlayHost() = default;
  ~OverlayHost();

  OverlayHost(const OverlayHost&) = delete;
  OverlayHost& operator=(const OverlayHost&) = delete;

  void Initialize(HINSTANCE instance, CaptureRouter* router);
  // 悬浮条由宿主统一管理：遮罩显示时出现在锚定屏顶部
  bool InitializeFloatBar(const std::wstring& hotkeyText);
  FloatBar* floatBar() { return floatBarReady_ ? &floatBar_ : nullptr; }

  // 抓取每屏快照并显示遮罩；返回是否全部成功
  bool Show();
  void Hide();
  void Destroy();

  // 系统模态对话框（另存为）期间临时隐藏：遮罩/浮层是置顶窗，不藏起来对话框会被压住。
  // 只做 ShowWindow 切换，不重新抓屏、不动选区与快照，恢复后画面与退出前完全一致
  void SetTemporarilyHidden(bool hidden);
  // 锚定屏遮罩窗句柄：给系统对话框当属主，保证对话框出现在置顶层之上
  HWND anchorWindowHandle() const;
  // 把键盘焦点抢回遮罩：点过悬浮条/决策条之后，焦点会落到那些分层窗上，
  // 不抢回来 Esc/Enter/Ctrl+S 就全部失灵（真机交互验收发现）
  void FocusOverlay();
  // 抢焦点/重绘会把遮罩提到置顶层最前，悬浮条会被压在下面：
  // 需要它可见时（抓取态、长截图抓取期间）重新压回最上层
  void RaiseFloatBar();

  bool IsVisible() const { return visible_; }
  size_t windowCount() const { return windows_.size(); }
  OverlayWindow* windowAt(size_t index);

  // 显示器变化（插拔/分辨率变更）后重建
  void Rebuild();

  void SetOnDismiss(std::function<void()> callback) { onDismiss_ = std::move(callback); }
  void SetOnPointer(std::function<void(UINT, WPARAM, Point)> callback) { onPointer_ = std::move(callback); }
  // 键盘事件（Enter / Ctrl+S）：由宿主统一转发给会话层做门控
  void SetOnKey(std::function<void(UINT, bool)> callback) { onKey_ = std::move(callback); }
  void SetOnSelectionChanged(std::function<void(const Rect&)> callback) {
    onSelectionChanged_ = std::move(callback);
  }

  // 选框（虚拟桌面物理坐标），同步到各屏遮罩；拖拽态优先于悬停高亮
  void SetSelection(const Rect& selection);
  const Rect& selection() const { return selection_; }

  // 悬停高亮（T1.2c）：非拖拽态下光标所在窗口的矩形；命中桌面时是整块虚拟桌面
  void SetHover(const Rect& hover);
  const Rect& hover() const { return hover_; }
  // 按下瞬间的悬停目标：拖拽开始会清空 hover_，单击要按"按下前的目标"定选区（T1.12d）
  const Rect& hoverAtDown() const { return hoverAtDown_; }
  void SetOnHoverChanged(std::function<void(const Rect&)> callback) {
    onHoverChanged_ = std::move(callback);
  }
  // 命中计算注入点（默认走真实 HitTestAt）：测试与 E2E 用它脱开真实桌面
  void SetHitTest(std::function<WindowHit(Point)> hitTest) { hitTest_ = std::move(hitTest); }
  // 最近一次命中重算耗时（毫秒），供测试通道上报
  int lastHitTestMs() const { return lastHitTestMs_; }
  // 立刻按给定点重算悬停（无视 16ms 节流）：唤起瞬间必须命中当前光标下的目标
  void RefreshHoverAt(Point physical);
  // 按当前光标位置重算悬停；取不到光标返回 false
  bool RefreshHoverFromCursor();

  // 长截图态（T2.4/T2.7）：遮罩对采集区挖洞，露出目标窗口的实时内容，
  // GDI 抓帧才能抓到滚动后的画面；退出时恢复整块遮罩。
  void SetLongShot(bool longShot);
  bool longShot() const { return longShot_; }
  // 抓帧瞬间把悬浮条也藏起来：它压在采集区里会被 BitBlt 拼进长图；抓完恢复
  void SetFloatBarHiddenForCapture(bool hidden);

  DragPhase dragPhase() const { return dragPhase_; }
  // 决策态边框拉伸中（T1.15）
  bool resizing() const { return resizing_; }
  // 当前位置应显示的光标：决策态选区内＝移动手型、边框/角＝缩放；其余 nullptr（默认箭头）
  HCURSOR CursorForPoint(Point physical) const;
  // 锚定屏：与当前选区交集最大的显示器（并列取拖拽起始屏）；用于浮层定位
  int anchorMonitorIndex() const;
  const MonitorInfo* anchorMonitor() const;

  void SetDimAlpha(float alpha);
  float dimAlpha() const { return dimAlpha_; }
  void RepaintAll();

  // 用显示遮罩时抓的快照合成当前选区图像（T1.5d 复制/保存的数据来源）
  Result<CapturedBitmap> ComposeSelection() const;

  const std::vector<MonitorInfo>& monitors() const { return monitors_; }

 private:
  void CreateWindowsForMonitors();
  void ApplyCallbacks();
  const MonitorInfo& PrimaryOrFirstMonitor() const;
  // 遮罩窗鼠标事件：按下起框、移动更新、松开定选（T1.3）
  void HandlePointer(OverlayWindow* window, UINT message, WPARAM wParam, Point physical);
  // 以拖拽锚点与当前点求归一矩形，并按虚拟桌面裁剪
  Rect SelectionFromDrag(Point current) const;
  // 非拖拽态的悬停重算（16ms 节流）：命中窗口取窗口矩形，命中桌面/任务栏整屏层取虚拟桌面
  void UpdateHover(Point physical);
  // 悬浮条可见性统一由这里决定：纯悬停 + 悬停目标是桌面、或长截图抓取期间才显示；
  // 悬停命中具体窗口（P02）与已有选区（P03/P04）都隐藏（验收问题 9、C-48）
  void SyncFloatBar();
  void EndDrag();

  HINSTANCE instance_ = nullptr;
  CaptureRouter* router_ = nullptr;
  std::vector<std::unique_ptr<OverlayWindow>> windows_;
  std::vector<MonitorInfo> monitors_;
  Rect selection_;
  bool visible_ = false;
  float dimAlpha_ = tok::kDimAlpha;
  std::function<void()> onDismiss_;
  std::function<void(UINT, WPARAM, Point)> onPointer_;
  std::function<void(UINT, bool)> onKey_;
  std::function<void(const Rect&)> onSelectionChanged_;
  std::function<void(const Rect&)> onHoverChanged_;
  std::function<WindowHit(Point)> hitTest_;
  Rect hover_;
  // 悬浮条当前是否显示：避免每次鼠标移动都 SetWindowPos
  bool floatBarShown_ = false;
  // 抓帧瞬间临时压制悬浮条（见 SetFloatBarHiddenForCapture）
  bool floatBarCaptureHidden_ = false;
  // 按下（拖拽/单击）那一刻的悬停目标，供"单击选中"使用
  Rect hoverAtDown_;
  long long lastHitTick_ = 0;
  int lastHitTestMs_ = 0;
  DragPhase dragPhase_ = DragPhase::None;
  bool longShot_ = false;
  Point dragAnchor_{};
  Rect dragBounds_;
  // 决策态整体移动选区（验收问题 8）：按下候选 → 超过阈值才真正移动
  bool moveCandidate_ = false;
  bool movingSelection_ = false;
  Point moveStart_{};
  Rect moveStartSelection_;
  Rect moveBounds_;
  // 决策态边框拉伸（T1.15）：按下瞬间的选区与抓取部位
  bool resizing_ = false;
  SelectionZone resizeZone_ = SelectionZone::Outside;
  Rect resizeStartRect_;
  Rect resizeBounds_;
  HWND captureWindow_ = nullptr;
  // 拖拽起始屏：跨屏拖拽时坐标连续、锚定屏在起始屏与最大交集屏之间切换
  int dragStartMonitor_ = 0;
  D2DRenderer renderer_;
  // 遮罩上的描边/尺寸标签直接画进不透明快照，alpha 用 IGNORE
  D2DRenderer chromeRenderer_;
  FloatBar floatBar_;
  bool floatBarReady_ = false;
};

}  // namespace xcap

