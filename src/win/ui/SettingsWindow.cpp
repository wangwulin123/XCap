#include "ui/SettingsWindow.h"

#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "DesignTokens.h"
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
constexpr const wchar_t* kRowTitles[5] = {L"唤起截图", L"开机自启", L"保存格式", L"名字前缀",
                                          L"后缀方式"};
constexpr const wchar_t* kRowSubs[5] = {
    L"全局生效 · 与系统或其他软件冲突时拒绝保存",
    L"写入 HKCU\\Run，登录后自动常驻托盘 · 修改即时生效",
    L"PNG 无损、体积较大 · JPG 有损、质量固定 95",
    L"默认「截图」· 支持中文与空格 · 最长 20 字符",
    L"日期 = 到秒不重名 · 数字自增 = 同前缀取最大值 +1",
};
constexpr const wchar_t* kFooterNote = L"所有修改即时生效并自动保存 · 关闭窗口不撤销";
constexpr const wchar_t* kResetLabel = L"恢复默认";
constexpr const wchar_t* kTitle = L"设置";
constexpr const wchar_t* kExampleLabel = L"当前命名示例";

// 第 section 组第 row 行在 kRowTitles/kRowSubs 里的下标
int TextIndexOf(int section, int row) {
  if (section == 0) {
    return 0;
  }
  if (section == 1) {
    return 1 + row;
  }
  return 3 + row;
}

std::vector<std::wstring> SplitKeycaps(const std::wstring& hotkey) {
  std::vector<std::wstring> parts;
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
  return true;
}

