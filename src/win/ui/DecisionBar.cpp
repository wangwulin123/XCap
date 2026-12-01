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

// 气泡（原型 .db-btn .tip）：高 26、左右内边距 9、距按钮 10
constexpr float kBubblePadX = 9.f;
constexpr float kBubbleGap = tok::kDecisionBubbleGap;
constexpr float kBubbleHeight = tok::kDecisionBubbleH;
// 分层窗为气泡预留的竖直带宽：上方或下方整条 10 + 26
constexpr float kBubbleBand = kBubbleGap + kBubbleHeight;
// 悬停高亮（原型 .db-btn:hover{background:rgba(255,255,255,.11)}）
constexpr float kHoverAlpha = 0.11f;

uint32_t DpiFromScale(float scale) { return static_cast<uint32_t>(scale * 96.f + 0.5f); }

float ClampFloat(float value, float lo, float hi) {
  return value < lo ? lo : (value > hi ? hi : value);
}

}  // namespace

DecisionBarLayout SolveDecisionBarLayout(float metaTextWidthDip, float longLabelTextWidthDip) {
  DecisionBarLayout layout;
  const float textWidth = metaTextWidthDip > 0.f ? metaTextWidthDip : 0.f;
  layout.height = tok::kDecisionH;

  float x = tok::kDecisionPadX;
  if (longLabelTextWidthDip > 0.f) {
    // 「长截图中」胶囊：margin-left 3 + 内边距 11 + 圆点 6 + 间距 7 + 文字 + 内边距 11 + margin-right 4
    layout.labelX = x + tok::kPillMarginLeft;
    layout.labelWidth = tok::kPillPadX * 2.f + tok::kPillDotSize + tok::kPillDotGap +
                        longLabelTextWidthDip;
    x = layout.labelX + layout.labelWidth + tok::kPillMarginRight;
  }
  layout.metaX = x;
  layout.metaWidth = kMetaPadLeft + textWidth + kMetaPadRight;

  x = layout.metaX + layout.metaWidth;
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

const wchar_t* DecisionActionLabel(DecisionAction action, bool longMode) {
  switch (action) {
    case DecisionAction::LongShot:
      return longMode ? L"普通截图" : L"长截图";
    case DecisionAction::Save:
      return longMode ? L"保存长图" : L"保存";
    case DecisionAction::Cancel:
      return L"取消";
    case DecisionAction::Confirm:
      // 原型 P05 的末键气泡是「复制长图」；普通态沿用既定文案
      return longMode ? L"复制长图" : L"确认";
  }
  return L"";
}

const wchar_t* DecisionActionShortcut(DecisionAction action) {
  switch (action) {
    case DecisionAction::LongShot:
      return L"";
    case DecisionAction::Save:
      // 原型键帽内是「Ctrl S」（L1079 的 <i>Ctrl S</i>），纯文本渲染时保持空格写法
      return L"Ctrl S";
    case DecisionAction::Cancel:
      return L"Esc";
    case DecisionAction::Confirm:
      return L"Enter";
  }
  return L"";
}

IconId DecisionActionIcon(DecisionAction action, bool longMode) {
  switch (action) {
    case DecisionAction::LongShot:
      return longMode ? IconId::ToNormal : IconId::LongShot;
    case DecisionAction::Save:
      return IconId::Save;
    case DecisionAction::Cancel:
      return IconId::Cancel;
    case DecisionAction::Confirm:
      return IconId::Confirm;
  }
  return IconId::Unknown;
}

std::wstring DecisionActionBubbleText(DecisionAction action, bool longMode) {
  std::wstring text = DecisionActionLabel(action, longMode);
  const std::wstring shortcut = DecisionActionShortcut(action);
  if (!shortcut.empty()) {
    text += L" ";
    text += shortcut;
  }
  return text;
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
  wc.style = CS_DBLCLKS;  // 双击＝取消，需要 WM_*BUTTONDBLCLK（验收问题 7）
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
  const float labelWidth =
      (longMode_ && renderer_ != nullptr) ? renderer_->MeasureText(L"长截图", tok::kPillFont) : 0.f;
  layout_ = SolveDecisionBarLayout(textWidth, labelWidth);
}

void DecisionBar::Show(const MonitorInfo& anchorMonitor, const Rect& selectionPhysical,
                       const std::wstring& sizeText) {
  if (hwnd_ == nullptr) {
    return;
  }
  monitor_ = anchorMonitor;
  scale_ = monitor_.scale > 0.f ? monitor_.scale : 1.f;
  // 重新摆位（选区移动/重进决策态）时取消"用户拖走"的偏移，让决策条回到布局锚点
  dragging_ = false;
  if (hwnd_ != nullptr && ::GetCapture() == hwnd_) {
    ::ReleaseCapture();
  }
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
  in.longMode = longMode_;
  in.frameCount = longShotFrames_;
  const LayoutOutput solved = Solve(in);
  place_ = solved.dbPlace;

  const RectF card = RectF{static_cast<float>(solved.decisionPos.x),
                           static_cast<float>(solved.decisionPos.y), layout_.width, layout_.height};
  cardRect_ = DipToPhysical(card, monitor_);

  // 气泡带：条在选区上方时气泡翻到按钮下方（原型 .decisionbar[data-place="above"]），
  // 其余情况气泡在按钮上方。带子只加在需要的一侧，避免窗口无谓变大去吞鼠标点击。
  const uint32_t dpi = DpiFromScale(scale_);
  bandTopDip_ = place_ == LayoutOutput::DBPlace::Above ? 0.f : kBubbleBand;
  const int bandPx = tok::RoundToPx(bandTopDip_, dpi);
  windowRect_ = Rect{cardRect_.x, cardRect_.y - bandPx, cardRect_.w,
                     tok::RoundToPx(tok::kDecisionH + kBubbleBand, dpi)};
  // 卡片矩形从分层窗反推：Paint 的卡顶就是窗口顶 + 气泡带。判"会不会被截进长图"的矩形
  // 必须与实际像素同源，两边各自取整会在非整数缩放下差 1px
  cardRect_ = Rect{windowRect_.x, windowRect_.y + bandPx, windowRect_.w,
                   tok::RoundToPx(tok::kDecisionH, dpi)};

  EnsureSurface();
  Paint();
  ::ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
  // 同 FloatBar：遮罩自己会提到置顶层最前，决策条必须显式再置顶一次才看得见
  ::SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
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
  const float cardTop = tok::Scale(bandTopDip_, dpi);
  const float cardHeight = tok::Scale(tok::kDecisionH, dpi);

  if (renderer_ != nullptr && renderer_->BeginFrame(memoryDc_, surfaceWidth_, surfaceHeight_)) {
    const float radius = tok::Scale(tok::kDecisionRadius, dpi);
    renderer_->FillRoundRect(0.f, cardTop, cardWidth, cardHeight, radius,
                             tok::kDecisionBarBg.WithAlpha(tok::kDecisionBarAlpha));
    renderer_->StrokeRoundRect(0.f, cardTop, cardWidth, cardHeight, radius,
                               tok::kCard.WithAlpha(tok::kGlassBorderAlpha), tok::Scale(1.f, dpi));

    // 长截图标识胶囊（原型 .db-label）：蓝底 20% + 圆点 + 「长截图」，圆点常亮不呼吸
    if (layout_.labelWidth > 0.f) {
      const float lx = tok::Scale(layout_.labelX, dpi);
      const float lw = tok::Scale(layout_.labelWidth, dpi);
      const float lh = tok::Scale(tok::kPillLabelH, dpi);
      const float ly = cardTop + (cardHeight - lh) / 2.f;
      const float labelRadius = lh / 2.f;
      renderer_->FillRoundRect(lx, ly, lw, lh, labelRadius,
                               tok::kAccent.WithAlpha(tok::kPillBgAlpha));
      renderer_->StrokeRoundRect(lx, ly, lw, lh, labelRadius,
                                 tok::kPillDot.WithAlpha(tok::kPillBorderAlpha),
                                 tok::Scale(1.f, dpi));
      const float dot = tok::Scale(tok::kPillDotSize, dpi);
      const float dotX = lx + tok::Scale(tok::kPillPadX, dpi);
      renderer_->FillRoundRect(dotX, ly + (lh - dot) / 2.f, dot, dot, dot / 2.f, tok::kPillDot);
      const float textX = dotX + dot + tok::Scale(tok::kPillDotGap, dpi);
      renderer_->DrawText(L"长截图", textX, ly,
                          lx + lw - tok::Scale(tok::kPillPadX, dpi) - textX, lh,
                          tok::Scale(tok::kPillFont, dpi), tok::kPillText, 0);
    }

    // 尺寸元信息：mono 12、白 60%（原型 .db-meta）
    renderer_->DrawText(
        sizeText_, tok::Scale(layout_.metaX + kMetaPadLeft, dpi), cardTop,
        tok::Scale(layout_.metaWidth - kMetaPadLeft - kMetaPadRight, dpi), cardHeight,
        tok::Scale(tok::kFontDecisionMeta, dpi), tok::kCard.WithAlpha(tok::kDecisionMetaAlpha), 0);

    // 分隔线 1×20，垂直居中
    renderer_->FillRect(tok::Scale(layout_.dividerX, dpi),
                        cardTop + tok::Scale((tok::kDecisionH - tok::kDecisionDividerH) / 2.f, dpi),
                        tok::Scale(kDividerWidth, dpi), tok::Scale(tok::kDecisionDividerH, dpi),
                        tok::kCard.WithAlpha(tok::kGlassDividerAlpha));

    // 四键：前三键透明底（悬停时浅白高亮），主键实心蓝；图标 18 居中
    for (int i = 0; i < kDecisionButtonCount; ++i) {
      const DecisionButtonRect& rect = layout_.buttons[i];
      const bool primary = i == static_cast<int>(DecisionAction::Confirm);
      const float x = tok::Scale(rect.x, dpi);
      const float y = cardTop + tok::Scale(rect.y, dpi);
      const float w = tok::Scale(rect.w, dpi);
      const float h = tok::Scale(rect.h, dpi);
      if (primary) {
        renderer_->FillRoundRect(x, y, w, h, tok::Scale(tok::kRadiusSm, dpi),
                                 hoverIndex_ == i ? tok::kAccentHi : tok::kAccent);
      } else if (hoverIndex_ == i) {
        renderer_->FillRoundRect(x, y, w, h, tok::Scale(tok::kRadiusSm, dpi),
                                 tok::kCard.WithAlpha(kHoverAlpha));
      }
      const float iconSize = tok::Scale(tok::kDecisionIcon, dpi);
      DrawIcon(*renderer_, DecisionActionIcon(static_cast<DecisionAction>(i), longMode_),
               x + (w - iconSize) / 2.f, y + (h - iconSize) / 2.f, iconSize,
               primary ? tok::kCard : tok::kGlassText);
    }

    if (hoverIndex_ >= 0 && hoverIndex_ < kDecisionButtonCount) {
      PaintBubble(static_cast<DecisionAction>(hoverIndex_));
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

bool DecisionBar::BubbleGeometry(DecisionAction action, float& x, float& y, float& w, float& h) const {
  if (renderer_ == nullptr) {
    return false;
  }
  const std::wstring text = DecisionActionBubbleText(action, longMode_);
  w = renderer_->MeasureText(text, tok::kFontSizeTag) + 2.f * kBubblePadX;
  h = kBubbleHeight;
  const DecisionButtonRect& rect = layout_.buttons[static_cast<int>(action)];
  // 水平居中于按钮后再夹进表面：主键在最右侧，不夹会溢出分层窗被裁掉
  x = ClampFloat(rect.x + rect.w / 2.f - w / 2.f, 0.f, std::max(0.f, layout_.width - w));
  y = place_ == LayoutOutput::DBPlace::Above ? bandTopDip_ + tok::kDecisionH + kBubbleGap
                                             : bandTopDip_ - kBubbleGap - kBubbleHeight;
  return true;
}

void DecisionBar::PaintBubble(DecisionAction action) {
  float x = 0.f;
  float y = 0.f;
  float w = 0.f;
  float h = 0.f;
  if (renderer_ == nullptr || !BubbleGeometry(action, x, y, w, h)) {
    return;
  }
  const uint32_t dpi = DpiFromScale(scale_);
  const float px = tok::Scale(x, dpi);
  const float py = tok::Scale(y, dpi);
  const float pw = tok::Scale(w, dpi);
  const float ph = tok::Scale(h, dpi);
  // 原型气泡是 97% 白底 + 深色文字；投影（box-shadow）在 DC 渲染目标上没有可用原语，见回报偏差
  renderer_->FillRoundRect(px, py, pw, ph, tok::Scale(tok::kRadiusXs, dpi),
                           tok::kPaper2.WithAlpha(0.97f));
  renderer_->DrawText(DecisionActionBubbleText(action, longMode_), px + tok::Scale(kBubblePadX, dpi), py,
                      pw - tok::Scale(kBubblePadX * 2.f, dpi), ph,
                      tok::Scale(tok::kFontSizeTag, dpi), tok::kTxt, 1);
}

int DecisionBar::HitTest(Point physical) const {
  if (!visible_ || cardRect_.Empty() || !cardRect_.Contains(physical)) {
    return -1;
  }
  const float dipX = static_cast<float>(physical.x - cardRect_.x) / scale_;
  const float dipY = static_cast<float>(physical.y - cardRect_.y) / scale_;
  // 主键优先：它是用户最常点的确认键
  const int order[kDecisionButtonCount] = {static_cast<int>(DecisionAction::Confirm),
                                           static_cast<int>(DecisionAction::LongShot),
                                           static_cast<int>(DecisionAction::Save),
                                           static_cast<int>(DecisionAction::Cancel)};
  for (int slot = 0; slot < kDecisionButtonCount; ++slot) {
    const int index = order[slot];
    const DecisionButtonRect& rect = layout_.buttons[index];
    if (dipX >= rect.x && dipX < rect.x + rect.w && dipY >= rect.y && dipY < rect.y + rect.h) {
      return index;
    }
  }
  return -1;
}

void DecisionBar::SetHoverIndexForTest(int index) {
  const int clamped = (index < -1 || index >= kDecisionButtonCount) ? -1 : index;
  if (clamped == hoverIndex_) {
    return;
  }
  hoverIndex_ = clamped;
  if (visible_) {
    Paint();
  }
}

Rect DecisionBar::BubbleRectForTest(int index) const {
  if (!visible_ || index < 0 || index >= kDecisionButtonCount) {
    return Rect{};
  }
  float x = 0.f;
  float y = 0.f;
  float w = 0.f;
  float h = 0.f;
  if (!BubbleGeometry(static_cast<DecisionAction>(index), x, y, w, h)) {
    return Rect{};
  }
  const uint32_t dpi = DpiFromScale(scale_);
  return Rect{windowRect_.x + tok::RoundToPx(x, dpi), windowRect_.y + tok::RoundToPx(y, dpi),
              tok::RoundToPx(w, dpi), tok::RoundToPx(h, dpi)};
}

void DecisionBar::Hide() {
  dragging_ = false;
  if (hwnd_ != nullptr) {
    if (::GetCapture() == hwnd_) {
      ::ReleaseCapture();
    }
    ::ShowWindow(hwnd_, SW_HIDE);
  }
  visible_ = false;
  hoverIndex_ = -1;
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
  switch (message) {
    case WM_NCHITTEST: {
      // 气泡带是窗口上/下方那条透明区：它不该吞点击，否则选区靠条的一侧点不动
      // （验收问题 6/8）。卡片以外的点一律透传给它下面的遮罩窗。
      POINT screen{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
      if (!cardRect_.Contains(Point{screen.x, screen.y})) {
        return HTTRANSPARENT;
      }
      return HTCLIENT;
    }
    case WM_SETCURSOR: {
      // 卡片上（按钮与拖动区都算）显示手型＝"这里可以按/可以拖"（T1.15）；其余交回默认
      if (LOWORD(lParam) == HTCLIENT) {
        POINT cursor{};
        if (::GetCursorPos(&cursor) != 0 &&
            cardRect_.Contains(Point{cursor.x, cursor.y}) &&
            (!longMode_ || HitTest(Point{cursor.x, cursor.y}) >= 0)) {
          ::SetCursor(::LoadCursorW(nullptr, IDC_HAND));
          return TRUE;
        }
      }
      break;
    }
    case WM_LBUTTONDOWN: {
      // 非按钮区按下＝准备拖动决策条（验收问题 8）；按钮区交给 LBUTTONUP 的命中判定。
      // 长截图期间条不可拖动，避免误触把决策条挪走
      POINT downPoint{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
      ::ClientToScreen(window, &downPoint);
      if (!longMode_ && HitTest(Point{downPoint.x, downPoint.y}) < 0) {
        dragging_ = true;
        dragOrigin_ = downPoint;
        dragOriginCard_ = cardRect_;
        dragOriginWindow_ = windowRect_;
        ::SetCapture(window);
      }
      return 0;
    }
    case WM_MOUSEMOVE: {
      if (dragging_) {
        POINT movePoint{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
        ::ClientToScreen(window, &movePoint);
        int dx = movePoint.x - dragOrigin_.x;
        int dy = movePoint.y - dragOrigin_.y;
        // 夹在锚定屏内：拖出屏幕外就再也抓不回来了
        const Rect& bounds = monitor_.physicalBounds;
        dx = std::clamp(dx, bounds.x - dragOriginCard_.x, bounds.Right() - dragOriginCard_.Right());
        dy = std::clamp(dy, bounds.y - dragOriginCard_.y, bounds.Bottom() - dragOriginCard_.Bottom());
        cardRect_ = Rect{dragOriginCard_.x + dx, dragOriginCard_.y + dy, dragOriginCard_.w,
                         dragOriginCard_.h};
        windowRect_ = Rect{dragOriginWindow_.x + dx, dragOriginWindow_.y + dy,
                           dragOriginWindow_.w, dragOriginWindow_.h};
        Paint();
        return 0;
      }
      // 首次进入窗口时订阅离开事件，否则鼠标移出后气泡会一直挂着
      TRACKMOUSEEVENT track{};
      track.cbSize = sizeof(track);
      track.dwFlags = TME_LEAVE;
      track.hwndTrack = window;
      ::TrackMouseEvent(&track);

      POINT point{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
      ::ClientToScreen(window, &point);
      const int index = HitTest(Point{point.x, point.y});
      if (index != hoverIndex_) {
        hoverIndex_ = index;
        if (visible_) {
          Paint();
        }
      }
      return 0;
    }
    case WM_MOUSELEAVE:
      if (hoverIndex_ != -1) {
        hoverIndex_ = -1;
        if (visible_) {
          Paint();
        }
      }
      return 0;
    case WM_RBUTTONUP:
      // 右键＝取消（同 Esc）：点在条上也要能退出（验收问题 7）
      if (onDismiss_) {
        onDismiss_();
      }
      return 0;
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDBLCLK: {
      // 双击＝取消；但双击按钮不当作取消，避免"确认"被双击误吞
      POINT doublePoint{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
      ::ClientToScreen(window, &doublePoint);
      if (HitTest(Point{doublePoint.x, doublePoint.y}) < 0 && onDismiss_) {
        onDismiss_();
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      if (dragging_) {
        dragging_ = false;
        if (::GetCapture() == window) {
          ::ReleaseCapture();
        }
        return 0;  // 拖动结束不算点按钮
      }
      POINT point{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
      ::ClientToScreen(window, &point);
      const int index = HitTest(Point{point.x, point.y});
      if (index >= 0 && onButton_) {
        onButton_(index);
      }
      return 0;
    }
    case WM_CAPTURECHANGED:
      dragging_ = false;
      return 0;
    default:
      break;
  }
  (void)wParam;
  return ::DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace xcap
