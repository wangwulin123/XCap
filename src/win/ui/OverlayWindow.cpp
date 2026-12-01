#include "ui/OverlayWindow.h"

#include <algorithm>
#include <cstring>
#include <string>

#include "LayoutArbiter.h"
#include "capture/DpiHelper.h"

namespace xcap {
namespace {

constexpr const wchar_t* kOverlayClass = L"XCap.Overlay";

int RoundClamp(float value) { return static_cast<int>(value >= 0.f ? value + 0.5f : value - 0.5f); }

}  // namespace

OverlayWindow::~OverlayWindow() {
  if (dimDc_ != nullptr) {
    ::SelectObject(dimDc_, dimOld_);
    ::DeleteDC(dimDc_);
    dimDc_ = nullptr;
  }
  if (dimBitmap_ != nullptr) {
    ::DeleteObject(dimBitmap_);
    dimBitmap_ = nullptr;
  }
  if (backDc_ != nullptr) {
    ::SelectObject(backDc_, backOld_);
    ::DeleteDC(backDc_);
    backDc_ = nullptr;
  }
  if (backBitmap_ != nullptr) {
    ::DeleteObject(backBitmap_);
    backBitmap_ = nullptr;
  }
  Destroy();
}

bool OverlayWindow::Create(HINSTANCE instance, const MonitorInfo& monitor) {
  instance_ = instance;
  monitor_ = monitor;

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.style = CS_DBLCLKS;  // 双击要能收到 WM_LBUTTONDBLCLK（双击＝取消，验收问题 7）
  wc.lpfnWndProc = &OverlayWindow::WndProcThunk;
  wc.hInstance = instance;
  wc.lpszClassName = kOverlayClass;
  wc.hCursor = ::LoadCursorW(nullptr, IDC_CROSS);
  wc.hbrBackground = nullptr;  // 全部自绘，避免闪白
  if (::RegisterClassExW(&wc) == 0 && ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
    return false;
  }

  hwnd_ = ::CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kOverlayClass, L"XCap",
                            WS_POPUP, monitor.physicalBounds.x, monitor.physicalBounds.y,
                            monitor.physicalBounds.w, monitor.physicalBounds.h, nullptr, nullptr,
                            instance, this);
  return hwnd_ != nullptr;
}

void OverlayWindow::Destroy() {
  if (hwnd_ != nullptr) {
    HWND window = hwnd_;
    hwnd_ = nullptr;
    ::DestroyWindow(window);
  }
  visible_ = false;
}

void OverlayWindow::SetSnapshot(CapturedBitmap snapshot) {
  snapshot_ = std::move(snapshot);
  // 尺寸变化由 EnsureBackBuffer 自己判断并重建（它已把 backWidth_/backHeight_ 更新成新尺寸），
  // 这里再判一次尺寸只会得到恒不成立的分支
  EnsureBackBuffer(nullptr);
}

