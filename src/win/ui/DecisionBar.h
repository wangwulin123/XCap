// 决策条：尺寸元信息 + 分隔线 + 四键（长截图/保存/取消/确认）（实施计划 T1.5b/T1.5c）
//
// 视觉基准是产品原型 docs/XCap-原型-v2-2026-11-29.html 的 .decisionbar（L344-L406）：
// 高 44、圆角 12、内边距 5、尺寸元信息 mono 12 白 60%、分隔线 1×20、图标键 34×34、
// 主键宽 38 实心蓝、图标 18、条内元素间距 2。
// 位置一律由 LayoutArbiter::Solve() 给出（下方 8 → 上方 8 → 选区内右下内缩 10）。
#pragma once

#include <windows.h>

#include <cstdint>
#include <functional>
#include <string>

#include "DesignTokens.h"
#include "LayoutArbiter.h"
#include "capture/DpiHelper.h"
#include "session.h"
#include "ui/D2DRenderer.h"
#include "ui/Icons.h"

namespace xcap {

// 按钮顺序与原型 data-act 一致：长截图 / 保存 / 取消 / 确认（确认是主键）
enum class DecisionAction { LongShot = 0, Save = 1, Cancel = 2, Confirm = 3 };
inline constexpr int kDecisionButtonCount = 4;

struct DecisionButtonRect {
  float x = 0.f;  // 相对卡片左上角，DIP
  float y = 0.f;
  float w = 0.f;
  float h = 0.f;
};

struct DecisionBarLayout {
  float width = 0.f;               // 卡片宽（DIP，由实测文本决定）
  float height = tok::kDecisionH;  // 卡片高（DIP）
  float labelX = 0.f;              // 长截图标识胶囊起点（DIP）；0 宽表示不显示
  float labelWidth = 0.f;
  float metaX = 0.f;               // 尺寸元信息文本外框起点（DIP，含左右内边距）
  float metaWidth = 0.f;
  float dividerX = 0.f;  // 分隔线 1×20（DIP）
  DecisionButtonRect buttons[kDecisionButtonCount];
};

// 纯函数：原型 .decisionbar 的横排（内边距 5、元素间距 2、元信息左右内边距 8/10、
// 分隔线 1 宽并带 2/4 外边距、按钮 34/34/34/38）；
// longLabelTextWidthDip > 0 时长截图标识胶囊排在最左（原型 .db-label）
DecisionBarLayout SolveDecisionBarLayout(float metaTextWidthDip,
                                         float longLabelTextWidthDip = 0.f);

const wchar_t* DecisionActionLabel(DecisionAction action, bool longMode = false);
// 原型气泡里的快捷键（保存 Ctrl S / 取消 Esc / 确认 Enter；长截图无键位）
const wchar_t* DecisionActionShortcut(DecisionAction action);
IconId DecisionActionIcon(DecisionAction action, bool longMode = false);
// 气泡文案：名称 + 快捷键（无键位时只有名称）
std::wstring DecisionActionBubbleText(DecisionAction action, bool longMode = false);

// 分层窗渲染的决策条（与 FloatBar 同一套 UpdateLayeredWindow 提交范式）
class DecisionBar {
 public:
  DecisionBar() = default;
  ~DecisionBar();

  DecisionBar(const DecisionBar&) = delete;
  DecisionBar& operator=(const DecisionBar&) = delete;

  bool Create(HINSTANCE instance, D2DRenderer* renderer);

  // 摆位并显示：selectionPhysical 为虚拟桌面物理像素选区，sizeText 为「宽 × 高」
  void Show(const MonitorInfo& anchorMonitor, const Rect& selectionPhysical,
            const std::wstring& sizeText);
  // 长截图变体：最左「长截图」标识，首键换成「普通截图」；改完需重新 Show
  void SetLongMode(bool longMode) { longMode_ = longMode; }
  bool longMode() const { return longMode_; }
  // 长截图已拼接帧数（不含首帧）：布局据此判断预览图占住上/下哪一侧
  void SetLongShotFrames(int frames) { longShotFrames_ = frames < 0 ? 0 : frames; }
  void Hide();
  bool IsVisible() const { return visible_; }
  HWND hwnd() const { return hwnd_; }

