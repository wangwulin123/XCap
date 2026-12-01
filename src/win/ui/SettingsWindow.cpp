#include "ui/SettingsWindow.h"

#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "DesignTokens.h"
#include "FileNameGenerator.h"
#include "HotkeyRules.h"
#include "HotkeyText.h"
#include "infra/Log.h"
#include "ui/D2DRenderer.h"
#include "ui/Icons.h"

namespace xcap {
namespace {

constexpr const wchar_t* kSettingsClass = L"XCap.Settings";

#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
// Win11 圆角：Win10 SDK 头里没有这两个常量，就地定义，失败时保持方角（不影响功能）
constexpr DWORD kDwmCornerPreference = 33;
constexpr int kDwmRound = 2;
#endif

int RoundToInt(float value) { return static_cast<int>(value >= 0.f ? value + 0.5f : value - 0.5f); }

float ScaleOf(const MonitorInfo& monitor) { return monitor.scale > 0.f ? monitor.scale : 1.f; }

// 三组配置的文案：与原型 P07 逐字一致
constexpr const wchar_t* kSectionTitles[3] = {L"快捷键", L"常规", L"文件名"};
constexpr const wchar_t* kSectionBadges[3] = {L"01", L"02", L"03"};
constexpr const wchar_t* kSectionDesc =
    L"点击键盘帽后直接按组合键录入，必须含 Ctrl / Alt / Shift / Win 之一 + 一个普通键；"
    L"录入后立即检测占用，冲突不保存、沿用原组合。";
constexpr const wchar_t* kRowTitles[6] = {L"唤起截图", L"开机自启", L"保存格式", L"名字前缀",
                                          L"后缀方式", L"快捷键唤起状态"};
constexpr const wchar_t* kRowSubs[6] = {
    L"全局生效 · 与系统或其他软件冲突时拒绝保存",
    L"写入 HKCU\\Run，登录后自动常驻托盘 · 修改即时生效",
    L"PNG 无损、体积较大 · JPG 有损、质量固定 95",
    L"默认「截图」· 支持中文与空格 · 最长 20 字符",
    L"日期 = 到秒不重名 · 数字自增 = 同前缀取最大值 +1",
    L"按快捷键唤起后直接进入所选模式 · 长截图在选定区域后开始拼接",
};
constexpr const wchar_t* kFooterNote = L"所有修改即时生效并自动保存 · 关闭窗口不撤销";
constexpr const wchar_t* kResetLabel = L"恢复默认";
constexpr const wchar_t* kTitle = L"设置";
constexpr const wchar_t* kExampleLabel = L"当前命名示例";
// 录制态的占位与保存成功提示；错误文案由上层（单键/保留/占用）现算后传入
constexpr const wchar_t* kRecordHint = L"按下组合键…";
constexpr const wchar_t* kTipSaved = L"已录制并保存，立即生效";

constexpr UINT_PTR kCaretTimerId = 1;
constexpr UINT kCaretBlinkMs = 500;

// 前缀输入框：子窗口 ID（WM_COMMAND 用它区分通知来源）
constexpr int kPrefixEditId = 1001;
// 原型 #fnameErr 的文案，逐字一致
constexpr const wchar_t* kPrefixTip =
    L"不能包含 \\ / : * ? \" < > | ，留空或非法将回退为「截图」";

std::wstring Utf8ToWide(const std::string& text) {
  if (text.empty()) {
    return std::wstring();
  }
  const int size = ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0);
  if (size <= 0) {
    return std::wstring();
  }
  std::wstring wide(static_cast<size_t>(size), L'\0');
  ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
  return wide;
}

// 与 core/ConfigModel 的前缀规则同源：9 个非法字符
bool HasIllegalPrefixChar(const std::wstring& text) {
  return text.find_first_of(L"\\/:*?\"<>|") != std::wstring::npos;
}

std::wstring TrimWide(const std::wstring& text) {
  const size_t first = text.find_first_not_of(L" \t\r\n");
  if (first == std::wstring::npos) {
    return std::wstring();
  }
  const size_t last = text.find_last_not_of(L" \t\r\n");
  return text.substr(first, last - first + 1);
}

// 两格分段控件的宽度：两格实测文字各留 30 内边距，再取最小宽度与容器内边距
float SegWidthOf(D2DRenderer* renderer, const wchar_t* first, const wchar_t* second,
                 float minFirst, float minSecond) {
  return std::max(minFirst, renderer->MeasureText(first, tok::kFontSegItem) + 30.f) +
         std::max(minSecond, renderer->MeasureText(second, tok::kFontSegItem) + 30.f) +
         tok::kSegPad * 2.f + tok::kSegGap;
}

// 第 section 组第 row 行在 kRowTitles/kRowSubs 里的下标（表与布局同形，新增行时不会错位）
constexpr int kRowTextIndex[3][2] = {{0, 5}, {1, 2}, {3, 4}};

std::vector<std::wstring> SplitKeycaps(const std::wstring& hotkey) {  std::vector<std::wstring> parts;
  std::wstring current;
  for (wchar_t ch : hotkey) {
    if (ch == L'+') {
      if (!current.empty()) {
        parts.push_back(current);
        current.clear();
      }
      continue;
    }
    if (ch == L' ') {
      continue;
    }
    current.push_back(ch);
  }
  if (!current.empty()) {
    parts.push_back(current);
  }
  return parts;
}

}  // namespace

SettingsWindow::~SettingsWindow() {
  if (prefixCardBrush_ != nullptr) {
    ::DeleteObject(prefixCardBrush_);
    prefixCardBrush_ = nullptr;
  }
  if (prefixDangerBrush_ != nullptr) {
    ::DeleteObject(prefixDangerBrush_);
    prefixDangerBrush_ = nullptr;
  }
  if (prefixFont_ != nullptr) {
    ::DeleteObject(prefixFont_);
    prefixFont_ = nullptr;
  }
  if (memoryDc_ != nullptr) {
    ::SelectObject(memoryDc_, oldBitmap_);
    ::DeleteDC(memoryDc_);
    memoryDc_ = nullptr;
  }
  if (bitmap_ != nullptr) {
    ::DeleteObject(bitmap_);
    bitmap_ = nullptr;
  }
  if (hwnd_ != nullptr) {
    ::DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
}

bool SettingsWindow::Create(HINSTANCE instance, D2DRenderer* renderer) {
  renderer_ = renderer;
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = &SettingsWindow::WndProcThunk;
  wc.hInstance = instance;
  wc.lpszClassName = kSettingsClass;
  wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
  wc.style = CS_DBLCLKS;
  if (::RegisterClassExW(&wc) == 0 && ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
    return false;
  }
  // 不做分层窗：后面要放原生 EDIT 子控件（IME），分层窗的子窗口不会被合成
  hwnd_ = ::CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kSettingsClass, L"XCap 设置",
                            WS_POPUP | WS_CLIPCHILDREN, 0, 0, 100, 100, nullptr, nullptr, instance,
                            this);
  if (hwnd_ == nullptr) {
    return false;
  }
  // Win11 圆角（失败就保持方角，视觉差异记入计划 C-41）
  const int preference = kDwmRound;
  ::DwmSetWindowAttribute(hwnd_, static_cast<DWMWINDOWATTRIBUTE>(kDwmCornerPreference), &preference,
                          sizeof(preference));
  CreatePrefixEdit(instance);
  return true;
}

