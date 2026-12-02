// 托盘菜单模型（PRD §7.6 / 原型 P06）
//
// 只描述"有哪些项、怎么分组、哪个能勾"，不含任何窗口与绘制；
// 尺寸/配色一律走 core/DesignTokens.h（tok::kMenu*），避免两处数值。
#pragma once

#include <windows.h>

#include <array>
#include <cstddef>
#include <functional>
#include <utility>

#include "capture/DpiHelper.h"
#include "session.h"

namespace xcap {

enum class TrayCommand {
  Screenshot,       // 开始截图
  LongScreenshot,   // 长截图
  OpenFolder,       // 打开截图文件夹
  Settings,         // 设置
  ToggleAutoStart,  // 开机自启（勾选项）
  Exit,             // 退出
};

struct TrayMenuItem {
  TrayCommand command = TrayCommand::Screenshot;
  const wchar_t* label = L"";
  // 分隔线挂在项的上边：第 3 项与第 6 项各一条，正好把 6 项分成三段
  bool separatorBefore = false;
  bool checkable = false;
};

class TrayMenu {
 public:
  static constexpr size_t kItemCount = 6;
  static constexpr size_t kSeparatorCount = 2;

  // 顶部只显示应用名，不显示版本号（PRD §7.6）
  static const wchar_t* Title();

  static const std::array<TrayMenuItem, kItemCount>& Items();

  // 勾选态是运行时状态（来自开机自启的实际注册状态），不烘进常量表
  static bool IsChecked(TrayCommand command, bool autoStartRegistered);
};

// 菜单几何（DIP，坐标相对菜单左上角）。纯函数求值，绘制与命中判定共用同一份结果。
struct TrayMenuLayout {
  float width = 0.f;
  float height = 0.f;
  float headTop = 0.f;     // 头部内容区起点
  float headLineY = 0.f;   // 头部下边线
  std::array<RectF, TrayMenu::kItemCount> items{};
  std::array<float, TrayMenu::kSeparatorCount> separators{};
};

// 尺寸全部由令牌推出：7 内边距 + 头部（6+22+10+5+1）+ 6×36 + 2×（1+5+5）+ 7
TrayMenuLayout SolveTrayMenuLayout();

// 工作区内贴右下角：菜单下缘与任务栏上缘留 kMenuAnchorGap，右缘留 kMenuAnchorRight
RectF SolveTrayMenuPosition(const RectF& workAreaDip, const TrayMenuLayout& layout);

class D2DRenderer;
class TrayMenuWindow {
 public:
  TrayMenuWindow() = default;
  ~TrayMenuWindow();

  TrayMenuWindow(const TrayMenuWindow&) = delete;
  TrayMenuWindow& operator=(const TrayMenuWindow&) = delete;

  // renderer 由调用方持有：D2D 的 DC 渲染目标不可重入，每个浮层一套
  bool Create(HINSTANCE instance, D2DRenderer* renderer);

  // 在 anchorMonitor 的工作区内贴右下角弹出；anchorPhysical 为托盘图标矩形（仅用于竖向避让）
  void Show(const MonitorInfo& anchorMonitor, const RectF& workAreaDip, bool autoStartChecked);
  void Hide();
  bool IsVisible() const { return visible_; }
  // 最近一次因失焦收起的时间（GetTickCount64；0＝没发生过）：托盘图标点击要靠它区分
  //「这次点击把菜单关掉了」和「用户先在别处点掉、过一会儿又想点开」
  unsigned long long lastFocusLossHideMs() const { return lastFocusLossHideMs_; }
  // 最近一次弹出的时间：刚弹出的一小段时间里，外壳抢焦点导致的失焦不收起菜单
  unsigned long long shownAtMs() const { return shownAtMs_; }

  const RectF& physicalRect() const { return physicalRect_; }
  HWND hwnd() const { return hwnd_; }
  // 第 index 项（0..5）的物理矩形，测试通道与命中判定共用
  Rect ButtonRectForTest(int index) const;
  const TrayMenuLayout& layout() const { return layout_; }
  int hoverIndex() const { return hoverIndex_; }

  // 点击项 / 按 Enter 触发；Esc、点到菜单外、失去焦点走 dismiss（等价"关掉菜单"）
  void SetOnActivate(std::function<void(TrayCommand)> callback) { onActivate_ = std::move(callback); }
  void SetOnDismiss(std::function<void()> callback) { onDismiss_ = std::move(callback); }

 private:
  static LRESULT CALLBACK WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);

  int HitTestItem(int screenX, int screenY) const;
  void SetHover(int index);
  void Activate(int index);

  void EnsureSurface();
  void ReleaseSurface();
  void Paint();

  HWND hwnd_ = nullptr;
  D2DRenderer* renderer_ = nullptr;
  MonitorInfo monitor_;
  RectF workAreaDip_;  // 弹出时的工作区（DIP）：DPI 变化后按同一锚点重算物理位置
  TrayMenuLayout layout_;
  RectF physicalRect_;
  float scale_ = 1.f;
  bool visible_ = false;
  unsigned long long lastFocusLossHideMs_ = 0;
  unsigned long long shownAtMs_ = 0;
  bool autoStartChecked_ = false;
  int hoverIndex_ = -1;
  bool trackingLeave_ = false;
  std::function<void(TrayCommand)> onActivate_;
  std::function<void()> onDismiss_;

  HDC memoryDc_ = nullptr;
  HBITMAP bitmap_ = nullptr;
  HGDIOBJ oldBitmap_ = nullptr;
  void* bits_ = nullptr;
  int surfaceWidth_ = 0;
  int surfaceHeight_ = 0;
};

}  // namespace xcap
