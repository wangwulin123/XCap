// 应用控制器：启动序列、消息窗口、退出清理（实施计划 T0.7b，后续任务在此挂服务）
#pragma once

#include <windows.h>

#include <filesystem>
#include <memory>
#include <string>

#include "StitchEngine.h"
#include "ScrollPolicy.h"
#include "infra/ConfigStoreWin.h"
#include "app/SingleInstance.h"
#include "app/TestChannel.h"
#include "capture/CaptureRouter.h"
#include "capture/ScrollDriver.h"
#include "SessionController.h"
#include "infra/EventLoopWin.h"
#include "shell/HotkeyService.h"
#include "shell/AutoStartService.h"
#include "shell/TrayMenu.h"
#include "shell/TrayService.h"
#include "ui/ConflictDialog.h"
#include "ui/DecisionBar.h"
#include "ui/LongShotHud.h"
#include "ui/OverlayHost.h"
#include "ui/PreviewBar.h"
#include "ui/SettingsWindow.h"
#include "ui/Toast.h"

namespace xcap {

class AppController {
 public:
  AppController() = default;
  ~AppController();

  AppController(const AppController&) = delete;
  AppController& operator=(const AppController&) = delete;

  // 创建隐藏消息窗口并完成基础初始化；返回 false 表示初始化失败
  bool Initialize(HINSTANCE instance, const std::wstring& commandLine);

  // 进入消息循环，退出码 0 表示正常退出
  int Run();

  // 请求退出（可从任意线程调用）
  void Quit();

  HWND messageWindow() const { return messageWindow_; }

 private:
  static LRESULT CALLBACK WindowProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);

  bool RegisterWindowClass();
  void DestroyMessageWindow();
  std::string HandleTestCommand(const std::string& command);

  // 遮罩唤起/收起（热键与测试通道共用同一条路径）
  void ActivateOverlay();
  void DismissSession();
  // 决策动作：0=长截图 1=保存 2=取消 3=确认（复制）
  void ApplyDecisionAction(int index);
  void CopySelectionToClipboard();
  void SaveSelectionToFile();
  void ShowDecisionBar();
  void HideDecisionBar();
  void ShowToast(ToastKind kind, const std::wstring& title, const std::wstring& subtitle);
  // 键盘路由：只有状态门控通过的按键才会执行动作
  void HandleShortcutKey(UINT virtualKey, bool ctrl);
  // 单击未拖动：按按下时的命中目标（窗口/桌面/任务栏）确定选区并进入决策态
  void SelectByHover();
  std::wstring CreateDefaultSaveName();
  // 托盘菜单：右键图标弹出；命令分发与六项接线（T3.1d）
  void ShowTrayMenu();
  void HandleTrayCommand(TrayCommand command);
  void RequestQuit();
  // 设置窗（T3.2）：托盘「设置」与冲突弹窗「修改」共用；内容取自当前配置
  void ShowSettings();
  void CloseSettings();
  SettingsViewState MakeSettingsViewState();
  // 设置改动即时落盘（PRD §7.7「所有修改即时生效并自动保存」）
  void PersistConfig();

  // ---- 长截图（T2.4/T2.6/T2.7）：真滚轮、真拼接、长图输出 ----
  // 进入：首帧取遮罩快照里的选区，遮罩挖洞露出目标窗口，装滚轮钩子
  void EnterLongShot();
  void EnsureLongShotUi();
  // 退出：keepCache=true 表示切回普通截图但保留已拼帧（同选区可续拼，T2.5）
  void ExitLongShot(bool keepCache);
  // 抓一帧并喂给拼接引擎，更新预览条/决策条/状态提示
  void CaptureLongFrame();
  void UpdateLongShotUi();
  void OnLongShotWheel(int delta, Point screenPoint, bool inside);
  void OnLongShotTimer();
  void StopLongShotCapture();
  void ShowLongShotPill(const std::wstring& text, PillKind kind);
  // 已拼长图（BGRA）；没有可保存内容时返回 false
  bool BuildLongShotBitmap(CapturedBitmap* out) const;
  Point LongShotCenter() const;
  std::wstring CurrentSizeText() const;

  static constexpr UINT_PTR kLongShotTimerId = 2;

  HINSTANCE instance_ = nullptr;
  HWND messageWindow_ = nullptr;
  EventLoop loop_;
  TrayService tray_;
  HotkeyService hotkey_;
  AutoStartService autoStart_;
  // 本进程可执行文件路径：写 Run 值、回显自启状态都拿它比对
  std::wstring executablePath_;
  CaptureRouter captureRouter_;
  OverlayHost overlayHost_;
  // 会话状态机：遮罩/悬停/框选/决策的迁移都走它，窗口层不再各自维护状态（T1.10）
  SessionController session_;
  bool pointerDown_ = false;
  // 按下瞬间的命中目标（窗口/桌面/任务栏），用于"单击未拖动即选中"
  Rect hoverBeforeDown_;
  // 决策条、Toast、冲突弹窗各自一套 D2D 渲染器（分层窗，预乘 alpha）：
  // D2D 的 DC 渲染目标不可重入，共用一套时"Toast 在画"与"决策条刷新"并发就会崩
  D2DRenderer decisionRenderer_;
  D2DRenderer toastRenderer_;
  D2DRenderer conflictRenderer_;
  D2DRenderer menuRenderer_;
  D2DRenderer settingsRenderer_;
  D2DRenderer previewRenderer_;
  D2DRenderer guideRenderer_;
  D2DRenderer pillRenderer_;
  DecisionBar decisionBar_;
  Toast toast_;
  ConflictDialog conflictDialog_;
  TrayMenuWindow trayMenu_;
  SettingsWindow settingsWindow_;
  PreviewBar previewBar_;
  GuideCard guideCard_;
  StatePill statePill_;
  ScrollDriver scrollDriver_;
  ScrollGate scrollGate_;
  std::unique_ptr<StitchEngine> stitch_;
  std::filesystem::path stitchDir_;
  Rect longShotSelection_;
  bool longShotActive_ = false;
  bool pendingLongShot_ = false;  // 从悬浮条/托盘进长截图：等用户选定采集区后直接开始
  bool longShotPaused_ = false;   // 拼接中断后停止采帧，但长图仍可保存
  bool longShotCached_ = false;   // 切回普通截图后保留的拼接待续
  bool tooLongWarned_ = false;
  bool guideShown_ = false;
  bool capturing_ = false;
  bool longShotUiReady_ = false;  // 长截图浮层按需创建（T4.1b 内存预算）
  Config config_;
  std::wstring configPath_;
  TestChannel testChannel_;
  bool testMode_ = false;
  // 首次启动判定：启动时配置文件是否存在（T1.12c）
  bool configExistedAtStartup_ = true;
  bool hotkeyRegistered_ = false;
  // 当前生效的热键组合（设置窗挂起/恢复用；T3.3 起改为从配置解析）
  UINT hotkeyMods_ = kModControl | kModShift;
  UINT hotkeyVk_ = static_cast<UINT>('A');
  bool quitRequested_ = false;
};

}  // namespace xcap