void OverlayWindow::EnsureBackBuffer(HDC) {
  if (snapshot_.width <= 0 || snapshot_.height <= 0) {
    return;
  }
  if (backDc_ != nullptr && backWidth_ == snapshot_.width && backHeight_ == snapshot_.height) {
    return;
  }

  if (backDc_ != nullptr) {
    ::SelectObject(backDc_, backOld_);
    ::DeleteDC(backDc_);
    backDc_ = nullptr;
  }
  if (backBitmap_ != nullptr) {
    ::DeleteObject(backBitmap_);
    backBitmap_ = nullptr;
  }

  HDC screenDc = ::GetDC(nullptr);
  backDc_ = ::CreateCompatibleDC(screenDc);
  ::ReleaseDC(nullptr, screenDc);
  if (backDc_ == nullptr) {
    return;
  }

  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = snapshot_.width;
  info.bmiHeader.biHeight = -snapshot_.height;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;

  void* bits = nullptr;
  backBitmap_ = ::CreateDIBSection(backDc_, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (backBitmap_ == nullptr || bits == nullptr) {
    ::DeleteDC(backDc_);
    backDc_ = nullptr;
    return;
  }
  backOld_ = ::SelectObject(backDc_, backBitmap_);
  backBits_ = bits;
  backWidth_ = snapshot_.width;
  backHeight_ = snapshot_.height;
  std::memcpy(backBits_, snapshot_.pixels.data(), snapshot_.pixels.size() * sizeof(uint32_t));
}

bool OverlayWindow::EnsureDimSurface() {
  if (dimDc_ != nullptr && dimWidth_ == backWidth_ && dimHeight_ == backHeight_) {
    return true;
  }
  if (dimDc_ != nullptr) {
    ::SelectObject(dimDc_, dimOld_);
    ::DeleteDC(dimDc_);
    dimDc_ = nullptr;
  }
  if (dimBitmap_ != nullptr) {
    ::DeleteObject(dimBitmap_);
    dimBitmap_ = nullptr;
  }
  if (backDc_ == nullptr || backWidth_ <= 0 || backHeight_ <= 0) {
    return false;
  }

  dimDc_ = ::CreateCompatibleDC(backDc_);
  if (dimDc_ == nullptr) {
    return false;
  }

  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = backWidth_;
  info.bmiHeader.biHeight = -backHeight_;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;

  void* bits = nullptr;
  dimBitmap_ = ::CreateDIBSection(dimDc_, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (dimBitmap_ == nullptr || bits == nullptr) {
    ::DeleteDC(dimDc_);
    dimDc_ = nullptr;
    return false;
  }
  dimOld_ = ::SelectObject(dimDc_, dimBitmap_);
  auto* pixels = static_cast<uint32_t*>(bits);
  // DIB 内存序是 B,G,R,A，正好是 Color 的 0xAARRGGBB 整数按小端存放
  std::fill(pixels, pixels + static_cast<size_t>(backWidth_) * static_cast<size_t>(backHeight_),
            tok::kDimBase.ToArgb());
  dimWidth_ = backWidth_;
  dimHeight_ = backHeight_;
  return true;
}

void OverlayWindow::SetSelection(const Rect& selection) {
  selection_ = selection;
  Repaint();
}

void OverlayWindow::SetHoleRect(const Rect& holePhysical) {
  holeClient_ = Rect{};
  if (hwnd_ == nullptr) {
    return;
  }
  const Rect local = holePhysical.Intersect(monitor_.physicalBounds);
  if (local.Empty()) {
    ::SetWindowRgn(hwnd_, nullptr, TRUE);
    return;
  }
  // 挖洞比采集区各外扩 2px：把选区边线也让出去，抓到的帧里不会混进遮罩自己画的描边
  RECT hole{local.x - monitor_.physicalBounds.x, local.y - monitor_.physicalBounds.y,
            local.x - monitor_.physicalBounds.x + local.w,
            local.y - monitor_.physicalBounds.y + local.h};
  ::InflateRect(&hole, 2, 2);
  hole.left = std::max<LONG>(hole.left, 0);
  hole.top = std::max<LONG>(hole.top, 0);
  hole.right = std::min<LONG>(hole.right, monitor_.physicalBounds.w);
  hole.bottom = std::min<LONG>(hole.bottom, monitor_.physicalBounds.h);
  if (hole.right <= hole.left || hole.bottom <= hole.top) {
    holeClient_ = Rect{};
    ::SetWindowRgn(hwnd_, nullptr, TRUE);
    return;
  }
  holeClient_ = Rect{static_cast<int>(hole.left), static_cast<int>(hole.top),
                     static_cast<int>(hole.right - hole.left),
                     static_cast<int>(hole.bottom - hole.top)};
  HRGN windowRegion = ::CreateRectRgn(0, 0, monitor_.physicalBounds.w, monitor_.physicalBounds.h);
  HRGN holeRegion = ::CreateRectRgn(hole.left, hole.top, hole.right, hole.bottom);
  ::CombineRgn(windowRegion, windowRegion, holeRegion, RGN_DIFF);
  ::DeleteObject(holeRegion);
  ::SetWindowRgn(hwnd_, windowRegion, TRUE);  // 成功后区域归系统所有
}

void OverlayWindow::Invalidate() {
  if (hwnd_ != nullptr) {
    ::InvalidateRect(hwnd_, nullptr, FALSE);
  }
}

void OverlayWindow::SetHover(const Rect& hover) {
  if (hover_ == hover) {
    return;
  }
  hover_ = hover;
  Invalidate();
}

void OverlayWindow::Show() {
  if (hwnd_ == nullptr) {
    return;
  }
  ::SetWindowPos(hwnd_, HWND_TOPMOST, monitor_.physicalBounds.x, monitor_.physicalBounds.y,
                 monitor_.physicalBounds.w, monitor_.physicalBounds.h, SWP_NOACTIVATE);
  ::ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
  ::SetForegroundWindow(hwnd_);
  ::SetFocus(hwnd_);
  visible_ = true;
  Repaint();
}

void OverlayWindow::Hide() {
  if (hwnd_ == nullptr) {
    visible_ = false;
    return;
  }
  ::ShowWindow(hwnd_, SW_HIDE);
  visible_ = false;
}

void OverlayWindow::Repaint() {
  if (hwnd_ == nullptr) {
    return;
  }
  ::InvalidateRect(hwnd_, nullptr, FALSE);
  ::UpdateWindow(hwnd_);
}

Point OverlayWindow::ToPhysical(LPARAM lParam) const {
  const int x = static_cast<short>(LOWORD(lParam));
  const int y = static_cast<short>(HIWORD(lParam));
  return Point{monitor_.physicalBounds.x + x, monitor_.physicalBounds.y + y};
}

void OverlayWindow::Dismiss() {
  if (onDismiss_) {
    onDismiss_();
  } else {
    Hide();
  }
}

LRESULT CALLBACK OverlayWindow::WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  OverlayWindow* self = reinterpret_cast<OverlayWindow*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
  if (message == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
    self = static_cast<OverlayWindow*>(create->lpCreateParams);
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

LRESULT OverlayWindow::HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  switch (message) {
    case WM_ERASEBKGND:
      return 1;  // 全量自绘
    case WM_PAINT: {
      PAINTSTRUCT paint{};
      HDC dc = ::BeginPaint(window, &paint);
      Paint(dc);
      ::EndPaint(window, &paint);
      return 0;
    }
    case WM_KEYDOWN: {
      if (wParam == VK_ESCAPE) {
        Dismiss();
        return 0;
      }
      // 其余键交给上层做状态门控（Enter 复制、Ctrl+S 保存）
      if (onKey_) {
        const bool ctrl = (::GetKeyState(VK_CONTROL) & 0x8000) != 0;
        onKey_(static_cast<UINT>(wParam), ctrl);
      }
      return 0;
    }
    case WM_RBUTTONUP:
      Dismiss();
      return 0;
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDBLCLK:
      // 双击＝取消，与 Esc/右键同语义（验收问题 7）
      Dismiss();
      return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
      if (onPointer_) {
        onPointer_(message, wParam, ToPhysical(lParam));
      }
      return 0;
    case WM_SETCURSOR:
      // 落在客户区时由宿主决定光标（决策态：选区内＝移动手型、边框＝缩放）；其余交回默认
      if (LOWORD(lParam) == HTCLIENT && onCursor_) {
        HCURSOR cursor = onCursor_();
        if (cursor != nullptr) {
          ::SetCursor(cursor);
          return TRUE;
        }
      }
      break;
    default:
      break;
  }
  return ::DefWindowProcW(window, message, wParam, lParam);
}

void OverlayWindow::Paint(HDC dc) {
  RECT client{};
  ::GetClientRect(hwnd_, &client);

  if (backDc_ == nullptr || backBits_ == nullptr || backWidth_ <= 0 || backHeight_ <= 0 ||
      snapshot_.width != backWidth_ || snapshot_.height != backHeight_) {
    ::FillRect(dc, &client, static_cast<HBRUSH>(::GetStockObject(BLACK_BRUSH)));
    return;
  }

  // 每帧从快照重建后备位图：快照 1:1 不缩放，描边/标签不累积
  std::memcpy(backBits_, snapshot_.pixels.data(), snapshot_.pixels.size() * sizeof(uint32_t));

  PaintDim();
  PaintSelectionChrome();

  ::BitBlt(dc, 0, 0, backWidth_, backHeight_, backDc_, 0, 0, SRCCOPY);
}

void OverlayWindow::PaintDim() {
  if (dimAlpha_ <= 0.f || !EnsureDimSurface()) {
    return;
  }

  // 压暗层：仅压选区（或悬停高亮）以外的部分，框内保持原样
  RECT selectionClient{0, 0, backWidth_, backHeight_};
  const Rect& frame = displayRect();
  if (!frame.Empty()) {
    const Rect local = frame.Intersect(monitor_.physicalBounds);
    if (local.Empty()) {
      selectionClient = RECT{0, 0, 0, 0};
    } else {
      selectionClient.left = local.x - monitor_.physicalBounds.x;
      selectionClient.top = local.y - monitor_.physicalBounds.y;
      selectionClient.right = selectionClient.left + local.w;
      selectionClient.bottom = selectionClient.top + local.h;
    }
  }

  const int alpha = std::clamp(RoundClamp(dimAlpha_ * 255.f), 0, 255);
  const BLENDFUNCTION blend{AC_SRC_OVER, 0, static_cast<BYTE>(alpha), 0};

  if (frame.Empty() || selectionClient.right <= selectionClient.left) {
    ::AlphaBlend(backDc_, 0, 0, backWidth_, backHeight_, dimDc_, 0, 0, backWidth_, backHeight_, blend);
    return;
  }

  const RECT parts[4] = {
      {0, 0, backWidth_, selectionClient.top},
      {0, selectionClient.bottom, backWidth_, backHeight_},
      {0, selectionClient.top, selectionClient.left, selectionClient.bottom},
      {selectionClient.right, selectionClient.top, backWidth_, selectionClient.bottom},
  };
  for (const RECT& part : parts) {
    if (part.right <= part.left || part.bottom <= part.top) {
      continue;
    }
    const int partW = part.right - part.left;
    const int partH = part.bottom - part.top;
    ::AlphaBlend(backDc_, part.left, part.top, partW, partH, dimDc_, 0, 0, partW, partH, blend);
  }
}

void OverlayWindow::PaintSelectionChrome() {
  const Rect& frame = displayRect();
  if (renderer_ == nullptr || frame.Empty()) {
    return;
  }
  const Rect local = frame.Intersect(monitor_.physicalBounds);
  if (local.Empty()) {
    return;
  }
  const RectF sel = PhysicalToDip(local, monitor_);
  if (sel.w <= 0.f || sel.h <= 0.f) {
    return;
  }
  if (!renderer_->BeginFrame(backDc_, backWidth_, backHeight_)) {
    return;
  }

  const float scale = monitor_.scale > 0.f ? monitor_.scale : 1.f;
  const uint32_t dpi = static_cast<uint32_t>(monitor_.scale * 96.f + 0.5f);

  // 绘制目标是物理像素缓冲：几何一律用物理坐标，只有交给布局仲裁的尺寸/位置才折回 DIP
  const float selX = sel.x * scale;
  const float selY = sel.y * scale;
  const float selW = sel.w * scale;
  const float selH = sel.h * scale;

  // 描边：只有 1px 品牌蓝实线。原型 .outline 的 box-shadow（4px 16% + 24px 22%）
  // 在验收里被判定为"非预期蓝色阴影"，因此不再绘制外侧光晕/蓝辉
  const float radius = tok::Scale(1.f, dpi);
  const float line = tok::Scale(tok::kOutlineWidth, dpi);
  renderer_->StrokeRoundRect(selX, selY, selW, selH, radius, tok::kAccent, line);

  // 长截图挖洞把选区边线一起裁掉了：沿洞的外沿补一条品牌蓝细框，
  // 让采集区在长截图态也保持和普通截图一样的蓝色外框
  if (!holeClient_.Empty()) {
    const float hx = static_cast<float>(holeClient_.x);
    const float hy = static_cast<float>(holeClient_.y);
    const float hw = static_cast<float>(holeClient_.w);
    const float hh = static_cast<float>(holeClient_.h);
    renderer_->FillRect(hx - line, hy - line, hw + line * 2.f, line, tok::kAccent);
    renderer_->FillRect(hx - line, hy + hh, hw + line * 2.f, line, tok::kAccent);
    renderer_->FillRect(hx - line, hy, line, hh, tok::kAccent);
    renderer_->FillRect(hx + hw, hy, line, hh, tok::kAccent);
  }

  // 角标：左上与右下各 9×9、线宽 2、外偏 2（原型 .outline::before/::after）
  const float bracket = tok::Scale(tok::kCornerBracket, dpi);
  const float bracketW = tok::Scale(tok::kCornerBracketWidth, dpi);
  const float offset = tok::Scale(2.f, dpi);
  const float right = selX + selW;
  const float bottom = selY + selH;
  renderer_->FillRect(selX - offset, selY - offset, bracket, bracketW, tok::kCard);
  renderer_->FillRect(selX - offset, selY - offset, bracketW, bracket, tok::kCard);
  renderer_->FillRect(right + offset - bracket, bottom + offset - bracketW, bracket, bracketW,
                      tok::kCard);
  renderer_->FillRect(right + offset - bracketW, bottom + offset - bracket, bracketW, bracket,
                      tok::kCard);

  // 尺寸标签：物理像素数值，位置走布局仲裁（T1.4b）
  const std::wstring text = std::to_wstring(local.w) + L" × " + std::to_wstring(local.h);
  const float tagW = renderer_->MeasureText(text, tok::Scale(tok::kFontSizeTag, dpi)) +
                     tok::Scale(tok::kSizeTagPadX * 2.f, dpi);
  const float tagH = tok::Scale(tok::kSizeTagH, dpi);

  LayoutInput in;
  in.sel = RectD{sel.x, sel.y, sel.w, sel.h};
  in.workArea = RectD{0.0, 0.0, static_cast<double>(monitor_.physicalWork.w) / scale,
                      static_cast<double>(monitor_.physicalWork.h) / scale};
  in.sizeTag = SizeD{static_cast<double>(tagW) / scale, static_cast<double>(tagH) / scale};
  in.selectionIsFullScreen = local.w * 10 > monitor_.physicalBounds.w * 9 &&
                             local.h * 10 > monitor_.physicalBounds.h * 9;
  const LayoutOutput layout = Solve(in);

  const float tagX = static_cast<float>(layout.sizeTagPos.x) * scale;
  const float tagY = static_cast<float>(layout.sizeTagPos.y) * scale;
  renderer_->FillRoundRect(tagX, tagY, tagW, tagH, tok::Scale(tok::kRadiusXs, dpi),
                           tok::kPreviewBg.WithAlpha(0.94f));
  renderer_->StrokeRoundRect(tagX, tagY, tagW, tagH, tok::Scale(tok::kRadiusXs, dpi),
                             tok::kCard.WithAlpha(0.09f), tok::Scale(1.f, dpi));
  renderer_->DrawText(text, tagX + tok::Scale(tok::kSizeTagPadX, dpi), tagY,
                      tagW - tok::Scale(tok::kSizeTagPadX * 2.f, dpi), tagH,
                      tok::Scale(tok::kFontSizeTag, dpi), tok::kGlassTextDim, 1);

  renderer_->EndFrame();
}

}  // namespace xcap
