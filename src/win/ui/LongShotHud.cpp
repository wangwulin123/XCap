#include "ui/LongShotHud.h"

#include <algorithm>
#include <cstring>

#include "ui/Icons.h"

namespace xcap {

HudSurface::~HudSurface() { Release(); }

bool HudSurface::Ensure(int w, int h) {
  if (dc != nullptr && width == w && height == h) {
    return true;
  }
  Release();
  HDC screen = ::GetDC(nullptr);
  dc = ::CreateCompatibleDC(screen);
  ::ReleaseDC(nullptr, screen);
  if (dc == nullptr) {
    return false;
  }
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = w;
  info.bmiHeader.biHeight = -h;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  void* pixels = nullptr;
  bitmap = ::CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
  if (bitmap == nullptr || pixels == nullptr) {
    Release();
    return false;
  }
  oldBitmap = ::SelectObject(dc, bitmap);
  bits = static_cast<uint32_t*>(pixels);
  width = w;
  height = h;
  return true;
}

void HudSurface::Release() {
  if (dc != nullptr) {
    ::SelectObject(dc, oldBitmap);
    ::DeleteDC(dc);
    dc = nullptr;
  }
  if (bitmap != nullptr) {
    ::DeleteObject(bitmap);
    bitmap = nullptr;
  }
  bits = nullptr;
  width = 0;
  height = 0;
}

namespace {

constexpr const wchar_t* kGuideClass = L"XCap.LongGuide";
constexpr const wchar_t* kPillClass = L"XCap.LongPill";

int RoundToInt(float value) { return static_cast<int>(value >= 0.f ? value + 0.5f : value - 0.5f); }

uint32_t DpiOf(const MonitorInfo& monitor) {
  return static_cast<uint32_t>((monitor.scale > 0.f ? monitor.scale : 1.f) * 96.f + 0.5f);
}

void RegisterIfNeeded(const wchar_t* cls, WNDPROC proc) {
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = proc;
  wc.hInstance = ::GetModuleHandleW(nullptr);
  wc.lpszClassName = cls;
  wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
  ::RegisterClassExW(&wc);
}

}  // namespace

// ---------------------------------------------------------------------------
// GuideCard
// ---------------------------------------------------------------------------

const wchar_t* GuideCard::Title() { return L"滚动鼠标滚轮，向下拼接长图"; }
const wchar_t* GuideCard::Subtitle() { return L"内容会实时追加到预览，无需按住任何按键"; }

GuideCard::~GuideCard() {
  if (hwnd_ != nullptr) {
    ::DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
}

bool GuideCard::Create(HINSTANCE instance, D2DRenderer* renderer) {
  renderer_ = renderer;
  RegisterIfNeeded(kGuideClass, &GuideCard::WndProcThunk);
  hwnd_ = ::CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                            kGuideClass, L"XCap", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr,
                            instance, this);
  return hwnd_ != nullptr;
}

void GuideCard::Show(const MonitorInfo& anchorMonitor, const Rect& capturePhysical) {
  if (hwnd_ == nullptr) {
    return;
  }
  monitor_ = anchorMonitor;
  const uint32_t dpi = DpiOf(monitor_);
  const float scale = monitor_.scale > 0.f ? monitor_.scale : 1.f;
  const float padX = tok::Scale(tok::kGuidePadX, dpi);
  const float padTop = tok::Scale(tok::kGuidePadY, dpi);
  const float padBottom = tok::Scale(14.f, dpi);
  const float icon = tok::Scale(tok::kGuideIconSize, dpi);
  const float gap = tok::Scale(tok::kGuideGap, dpi);
  const float titleFont = tok::Scale(tok::kGuideTitleFont, dpi);
  const float subFont = tok::Scale(tok::kGuideSubFont, dpi);
  const float titleH = titleFont * 1.45f;
  const float subH = subFont * 1.5f;
  const float arrow = tok::Scale(16.f, dpi);

  float textW = padX * 2.f;
  if (renderer_ != nullptr) {
    textW = std::max(renderer_->MeasureText(Title(), tok::kGuideTitleFont),
                     renderer_->MeasureText(Subtitle(), tok::kGuideSubFont)) *
                scale +
            padX * 2.f;
  }
  const float widthPx = std::max(textW, icon + padX * 2.f);
  const float heightPx = padTop + icon + gap * 0.5f + gap + titleH + gap + subH +
                         tok::Scale(4.f, dpi) + arrow + padBottom;

  const RectF area = PhysicalToDip(capturePhysical, monitor_);
  const RectF work = PhysicalToDip(monitor_.physicalWork, monitor_);
  RectF rect{area.x + (area.w - widthPx / scale) / 2.f, area.y + (area.h - heightPx / scale) / 2.f,
             widthPx / scale, heightPx / scale};
  // 夹在工作区内，别被屏幕边缘裁掉
  rect.x = std::clamp(rect.x, work.x + 8.f, std::max(work.x + 8.f, work.x + work.w - 8.f - rect.w));
  rect.y = std::clamp(rect.y, work.y + 8.f, std::max(work.y + 8.f, work.y + work.h - 8.f - rect.h));
  windowRect_ = DipToPhysical(rect, monitor_);

  if (!surface_.Ensure(windowRect_.w, windowRect_.h)) {
    return;
  }
  std::memset(surface_.bits, 0,
              static_cast<size_t>(surface_.width) * static_cast<size_t>(surface_.height) *
                  sizeof(uint32_t));
  if (renderer_ != nullptr && renderer_->BeginFrame(surface_.dc, surface_.width, surface_.height)) {
    const float w = static_cast<float>(surface_.width);
    const float h = static_cast<float>(surface_.height);
    renderer_->FillRoundRect(0.f, 0.f, w, h, tok::Scale(tok::kGuideRadius, dpi),
                             tok::kPreviewBg.WithAlpha(tok::kGuideBgAlpha));
    renderer_->StrokeRoundRect(0.f, 0.f, w, h, tok::Scale(tok::kGuideRadius, dpi),
                               tok::kPillDot.WithAlpha(tok::kGuideBorderAlpha), tok::Scale(1.f, dpi));
    const float cx = w / 2.f;
    DrawIcon(*renderer_, IconId::LongShot, cx - icon / 2.f, padTop, icon, tok::kPillDot);
    float y = padTop + icon + gap + gap * 0.5f;
    renderer_->DrawText(Title(), 0.f, y, w, titleH, titleFont, tok::kCard, 1);
    y += titleH + gap;
    renderer_->DrawText(Subtitle(), 0.f, y, w, subH, subFont,
                        tok::kGlassText.WithAlpha(0.58f), 1);
    y += subH + tok::Scale(4.f, dpi);
    // 原型 .lg-arrow：16×16 向下的 chevron，颜色 #7AA6FF
    DrawIcon(*renderer_, IconId::ChevronDown, cx - arrow / 2.f, y, arrow, tok::kAccentSoft);
    renderer_->EndFrame();
  }
  ::ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
  ::SetWindowPos(hwnd_, HWND_TOPMOST, windowRect_.x, windowRect_.y, windowRect_.w, windowRect_.h,
                 SWP_SHOWWINDOW | SWP_NOACTIVATE);
  HDC screen = ::GetDC(nullptr);
  POINT dst{windowRect_.x, windowRect_.y};
  SIZE size{surface_.width, surface_.height};
  POINT src{0, 0};
  BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
  ::UpdateLayeredWindow(hwnd_, screen, &dst, &size, surface_.dc, &src, 0, &blend, ULW_ALPHA);
  ::ReleaseDC(nullptr, screen);
  visible_ = true;
}

void GuideCard::Hide() {
  if (hwnd_ != nullptr) {
    ::ShowWindow(hwnd_, SW_HIDE);
  }
  visible_ = false;
}

LRESULT CALLBACK GuideCard::WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  GuideCard* self = reinterpret_cast<GuideCard*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
  if (message == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
    self = static_cast<GuideCard*>(create->lpCreateParams);
    ::SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    if (self != nullptr) {
      self->hwnd_ = window;
    }
  }
  if (message == WM_NCHITTEST) {
    return HTTRANSPARENT;
  }
  return ::DefWindowProcW(window, message, wParam, lParam);
}

