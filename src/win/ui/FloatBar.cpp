#include "ui/FloatBar.h"

#include <algorithm>
#include <cstring>

#include "ui/Icons.h"

namespace xcap {
namespace {

constexpr const wchar_t* kFloatBarClass = L"XCap.FloatBar";

// 原型 .floatbar / .fb-* 的 flex 与内边距（CSS 值，不是设计令牌）
constexpr float kItemGap = 2.f;        // .floatbar{gap:2px}
constexpr float kTipPadLeft = 6.f;     // .fb-tip{padding:0 8px 0 6px}
constexpr float kTipPadRight = 8.f;
constexpr float kSepWidth = 1.f;       // .fb-sep{width:1px;height:18px}
constexpr float kSepHeight = 18.f;
constexpr float kSepMargin = 3.f;      // .fb-sep{margin:0 3px}
constexpr float kIconLabelGap = 7.f;   // .fb-btn{gap:7px}
constexpr float kHoverAlpha = 0.10f;   // .fb-btn:hover{background:rgba(255,255,255,.10)}
constexpr float kIconOpacity = 0.9f;   // .fb-btn svg{opacity:.9}

uint32_t DpiFromScale(float scale) {
  return static_cast<uint32_t>(scale * 96.f + 0.5f);
}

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

const wchar_t* FloatBarLabel(FloatBarMode mode) {
  switch (mode) {
    case FloatBarMode::Capture:
      return L"截图";
    case FloatBarMode::LongShot:
      return L"长截图";
  }
  return L"";
}

FloatBarContent SolveFloatBarContent(float hotkeyWidthDip, float captureLabelWidthDip,
                                     float longShotLabelWidthDip) {
  FloatBarContent content;
  const float labelWidths[2] = {captureLabelWidthDip, longShotLabelWidthDip};

  float x = tok::kFloatBarPadX;
  content.tipX = x + kTipPadLeft;
  content.tipWidth = kTipPadLeft + hotkeyWidthDip + kTipPadRight;
  content.sepH = kSepHeight;
  x += content.tipWidth;

  for (int i = 0; i < 2; ++i) {
    // 分隔线：元素间距 2 + 外边距 3 + 线宽 1 + 外边距 3 后才轮到按钮
    x += kItemGap + kSepMargin;
    content.sepX[i] = x;
    x += kSepWidth + kSepMargin;
    x += kItemGap;

    FloatBarButton& button = content.buttons[i];
    button.x = x;
    button.y = (tok::kFloatBarH - tok::kFloatBtnH) / 2.f;
    button.h = tok::kFloatBtnH;
    button.w = tok::kFloatBtnPadX * 2.f + tok::kFloatIcon + kIconLabelGap + labelWidths[i];
    button.iconX = button.x + tok::kFloatBtnPadX;
    button.iconY = button.y + (button.h - tok::kFloatIcon) / 2.f;
    button.iconSize = tok::kFloatIcon;
    button.labelX = button.iconX + tok::kFloatIcon + kIconLabelGap;
    button.labelWidth = labelWidths[i];
    x += button.w;
  }

  content.width = x + tok::kFloatBarPadX;
  return content;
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
  float hotkeyWidth = 80.f;
  float labelWidths[2] = {40.f, 48.f};
  if (renderer_ != nullptr) {
    hotkeyWidth = renderer_->MeasureText(hotkeyText_, tok::kFontHotkeyHint);
    for (int i = 0; i < 2; ++i) {
      labelWidths[i] =
          renderer_->MeasureText(FloatBarLabel(static_cast<FloatBarMode>(i)), tok::kFontBtn);
    }
  }
  content_ = SolveFloatBarContent(hotkeyWidth, labelWidths[0], labelWidths[1]);
  barWidthDip_ = content_.width;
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
  const uint32_t dpi = DpiFromScale(monitor_.scale > 0.f ? monitor_.scale : 1.f);
  const int width = RoundToInt(tok::Scale(barWidthDip_, dpi));
  const int height = RoundToInt(tok::Scale(heightDip(), dpi));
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
  surfaceBits_ = nullptr;

  HDC screenDc = ::GetDC(nullptr);
  memoryDc_ = ::CreateCompatibleDC(screenDc);
  ::ReleaseDC(nullptr, screenDc);
  if (memoryDc_ == nullptr) {
    return;
  }

  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = width;
  info.bmiHeader.biHeight = -height;  // 自上而下，与 UpdateLayeredWindow 的预乘缓冲一致
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;

  void* bits = nullptr;
  bitmap_ = ::CreateDIBSection(memoryDc_, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (bitmap_ == nullptr || bits == nullptr) {
    ::DeleteObject(bitmap_);
    bitmap_ = nullptr;
    return;
  }
  oldBitmap_ = ::SelectObject(memoryDc_, bitmap_);
  surfaceBits_ = static_cast<uint32_t*>(bits);
  surfaceWidth_ = width;
  surfaceHeight_ = height;
}

void FloatBar::Paint() {
  if (memoryDc_ == nullptr || surfaceBits_ == nullptr || hwnd_ == nullptr) {
    return;
  }
  // 分层窗必须整面重画：先清零成全透明（分层窗内容由 alpha 决定，不能靠 GDI 覆盖）
  std::memset(surfaceBits_, 0,
              static_cast<size_t>(surfaceWidth_) * static_cast<size_t>(surfaceHeight_) *
                  sizeof(uint32_t));

  const float scale = monitor_.scale > 0.f ? monitor_.scale : 1.f;
  const uint32_t dpi = DpiFromScale(scale);
  const float width = static_cast<float>(surfaceWidth_);
  const float height = static_cast<float>(surfaceHeight_);
  const auto px = [dpi](float dip) { return tok::Scale(dip, dpi); };

  if (renderer_ != nullptr && renderer_->BeginFrame(memoryDc_, surfaceWidth_, surfaceHeight_)) {
    const float radius = px(tok::kFloatBarRadius);
    renderer_->FillRoundRect(0.f, 0.f, width, height, radius,
                             tok::kFloatBarBg.WithAlpha(tok::kFloatBarAlpha));
    renderer_->StrokeRoundRect(0.f, 0.f, width, height, radius,
                               tok::kCard.WithAlpha(tok::kGlassBorderAlpha), px(1.f));

    // 热键提示：原型 .fb-tip（mono 10.5、白 50%）
    renderer_->DrawText(hotkeyText_, px(content_.tipX), 0.f, px(content_.tipWidth), height,
                        px(tok::kFontHotkeyHint), tok::kCard.WithAlpha(tok::kHotkeyHintAlpha), 0);

    // 分隔线 1×18，垂直居中
    for (const float sepX : content_.sepX) {
      renderer_->FillRect(px(sepX), (height - px(content_.sepH)) / 2.f, px(kSepWidth),
                          px(content_.sepH), tok::kCard.WithAlpha(tok::kGlassDividerAlpha));
    }

    for (int i = 0; i < 2; ++i) {
      const FloatBarButton& button = content_.buttons[i];
      const bool active = static_cast<int>(mode_) == i;
      if (active) {
        // 原型 .fb-btn.on：实心品牌蓝 + 白字
        renderer_->FillRoundRect(px(button.x), px(button.y), px(button.w), px(button.h),
                                 px(tok::kRadiusSm), tok::kAccent);
      } else if (hoverIndex_ == i) {
        renderer_->FillRoundRect(px(button.x), px(button.y), px(button.w), px(button.h),
                                 px(tok::kRadiusSm), tok::kCard.WithAlpha(kHoverAlpha));
      }
      const tok::Color ink = active ? tok::kCard : tok::kGlassText.WithAlpha(kIconOpacity);
      DrawIcon(*renderer_, i == 0 ? IconId::Capture : IconId::LongShot, px(button.iconX),
               px(button.iconY), px(button.iconSize), ink);
      // 文字横向剩余空间全部给标签，实测宽度抖动时不会折行
      const float labelWidth = button.w - (button.labelX - button.x);
      renderer_->DrawText(FloatBarLabel(static_cast<FloatBarMode>(i)), px(button.labelX),
                          px(button.y), px(labelWidth), px(button.h), px(tok::kFontBtn), ink, 0);
    }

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
  const uint32_t dpi = DpiFromScale(monitor_.scale);
  const RectF workDip = PhysicalToDip(monitor_.physicalWork, monitor_);
  const FloatBarLayout layout = SolveFloatBarLayout(workDip, barWidthDip_, heightDip());
  const Point topLeft = DipToPhysical(PointF{layout.x, layout.y}, monitor_);
  physicalRect_ = Rect{topLeft.x, topLeft.y, RoundToInt(tok::Scale(layout.w, dpi)),
                       RoundToInt(tok::Scale(layout.h, dpi))};

  EnsureSurface();
  Paint();
  ::ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
  // 遮罩窗在 Show 时会 SetWindowPos(HWND_TOPMOST) 把自己提到置顶层最前，
  // 只 ShowWindow 的浮层会留在它下面（被整屏遮罩盖住 → 用户看不到），因此显式再提一次
  ::SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
  visible_ = true;
}

void FloatBar::Hide() {
  if (hwnd_ != nullptr) {
    ::ShowWindow(hwnd_, SW_HIDE);
  }
  visible_ = false;
  hoverIndex_ = -1;
}

void FloatBar::SetHotkeyText(const std::wstring& hotkeyText) {
  if (hotkeyText_ == hotkeyText) {
    return;
  }
  hotkeyText_ = hotkeyText;
  MeasureContent();
  if (visible_ && hwnd_ != nullptr) {
    Show(monitor_);  // 文字宽度变了 → 重新摆位并重绘
  }
}

void FloatBar::SetMode(FloatBarMode mode) {
  if (mode_ == mode) {
    return;
  }
  mode_ = mode;
  if (visible_) {
    Paint();
  }
}

void FloatBar::UpdateHover(int index) {
  if (index == hoverIndex_) {
    return;
  }
  hoverIndex_ = index;
  if (visible_) {
    Paint();
  }
}

void FloatBar::SetHoverIndexForTest(int index) {
  UpdateHover((index < -1 || index > 1) ? -1 : index);
}

int FloatBar::HitTest(Point physical) const {
  if (!visible_ || physicalRect_.Empty() || !physicalRect_.Contains(physical)) {
    return -1;
  }
  const float scale = monitor_.scale > 0.f ? monitor_.scale : 1.f;
  const float dipX = static_cast<float>(physical.x - physicalRect_.x) / scale;
  const float dipY = static_cast<float>(physical.y - physicalRect_.y) / scale;
  for (int i = 0; i < 2; ++i) {
    const FloatBarButton& button = content_.buttons[i];
    if (dipX >= button.x && dipX < button.x + button.w && dipY >= button.y &&
        dipY < button.y + button.h) {
      return i;
    }
  }
  return -1;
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
    case WM_MOUSEMOVE: {
      // 首次进入窗口时订阅离开事件，否则鼠标移出后高亮会一直挂着
      TRACKMOUSEEVENT track{};
      track.cbSize = sizeof(track);
      track.dwFlags = TME_LEAVE;
      track.hwndTrack = window;
      ::TrackMouseEvent(&track);

      POINT point{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
      ::ClientToScreen(window, &point);
      UpdateHover(HitTest(Point{point.x, point.y}));
      return 0;
    }
    case WM_MOUSELEAVE:
      UpdateHover(-1);
      return 0;
    case WM_LBUTTONUP: {
      POINT point{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
      ::ClientToScreen(window, &point);
      const int index = HitTest(Point{point.x, point.y});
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