void SettingsWindow::SolveGeometry() {
  // 控件宽度全靠实测：文字换字体/换语言时控件跟着变宽，右侧仍贴齐正文右缘
  metrics_ = SettingsMetrics{};
  if (renderer_ != nullptr) {
    metrics_.formatSegW = std::max(60.f, renderer_->MeasureText(L"PNG", tok::kFontSegItem) + 30.f) +
                          std::max(60.f, renderer_->MeasureText(L"JPG", tok::kFontSegItem) + 30.f) +
                          tok::kSegPad * 2.f + tok::kSegGap;
    metrics_.suffixSegW =
        std::max(54.f, renderer_->MeasureText(L"日期", tok::kFontSegItem) + 30.f) +
        std::max(78.f, renderer_->MeasureText(L"数字自增", tok::kFontSegItem) + 30.f) +
        tok::kSegPad * 2.f + tok::kSegGap;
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
  layout_ = SolveSettingsLayout(metrics_);
  layout_.width = tok::kSettingsW;
}

void SettingsWindow::Show(const MonitorInfo& anchorMonitor, const SettingsViewState& state) {
  if (hwnd_ == nullptr) {
    return;
  }
  monitor_ = anchorMonitor;
  state_ = state;
  visible_ = true;
  SolveGeometry();

  const RectF workArea = PhysicalToDip(monitor_.physicalWork, monitor_);
  // 超过可用高度就按 86% 截断（内容区滚动在后续小任务接）
  const float maxHeight = workArea.h * tok::kSettingsMaxHeightRatio;
  const float height = std::min(layout_.height, maxHeight);
  const RectF position{workArea.x + (workArea.w - layout_.width) / 2.f,
                       workArea.y + (workArea.h - height) / 2.f, layout_.width, height};
  const Rect physical = DipToPhysical(position, monitor_);
  physicalRect_ = RectF{static_cast<float>(physical.x), static_cast<float>(physical.y),
                        static_cast<float>(physical.w), static_cast<float>(physical.h)};

  ::SetWindowPos(hwnd_, HWND_TOPMOST, physical.x, physical.y, physical.w, physical.h,
                 SWP_SHOWWINDOW);
  ::ShowWindow(hwnd_, SW_SHOW);
  ::SetForegroundWindow(hwnd_);
  ::InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::Update(const SettingsViewState& state) {
  state_ = state;
  if (!visible_) {
    return;
  }
  SolveGeometry();
  ::InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::Hide() {
  visible_ = false;
  closeHover_ = false;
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
                             tok::kLine2, 1.f);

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
  renderer_->FillRoundRect(rect.x * scale, rect.y * scale, rect.w * scale, rect.h * scale,
                           tok::kRadiusSm * scale, tok::kCard);
  renderer_->StrokeRoundRect(rect.x * scale, rect.y * scale, rect.w * scale, rect.h * scale,
                             tok::kRadiusSm * scale, tok::kLine2, 1.f);
  const std::vector<std::wstring> caps = SplitKeycaps(state_.hotkey);
  float x = rect.x + tok::kHotkeyFieldPadX;
  const float capH = 21.f;
  const float capY = rect.y + (rect.h - capH) / 2.f;
  for (size_t i = 0; i < caps.size(); ++i) {
    const float textW = renderer_->MeasureText(caps[i], tok::kFontKeycap);
    const float capW = std::max(tok::kKeycapMinW, textW + 12.f);
    renderer_->FillRoundRect(x * scale, capY * scale, capW * scale, capH * scale,
                             tok::kKeycapRadius * scale, tok::kKeycapBg);
    renderer_->StrokeRoundRect(x * scale, capY * scale, capW * scale, capH * scale,
                               tok::kKeycapRadius * scale, tok::kLine2, 1.f);
    renderer_->DrawText(caps[i], x * scale, capY * scale, capW * scale, capH * scale,
                        tok::kFontKeycap * scale, tok::kAccentDeep, 1);
    x += capW + tok::kKeycapGap;
  }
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
                             tok::kRadiusMd * scale, tok::kLine, 1.f);
  const float inner = rect.w - tok::kSegPad * 2.f;
  float w1 = std::max(26.f, renderer_->MeasureText(first, tok::kFontSegItem) +
                                tok::kSegItemPadX * 2.f);
  float w2 = std::max(26.f, renderer_->MeasureText(second, tok::kFontSegItem) +
                                tok::kSegItemPadX * 2.f);
  const float wanted = w1 + w2 + tok::kSegGap;
  if (wanted < inner) {
    w1 += (inner - wanted) / 2.f;
    w2 += (inner - wanted) / 2.f;
  }
  const float itemH = rect.h - tok::kSegPad * 2.f;
  const float y = rect.y + tok::kSegPad;
  const float x1 = rect.x + tok::kSegPad;
  const float x2 = x1 + w1 + tok::kSegGap;
  if (!secondActive) {
    renderer_->FillRoundRect(x1 * scale, y * scale, w1 * scale, itemH * scale,
                             tok::kSegItemRadius * scale, tok::kCard);
  } else {
    renderer_->FillRoundRect(x2 * scale, y * scale, w2 * scale, itemH * scale,
                             tok::kSegItemRadius * scale, tok::kCard);
  }
  renderer_->DrawText(first, x1 * scale, y * scale, w1 * scale, itemH * scale,
                      tok::kFontSegItem * scale, secondActive ? tok::kTxt2 : tok::kTxt, 1);
  renderer_->DrawText(second, x2 * scale, y * scale, w2 * scale, itemH * scale,
                      tok::kFontSegItem * scale, secondActive ? tok::kTxt : tok::kTxt2, 1);
}

void SettingsWindow::DrawPrefixInput(const RectF& rect, float scale) {
  renderer_->FillRoundRect(rect.x * scale, rect.y * scale, rect.w * scale, rect.h * scale,
                           tok::kRadiusSm * scale, tok::kCard);
  renderer_->StrokeRoundRect(rect.x * scale, rect.y * scale, rect.w * scale, rect.h * scale,
                             tok::kRadiusSm * scale, tok::kLine2, 1.f);
  renderer_->DrawText(state_.prefix, (rect.x + tok::kInputPadX) * scale, rect.y * scale,
                      (rect.w - tok::kInputPadX * 2.f) * scale, rect.h * scale,
                      tok::kFontSettingsRow * scale, tok::kTxt, 0);
}

void SettingsWindow::DrawExampleCard(const RectF& rect, float scale) {
  renderer_->FillRoundRect(rect.x * scale, rect.y * scale, rect.w * scale, rect.h * scale,
                           tok::kRadiusSm * scale, tok::kFnameCardBg);
  renderer_->StrokeRoundRect(rect.x * scale, rect.y * scale, rect.w * scale, rect.h * scale,
                             tok::kRadiusSm * scale, tok::kLine, 1.f);
  const float midY = rect.y;
  renderer_->DrawText(kExampleLabel, (rect.x + tok::kFnameCardPadX) * scale, midY * scale,
                      140.f * scale, rect.h * scale, tok::kFontFnameLabel * scale, tok::kTxt3, 0);

  // 右侧：前缀高亮（品牌蓝软底）+ 其余部分
  const float prefixW = renderer_->MeasureText(state_.prefix, tok::kFontFnameValue) + 8.f * scale;
  const std::wstring tail = state_.example.size() > state_.prefix.size()
                                ? state_.example.substr(state_.prefix.size())
                                : std::wstring();
  const float tailW = renderer_->MeasureText(tail, tok::kFontFnameValue);
  const float totalW = prefixW + tailW;
  const float startX = (rect.x + rect.w - tok::kFnameCardPadX) * scale - totalW;
  const float plateH = 18.f;
  renderer_->FillRoundRect(startX, (midY + (rect.h - plateH) / 2.f) * scale, prefixW,
                           plateH * scale, 3.f * scale, tok::kAccentSoft);
  renderer_->DrawText(state_.prefix, startX, midY * scale, prefixW, rect.h * scale,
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
      DrawRowText(row, kRowTitles[TextIndexOf(static_cast<int>(s), r)],
                  kRowSubs[TextIndexOf(static_cast<int>(s), r)], scale);
      // 行分隔线（最后一行不画，.row:last-child）
      if (r < section.rowCount - 1) {
        renderer_->FillRect(row.row.x * scale, (row.row.y + row.row.h) * scale - 1.f,
                            row.row.w * scale, 1.f, tok::kRowLine);
      }
    }

    // 控件
    if (s == 0) {
      DrawHotkeyField(section.rows[0].control, scale);
    } else if (s == 1) {
      DrawToggle(section.rows[0].control, scale);
      DrawSeg(section.rows[1].control, L"PNG", L"JPG", state_.format == SaveFormat::Jpg, scale);
    } else {
      DrawPrefixInput(section.rows[0].control, scale);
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
  // 恢复默认：ghost 按钮（无底无框，仅文字）
  const RectF& button = layout.resetButton;
  renderer_->DrawText(kResetLabel, button.x * scale, button.y * scale, button.w * scale,
                      button.h * scale, tok::kFontBtn * scale, tok::kTxt3, 1);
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
    case WM_MOUSEMOVE: {
      POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      ::ClientToScreen(hwnd_, &pt);
      const Rect close = CloseButtonRectForTest();
      const bool hover = pt.x >= close.x && pt.x < close.x + close.w && pt.y >= close.y &&
                         pt.y < close.y + close.h;
      if (hover != closeHover_) {
        closeHover_ = hover;
        ::InvalidateRect(hwnd_, nullptr, FALSE);
      }
      return 0;
    }
    case WM_SETCURSOR: {
      if (LOWORD(lParam) == HTCLIENT) {
        POINT pt{};
        ::GetCursorPos(&pt);
        const Rect close = CloseButtonRectForTest();
        const bool onClose = pt.x >= close.x && pt.x < close.x + close.w && pt.y >= close.y &&
                             pt.y < close.y + close.h;
        ::SetCursor(::LoadCursorW(nullptr, onClose ? IDC_HAND : IDC_ARROW));
        return TRUE;
      }
      break;
    }
    case WM_LBUTTONUP: {
      POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      ::ClientToScreen(hwnd_, &pt);
      const Rect close = CloseButtonRectForTest();
      if (pt.x >= close.x && pt.x < close.x + close.w && pt.y >= close.y &&
          pt.y < close.y + close.h) {
        Hide();
        if (onClose_) {
          onClose_();
        }
      }
      return 0;
    }
    case WM_KEYDOWN:
      if (wParam == VK_ESCAPE) {
        Hide();
        if (onClose_) {
          onClose_();
        }
        return 0;
      }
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
