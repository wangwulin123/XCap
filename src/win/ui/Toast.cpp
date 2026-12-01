#include "ui/Toast.h"

#include <algorithm>
#include <cstring>

namespace xcap {
namespace {

constexpr const wchar_t* kToastClass = L"XCap.Toast";

// 原型 .toast 的排版细节（令牌里没有的量，集中在此并注明出处）
constexpr float kIconGapDip = 11.f;      // 图标与正文间距（.toast gap:11px）
constexpr float kTitleLineDip = 17.f;    // 标题行高（12.5 × 1.36，取整）
constexpr float kSubLineDip = 16.f;      // 副文行高（10.5 × 1.5 ≈ 15.75，取整）
constexpr float kSubGapDip = 3.f;        // 标题与副文间距（.toast span margin-top:3px）
constexpr float kMaxWidthRatio = 0.78f;  // 最宽不超过工作区 78%（.toast max-width:78%）
constexpr int kSubMaxLines = 2;          // 副文最多两行
constexpr float kIconPlateAlpha = 0.18f; // 图标底盘透明度（.t-ico.ok/.err 的 .18）
constexpr float kSubTextAlpha = 0.55f;   // 副文透明度（rgba(226,232,240,.55)）
constexpr float kGlyphRatio = 0.42f;     // 图标内图形占底盘比例（真实勾/叉在 T1.11 校准）

int RoundToInt(float value) { return static_cast<int>(value >= 0.f ? value + 0.5f : value - 0.5f); }

uint32_t DpiOf(const MonitorInfo& monitor) {
  const float scale = monitor.scale > 0.f ? monitor.scale : 1.f;
  return static_cast<uint32_t>(scale * 96.f + 0.5f);
}

float ScaleOf(const MonitorInfo& monitor) {
  return monitor.scale > 0.f ? monitor.scale : 1.f;
}

}  // namespace

ToastLayout SolveToastLayout(const RectF& workAreaDip, float toastWidthDip, float toastHeightDip) {
  ToastLayout layout;
  layout.w = toastWidthDip;
  layout.h = toastHeightDip;
  layout.x = workAreaDip.x + workAreaDip.w - tok::kToastRight - toastWidthDip;
  layout.y = workAreaDip.y + workAreaDip.h - tok::kToastBottom - toastHeightDip;
  return layout;
}

Toast::~Toast() {
  ReleaseSurface();
  if (hwnd_ != nullptr) {
    ::DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
}

void Toast::ReleaseSurface() {
  if (memoryDc_ != nullptr) {
    ::SelectObject(memoryDc_, oldBitmap_);
    ::DeleteDC(memoryDc_);
    memoryDc_ = nullptr;
  }
  if (bitmap_ != nullptr) {
    ::DeleteObject(bitmap_);
    bitmap_ = nullptr;
  }
  bits_ = nullptr;
  surfaceWidth_ = 0;
  surfaceHeight_ = 0;
}

bool Toast::Create(HINSTANCE instance, D2DRenderer* renderer) {
  instance_ = instance;
  renderer_ = renderer;

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = &Toast::WndProcThunk;
  wc.hInstance = instance;
  wc.lpszClassName = kToastClass;
  wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
  if (::RegisterClassExW(&wc) == 0 && ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
    return false;
  }
  hwnd_ = ::CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                            kToastClass, L"XCap", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr,
                            instance, this);
  return hwnd_ != nullptr;
}

tok::Color Toast::iconColor() const {
  if (kind_ == ToastKind::Failed) {
    return tok::kDanger;
  }
  if (kind_ == ToastKind::Info) {
    return tok::kAccent;
  }
  return tok::kOk;
}

void Toast::MeasureContent() {
  // 尺寸全部实测：正文宽度取标题/副文较宽者，再叠加图标与内边距
  const float chrome = tok::kToastPadX * 2.f + tok::kToastIcon + kIconGapDip;
  float contentWidth = 0.f;
  float subtitleWidth = 0.f;
  if (renderer_ != nullptr) {
    contentWidth = renderer_->MeasureText(title_, tok::kFontToastTitle);
    subtitleWidth = renderer_->MeasureText(subtitle_, tok::kFontToastSub);
    contentWidth = std::max(contentWidth, subtitleWidth);
  }

  const float maxWidth = std::max(tok::kToastMinW, workAreaDip_.w * kMaxWidthRatio);
  widthDip_ = std::clamp(chrome + contentWidth, tok::kToastMinW, maxWidth);

  // 副文最多两行：超过正文可用宽则按两行高度预留
  subtitleLines_ = 0;
  if (!subtitle_.empty()) {
    subtitleLines_ = subtitleWidth > widthDip_ - chrome ? kSubMaxLines : 1;
  }

  float textHeight = kTitleLineDip;
  if (subtitleLines_ > 0) {
    textHeight += kSubGapDip + kSubLineDip * static_cast<float>(subtitleLines_);
  }
  heightDip_ = tok::kToastPadY * 2.f + std::max(tok::kToastIcon, textHeight);
}

void Toast::EnsureSurface() {
  const uint32_t dpi = DpiOf(monitor_);
  const int width = tok::RoundToPx(widthDip_, dpi);
  const int height = tok::RoundToPx(heightDip_, dpi);
  if (memoryDc_ != nullptr && surfaceWidth_ == width && surfaceHeight_ == height) {
    return;
  }
  ReleaseSurface();

  HDC screenDc = ::GetDC(nullptr);
  memoryDc_ = ::CreateCompatibleDC(screenDc);
  ::ReleaseDC(nullptr, screenDc);
  if (memoryDc_ == nullptr) {
    return;
  }

  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = width;
  info.bmiHeader.biHeight = -height;  // 自上而下
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;

  bitmap_ = ::CreateDIBSection(memoryDc_, &info, DIB_RGB_COLORS, &bits_, nullptr, 0);
  if (bitmap_ == nullptr) {
    return;
  }
  oldBitmap_ = ::SelectObject(memoryDc_, bitmap_);
  surfaceWidth_ = width;
  surfaceHeight_ = height;
}

void Toast::Paint() {
  if (memoryDc_ == nullptr || hwnd_ == nullptr || bits_ == nullptr) {
    return;
  }
  const float scale = ScaleOf(monitor_);
  const float width = static_cast<float>(surfaceWidth_);
  const float height = static_cast<float>(surfaceHeight_);

  // 先清成全透明（预乘 alpha 下 0 即透明黑）
  std::memset(bits_, 0, static_cast<size_t>(surfaceWidth_) * static_cast<size_t>(surfaceHeight_) * 4u);

  if (renderer_ != nullptr && renderer_->BeginFrame(memoryDc_, surfaceWidth_, surfaceHeight_)) {
    // 卡片底 + 细描边
    renderer_->FillRoundRect(0.f, 0.f, width, height, tok::kToastRadius * scale,
                             tok::kToastBg.WithAlpha(tok::kToastAlpha));
    renderer_->StrokeRoundRect(0.f, 0.f, width, height, tok::kToastRadius * scale,
                               tok::kCard.WithAlpha(tok::kGlassBorderAlpha), 1.f * scale);

    // 图标底盘（色块近似，真实勾/叉在 T1.11 校准）
    const float iconSize = tok::kToastIcon * scale;
    const float iconX = tok::kToastPadX * scale;
    const float iconY = (height - iconSize) / 2.f;
    renderer_->FillRoundRect(iconX, iconY, iconSize, iconSize, tok::kRadiusSm * scale,
                             iconColor().WithAlpha(kIconPlateAlpha));
    const float glyphSize = iconSize * kGlyphRatio;
    renderer_->FillRoundRect(iconX + (iconSize - glyphSize) / 2.f, iconY + (iconSize - glyphSize) / 2.f,
                             glyphSize, glyphSize, tok::kRadiusXs * scale, iconColor());

    // 正文：标题 + 可选副文，整体在内容区内垂直居中
    const float textHeight = kTitleLineDip + (subtitleLines_ > 0
                                                  ? kSubGapDip + kSubLineDip * static_cast<float>(subtitleLines_)
                                                  : 0.f);
    const float contentHeight = std::max(tok::kToastIcon, textHeight);
    const float textX = (tok::kToastPadX + tok::kToastIcon + kIconGapDip) * scale;
    const float textWidth = std::max(0.f, width - textX - tok::kToastPadX * scale);
    const float textTop = tok::kToastPadY + (contentHeight - textHeight) / 2.f;
    renderer_->DrawText(title_, textX, textTop * scale, textWidth, kTitleLineDip * scale,
                        tok::kFontToastTitle * scale, tok::kGlassTextDim, 0);
    if (subtitleLines_ > 0) {
      const float subTop = textTop + kTitleLineDip + kSubGapDip;
      renderer_->DrawText(subtitle_, textX, subTop * scale, textWidth,
                          kSubLineDip * static_cast<float>(subtitleLines_) * scale,
                          tok::kFontToastSub * scale, tok::kGlassText.WithAlpha(kSubTextAlpha), 0);
    }

    // 底部进度条（原型为蓝渐变，先用品牌蓝实色近似）
    const float barHeight = tok::kToastProgressH * scale;
    renderer_->FillRect(0.f, height - barHeight, width * ProgressRatio(), barHeight, tok::kAccent);

    renderer_->EndFrame();
  }

  HDC screenDc = ::GetDC(nullptr);
  POINT destination{physicalRect_.x, physicalRect_.y};
  SIZE size{surfaceWidth_, surfaceHeight_};
  POINT source{0, 0};
  BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
  ::UpdateLayeredWindow(hwnd_, screenDc, &destination, &size, memoryDc_, &source, 0, &blend,
                        ULW_ALPHA);
  ::ReleaseDC(nullptr, screenDc);
}

ULONGLONG Toast::Now() const {
  return clock_ ? clock_() : ::GetTickCount64();
}

float Toast::ProgressRatio() const {
  if (!visible_) {
    return 0.f;
  }
  const ULONGLONG elapsed = Now() - shownAtMs_;
  if (elapsed >= static_cast<ULONGLONG>(tok::kToastDurationMs)) {
    return 0.f;
  }
  return 1.f - static_cast<float>(elapsed) / static_cast<float>(tok::kToastDurationMs);
}

void Toast::Update() {
  if (!visible_) {
    return;
  }
  if (Now() - shownAtMs_ >= static_cast<ULONGLONG>(tok::kToastDurationMs)) {
    Hide();
    return;
  }
  Paint();  // 进度条按剩余时间缩短
}

void Toast::Show(const MonitorInfo& monitor, ToastKind kind, const std::wstring& title,
                 const std::wstring& subtitle) {
  if (hwnd_ == nullptr) {
    return;
  }
  monitor_ = monitor;
  kind_ = kind;
  title_ = title;
  subtitle_ = subtitle;
  workAreaDip_ = PhysicalToDip(monitor_.physicalWork, monitor_);
  // 后到的提示直接替换前一条，并重新计时（无排队、无按钮）
  shownAtMs_ = Now();

  MeasureContent();
  const ToastLayout layout = SolveToastLayout(workAreaDip_, widthDip_, heightDip_);
  physicalRect_ = DipToPhysical(RectF{layout.x, layout.y, layout.w, layout.h}, monitor_);

  EnsureSurface();
  Paint();
  ::ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
  // 同 FloatBar：决策态下遮罩仍在屏幕上，Toast 必须显式置顶才不会被压住
  ::SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
  visible_ = true;
}

void Toast::Hide() {
  if (hwnd_ != nullptr) {
    ::ShowWindow(hwnd_, SW_HIDE);
  }
  visible_ = false;
}

LRESULT CALLBACK Toast::WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  Toast* self = reinterpret_cast<Toast*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
  if (message == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
    self = static_cast<Toast*>(create->lpCreateParams);
    ::SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    if (self != nullptr) {
      self->hwnd_ = window;
    }
  }
  if (self != nullptr) {
    return self->HandleMessage(window, message, wParam, lParam);
  }
  return ::DefWindowProcW(window, message, wParam, lParam);
}

LRESULT Toast::HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  // 纯通知：无按钮、不可激活、不响应鼠标
  return ::DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace xcap
