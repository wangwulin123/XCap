// 设置窗（原型 P07 / PRD §7.7）：单页一列、三组配置、无「完成」按钮
//
// 本文件只放几何：全部常量取自 core/DesignTokens.h（tok::kSettings* / kRow* / kSeg* …），
// 控件宽度这类"内容决定"的尺寸由调用方实测后传入（SettingsMetrics），
// 这样纯布局可以单测、绘制时又不会和真实文字宽度脱节。
#pragma once

#include <windows.h>

#include <array>
#include <cstddef>
#include <functional>
#include <string>

#include "ConfigModel.h"
#include "HotkeyText.h"
#include "capture/DpiHelper.h"
#include "session.h"

namespace xcap {

class D2DRenderer;

// 内容相关的实测宽度（DIP）；不传则用原型默认值
struct SettingsMetrics {
  float hotkeyFieldW = 172.f;  // .hkfield min-width，实际取键帽宽度与它的较大值
  float hotkeyModeSegW = 128.f;  // 截图 / 长截图 分段控件
  float formatSegW = 128.f;    // PNG / JPG 分段控件
  float suffixSegW = 140.f;    // 日期 / 数字自增分段控件
  float prefixEditW = 150.f;   // 行内 style="width:150px"
  float resetButtonW = 82.f;   // 「恢复默认」按钮（文字实测 + 左右 16）
  // 三个分组标题（快捷键 / 常规 / 文件名）的实测宽度：序号徽标紧跟在标题文字后面
  std::array<float, 3> sectionTitleW = {39.f, 26.f, 39.f};
};

struct SettingsRowLayout {
  RectF row;        // 整行（含上下 padding）
  RectF label;      // 左侧文案区
  RectF control;    // 右侧控件；hasControl=false 时为空
  bool hasControl = false;
};

struct SettingsSectionLayout {
  RectF title;                        // 分组标题文字区
  RectF badge;                        // 「01/02/03」序号徽标
  RectF desc;                         // 分组说明；空表示该组没有说明
  RectF tip;                          // 快捷键组的校验提示行；空表示当前不显示
  std::array<SettingsRowLayout, 3> rows{};
  int rowCount = 0;
  float lineY = -1.f;                 // 分组下边线；最后一组为 -1（不画）
  RectF exampleCard;                  // 命名示例卡（仅第三组）
};

struct SettingsLayout {
  float width = 0.f;
  float height = 0.f;
  RectF titleBar;
  RectF closeButton;
  RectF body;
  std::array<SettingsSectionLayout, 3> sections{};
  RectF footer;
  RectF note;
  RectF resetButton;
};

// 高度按内容累加：标题 44 + 三组（12 + 标题 18 + 说明/行 + 8）+ 底部 8 + 页脚 56。
// hotkeyTip=true 时第一组多一行校验提示（原型 .err-tip/.ok-tip 会撑高窗口）；
// prefixTip=true 时第三组在前缀行与后缀行之间插一行错误提示（原型 #fnameErr）。
// 超出屏幕可用高度时由窗口改为整体滚动（T3.2a 只保证几何正确）。
SettingsLayout SolveSettingsLayout(const SettingsMetrics& metrics = SettingsMetrics{},
                                   bool hotkeyTip = false, bool prefixTip = false);

// 设置窗当前要显示的内容（一屏即可画完，后续小任务只往里加交互状态）
struct SettingsViewState {
  std::wstring hotkey = L"Ctrl+Shift+A";
  bool autoStart = false;
  SaveFormat format = SaveFormat::Png;
  HotkeyMode hotkeyMode = HotkeyMode::Capture;
  std::wstring prefix = L"截图";
  SuffixMode suffix = SuffixMode::Date;
  std::wstring example = L"截图_20261129_173512.png";
};

class SettingsWindow {
 public:
  SettingsWindow() = default;
  ~SettingsWindow();

  SettingsWindow(const SettingsWindow&) = delete;
  SettingsWindow& operator=(const SettingsWindow&) = delete;

  bool Create(HINSTANCE instance, D2DRenderer* renderer);

