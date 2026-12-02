// 应用控制器：启动序列、消息窗口、退出清理（实施计划 T0.7b，后续任务在此挂服务）
#pragma once

#include <windows.h>

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "StitchWorker.h"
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
#include "ui/LongShotBanner.h"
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

  // 请求退出：可从任意线程调用（只写原子标记 + PostMessage，窗口已销毁时投递自然失败）
  void Quit();

  HWND messageWindow() const { return messageWindow_; }
  // 托盘菜单当前是否可见：组件测试与 E2E 读状态用，不参与产品逻辑
  bool trayMenuVisible() const { return trayMenu_.IsVisible(); }

 private:
  // 长截图会话事实源统一走会话层（技术方案 §10.2），UI 不再自己留标记
  ScrollSession& ScrollState() { return session_.scrollState(); }
  const ScrollSession* ScrollStateOrNull() const { return session_.scrollStateOrNull(); }
  static LRESULT CALLBACK WindowProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);

  bool RegisterWindowClass();
  void DestroyMessageWindow();
  std::string HandleTestCommand(const std::string& command);

  // 遮罩唤起/收起（热键与测试通道共用同一条路径）
  void ActivateOverlay();
  // 快捷键唤起：按配置决定进入普通截图还是长截图
  void ActivateOverlayForHotkey();
  void DismissSession();
  // 决策动作：0=长截图 1=保存 2=取消 3=确认（复制）
  void ApplyDecisionAction(int index);
  void CopySelectionToClipboard();
  void SaveSelectionToFile();
  void ShowDecisionBar();
  void HideDecisionBar();
  // 点击遮罩会把遮罩抬到置顶层最前：把当前该显示的预览/决策条/横幅重新压回去
  void RaiseFloatingLayers();
  void ShowToast(ToastKind kind, const std::wstring& title, const std::wstring& subtitle);
  // 键盘路由：只有状态门控通过的按键才会执行动作
  void HandleShortcutKey(UINT virtualKey, bool ctrl);
  // 单击未拖动：按按下时的命中目标（窗口/桌面/任务栏）确定选区并进入决策态
  void SelectByHover();
  std::wstring CreateDefaultSaveName();
  // 托盘菜单：右键图标弹出；命令分发与六项接线（T3.1d）
  void ShowTrayMenu();
  // 托盘图标点击（左键/右键/溢出区）：开着就收起，刚被这次点击按掉时不再重新弹出（C-69）
  void ToggleTrayMenu();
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
  // 抓一帧（浮层藏好→抓屏→恢复浮层）并把整帧入队，拼接在工作线程做。
  // countNoChange=false：补抓帧（滚轮已停，只是再确认一次），无变化时不计入「到末尾」计数
  void CaptureLongFrame(bool countNoChange = true);
  // 工作线程回投的结果在 UI 线程落地：提示文案、预览条、决策条
  void DrainFrameOutcomes();
  void OnFrameStitched(const StitchFrameOutcome& outcome);
  void UpdateLongShotUi();
  // 滚动停顿/抓帧停止后，把抓帧期间临时藏起的预览与决策条恢复回来
  void RestoreLongShotFloats();
  void OnLongShotWheel(int delta, Point screenPoint, bool inside);
  void OnLongShotTimer();
  void StopLongShotCapture();
  // 横幅：hint 常态引导 / warn 异常告警；autoHideMs > 0 时到点自动收起
  void ShowBanner(const std::wstring& text, BannerKind kind, int autoHideMs = 0);
  void HideBanner();
  // 用最新缩略图刷新预览图（离屏抓帧期间不重取，避免 UI 线程等拼接锁）
  void RefreshLongShotPreview();
  // 已拼长图（BGRA）；没有可保存内容时返回 false
  bool BuildLongShotBitmap(CapturedBitmap* out);
  // 诊断：XCAP_LONGSHOT_DUMP=<目录> 时把每帧原样落盘（正常使用不启用、不写盘）。
  // 用于复现「反向滚动拼出重复段」这类只看数字定位不了的问题
  void DumpLongShotFrame(const Bitmap& frame);
  // 单帧诊断日志（位移/匹配质量/视口位置/时间间隔），定位"预览视口偶发往上跳"用
  void LogLongShotFrame(const char* tag, const StitchFrameOutcome& outcome);
  Point LongShotCenter() const;
  std::wstring CurrentSizeText() const;

  static constexpr UINT_PTR kLongShotTimerId = 2;
  static constexpr UINT_PTR kBannerTimerId = 3;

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
  D2DRenderer bannerRenderer_;
  DecisionBar decisionBar_;
  Toast toast_;
  ConflictDialog conflictDialog_;
  TrayMenuWindow trayMenu_;
  SettingsWindow settingsWindow_;
  PreviewBar previewBar_;
  LongShotBanner banner_;
  ScrollDriver scrollDriver_;
  ScrollGate scrollGate_;
  // 长截图拼接线程：UI 只负责抓屏与入队，匹配/追加/落盘都在 worker 做
  StitchWorker stitchWorker_;
  // worker 线程回调把结果堆在这里，UI 线程按消息取走（浮层只能在 UI 线程碰）
  mutable std::mutex frameOutcomeMutex_;
  std::vector<StitchFrameOutcome> pendingFrameOutcomes_;
  // UI 线程缓存的缩略图：抓帧期间不重取，避免等拼接锁；结果到达时刷新
  StitchPreview previewSnapshot_;
  std::filesystem::path stitchDir_;
  // 长截图选区/活跃/暂停/续拼/引导横幅已收敛到 ScrollSession（ScrollState()）
  bool pendingLongShot_ = false;  // 从悬浮条/托盘进长截图：等用户选定采集区后直接开始
  bool tooLongWarned_ = false;
  int lastDroppedFrames_ = 0;  // 上次已知的拼接丢帧数：只在新增丢帧时告警一次
  // 滚动抓帧期间被临时藏起的浮层（只藏压在采集区里的）；滚动停顿后统一恢复
  bool previewHiddenForScroll_ = false;
  bool decisionHiddenForScroll_ = false;
  // 恢复失败（锚定屏/会话暂不可用）时只记一次日志，避免 50ms 定时器刷屏
  bool restoreRetryLogged_ = false;
  // 系统另存为对话框打开期间暂停抓帧与浮层恢复：否则置顶浮层会盖到对话框上（C-34）
  bool saveDialogOpen_ = false;
  // 托盘图标点击去重：同一次物理点击会被外壳拆成多条回调，只处理第一条（C-71）
  unsigned long long lastTrayClickMs_ = 0;
  // 长截图单帧诊断：上一次记日志的时间、最近一次抓帧取走的滚轮增量（方向诊断用）
  long long lastLongShotLogMs_ = -1;
  int lastWheelDeltaForLog_ = 0;
  // 诊断落盘：目录只解析一次（空表示不启用），index 用于按抓帧顺序对齐日志
  bool longShotDumpInited_ = false;
  std::filesystem::path longShotDumpDir_;
  int longShotDumpIndex_ = 0;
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
  std::atomic<bool> quitRequested_{false};
};

}  // namespace xcap