void SettingsWindow::SolveGeometry() {
  // 控件宽度全靠实测：文字换字体/换语言时控件跟着变宽，右侧仍贴齐正文右缘
  metrics_ = SettingsMetrics{};
  if (renderer_ != nullptr) {
    metrics_.formatSegW = SegWidthOf(renderer_, L"PNG", L"JPG", 60.f, 60.f);
    metrics_.hotkeyModeSegW = SegWidthOf(renderer_, L"截图", L"长截图", 60.f, 78.f);
    metrics_.suffixSegW = SegWidthOf(renderer_, L"日期", L"数字自增", 54.f, 78.f);
    const std::vector<std::wstring> caps = SplitKeycaps(state_.hotkey);
    float capsW = tok::kHotkeyFieldPadX * 2.f;
    for (size_t i = 0; i < caps.size(); ++i) {
      if (i > 0) {
        capsW += tok::kKeycapGap;
      }
      capsW += std::max(tok::kKeycapMinW, renderer_->MeasureText(caps[i], tok::kFontKeycap) + 12.f);
    }
    metrics_.hotkeyFieldW = std::max(tok::kHotkeyFieldW, capsW);
    metrics_.resetButtonW =
        renderer_->MeasureText(kResetLabel, tok::kFontBtn) + tok::kButtonPadX * 2.f;
    for (size_t i = 0; i < 3; ++i) {
      metrics_.sectionTitleW[i] =
          renderer_->MeasureText(kSectionTitles[i], tok::kFontSettingsSection);
    }
  }
  layout_ = SolveSettingsLayout(metrics_, tipState_ != TipState::None, prefixInvalid_);
}