  // 在 anchorMonitor 工作区内居中弹出；超过可用高度时按 86% 截断（内容区可滚动，后续小任务接）
  void Show(const MonitorInfo& anchorMonitor, const SettingsViewState& state);
  void Hide();
  bool IsVisible() const { return visible_; }

  // 用最新状态重画（配置变化后调用，不改变窗口位置）
  void Update(const SettingsViewState& state);

  HWND hwnd() const { return hwnd_; }
  const RectF& physicalRect() const { return physicalRect_; }
  const SettingsLayout& layout() const { return layout_; }
  Rect CloseButtonRectForTest() const;
  Rect ControlRectForTest(int section, int row) const;
  Rect ResetButtonRectForTest() const;

  void SetOnClose(std::function<void()> callback) { onClose_ = std::move(callback); }
  // 录制成功：把新组合交给上层试注册并落库；返回 false 表示未采用（占用/非法），
  // 此时窗口保持原键帽，红提示文案由上层用 ShowHotkeyTipError 指定
  void SetOnHotkeyRecorded(std::function<bool(const std::wstring&)> callback) {
    onHotkeyRecorded_ = std::move(callback);
  }
  // 开关与分段控件：点击即改本窗状态并回调上层（落库在 T3.2e）
  void SetOnAutoStartToggled(std::function<void(bool)> callback) {
    onAutoStartToggled_ = std::move(callback);
  }
  void SetOnFormatChanged(std::function<void(SaveFormat)> callback) {
    onFormatChanged_ = std::move(callback);
  }
  void SetOnHotkeyModeChanged(std::function<void(HotkeyMode)> callback) {
    onHotkeyModeChanged_ = std::move(callback);
  }
  void SetOnSuffixChanged(std::function<void(SuffixMode)> callback) {
    onSuffixChanged_ = std::move(callback);
  }
  void SetOnResetDefaults(std::function<void()> callback) { onResetDefaults_ = std::move(callback); }

  // 当前显示状态（测试与 E2E 断言用）
  const SettingsViewState& viewState() const { return state_; }
  HWND prefixEditForTest() const { return prefixEdit_; }
  bool prefixInvalid() const { return prefixInvalid_; }
  void SetOnPrefixCommitted(std::function<void(const std::wstring&)> callback) {
    onPrefixCommitted_ = std::move(callback);
  }

  // 快捷键录制（T3.2b）：点击录制框进入；Esc/点别处取消；主键抬起时校验
  void StartRecording();
  void CancelRecording();
  bool IsRecording() const { return recording_; }
  bool HasRecordError() const { return tipState_ == TipState::Error; }
  const std::wstring& hotkeyText() const { return state_.hotkey; }
  const std::wstring& hotkeyTip() const { return tipText_; }
  // 上层试注册的结果回填：占用/系统保留给红色说明，成功给绿色「已录制并保存，立即生效」
  void ShowHotkeyTipError(const std::wstring& text);
  void ShowHotkeyTipSaved();

 private:
  static LRESULT CALLBACK WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
  // 前缀 EDIT 只转发 Esc（其余消息交回系统 EDIT 过程），让焦点在输入框里也能关窗
  static LRESULT CALLBACK PrefixEditProc(HWND window, UINT message, WPARAM wParam,
                                         LPARAM lParam);
  LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);

  // 校验提示行：无 / 红（错误说明） / 绿（已保存）；文案由调用方传入
  enum class TipState { None, Error, Ok };

  // 命中结果：点击与光标共用一份判定；分段控件用 sub 区分左右两格
  enum class Control { None, Close, Hotkey, HotkeyModeSeg, Toggle, FormatSeg, SuffixSeg, PrefixEdit, Reset };
  struct HitResult {
    Control control = Control::None;
    int sub = 0;
  };
  HitResult HitTest(int screenX, int screenY) const;
  std::array<RectF, 2> SegItemRects(const RectF& seg, const wchar_t* first,
                                    const wchar_t* second) const;