  const Rect& physicalRect() const { return cardRect_; }  // 卡片本身（物理像素）
  // 含气泡带/阴影的整窗矩形：抓帧前判断会不会压进采集区要用它
  const Rect& windowPhysicalRect() const { return windowRect_; }
  const Rect& windowRect() const { return windowRect_; }  // 分层窗（物理像素，含气泡带）
  LayoutOutput::DBPlace place() const { return place_; }
  const DecisionBarLayout& layout() const { return layout_; }
  float widthDip() const { return layout_.width; }
  float heightDip() const { return layout_.height; }

  // 命中区（虚拟桌面物理坐标）：0=长截图 1=保存 2=取消 3=确认；主键优先，未命中 -1
  int HitTest(Point physical) const;

  int hoverIndex() const { return hoverIndex_; }
  // 悬停态注入点：真实鼠标消息与测试共用同一条重绘路径
  void SetHoverIndexForTest(int index);
  // 气泡矩形（物理像素）；索引非法或渲染器不可用时为空
  Rect BubbleRectForTest(int index) const;

  // 供 T1.5d 接线：用户点了某个键（不在此处执行动作语义）
  void SetOnButton(std::function<void(int)> callback) { onButton_ = std::move(callback); }
  // 右键/双击＝取消（同 Esc）：由 AppController 接到 DismissSession（验收问题 7）
  void SetOnDismiss(std::function<void()> callback) { onDismiss_ = std::move(callback); }

  // 分层窗内容无法用 BitBlt 回读，测试直接取提交前的预乘 DIB 像素（BGRA）
  const uint32_t* surfaceBitsForTest() const { return surfaceBits_; }
  int surfaceWidthForTest() const { return surfaceWidth_; }
  int surfaceHeightForTest() const { return surfaceHeight_; }

 private:
  static LRESULT CALLBACK WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  LRESULT HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  void MeasureContent(const std::wstring& sizeText);
  void EnsureSurface();
  void Paint();
  void PaintBubble(DecisionAction action);
  // 气泡几何（分层窗表面内 DIP）：水平居中于按钮并夹紧在表面内
  bool BubbleGeometry(DecisionAction action, float& x, float& y, float& w, float& h) const;

  HWND hwnd_ = nullptr;
  HINSTANCE instance_ = nullptr;
  D2DRenderer* renderer_ = nullptr;
  bool visible_ = false;
  MonitorInfo monitor_;
  Rect cardRect_;
  Rect windowRect_;
  LayoutOutput::DBPlace place_ = LayoutOutput::DBPlace::Below;
  DecisionBarLayout layout_;
  std::wstring sizeText_;
  float scale_ = 1.f;
  bool longMode_ = false;
  int longShotFrames_ = 0;
  // 卡片在分层窗表面内的纵向偏移（DIP）：气泡在上方时表面向上让出气泡带
  float bandTopDip_ = 0.f;
  int hoverIndex_ = -1;

  HDC memoryDc_ = nullptr;
  HBITMAP bitmap_ = nullptr;
  HGDIOBJ oldBitmap_ = nullptr;
  uint32_t* surfaceBits_ = nullptr;
  int surfaceWidth_ = 0;
  int surfaceHeight_ = 0;

  std::function<void(int)> onButton_;
  std::function<void()> onDismiss_;

  // 拖拽移动（验收问题 8）：非按钮区按下时记录起点，移动时整体平移分层窗
  bool dragging_ = false;
  POINT dragOrigin_{};        // 按下时的屏幕坐标
  Rect dragOriginCard_;       // 按下时的卡片矩形（物理像素）
  Rect dragOriginWindow_;     // 按下时的分层窗矩形（物理像素）
};

}  // namespace xcap