// 按当前布局重算窗口位置（首次显示居中所属工作区，之后固定左上角）并提交；
// 提示行出现/消失时窗口高度跟着变，但不再整体挪动——否则点击会落在移动后的控件上。
void SettingsWindow::ApplyGeometry() {
  if (hwnd_ == nullptr) {
    return;
  }
  const RectF workArea = PhysicalToDip(monitor_.physicalWork, monitor_);
  const float maxHeight = workArea.h * tok::kSettingsMaxHeightRatio;
  const float height = std::min(layout_.height, maxHeight);
  Rect physical;
  if (!positioned_) {
    const RectF position{workArea.x + (workArea.w - layout_.width) / 2.f,
                         workArea.y + (workArea.h - height) / 2.f, layout_.width, height};
    physical = DipToPhysical(position, monitor_);
    positioned_ = true;
  } else {
    const uint32_t dpi = static_cast<uint32_t>(monitor_.scale * 96.f + 0.5f);
    physical = Rect{RoundToInt(physicalRect_.x), RoundToInt(physicalRect_.y),
                    tok::RoundToPx(layout_.width, dpi), tok::RoundToPx(height, dpi)};
  }
  physicalRect_ = RectF{static_cast<float>(physical.x), static_cast<float>(physical.y),
                        static_cast<float>(physical.w), static_cast<float>(physical.h)};
  ::SetWindowPos(hwnd_, HWND_TOPMOST, physical.x, physical.y, physical.w, physical.h,
                 SWP_NOACTIVATE);
  SyncPrefixEditGeometry();
  ::InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::Show(const MonitorInfo& anchorMonitor, const SettingsViewState& state) {
  if (hwnd_ == nullptr) {
    return;
  }
  monitor_ = anchorMonitor;
  state_ = state;
  recording_ = false;
  pendingVk_ = 0;
  recordHeld_ = HotkeySpec{};
  recordPending_ = HotkeySpec{};
  tipState_ = TipState::None;
  tipText_.clear();
  prefixInvalid_ = false;
  prefixFocused_ = false;
  committedPrefix_ = state.prefix;
  SetPrefixEditText(state_.prefix);
  visible_ = true;
  positioned_ = false;
  SolveGeometry();
  ApplyGeometry();
  ::ShowWindow(hwnd_, SW_SHOW);
  ::SetForegroundWindow(hwnd_);
}

void SettingsWindow::Update(const SettingsViewState& state) {
  state_ = state;
  committedPrefix_ = state.prefix;
  if (!visible_) {
    return;
  }
  SetPrefixEditText(state_.prefix);
  SolveGeometry();
  ApplyGeometry();
}

void SettingsWindow::SetTipState(TipState state, const std::wstring& text) {
  if (tipState_ == state && tipText_ == text) {
    return;
  }
  tipState_ = state;
  tipText_ = text;
  SolveGeometry();
  ApplyGeometry();
}

void SettingsWindow::StartRecording() {
  if (!visible_) {
    return;
  }
  // 键盘焦点必须在父窗上：前缀 EDIT 有焦点时按什么键都会打进输入框
  // （真机验收：点过名称前缀后再点快捷键框，组合键录不进去）
  ::SetFocus(hwnd_);
  recording_ = true;
  pendingVk_ = 0;
  recordHeld_ = HotkeySpec{};
  recordPending_ = HotkeySpec{};
  caretOn_ = true;
  if (!caretTimer_) {
    // 录制态光标闪烁：500ms 翻转一次，让用户知道正在等按键
    caretTimer_ = ::SetTimer(hwnd_, kCaretTimerId, 500, nullptr) != 0;
  }
  if (tipState_ != TipState::None) {
    SetTipState(TipState::None, std::wstring());  // 重新录制时清掉上次的红/绿提示
  }
  SPDLOG_INFO("快捷键录制开始");
  ::InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::CancelRecording() {
  if (!recording_) {
    return;
  }
  SPDLOG_INFO("快捷键录制取消");
  recording_ = false;
  pendingVk_ = 0;
  recordHeld_ = HotkeySpec{};
  recordPending_ = HotkeySpec{};
  if (caretTimer_) {
    ::KillTimer(hwnd_, kCaretTimerId);
    caretTimer_ = false;
  }
  ::InvalidateRect(hwnd_, nullptr, FALSE);
}

// 主键抬起：规则不允许（单键/缺主键/系统保留）→ 红框且不落库；
// 合法 → 交上层试注册，只有上层确认采用才换键帽并给绿色「已保存」
void SettingsWindow::FinishRecording(unsigned int vk) {
  HotkeySpec spec = recordPending_;
  spec.vk = vk;
  recording_ = false;
  pendingVk_ = 0;
  recordHeld_ = HotkeySpec{};
  recordPending_ = HotkeySpec{};
  if (caretTimer_) {
    ::KillTimer(hwnd_, kCaretTimerId);
    caretTimer_ = false;
  }

  const HotkeyCheck check = CheckHotkey(spec);
  if (check.problem != HotkeyProblem::None) {
    SPDLOG_INFO("快捷键录制被拒：规则不允许（主键码={}）", vk);
    SetTipState(TipState::Error, DescribeHotkeyProblem(check.problem));
    return;
  }
  const std::wstring text = FormatHotkeyText(spec);
  if (onHotkeyRecorded_ && !onHotkeyRecorded_(text)) {
    // 试注册失败：不换键帽、不落库，红提示由上层给出（占用者/失败原因）
    SPDLOG_INFO("快捷键录制未被采用 {}", xcap::ToUtf8(text));
    return;
  }
  state_.hotkey = text;
  SPDLOG_INFO("快捷键录制完成 {}", xcap::ToUtf8(text));
  ShowHotkeyTipSaved();
}

void SettingsWindow::ShowHotkeyTipError(const std::wstring& text) {
  SetTipState(TipState::Error, text);
}

void SettingsWindow::ShowHotkeyTipSaved() { SetTipState(TipState::Ok, kTipSaved); }

void SettingsWindow::NoteModifierDown(unsigned int vk) {
  switch (vk) {
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL:
      recordHeld_.ctrl = true;
      return;
    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT:
      recordHeld_.shift = true;
      return;
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU:
      recordHeld_.alt = true;
      return;
    case VK_LWIN:
    case VK_RWIN:
      recordHeld_.win = true;
      return;
    default:
      return;
  }
}

void SettingsWindow::NoteModifierUp(unsigned int vk) {
  switch (vk) {
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL:
      recordHeld_.ctrl = false;
      return;
    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT:
      recordHeld_.shift = false;
      return;
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU:
      recordHeld_.alt = false;
      return;
    case VK_LWIN:
    case VK_RWIN:
      recordHeld_.win = false;
      return;
    default:
      return;
  }
}

bool SettingsWindow::PointInHotkeyField(int screenX, int screenY) const {
  return HitTest(screenX, screenY).control == Control::Hotkey;
}

void SettingsWindow::CreatePrefixEdit(HINSTANCE instance) {
  // 原生 EDIT：中文输入法必须走系统控件；父窗只负责外框与校验提示
  prefixEdit_ = ::CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL | ES_LEFT, 0, 0, 10,
                                  10, hwnd_,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(kPrefixEditId)),
                                  instance, nullptr);
  if (prefixEdit_ == nullptr) {
    SPDLOG_WARN("设置窗：创建前缀输入框失败 错误码={}", static_cast<int>(::GetLastError()));
    return;
  }
  ::SendMessageW(prefixEdit_, EM_SETLIMITTEXT, static_cast<WPARAM>(kMaxNamePrefixChars), 0);
  prefixEditOldProc_ = reinterpret_cast<WNDPROC>(
      ::SetWindowLongPtrW(prefixEdit_, GWLP_WNDPROC,
                          reinterpret_cast<LONG_PTR>(&SettingsWindow::PrefixEditProc)));
  ::SetWindowLongPtrW(prefixEdit_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
}

// 位置/字号/左右内边距都按当前 DPI 现算：EDIT 是系统控件，不吃 D2D 的缩放
void SettingsWindow::SyncPrefixEditGeometry() {
  if (prefixEdit_ == nullptr) {
    return;
  }
  if (!visible_) {
    ::ShowWindow(prefixEdit_, SW_HIDE);
    return;
  }
  const float scale = ScaleOf(monitor_);
  const int fontPx = RoundToInt(tok::kFontSettingsRow * scale);
  if (prefixFont_ == nullptr || prefixFontPx_ != fontPx) {
    HFONT font = ::CreateFontW(-fontPx, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    if (font != nullptr) {
      ::SendMessageW(prefixEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
      if (prefixFont_ != nullptr) {
        ::DeleteObject(prefixFont_);
      }
      prefixFont_ = font;
      prefixFontPx_ = fontPx;
    }
  }
  // 文字距边框 9（控件内边距 10 减掉 1px 外框），150% 下取整会有 ±1px 偏差
  const int padX = RoundToInt((tok::kInputPadX - 1.f) * scale);
  ::SendMessageW(prefixEdit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                 MAKELPARAM(padX, padX));

  const RectF& control = layout_.sections[2].rows[0].control;
  const float inset = 1.f;  // 留 1 DIP 给父窗画的边框
  const int x = RoundToInt((control.x + inset) * scale);
  const int y = RoundToInt((control.y + inset) * scale);
  const int w = RoundToInt((control.w - inset * 2.f) * scale);
  const int h = RoundToInt((control.h - inset * 2.f) * scale);
  ::SetWindowPos(prefixEdit_, nullptr, x, y, std::max(1, w), std::max(1, h),
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

std::wstring SettingsWindow::PrefixEditText() const {
  if (prefixEdit_ == nullptr) {
    return state_.prefix;
  }
  const int length = ::GetWindowTextLengthW(prefixEdit_);
  if (length <= 0) {
    return std::wstring();
  }
  std::wstring text(static_cast<size_t>(length), L'\0');
  ::GetWindowTextW(prefixEdit_, text.data(), length + 1);
  return text;
}

void SettingsWindow::SetPrefixEditText(const std::wstring& text) {
  if (prefixEdit_ == nullptr) {
    return;
  }
  prefixSyncing_ = true;
  ::SetWindowTextW(prefixEdit_, text.c_str());
  prefixSyncing_ = false;
}

std::wstring SettingsWindow::ExamplePrefix() const {
  const std::wstring trimmed = TrimWide(state_.prefix);
  return trimmed.empty() ? std::wstring(L"截图") : trimmed;
}

// 命名示例＝"现在按保存会得到的名字"：前缀高亮 + 后缀 + 扩展名（原型 syncFileNameExample）
void SettingsWindow::RebuildExample() {
  const std::string prefix = ToUtf8(ExamplePrefix());
  std::string tail;
  if (state_.suffix == SuffixMode::Sequence) {
    tail = FormatSequenceSuffix(1);
  } else {
    SYSTEMTIME now{};
    ::GetLocalTime(&now);
    DateTime time;
    time.year = now.wYear;
    time.month = now.wMonth;
    time.day = now.wDay;
    time.hour = now.wHour;
    time.minute = now.wMinute;
    time.second = now.wSecond;
    tail = FormatDateSuffix(time);
  }
  state_.example =
      Utf8ToWide(prefix + "_" + tail + "." + SaveFormatExtension(state_.format));
}

// 输入中：只高亮非法字符（原型 /[\\\/:*?"<>|]/），空值留到失焦再回退
void SettingsWindow::OnPrefixChanged() {
  if (prefixSyncing_) {
    return;
  }
  state_.prefix = PrefixEditText();
  const bool invalid = HasIllegalPrefixChar(state_.prefix);
  RebuildExample();
  if (invalid != prefixInvalid_) {
    prefixInvalid_ = invalid;
    SolveGeometry();
    ApplyGeometry();
  }
  ::InvalidateRect(hwnd_, nullptr, FALSE);
}

// 失焦/关闭时定稿：清洗非法字符/超长，空则回退「截图」，清掉红框；
// 与已落库值不同才回调上层（输入过程中 state_ 已跟着变，不能拿它当基准）
void SettingsWindow::CommitPrefixOnBlur() {
  const std::wstring typed = PrefixEditText();
  const std::wstring sanitized = Utf8ToWide(SanitizeNamePrefix(ToUtf8(typed)));
  if (sanitized != typed) {
    SetPrefixEditText(sanitized);
  }
  const bool changed = sanitized != committedPrefix_;
  state_.prefix = sanitized;
  committedPrefix_ = sanitized;
  RebuildExample();
  if (prefixInvalid_) {
    prefixInvalid_ = false;
    SolveGeometry();
    ApplyGeometry();
  }
  ::InvalidateRect(hwnd_, nullptr, FALSE);
  if (changed && onPrefixCommitted_) {
    onPrefixCommitted_(sanitized);
  }
}

HBRUSH SettingsWindow::PrefixBackgroundBrush() {
  HBRUSH* slot = prefixInvalid_ ? &prefixDangerBrush_ : &prefixCardBrush_;
  if (*slot == nullptr) {
    const tok::Color color = prefixInvalid_ ? tok::kDangerSoft : tok::kCard;
    *slot = ::CreateSolidBrush(RGB(color.r, color.g, color.b));
  }
  return *slot;
}

LRESULT CALLBACK SettingsWindow::PrefixEditProc(HWND window, UINT message, WPARAM wParam,
                                                LPARAM lParam) {
  SettingsWindow* self =
      reinterpret_cast<SettingsWindow*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
  // 焦点在输入框里按 Esc 也要能关窗：转发给父窗（其余按键交给系统 EDIT）
  if (message == WM_KEYDOWN && wParam == VK_ESCAPE) {
    ::PostMessageW(::GetParent(window), WM_KEYDOWN, VK_ESCAPE, 0);
    return 0;
  }
  if (self != nullptr && self->prefixEditOldProc_ != nullptr) {
    return ::CallWindowProcW(self->prefixEditOldProc_, window, message, wParam, lParam);
  }
  return ::DefWindowProcW(window, message, wParam, lParam);
}

// 分段控件两格的矩形：先按文字实测宽度分配，剩余空间均分（与绘制共用）
std::array<RectF, 2> SettingsWindow::SegItemRects(const RectF& seg, const wchar_t* first,
                                                  const wchar_t* second) const {
  std::array<RectF, 2> items{};
  const float inner = seg.w - tok::kSegPad * 2.f;
  float w1 = std::max(26.f, (renderer_ != nullptr ? renderer_->MeasureText(first, tok::kFontSegItem)
                                                  : 0.f) + tok::kSegItemPadX * 2.f);
  float w2 = std::max(26.f, (renderer_ != nullptr ? renderer_->MeasureText(second, tok::kFontSegItem)
                                                  : 0.f) + tok::kSegItemPadX * 2.f);
  const float wanted = w1 + w2 + tok::kSegGap;
  if (wanted < inner) {
    w1 += (inner - wanted) / 2.f;
    w2 += (inner - wanted) / 2.f;
  }
  const float itemH = seg.h - tok::kSegPad * 2.f;
  items[0] = RectF{seg.x + tok::kSegPad, seg.y + tok::kSegPad, w1, itemH};
  items[1] = RectF{items[0].x + w1 + tok::kSegGap, items[0].y, w2, itemH};
  return items;
}

SettingsWindow::HitResult SettingsWindow::HitTest(int screenX, int screenY) const {
  HitResult result;
  if (!visible_) {
    return result;
  }
  const float scale = ScaleOf(monitor_);
  const int originX = RoundToInt(physicalRect_.x);
  const int originY = RoundToInt(physicalRect_.y);
  const float localX = (static_cast<float>(screenX) - static_cast<float>(originX)) / scale;
  const float localY = (static_cast<float>(screenY) - static_cast<float>(originY)) / scale;
  const auto insideDip = [localX, localY](const RectF& rect) {
    return localX >= rect.x && localX < rect.x + rect.w && localY >= rect.y &&
           localY < rect.y + rect.h;
  };
  const auto itemOf = [this](int section, int row) {
    return layout_.sections[static_cast<size_t>(section)].rows[static_cast<size_t>(row)].control;
  };

  if (insideDip(layout_.closeButton)) {
    result.control = Control::Close;
    return result;
  }
  if (insideDip(itemOf(0, 0))) {
    result.control = Control::Hotkey;
    return result;
  }
  if (insideDip(itemOf(0, 1))) {
    result.control = Control::HotkeyModeSeg;
    const std::array<RectF, 2> items = SegItemRects(itemOf(0, 1), L"截图", L"长截图");
    result.sub = localX >= items[1].x ? 1 : 0;
    return result;
  }
  if (insideDip(itemOf(1, 0))) {
    result.control = Control::Toggle;
    return result;
  }
  if (insideDip(itemOf(1, 1))) {
    result.control = Control::FormatSeg;
    const std::array<RectF, 2> items = SegItemRects(itemOf(1, 1), L"PNG", L"JPG");
    result.sub = localX >= items[1].x ? 1 : 0;
    return result;
  }
  if (insideDip(itemOf(2, 0))) {
    result.control = Control::PrefixEdit;
    return result;
  }
  if (insideDip(itemOf(2, 1))) {
    result.control = Control::SuffixSeg;
    const std::array<RectF, 2> items = SegItemRects(itemOf(2, 1), L"日期", L"数字自增");
    result.sub = localX >= items[1].x ? 1 : 0;
    return result;
  }
  if (insideDip(layout_.resetButton)) {
    result.control = Control::Reset;
  }
  return result;
}

void SettingsWindow::Hide() {
  // 关闭前把前缀定稿：隐藏窗口不一定会给 EDIT 发 EN_KILLFOCUS，
  // 用户刚改的名字会丢（真机验收：关闭设置页后前缀回弹成默认值）
  if (visible_) {
    CommitPrefixOnBlur();
  }
  // 先落可见标志再收窗：ShowWindow 会立刻派发 WM_KILLFOCUS，否则会二次收起/重复回调
  visible_ = false;
  closeHover_ = false;
  CancelRecording();
  if (hwnd_ != nullptr) {
    ::ShowWindow(hwnd_, SW_HIDE);
  }
}

Rect SettingsWindow::CloseButtonRectForTest() const {
  const Rect local = DipToPhysical(layout_.closeButton, monitor_);
  return Rect{RoundToInt(physicalRect_.x) + local.x, RoundToInt(physicalRect_.y) + local.y, local.w,
              local.h};
}

Rect SettingsWindow::ControlRectForTest(int section, int row) const {
  if (section < 0 || section > 2) {
    return Rect{};
  }
  const SettingsSectionLayout& target = layout_.sections[static_cast<size_t>(section)];
  if (row < 0 || row >= target.rowCount) {
    return Rect{};
  }
  const Rect local = DipToPhysical(target.rows[static_cast<size_t>(row)].control, monitor_);
  return Rect{RoundToInt(physicalRect_.x) + local.x, RoundToInt(physicalRect_.y) + local.y, local.w,
              local.h};
}

Rect SettingsWindow::ResetButtonRectForTest() const {
  const Rect local = DipToPhysical(layout_.resetButton, monitor_);
  return Rect{RoundToInt(physicalRect_.x) + local.x, RoundToInt(physicalRect_.y) + local.y, local.w,
              local.h};
}

void SettingsWindow::Paint() {
  if (renderer_ == nullptr || memoryDc_ == nullptr || bits_ == nullptr) {
    return;
  }
  const float scale = ScaleOf(monitor_);
  const float width = static_cast<float>(surfaceWidth_);
  const float height = static_cast<float>(surfaceHeight_);
  std::memset(bits_, 0, static_cast<size_t>(surfaceWidth_) * static_cast<size_t>(surfaceHeight_) * 4u);

  if (!renderer_->BeginFrame(memoryDc_, surfaceWidth_, surfaceHeight_)) {
    return;
  }
  // 不透明底：窗口不是分层窗，先铺白再画
  renderer_->FillRect(0.f, 0.f, width, height, tok::kCard);
  renderer_->StrokeRoundRect(0.f, 0.f, width - 1.f, height - 1.f, tok::kSettingsRadius * scale,
                             tok::kLine2, 1.f * scale);

  DrawTitle(layout_, scale);
  DrawSections(layout_, scale);
  DrawFooter(layout_, scale);

  renderer_->EndFrame();
}

void SettingsWindow::DrawTitle(const SettingsLayout& layout, float scale) {
  const float titleH = tok::kSettingsTitleH * scale;
  const float iconSize = tok::kTitleIcon * scale;
  const float iconX = tok::kTitlePadLeft * scale;
  DrawIcon(*renderer_, IconId::Settings, iconX, (titleH - iconSize) / 2.f, iconSize, tok::kTxt2);
  const float textX = iconX + iconSize + tok::kTitleIconGap * scale;
  renderer_->DrawText(kTitle, textX, 0.f, layout.width * scale - textX - 120.f * scale, titleH,
                      tok::kFontTitle * scale, tok::kTxt, 0);
  // 标题下边线
  renderer_->FillRect(0.f, titleH - 1.f, layout.width * scale, 1.f, tok::kLine);

  const RectF& close = layout.closeButton;
  if (closeHover_) {
    renderer_->FillRoundRect(close.x * scale, close.y * scale, close.w * scale, close.h * scale,
                             tok::kRadiusSm * scale, tok::kDangerSoft);
  }
  const float cross = 14.f * scale;
  DrawIcon(*renderer_, IconId::Cancel, (close.x + close.w / 2.f) * scale - cross / 2.f,
           (close.y + close.h / 2.f) * scale - cross / 2.f, cross,
           closeHover_ ? tok::kDangerText : tok::kTxt3);
}

void SettingsWindow::DrawRowText(const SettingsRowLayout& row, const wchar_t* title,
                                 const wchar_t* sub, float scale) {
  const float titleH = tok::kRowTitleLineH * scale;
  const float subH = tok::kRowSubLineH * scale;
  const float gap = tok::kRowTitleGap * scale;
  const float total = titleH + gap + subH;
  const float top = row.row.y * scale + (row.row.h * scale - total) / 2.f;
  renderer_->DrawText(title, row.label.x * scale, top, row.label.w * scale, titleH,
                      tok::kFontSettingsRow * scale, tok::kTxt, 0);
  renderer_->DrawText(sub, row.label.x * scale, top + titleH + gap, row.label.w * scale, subH,
                      tok::kFontSettingsSub * scale, tok::kTxt3, 0);
}

void SettingsWindow::DrawHotkeyField(const RectF& rect, float scale) {
  const bool error = tipState_ == TipState::Error;
  const float radius = tok::kRadiusSm * scale;

  if (recording_) {
    // 录制光环（原型 .hkfield.rec：3px 品牌蓝 16% 外圈）
    renderer_->FillRoundRect((rect.x - 3.f) * scale, (rect.y - 3.f) * scale,
                             (rect.w + 6.f) * scale, (rect.h + 6.f) * scale, radius + 3.f * scale,
                             tok::kAccent.WithAlpha(0.16f));
  }
  renderer_->FillRoundRect(rect.x * scale, rect.y * scale, rect.w * scale, rect.h * scale, radius,
                           error ? tok::kDangerSoft : tok::kCard);
  renderer_->StrokeRoundRect(rect.x * scale, rect.y * scale, rect.w * scale, rect.h * scale, radius,
                             error ? tok::kDangerLine
                                   : (recording_ ? tok::kAccent : tok::kLine2),
                             recording_ || error ? 1.5f * scale : 1.f * scale);

  const float capH = 21.f;
  const float capY = rect.y + (rect.h - capH) / 2.f;
  float x = rect.x + tok::kHotkeyFieldPadX;

  // 录制中显示"按住的修饰键 + 待确认主键"，否则显示当前生效的组合
  std::vector<std::wstring> caps;
  if (recording_) {
    HotkeySpec held = recordPending_.vk != 0 ? recordPending_ : recordHeld_;
    if (held.ctrl) {
      caps.push_back(L"Ctrl");
    }
    if (held.alt) {
      caps.push_back(L"Alt");
    }
    if (held.shift) {
      caps.push_back(L"Shift");
    }
    if (held.win) {
      caps.push_back(L"Win");
    }
    std::wstring keyName;
    const unsigned int vk = recordPending_.vk != 0 ? recordPending_.vk : pendingVk_;
    if (vk != 0 && KeyNameFromVk(vk, keyName)) {
      caps.push_back(keyName);
    }
  } else {
    caps = SplitKeycaps(state_.hotkey);
  }

  for (size_t i = 0; i < caps.size(); ++i) {
    const float textW = renderer_->MeasureText(caps[i], tok::kFontKeycap);
    const float capW = std::max(tok::kKeycapMinW, textW + 12.f);
    renderer_->FillRoundRect(x * scale, capY * scale, capW * scale, capH * scale,
                             tok::kKeycapRadius * scale, tok::kKeycapBg);
    renderer_->StrokeRoundRect(x * scale, capY * scale, capW * scale, capH * scale,
                               tok::kKeycapRadius * scale, tok::kLine2, 1.f * scale);
    renderer_->DrawText(caps[i], x * scale, capY * scale, capW * scale, capH * scale,
                        tok::kFontKeycap * scale, tok::kAccentDeep, 1);
    x += capW + tok::kKeycapGap;
  }

  if (recording_) {
    if (caps.empty()) {
      // 文案宽度按缩放后的字号实测；绘制宽度给到框内剩余空间，避免 150% 下被折成两行
      const float hintW = renderer_->MeasureText(kRecordHint, tok::kFontSizeTag * scale);
      const float available = (rect.x + rect.w - tok::kHotkeyFieldPadX) * scale - x * scale;
      renderer_->DrawText(kRecordHint, x * scale, rect.y * scale,
                          std::max(available, hintW + 4.f), rect.h * scale,
                          tok::kFontSizeTag * scale, tok::kAccentDeep, 0);
      x += hintW / scale + 4.f;
    }
    if (caretOn_) {
      // 闪烁光标：1×14 品牌蓝竖条
      renderer_->FillRect(x * scale, (rect.y + (rect.h - 14.f) / 2.f) * scale, scale, 14.f * scale,
                          tok::kAccent);
    }
  }
}

void SettingsWindow::DrawTip(const RectF& rect, const wchar_t* text, bool error, float scale) {
  if (rect.w <= 0.f) {
    return;
  }
  const tok::Color color = error ? tok::kDangerText : tok::kOkText;
  const float iconSize = tok::kSettingsTipIcon * scale;
  const float iconY = (rect.y + (rect.h - tok::kSettingsTipIcon) / 2.f) * scale;
  if (error) {
    // 圆形感叹号：外圈描边 + 竖点（与原型 err-tip 的图标同构，13px 下不追求逐像素）
    renderer_->StrokeRoundRect(rect.x * scale, iconY, iconSize, iconSize, iconSize / 2.f, color,
                               1.5f * scale);
    renderer_->FillRect((rect.x + 6.f) * scale, iconY + 3.5f * scale, 1.5f * scale, 4.f * scale,
                        color);
    renderer_->FillRect((rect.x + 6.f) * scale, iconY + 9.f * scale, 1.5f * scale,
                        1.5f * scale, color);
  } else {
    DrawIcon(*renderer_, IconId::Check, rect.x * scale, iconY, iconSize, color);
  }
  const float textX = rect.x + tok::kSettingsTipIcon + tok::kSettingsTipGap;
  renderer_->DrawText(text, textX * scale, rect.y * scale,
                      (rect.w - tok::kSettingsTipIcon - tok::kSettingsTipGap) * scale,
                      rect.h * scale, tok::kFontSettingsDesc * scale, color, 0);
}

void SettingsWindow::DrawToggle(const RectF& rect, float scale) {
  const bool on = state_.autoStart;
  renderer_->FillRoundRect(rect.x * scale, rect.y * scale, rect.w * scale, rect.h * scale,
                           rect.h * scale / 2.f, on ? tok::kAccent : tok::kToggleOff);
  const float knob = tok::kToggleKnob;
  const float knobX = on ? rect.x + rect.w - knob - 2.f : rect.x + 2.f;
  renderer_->FillRoundRect(knobX * scale, (rect.y + 2.f) * scale, knob * scale, knob * scale,
                           knob * scale / 2.f, tok::kCard);
}

void SettingsWindow::DrawSeg(const RectF& rect, const wchar_t* first, const wchar_t* second,
                             bool secondActive, float scale) {
  renderer_->FillRoundRect(rect.x * scale, rect.y * scale, rect.w * scale, rect.h * scale,
                           tok::kRadiusMd * scale, tok::kPaper2);
  renderer_->StrokeRoundRect(rect.x * scale, rect.y * scale, rect.w * scale, rect.h * scale,
                             tok::kRadiusMd * scale, tok::kLine, 1.f * scale);
  const std::array<RectF, 2> items = SegItemRects(rect, first, second);
  // 选中格用白底浮起；未选中格在悬停时文字加深（原型 .seg-i:hover span）
  const int selected = secondActive ? 1 : 0;
  renderer_->FillRoundRect(items[selected].x * scale, items[selected].y * scale,
                           items[selected].w * scale, items[selected].h * scale,
                           tok::kSegItemRadius * scale, tok::kCard);
  const tok::Color firstColor =
      selected == 0 ? tok::kTxt : (hoverSegItem_ == 0 ? tok::kTxt : tok::kTxt2);
  const tok::Color secondColor =
      selected == 1 ? tok::kTxt : (hoverSegItem_ == 1 ? tok::kTxt : tok::kTxt2);
  renderer_->DrawText(first, items[0].x * scale, items[0].y * scale, items[0].w * scale,
                      items[0].h * scale, tok::kFontSegItem * scale, firstColor, 1);
  renderer_->DrawText(second, items[1].x * scale, items[1].y * scale, items[1].w * scale,
                      items[1].h * scale, tok::kFontSegItem * scale, secondColor, 1);
}

// 只画外框与状态（背景/文字由原生 EDIT 自己画，父窗不重复绘制）
void SettingsWindow::DrawPrefixInput(const RectF& rect, float scale) {
  const float radius = tok::kRadiusSm * scale;
  if (prefixFocused_ && !prefixInvalid_) {
    // 聚焦光环（原型 .input:focus 的 3px 16% 品牌蓝外圈）
    renderer_->FillRoundRect((rect.x - 3.f) * scale, (rect.y - 3.f) * scale,
                             (rect.w + 6.f) * scale, (rect.h + 6.f) * scale, radius + 3.f * scale,
                             tok::kAccent.WithAlpha(0.16f));
  }
  renderer_->FillRoundRect(rect.x * scale, rect.y * scale, rect.w * scale, rect.h * scale, radius,
                           prefixInvalid_ ? tok::kDangerSoft : tok::kCard);
  renderer_->StrokeRoundRect(rect.x * scale, rect.y * scale, rect.w * scale, rect.h * scale, radius,
                             prefixInvalid_ ? tok::kDangerLine
                                            : (prefixFocused_ ? tok::kAccent : tok::kLine2),
                             prefixInvalid_ || prefixFocused_ ? 1.5f : 1.f);
}

void SettingsWindow::DrawExampleCard(const RectF& rect, float scale) {
  renderer_->FillRoundRect(rect.x * scale, rect.y * scale, rect.w * scale, rect.h * scale,
                           tok::kRadiusSm * scale, tok::kFnameCardBg);
  renderer_->StrokeRoundRect(rect.x * scale, rect.y * scale, rect.w * scale, rect.h * scale,
                             tok::kRadiusSm * scale, tok::kLine, 1.f * scale);
  const float midY = rect.y;
  renderer_->DrawText(kExampleLabel, (rect.x + tok::kFnameCardPadX) * scale, midY * scale,
                      140.f * scale, rect.h * scale, tok::kFontFnameLabel * scale, tok::kTxt3, 0);

  // 右侧：前缀高亮（品牌蓝软底）+ 其余部分；宽度按缩放后的字号实测，单位与绘制一致
  const std::wstring plate = ExamplePrefix();
  const float prefixW = renderer_->MeasureText(plate, tok::kFontFnameValue * scale) + 8.f * scale;
  const std::wstring tail = state_.example.rfind(plate, 0) == 0
                                ? state_.example.substr(plate.size())
                                : state_.example;
  const float tailW = renderer_->MeasureText(tail, tok::kFontFnameValue * scale);
  const float totalW = prefixW + tailW;
  const float startX = (rect.x + rect.w - tok::kFnameCardPadX) * scale - totalW;
  const float plateH = 18.f;
  renderer_->FillRoundRect(startX, (midY + (rect.h - plateH) / 2.f) * scale, prefixW,
                           plateH * scale, 3.f * scale, tok::kAccentSoft);
  renderer_->DrawText(plate, startX, midY * scale, prefixW, rect.h * scale,
                      tok::kFontFnameValue * scale, tok::kAccentDeep, 1);
  renderer_->DrawText(tail, startX + prefixW, midY * scale, tailW + 4.f * scale, rect.h * scale,
                      tok::kFontFnameValue * scale, tok::kTxt2, 0);
}

void SettingsWindow::DrawSections(const SettingsLayout& layout, float scale) {
  for (size_t s = 0; s < layout.sections.size(); ++s) {
    const SettingsSectionLayout& section = layout.sections[s];
    const float titleH = section.title.h * scale;
    renderer_->DrawText(kSectionTitles[s], section.title.x * scale, section.title.y * scale,
                        section.title.w * scale, titleH, tok::kFontSettingsSection * scale,
                        tok::kTxt, 0);
    // 序号徽标
    renderer_->FillRoundRect(section.badge.x * scale, section.badge.y * scale,
                             section.badge.w * scale, section.badge.h * scale,
                             4.f * scale, tok::kPaper2);
    renderer_->DrawText(kSectionBadges[s], section.badge.x * scale, section.badge.y * scale,
                        section.badge.w * scale, section.badge.h * scale,
                        tok::kFontSettingsBadge * scale, tok::kTxt3, 1);

    if (section.desc.w > 0.f) {
      renderer_->DrawText(kSectionDesc, section.desc.x * scale, section.desc.y * scale,
                          section.desc.w * scale, section.desc.h * scale,
                          tok::kFontSettingsDesc * scale, tok::kTxt3, 0);
    }

    for (int r = 0; r < section.rowCount; ++r) {
      const SettingsRowLayout& row = section.rows[static_cast<size_t>(r)];
      const int textIndex = kRowTextIndex[s][static_cast<size_t>(r)];
      DrawRowText(row, kRowTitles[textIndex], kRowSubs[textIndex], scale);
      // 行分隔线（最后一行不画，.row:last-child）
      if (r < section.rowCount - 1) {
        renderer_->FillRect(row.row.x * scale, (row.row.y + row.row.h) * scale - 1.f,
                            row.row.w * scale, 1.f, tok::kRowLine);
      }
    }

    // 控件
    if (s == 0) {
      DrawHotkeyField(section.rows[0].control, scale);
      DrawSeg(section.rows[1].control, L"截图", L"长截图",
              state_.hotkeyMode == HotkeyMode::LongShot, scale);
      if (section.tip.w > 0.f) {
        DrawTip(section.tip, tipText_.c_str(), tipState_ == TipState::Error, scale);
      }
    } else if (s == 1) {
      DrawToggle(section.rows[0].control, scale);
      DrawSeg(section.rows[1].control, L"PNG", L"JPG", state_.format == SaveFormat::Jpg, scale);
    } else {
      DrawPrefixInput(section.rows[0].control, scale);
      if (section.tip.w > 0.f) {
        DrawTip(section.tip, kPrefixTip, true, scale);
      }
      DrawSeg(section.rows[1].control, L"日期", L"数字自增", state_.suffix == SuffixMode::Sequence,
              scale);
      DrawExampleCard(section.exampleCard, scale);
    }

    if (section.lineY >= 0.f) {
      renderer_->FillRect(0.f, section.lineY * scale, layout.width * scale, 1.f, tok::kLine);
    }
  }
}

void SettingsWindow::DrawFooter(const SettingsLayout& layout, float scale) {
  renderer_->FillRect(0.f, layout.footer.y * scale, layout.width * scale, 1.f, tok::kLine);
  renderer_->DrawText(kFooterNote, layout.note.x * scale, layout.footer.y * scale,
                      layout.note.w * scale, layout.footer.h * scale,
                      tok::kFontSettingsDesc * scale, tok::kTxt3, 0);
  // 恢复默认：ghost 按钮（悬停时铺一层浅灰底，原型 .btn.ghost:hover）
  const RectF& button = layout.resetButton;
  if (hoverReset_) {
    renderer_->FillRoundRect(button.x * scale, button.y * scale, button.w * scale, button.h * scale,
                             tok::kRadiusSm * scale, tok::kPaper2);
  }
  renderer_->DrawText(kResetLabel, button.x * scale, button.y * scale, button.w * scale,
                      button.h * scale, tok::kFontBtn * scale,
                      hoverReset_ ? tok::kTxt : tok::kTxt3, 1);
}

void SettingsWindow::OnPaint() {
  PAINTSTRUCT paint{};
  HDC dc = ::BeginPaint(hwnd_, &paint);
  RECT client{};
  ::GetClientRect(hwnd_, &client);
  const int width = static_cast<int>(client.right - client.left);
  const int height = static_cast<int>(client.bottom - client.top);
  if (width <= 0 || height <= 0) {
    ::EndPaint(hwnd_, &paint);
    return;
  }
  if (memoryDc_ == nullptr || surfaceWidth_ != width || surfaceHeight_ != height) {
    if (memoryDc_ != nullptr) {
      ::SelectObject(memoryDc_, oldBitmap_);
      ::DeleteDC(memoryDc_);
      memoryDc_ = nullptr;
    }
    if (bitmap_ != nullptr) {
      ::DeleteObject(bitmap_);
      bitmap_ = nullptr;
    }
    HDC screen = ::GetDC(nullptr);
    memoryDc_ = ::CreateCompatibleDC(screen);
    ::ReleaseDC(nullptr, screen);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    bitmap_ = ::CreateDIBSection(memoryDc_, &info, DIB_RGB_COLORS, &bits_, nullptr, 0);
    oldBitmap_ = ::SelectObject(memoryDc_, bitmap_);
    surfaceWidth_ = width;
    surfaceHeight_ = height;
  }
  Paint();
  ::BitBlt(dc, 0, 0, surfaceWidth_, surfaceHeight_, memoryDc_, 0, 0, SRCCOPY);
  ::EndPaint(hwnd_, &paint);
}

LRESULT CALLBACK SettingsWindow::WndProcThunk(HWND window, UINT message, WPARAM wParam,
                                               LPARAM lParam) {
  SettingsWindow* self =
      reinterpret_cast<SettingsWindow*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
  if (message == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
    self = static_cast<SettingsWindow*>(create->lpCreateParams);
    ::SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    if (self != nullptr) {
      self->hwnd_ = window;
    }
  }
  if (self != nullptr) {
    return self->HandleMessage(message, wParam, lParam);
  }
  return ::DefWindowProcW(window, message, wParam, lParam);
}

LRESULT SettingsWindow::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
  switch (message) {
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT:
      OnPaint();
      return 0;
    case WM_CTLCOLOREDIT:
      // 前缀框的背景/文字由系统 EDIT 绘制：非法时给 danger-soft 底（原型 .input.err）
      if (reinterpret_cast<HWND>(lParam) == prefixEdit_) {
        HDC dc = reinterpret_cast<HDC>(wParam);
        ::SetTextColor(dc, RGB(tok::kTxt.r, tok::kTxt.g, tok::kTxt.b));
        ::SetBkColor(dc, RGB(prefixInvalid_ ? tok::kDangerSoft.r : tok::kCard.r,
                             prefixInvalid_ ? tok::kDangerSoft.g : tok::kCard.g,
                             prefixInvalid_ ? tok::kDangerSoft.b : tok::kCard.b));
        return reinterpret_cast<LRESULT>(PrefixBackgroundBrush());
      }
      break;
    case WM_COMMAND: {
      if (HIWORD(wParam) == EN_CHANGE && reinterpret_cast<HWND>(lParam) == prefixEdit_) {
        OnPrefixChanged();
        return 0;
      }
      if (HIWORD(wParam) == EN_SETFOCUS && reinterpret_cast<HWND>(lParam) == prefixEdit_) {
        prefixFocused_ = true;
        ::InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
      }
      if (HIWORD(wParam) == EN_KILLFOCUS && reinterpret_cast<HWND>(lParam) == prefixEdit_) {
        prefixFocused_ = false;
        CommitPrefixOnBlur();
        ::InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
      }
      break;
    }
    case WM_MOUSEMOVE: {
      POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      ::ClientToScreen(hwnd_, &pt);
      const HitResult hit = HitTest(pt.x, pt.y);
      const bool closeHover = hit.control == Control::Close;
      const int segHover = (hit.control == Control::HotkeyModeSeg ||
                            hit.control == Control::FormatSeg || hit.control == Control::SuffixSeg)
                               ? hit.sub
                               : -1;
      const bool resetHover = hit.control == Control::Reset;
      if (closeHover != closeHover_ || segHover != hoverSegItem_ || resetHover != hoverReset_) {
        closeHover_ = closeHover;
        hoverSegItem_ = segHover;
        hoverReset_ = resetHover;
        ::InvalidateRect(hwnd_, nullptr, FALSE);
      }
      return 0;
    }
    case WM_SETCURSOR: {
      if (LOWORD(lParam) == HTCLIENT) {
        POINT pt{};
        ::GetCursorPos(&pt);
        const HitResult hit = HitTest(pt.x, pt.y);
        const bool clickable = hit.control != Control::None && hit.control != Control::PrefixEdit;
        ::SetCursor(::LoadCursorW(nullptr, clickable ? IDC_HAND : IDC_ARROW));
        return TRUE;
      }
      break;
    }
    case WM_LBUTTONDOWN:
      // 点父窗任何位置＝离开原生 EDIT：焦点抢回父窗，否则录制的组合键会继续打进输入框
      ::SetFocus(hwnd_);
      break;
    case WM_LBUTTONUP: {
      POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      ::ClientToScreen(hwnd_, &pt);
      const HitResult hit = HitTest(pt.x, pt.y);
      switch (hit.control) {
        case Control::Close:
          Hide();
          if (onClose_) {
            onClose_();
          }
          return 0;
        case Control::Hotkey:
          // 点录制框＝开始录制；录制中再点＝取消
          if (recording_) {
            CancelRecording();
          } else {
            StartRecording();
          }
          return 0;
        case Control::HotkeyModeSeg: {
          const HotkeyMode mode = hit.sub == 1 ? HotkeyMode::LongShot : HotkeyMode::Capture;
          if (mode != state_.hotkeyMode) {
            state_.hotkeyMode = mode;
            SPDLOG_INFO("设置：快捷键唤起状态切换为 {}", HotkeyModeName(mode));
            ::InvalidateRect(hwnd_, nullptr, FALSE);
            if (onHotkeyModeChanged_) {
              onHotkeyModeChanged_(mode);
            }
          }
          return 0;
        }
        case Control::Toggle: {
          state_.autoStart = !state_.autoStart;
          SPDLOG_INFO("设置：开机自启切换为 {}", state_.autoStart ? 1 : 0);
          ::InvalidateRect(hwnd_, nullptr, FALSE);
          if (onAutoStartToggled_) {
            onAutoStartToggled_(state_.autoStart);
          }
          return 0;
        }
        case Control::FormatSeg: {
          const SaveFormat format = hit.sub == 1 ? SaveFormat::Jpg : SaveFormat::Png;
          if (format != state_.format) {
            state_.format = format;
            RebuildExample();
            SPDLOG_INFO("设置：保存格式切换为 {}", SaveFormatExtension(format));
            ::InvalidateRect(hwnd_, nullptr, FALSE);
            if (onFormatChanged_) {
              onFormatChanged_(format);
            }
          }
          return 0;
        }
        case Control::SuffixSeg: {
          const SuffixMode mode = hit.sub == 1 ? SuffixMode::Sequence : SuffixMode::Date;
          if (mode != state_.suffix) {
            state_.suffix = mode;
            RebuildExample();
            SPDLOG_INFO("设置：后缀方式切换为 {}", SuffixModeName(mode));
            ::InvalidateRect(hwnd_, nullptr, FALSE);
            if (onSuffixChanged_) {
              onSuffixChanged_(mode);
            }
          }
          return 0;
        }
        case Control::Reset:
          SPDLOG_INFO("设置：点击恢复默认");
          if (onResetDefaults_) {
            onResetDefaults_();
          }
          return 0;
        case Control::PrefixEdit:
        case Control::None:
        default:
          // 点到窗口内别处：等于放弃这次录制，但窗口不关
          if (recording_) {
            CancelRecording();
          }
          return 0;
      }
    }
    case WM_SYSKEYDOWN:
    case WM_KEYDOWN: {
      const unsigned int vk = static_cast<unsigned int>(wParam);
      if (recording_) {
        if (vk == VK_ESCAPE) {
          CancelRecording();
          return 0;
        }
        if (IsModifierVk(vk)) {
          NoteModifierDown(vk);
          ::InvalidateRect(hwnd_, nullptr, FALSE);
          return 0;
        }
        // 主键：记下"按下瞬间"的修饰键快照，抬起时定稿（与真实的组合键语义一致）
        if (pendingVk_ == 0) {
          pendingVk_ = vk;
          recordPending_ = recordHeld_;
          recordPending_.vk = vk;
          ::InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;
      }
      if (message == WM_KEYDOWN && vk == VK_ESCAPE) {
        Hide();
        if (onClose_) {
          onClose_();
        }
        return 0;
      }
      break;
    }
    case WM_SYSKEYUP:
    case WM_KEYUP: {
      if (!recording_) {
        break;
      }
      const unsigned int vk = static_cast<unsigned int>(wParam);
      if (IsModifierVk(vk)) {
        NoteModifierUp(vk);
        ::InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
      }
      if (pendingVk_ != 0 && vk == pendingVk_) {
        FinishRecording(vk);
        return 0;
      }
      return 0;
    }
    case WM_TIMER:
      if (wParam == kCaretTimerId && recording_) {
        caretOn_ = !caretOn_;
        ::InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
      }
      break;
    case WM_KILLFOCUS:
      // 焦点被抢走（Alt+Tab 等）：放弃录制，避免"按了半天其实没在录"
      CancelRecording();
      break;
    case WM_CLOSE:
      Hide();
      if (onClose_) {
        onClose_();
      }
      return 0;
    default:
      break;
  }
  return ::DefWindowProcW(hwnd_, message, wParam, lParam);
}

}  // namespace xcap
