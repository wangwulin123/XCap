#include "ui/FloatBar.h"

#include <algorithm>

namespace xcap {
namespace {

constexpr const wchar_t* kFloatBarClass = L"XCap.FloatBar";
constexpr const wchar_t* kCaptureLabel = L"截图";
constexpr const wchar_t* kLongShotLabel = L"长截图";
// 图标占位宽度（T1.5a 换成真实图标后按图标尺寸计算）
constexpr float kIconSlotDip = 17.f;
constexpr float kButtonGapDip = 7.f;
constexpr float kSepGapDip = 3.f;

int RoundToInt(float value) { return static_cast<int>(value >= 0.f ? value + 0.5f : value - 0.5f); }

}  // namespace

FloatBarLayout SolveFloatBarLayout(const RectF& workAreaDip, float barWidthDip, float barHeightDip) {
  FloatBarLayout layout;
  layout.w = barWidthDip;
  layout.h = barHeightDip;
  layout.x = workAreaDip.x + (workAreaDip.w - barWidthDip) / 2.f;
  layout.y = workAreaDip.y + tok::kFloatBarTop;
  return layout;
}

FloatBar::~FloatBar() {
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

void FloatBar::MeasureContent() {
  float width = tok::kFloatBarPadX * 2.f;
  if (renderer_ != nullptr) {
    width += renderer_->MeasureText(hotkeyText_, tok::kFontHotkeyHint) + 14.f;  // 提示左右留白
    width += renderer_->MeasureText(kCaptureLabel, tok::kFontBtn) + kIconSlotDip + kButtonGapDip +
             tok::kFloatBtnPadX * 2.f;
    width += renderer_->MeasureText(kLongShotLabel, tok::kFontBtn) + kIconSlotDip + kButtonGapDip +
             tok::kFloatBtnPadX * 2.f;
  } else {
    width += 240.f;
  }
  width += 1.f + kSepGapDip * 2.f;  // 分隔线
  width += 2.f * 4.f;               // 按钮间距
  barWidthDip_ = width;
}

bool FloatBar::Create(HINSTANCE instance, D2DRenderer* renderer, const std::wstring& hotkeyText) {
  instance_ = instance;
  renderer_ = renderer;
  hotkeyText_ = hotkeyText;
  MeasureContent();

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = &FloatBar::WndProcThunk;
  wc.hInstance = instance;
  wc.lpszClassName = kFloatBarClass;
  wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
  if (::RegisterClassExW(&wc) == 0 && ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
    return false;
  }
  hwnd_ = ::CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                            kFloatBarClass, L"XCap", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr,
                            instance, this);
  return hwnd_ != nullptr;
}

void FloatBar::EnsureSurface() {
  const int width = RoundToInt(tok::Scale(barWidthDip_, static_cast<uint32_t>(monitor_.scale * 96.f)));
  const int height = RoundToInt(tok::Scale(heightDip(), static_cast<uint32_t>(monitor_.scale * 96.f)));
  if (memoryDc_ != nullptr && surfaceWidth_ == width && surfaceHeight_ == height) {
    return;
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

  HDC screenDc = ::GetDC(nullptr);
  memoryDc_ = ::CreateCompatibleDC(screenDc);
  ::ReleaseDC(nullptr, screenDc);
  if (memoryDc_ == nullptr) {
    return;
  }

  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = width;
  info.bmiHeader.biHeight = -height;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;

  void* bits = nullptr;
  bitmap_ = ::CreateDIBSection(memoryDc_, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (bitmap_ == nullptr) {
    return;
  }
  oldBitmap_ = ::SelectObject(memoryDc_, bitmap_);
  surfaceWidth_ = width;
  surfaceHeight_ = height;
}

void FloatBar::Paint() {
  if (memoryDc_ == nullptr || hwnd_ == nullptr) {
    return;
  }
  const float scale = monitor_.scale > 0.f ? monitor_.scale : 1.f;
  const float width = static_cast<float>(surfaceWidth_);
  const float height = static_cast<float>(surfaceHeight_);

  // 先清成全透明
  std::memset(static_cast<void*>(nullptr), 0, 0);  // 占位，避免编译器警告（下行真正清零）
  {
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = surfaceWidth_;
    info.bmiHeader.biHeight = -surfaceHeight_;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    const uint32_t zero = 0;
    ::SetDIBits(memoryDc_, bitmap_, 0, static_cast<UINT>(surfaceHeight_), &zero, &info,
                DIB_RGB_COLORS);
  }

  if (renderer_ != nullptr && renderer_->BeginFrame(memoryDc_, surfaceWidth_, surfaceHeight_)) {
    const float radius = tok::Scale(tok::kFloatBarRadius, static_cast<uint32_t>(scale * 96.f));
    renderer_->FillRoundRect(0.f, 0.f, width, height, radius,
                             tok::kFloatBarBg.WithAlpha(tok::kFloatBarAlpha));
    renderer_->StrokeRoundRect(0.f, 0.f, width, height, radius,
                               tok::kCard.WithAlpha(tok::kGlassBorderAlpha), 1.f);

    // 热键提示
    float x = tok::Scale(tok::kFloatBarPadX + 6.f, static_cast<uint32_t>(scale * 96.f));
    const float textH = height;
    renderer_->DrawText(hotkeyText_, x, 0.f, tok::Scale(120.f, static_cast<uint32_t>(scale * 96.f)),
                        textH, tok::kFontHotkeyHint * scale,
                        tok::kGlassText.WithAlpha(tok::kHotkeyHintAlpha), 0);

    renderer_->EndFrame();
  }

  // 提交到分层窗
  HDC screenDc = ::GetDC(nullptr);
  POINT destination{physicalRect_.x, physicalRect_.y};
  SIZE size{surfaceWidth_, surfaceHeight_};
  POINT source{0, 0};
  BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
  ::UpdateLayeredWindow(hwnd_, screenDc, &destination, &size, memoryDc_, &source, 0, &blend,
                        ULW_ALPHA);
  ::ReleaseDC(nullptr, screenDc);
}

void FloatBar::Show(const MonitorInfo& anchorMonitor) {
  if (hwnd_ == nullptr) {
    return;
  }
  monitor_ = anchorMonitor;
  const uint32_t dpi = static_cast<uint32_t>(monitor_.scale * 96.f + 0.5f);
  const RectF workDip = PhysicalToDip(monitor_.physicalWork, monitor_);
  const FloatBarLayout layout = SolveFloatBarLayout(workDip, barWidthDip_, heightDip());
  const Point topLeft = DipToPhysical(PointF{layout.x, layout.y}, monitor_);
  physicalRect_ = Rect{topLeft.x, topLeft.y, RoundToInt(tok::Scale(layout.w, dpi)),
                       RoundToInt(tok::Scale(layout.h, dpi))};

  EnsureSurface();
  Paint();
  ::ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
  visible_ = true;
}

void FloatBar::Hide() {
  if (hwnd_ != nullptr) {
    ::ShowWindow(hwnd_, SW_HIDE);
  }
  visible_ = false;
}

void FloatBar::SetMode(FloatBarMode mode) {
  mode_ = mode;
  if (visible_) {
    Paint();
  }
}

int FloatBar::HitTest(Point physical) const {
  if (!visible_ || physicalRect_.Empty()) {
    return -1;
  }
  if (!physicalRect_.Contains(physical)) {
    return -1;
  }
  // 粗略分成左右两个按钮区：左半＝截图，右半＝长截图（精确命中区在 T1.3/T1.5 细化）
  const int middle = physicalRect_.x + physicalRect_.w / 2;
  return physical.x < middle ? 0 : 1;
}

LRESULT CALLBACK FloatBar::WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  FloatBar* self = reinterpret_cast<FloatBar*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
  if (message == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
    self = static_cast<FloatBar*>(create->lpCreateParams);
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

LRESULT FloatBar::HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  switch (message) {
    case WM_LBUTTONUP: {
      const int x = static_cast<short>(LOWORD(lParam));
      const int y = static_cast<short>(HIWORD(lParam));
      POINT screen{x, y};
      ::ClientToScreen(window, &screen);
      const int index = HitTest(Point{screen.x, screen.y});
      if (index >= 0 && onButton_) {
        onButton_(index);
      }
      return 0;
    }
    default:
      break;
  }
  return ::DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace xcap