  void SolveGeometry();
  void ApplyGeometry();
  void SetTipState(TipState state, const std::wstring& text);
  void FinishRecording(unsigned int vk);
  void NoteModifierDown(unsigned int vk);
  void NoteModifierUp(unsigned int vk);
  bool PointInHotkeyField(int screenX, int screenY) const;
  // 前缀输入：原生 EDIT（IME 需要），父窗负责边框与校验提示
  void CreatePrefixEdit(HINSTANCE instance);
  void SyncPrefixEditGeometry();
  void OnPrefixChanged();
  void CommitPrefixOnBlur();
  void RebuildExample();
  std::wstring PrefixEditText() const;
  void SetPrefixEditText(const std::wstring& text);
  std::wstring ExamplePrefix() const;
  HBRUSH PrefixBackgroundBrush();
  void Paint();
  void OnPaint();
  void DrawTitle(const SettingsLayout& layout, float scale);
  void DrawSections(const SettingsLayout& layout, float scale);
  void DrawRowText(const SettingsRowLayout& row, const wchar_t* title, const wchar_t* sub,
                   float scale);
  void DrawHotkeyField(const RectF& rect, float scale);
  void DrawTip(const RectF& rect, const wchar_t* text, bool error, float scale);
  void DrawToggle(const RectF& rect, float scale);
  void DrawSeg(const RectF& rect, const wchar_t* first, const wchar_t* second, bool secondActive,
               float scale);
  void DrawPrefixInput(const RectF& rect, float scale);
  void DrawExampleCard(const RectF& rect, float scale);
  void DrawFooter(const SettingsLayout& layout, float scale);

  HWND hwnd_ = nullptr;
  D2DRenderer* renderer_ = nullptr;
  MonitorInfo monitor_;
  SettingsViewState state_;
  SettingsMetrics metrics_;
  SettingsLayout layout_;
  RectF physicalRect_;
  bool visible_ = false;
  bool closeHover_ = false;
  std::function<void()> onClose_;
  std::function<bool(const std::wstring&)> onHotkeyRecorded_;
  std::function<void(bool)> onAutoStartToggled_;
  std::function<void(SaveFormat)> onFormatChanged_;
  std::function<void(HotkeyMode)> onHotkeyModeChanged_;
  std::function<void(SuffixMode)> onSuffixChanged_;
  std::function<void()> onResetDefaults_;
  std::function<void(const std::wstring&)> onPrefixCommitted_;
  HWND prefixEdit_ = nullptr;
  bool prefixInvalid_ = false;
  bool prefixFocused_ = false;
  bool prefixSyncing_ = false;   // 程序回写 EDIT 文本时抑制 EN_CHANGE 联动
  std::wstring committedPrefix_;  // 已落库的前缀：失焦/关闭时只在这两者不同才回调上层
  int prefixFontPx_ = 0;
  HFONT prefixFont_ = nullptr;
  WNDPROC prefixEditOldProc_ = nullptr;
  HBRUSH prefixCardBrush_ = nullptr;
  HBRUSH prefixDangerBrush_ = nullptr;
  bool positioned_ = false;  // 首次显示后才固定左上角，内容变高不再整体跳动
  // 悬停：分段控件左/右格（0/1，-1 无）与「恢复默认」按钮
  int hoverSegItem_ = -1;
  bool hoverReset_ = false;

  // 录制态：records 修饰键在录制期间持续累积，主键按下时快照，抬起时定稿
  bool recording_ = false;
  HotkeySpec recordHeld_;   // 当前按住的修饰键
  HotkeySpec recordPending_;  // 主键按下瞬间的修饰键快照 + 主键
  unsigned int pendingVk_ = 0;
  bool caretOn_ = true;
  bool caretTimer_ = false;
  TipState tipState_ = TipState::None;
  std::wstring tipText_;

  HDC memoryDc_ = nullptr;
  HBITMAP bitmap_ = nullptr;
  HGDIOBJ oldBitmap_ = nullptr;
  void* bits_ = nullptr;
  int surfaceWidth_ = 0;
  int surfaceHeight_ = 0;
};

}  // namespace xcap