// ---------------------------------------------------------------------------
// StatePill
// ---------------------------------------------------------------------------

StatePill::~StatePill() {
  if (hwnd_ != nullptr) {
    ::DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
}

bool StatePill::Create(HINSTANCE instance, D2DRenderer* renderer) {
  renderer_ = renderer;
  RegisterIfNeeded(kPillClass, &StatePill::WndProcThunk);
  hwnd_ = ::CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                            kPillClass, L"XCap", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr,
                            instance, this);
  return hwnd_ != nullptr;
}

void StatePill::Show(const MonitorInfo& anchorMonitor, const Rect& capturePhysical,
                     const std::wstring& text, PillKind kind) {
  if (hwnd_ == nullptr || text.empty()) {
    Hide();
    return;
  }
  monitor_ = anchorMonitor;
  text_ = text;
  kind_ = kind;
  const uint32_t dpi = DpiOf(monitor_);
  const float scale = monitor_.scale > 0.f ? monitor_.scale : 1.f;
  const float padX = tok::Scale(tok::kTipPadX, dpi);
  const float dot = tok::Scale(tok::kPillDotSize, dpi);
  const float gap = tok::Scale(tok::kPillDotGap, dpi);
  const float fontPx = tok::Scale(tok::kTipFont, dpi);
  float textW = 120.f * scale;
  if (renderer_ != nullptr) {
    textW = renderer_->MeasureText(text, tok::kTipFont) * scale;
  }
  const float widthPx = padX * 2.f + dot + gap + textW;
  const float heightPx = tok::Scale(tok::kPillH, dpi);

  const RectF area = PhysicalToDip(capturePhysical, monitor_);
  const RectF work = PhysicalToDip(monitor_.physicalWork, monitor_);
  RectF rect{area.x + (area.w - widthPx / scale) / 2.f, area.y + tok::kPillTopOffset,
             widthPx / scale, heightPx / scale};
  rect.x = std::clamp(rect.x, work.x + 8.f, std::max(work.x + 8.f, work.x + work.w - 8.f - rect.w));
  rect.y = std::clamp(rect.y, work.y + 8.f, std::max(work.y + 8.f, work.y + work.h - 8.f - rect.h));
  windowRect_ = DipToPhysical(rect, monitor_);

  if (!surface_.Ensure(windowRect_.w, windowRect_.h)) {
    return;
  }
  std::memset(surface_.bits, 0,
              static_cast<size_t>(surface_.width) * static_cast<size_t>(surface_.height) *
                  sizeof(uint32_t));
  if (renderer_ != nullptr && renderer_->BeginFrame(surface_.dc, surface_.width, surface_.height)) {
    const float w = static_cast<float>(surface_.width);
    const float h = static_cast<float>(surface_.height);
    const float radius = h / 2.f;
    renderer_->FillRoundRect(0.f, 0.f, w, h, radius, tok::kPreviewBg.WithAlpha(0.94f));
    const bool warn = kind_ == PillKind::Warn;
    renderer_->StrokeRoundRect(0.f, 0.f, w, h, radius,
                               warn ? tok::kWarnColor.WithAlpha(tok::kWarnBorderAlpha)
                                    : tok::kPillDot.WithAlpha(tok::kGuideBorderAlpha),
                               tok::Scale(1.f, dpi));
    renderer_->FillRoundRect(padX, (h - dot) / 2.f, dot, dot, dot / 2.f,
                             warn ? tok::kWarnColor : tok::kPillDot);
    renderer_->DrawText(text, padX + dot + gap, 0.f, w - padX * 2.f - dot - gap, h, fontPx,
                        warn ? tok::kWarnText : tok::kTipText, 0);
    renderer_->EndFrame();
  }
  ::ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
  ::SetWindowPos(hwnd_, HWND_TOPMOST, windowRect_.x, windowRect_.y, windowRect_.w, windowRect_.h,
                 SWP_SHOWWINDOW | SWP_NOACTIVATE);
  HDC screen = ::GetDC(nullptr);
  POINT dst{windowRect_.x, windowRect_.y};
  SIZE size{surface_.width, surface_.height};
  POINT src{0, 0};
  BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
  ::UpdateLayeredWindow(hwnd_, screen, &dst, &size, surface_.dc, &src, 0, &blend, ULW_ALPHA);
  ::ReleaseDC(nullptr, screen);
  visible_ = true;
}

void StatePill::Hide() {
  if (hwnd_ != nullptr) {
    ::ShowWindow(hwnd_, SW_HIDE);
  }
  visible_ = false;
}

LRESULT CALLBACK StatePill::WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  StatePill* self = reinterpret_cast<StatePill*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
  if (message == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
    self = static_cast<StatePill*>(create->lpCreateParams);
    ::SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    if (self != nullptr) {
      self->hwnd_ = window;
    }
  }
  if (message == WM_NCHITTEST) {
    return HTTRANSPARENT;
  }
  return ::DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace xcap
