#include "ui/LongShotBanner.h"

#include <algorithm>
#include <cstring>

#include "ui/Icons.h"

namespace xcap {
namespace {

constexpr const wchar_t* kBannerClass = L"XCap.LongBanner";

uint32_t DpiOf(const MonitorInfo& monitor) {
  return static_cast<uint32_t>((monitor.scale > 0.f ? monitor.scale : 1.f) * 96.f + 0.5f);
}

void RegisterIfNeeded(WNDPROC proc) {
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = proc;
  wc.hInstance = ::GetModuleHandleW(nullptr);
  wc.lpszClassName = kBannerClass;
  wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
  ::RegisterClassExW(&wc);
}

// 文本超出采集区可用宽时按原型做省略号截断（逐字测宽，文案都很短）
std::wstring FitText(D2DRenderer* renderer, const std::wstring& text, float maxDip) {
  if (renderer == nullptr || maxDip <= 0.f ||
      renderer->MeasureText(text, tok::kBannerFont) <= maxDip) {
    return text;
  }
  const std::wstring ellipsis = L"…";
  const float ellipsisW = renderer->MeasureText(ellipsis, tok::kBannerFont);
  std::wstring fitted;
  for (wchar_t ch : text) {
    const std::wstring candidate = fitted + ch;
    if (renderer->MeasureText(candidate, tok::kBannerFont) + ellipsisW > maxDip) {
      break;
    }
    fitted = candidate;
  }
  return fitted + ellipsis;
}

}  // namespace

LongShotBanner::~LongShotBanner() {
  if (dc_ != nullptr) {
    ::SelectObject(dc_, oldBitmap_);
    ::DeleteDC(dc_);
    dc_ = nullptr;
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

bool LongShotBanner::Create(HINSTANCE instance, D2DRenderer* renderer) {
  renderer_ = renderer;
  RegisterIfNeeded(&LongShotBanner::WndProcThunk);
  hwnd_ = ::CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                            kBannerClass, L"XCap", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr,
                            instance, this);
  return hwnd_ != nullptr;
}

void LongShotBanner::Show(const MonitorInfo& anchorMonitor, const Rect& capturePhysical,
                          const std::wstring& text, BannerKind kind) {
  if (hwnd_ == nullptr || text.empty()) {
    Hide();
    return;
  }
  monitor_ = anchorMonitor;
  kind_ = kind;

  const uint32_t dpi = DpiOf(monitor_);
  const RectF area = PhysicalToDip(capturePhysical, monitor_);
  const float maxW = std::max(150.f, area.w - tok::kBannerWidthPad);
  const float availText =
      std::max(1.f, maxW - tok::kBannerPadX * 2.f - tok::kBannerIcon - tok::kBannerIconGap);
  text_ = FitText(renderer_, text, availText);
  float textW = renderer_ != nullptr ? renderer_->MeasureText(text_, tok::kBannerFont) : 80.f;
  textW = std::min(textW, availText);
  const float wDip = std::min(maxW, tok::kBannerPadX * 2.f + tok::kBannerIcon + tok::kBannerIconGap +
                                        textW);
  float x = area.x + (area.w - wDip) / 2.f;
  x = std::clamp(x, area.x + tok::kBannerTopInset,
                 std::max(area.x + tok::kBannerTopInset, area.x + area.w - tok::kBannerTopInset - wDip));
  const RectF rect{x, area.y + tok::kBannerTopInset, wDip, tok::kBannerH};
  windowRect_ = DipToPhysical(rect, monitor_);

  if (!EnsureSurface(windowRect_.w, windowRect_.h)) {
    return;
  }
  std::memset(bits_, 0,
              static_cast<size_t>(surfaceWidth_) * static_cast<size_t>(surfaceHeight_) *
                  sizeof(uint32_t));
  if (renderer_ != nullptr &&
      renderer_->BeginFrame(dc_, surfaceWidth_, surfaceHeight_)) {
    const float w = static_cast<float>(surfaceWidth_);
    const float h = static_cast<float>(surfaceHeight_);
    const float radius = tok::Scale(tok::kBannerRadius, dpi);
    const bool warn = kind_ == BannerKind::Warn;
    renderer_->FillRoundRect(0.f, 0.f, w, h, radius,
                             warn ? tok::kBannerWarnBg.WithAlpha(tok::kBannerWarnBgAlpha)
                                  : tok::kBannerBg.WithAlpha(tok::kBannerBgAlpha));
    renderer_->StrokeRoundRect(
        0.f, 0.f, w, h, radius,
        warn ? tok::kWarnColor.WithAlpha(tok::kBannerWarnBorderAlpha)
             : tok::kBannerBorder.WithAlpha(tok::kBannerBorderAlpha),
        tok::Scale(1.f, dpi));
    const float pad = tok::Scale(tok::kBannerPadX, dpi);
    const float icon = tok::Scale(tok::kBannerIcon, dpi);
    DrawIcon(*renderer_, IconId::LongShot, pad, (h - icon) / 2.f, icon,
             warn ? tok::kWarnColor : tok::kPillDot);
    const float textX = pad + icon + tok::Scale(tok::kBannerIconGap, dpi);
    renderer_->DrawText(text_, textX, 0.f, std::max(0.f, w - textX - pad), h,
                        tok::Scale(tok::kBannerFont, dpi),
                        warn ? tok::kBannerWarnText : tok::kBannerText, 0);
    renderer_->EndFrame();
  }

  ::ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
  ::SetWindowPos(hwnd_, HWND_TOPMOST, windowRect_.x, windowRect_.y, windowRect_.w, windowRect_.h,
                 SWP_SHOWWINDOW | SWP_NOACTIVATE);
  HDC screen = ::GetDC(nullptr);
  POINT dst{windowRect_.x, windowRect_.y};
  SIZE size{surfaceWidth_, surfaceHeight_};
  POINT src{0, 0};
  BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
  ::UpdateLayeredWindow(hwnd_, screen, &dst, &size, dc_, &src, 0, &blend, ULW_ALPHA);
  ::ReleaseDC(nullptr, screen);
  visible_ = true;
}

void LongShotBanner::Hide() {
  if (hwnd_ != nullptr) {
    ::ShowWindow(hwnd_, SW_HIDE);
  }
  visible_ = false;
}

bool LongShotBanner::EnsureSurface(int width, int height) {
  if (dc_ != nullptr && surfaceWidth_ == width && surfaceHeight_ == height) {
    return true;
  }
  if (dc_ != nullptr) {
    ::SelectObject(dc_, oldBitmap_);
    ::DeleteDC(dc_);
    dc_ = nullptr;
  }
  if (bitmap_ != nullptr) {
    ::DeleteObject(bitmap_);
    bitmap_ = nullptr;
  }
  width = std::max(1, width);
  height = std::max(1, height);
  HDC screen = ::GetDC(nullptr);
  dc_ = ::CreateCompatibleDC(screen);
  ::ReleaseDC(nullptr, screen);
  if (dc_ == nullptr) {
    return false;
  }
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = width;
  info.bmiHeader.biHeight = -height;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  void* pixels = nullptr;
  bitmap_ = ::CreateDIBSection(dc_, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
  if (bitmap_ == nullptr || pixels == nullptr) {
    ::DeleteDC(dc_);
    dc_ = nullptr;
    return false;
  }
  oldBitmap_ = ::SelectObject(dc_, bitmap_);
  bits_ = static_cast<uint32_t*>(pixels);
  surfaceWidth_ = width;
  surfaceHeight_ = height;
  return true;
}

LRESULT CALLBACK LongShotBanner::WndProcThunk(HWND window, UINT message, WPARAM wParam,
                                              LPARAM lParam) {
  LongShotBanner* self =
      reinterpret_cast<LongShotBanner*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
  if (message == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
    self = static_cast<LongShotBanner*>(create->lpCreateParams);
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

LRESULT LongShotBanner::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
  // 纯展示：不抢焦点、不吃点击
  if (message == WM_NCHITTEST) {
    return HTTRANSPARENT;
  }
  return ::DefWindowProcW(hwnd_, message, wParam, lParam);
}

}  // namespace xcap
