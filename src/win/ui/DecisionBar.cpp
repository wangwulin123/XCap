#include "ui/DecisionBar.h"

#include <algorithm>
#include <cstring>

namespace xcap {
namespace {

constexpr const wchar_t* kDecisionBarClass = L"XCap.DecisionBar";

// 原型 .decisionbar 的排布常量（CSS 里的 flex gap 与外边距，不是设计令牌）
constexpr float kButtonGap = 2.f;          // .decisionbar{gap:2px}
constexpr float kMetaPadLeft = 8.f;        // .db-meta{padding:0 10px 0 8px}
constexpr float kMetaPadRight = 10.f;
constexpr float kDividerWidth = 1.f;       // .db-div{width:1px;height:20px}
constexpr float kDividerMarginLeft = 2.f;  // .db-div{margin:0 4px 0 2px}
constexpr float kDividerMarginRight = 4.f;

uint32_t DpiFromScale(float scale) { return static_cast<uint32_t>(scale * 96.f + 0.5f); }

}  // namespace

DecisionBarLayout SolveDecisionBarLayout(float metaTextWidthDip) {
  DecisionBarLayout layout;
  const float textWidth = metaTextWidthDip > 0.f ? metaTextWidthDip : 0.f;
  layout.metaX = tok::kDecisionPadX;
  layout.metaWidth = kMetaPadLeft + textWidth + kMetaPadRight;
  layout.height = tok::kDecisionH;

  float x = layout.metaX + layout.metaWidth;
  x += kButtonGap + kDividerMarginLeft;
  layout.dividerX = x;
  x += kDividerWidth + kDividerMarginRight;

  // 前三键 34×34，主键 38×34；键在 44 高的卡片里垂直居中
  const float widths[kDecisionButtonCount] = {tok::kDecisionBtn, tok::kDecisionBtn, tok::kDecisionBtn,
                                              tok::kDecisionPrimaryW};
  for (int i = 0; i < kDecisionButtonCount; ++i) {
    x += kButtonGap;
    DecisionButtonRect rect;
    rect.x = x;
    rect.y = (tok::kDecisionH - tok::kDecisionBtn) / 2.f;
    rect.w = widths[i];
    rect.h = tok::kDecisionBtn;
    layout.buttons[i] = rect;
    x += widths[i];
  }
  layout.width = x + tok::kDecisionPadX;
  return layout;
}

const wchar_t* DecisionActionLabel(DecisionAction action) {
  switch (action) {
    case DecisionAction::LongShot:
      return L"长截图";
    case DecisionAction::Save:
      return L"保存";
    case DecisionAction::Cancel:
      return L"取消";
    case DecisionAction::Confirm:
      return L"确认";
  }
  return L"";
}

const wchar_t* DecisionActionShortcut(DecisionAction action) {
  switch (action) {
    case DecisionAction::LongShot:
      return L"";
    case DecisionAction::Save:
      return L"Ctrl+S";
    case DecisionAction::Cancel:
      return L"Esc";
    case DecisionAction::Confirm:
      return L"Enter";
  }
  return L"";
}

IconId DecisionActionIcon(DecisionAction action) {
  switch (action) {
    case DecisionAction::LongShot:
      return IconId::LongShot;
    case DecisionAction::Save:
      return IconId::Save;
    case DecisionAction::Cancel:
      return IconId::Cancel;
    case DecisionAction::Confirm:
      return IconId::Confirm;
  }
  return IconId::Unknown;
}

DecisionBar::~DecisionBar() {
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

bool DecisionBar::Create(HINSTANCE instance, D2DRenderer* renderer) {
  instance_ = instance;
  renderer_ = renderer;
  MeasureContent(L"0 × 0");

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = &DecisionBar::WndProcThunk;
  wc.hInstance = instance;
  wc.lpszClassName = kDecisionBarClass;
  wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
  if (::RegisterClassExW(&wc) == 0 && ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
    return false;
  }
  hwnd_ = ::CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                            kDecisionBarClass, L"XCap", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr,
                            instance, this);
  return hwnd_ != nullptr;
}

void DecisionBar::MeasureContent(const std::wstring& sizeText) {
  sizeText_ = sizeText;
  // 宽度由实测文本决定（不同尺寸数字宽不同，写死会在 150% 下偏）
  const float textWidth =
      renderer_ != nullptr ? renderer_->MeasureText(sizeText, tok::kFontDecisionMeta) : 60.f;
  layout_ = SolveDecisionBarLayout(textWidth);
}

void DecisionBar::Show(const MonitorInfo& anchorMonitor, const Rect& selectionPhysical,
                       const std::wstring& sizeText) {
  if (hwnd_ == nullptr) {
    return;
  }
  monitor_ = anchorMonitor;
  scale_ = monitor_.scale > 0.f ? monitor_.scale : 1.f;
  MeasureContent(sizeText);

  // 摆位交给布局仲裁：下方 8 → 上方 8 → 选区内右下内缩 10
  const RectF selDip = PhysicalToDip(selectionPhysical, monitor_);
  const RectF workDip = PhysicalToDip(monitor_.physicalWork, monitor_);
  LayoutInput in;
  in.sel = RectD{static_cast<double>(selDip.x), static_cast<double>(selDip.y),
                 static_cast<double>(selDip.w), static_cast<double>(selDip.h)};
  in.workArea = RectD{static_cast<double>(workDip.x), static_cast<double>(workDip.y),
                      static_cast<double>(workDip.w), static_cast<double>(workDip.h)};
  in.decisionBar = SizeD{static_cast<double>(layout_.width), static_cast<double>(layout_.height)};
  const LayoutOutput solved = Solve(in);
  place_ = solved.dbPlace;

  const RectF card = RectF{static_cast<float>(solved.decisionPos.x),
                           static_cast<float>(solved.decisionPos.y), layout_.width, layout_.height};
  cardRect_ = DipToPhysical(card, monitor_);
  // 本小任务没有气泡带：分层窗与卡片等大
  windowRect_ = cardRect_;

  EnsureSurface();
  Paint();
  ::ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
  visible_ = true;
}

void DecisionBar::EnsureSurface() {
  const int width = windowRect_.w;
  const int height = windowRect_.h;
  if (width <= 0 || height <= 0) {
    return;
  }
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

void DecisionBar::Paint() {
  if (memoryDc_ == nullptr || surfaceBits_ == nullptr || hwnd_ == nullptr) {
    return;
  }
  std::memset(surfaceBits_, 0, static_cast<size_t>(surfaceWidth_) * static_cast<size_t>(surfaceHeight_) *
                                   sizeof(uint32_t));

  const uint32_t dpi = DpiFromScale(scale_);
  const float cardWidth = static_cast<float>(surfaceWidth_);
  const float cardHeight = static_cast<float>(surfaceHeight_);

  if (renderer_ != nullptr && renderer_->BeginFrame(memoryDc_, surfaceWidth_, surfaceHeight_)) {
    const float radius = tok::Scale(tok::kDecisionRadius, dpi);
    renderer_->FillRoundRect(0.f, 0.f, cardWidth, cardHeight, radius,
                             tok::kDecisionBarBg.WithAlpha(tok::kDecisionBarAlpha));
    renderer_->StrokeRoundRect(0.f, 0.f, cardWidth, cardHeight, radius,
                               tok::kCard.WithAlpha(tok::kGlassBorderAlpha), 1.f);

    // 尺寸元信息：mono 12、白 60%（原型 .db-meta）
    renderer_->DrawText(
        sizeText_, tok::Scale(layout_.metaX + kMetaPadLeft, dpi), 0.f,
        tok::Scale(layout_.metaWidth - kMetaPadLeft - kMetaPadRight, dpi), cardHeight,
        tok::Scale(tok::kFontDecisionMeta, dpi), tok::kCard.WithAlpha(tok::kDecisionMetaAlpha), 0);

    // 分隔线 1×20，垂直居中
    renderer_->FillRect(tok::Scale(layout_.dividerX, dpi),
                        tok::Scale((tok::kDecisionH - tok::kDecisionDividerH) / 2.f, dpi),
                        tok::Scale(kDividerWidth, dpi), tok::Scale(tok::kDecisionDividerH, dpi),
                        tok::kCard.WithAlpha(tok::kGlassDividerAlpha));

    // 四键：前三键透明底，主键实心蓝；图标 18 居中
    for (int i = 0; i < kDecisionButtonCount; ++i) {
      const DecisionButtonRect& rect = layout_.buttons[i];
      const bool primary = i == static_cast<int>(DecisionAction::Confirm);
      const float x = tok::Scale(rect.x, dpi);
      const float y = tok::Scale(rect.y, dpi);
      const float w = tok::Scale(rect.w, dpi);
      const float h = tok::Scale(rect.h, dpi);
      if (primary) {
        renderer_->FillRoundRect(x, y, w, h, tok::Scale(tok::kRadiusSm, dpi), tok::kAccent);
      }
      const float iconSize = tok::Scale(tok::kDecisionIcon, dpi);
      DrawIcon(*renderer_, DecisionActionIcon(static_cast<DecisionAction>(i)), x + (w - iconSize) / 2.f,
               y + (h - iconSize) / 2.f, iconSize, primary ? tok::kCard : tok::kGlassText);
    }

    renderer_->EndFrame();
  }

  HDC screenDc = ::GetDC(nullptr);
  POINT destination{windowRect_.x, windowRect_.y};
  SIZE size{surfaceWidth_, surfaceHeight_};
  POINT source{0, 0};
  BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
  ::UpdateLayeredWindow(hwnd_, screenDc, &destination, &size, memoryDc_, &source, 0, &blend,
                        ULW_ALPHA);
  ::ReleaseDC(nullptr, screenDc);
}

void DecisionBar::Hide() {
  if (hwnd_ != nullptr) {
    ::ShowWindow(hwnd_, SW_HIDE);
  }
  visible_ = false;
}

LRESULT CALLBACK DecisionBar::WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  DecisionBar* self = reinterpret_cast<DecisionBar*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
  if (message == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
    self = static_cast<DecisionBar*>(create->lpCreateParams);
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

LRESULT DecisionBar::HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  (void)wParam;
  (void)lParam;
  return ::DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace xcap
