// 长截图预览图实现（原型 2026-12 修订）：真实缩略 + 五档定位 + 蓝框。
#include "ui/PreviewBar.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace xcap {
namespace {

constexpr const wchar_t* kPreviewClass = L"XCap.PreviewBar";

uint32_t DpiOf(const MonitorInfo& monitor) {
  return static_cast<uint32_t>((monitor.scale > 0.f ? monitor.scale : 1.f) * 96.f + 0.5f);
}

// GDI 的 StretchDIBits / FillRect 不会把源像素的 alpha 写到 32 位 BI_RGB 目标上（实测落成 0），
// 而分层窗是按逐像素 alpha 合成的：不补回 0xFF，整块预览就成了"透明玻璃"，后面的窗口会透出来
// （验收反馈"预览图是透明的"）。圆角处按窗口半径内缩，保持角外 alpha 不变（那部分故意留透明吞点击）。
void ForceOpaqueKeepingCorners(uint32_t* bits, int stride, int winW, int winH, int x0, int y0,
                               int w, int h, int radius) {
  if (bits == nullptr || w <= 0 || h <= 0) {
    return;
  }
  const int r = std::max(0, std::min(radius, std::min(winW, winH) / 2));
  const double rr = static_cast<double>(r) * static_cast<double>(r);
  for (int row = 0; row < h; ++row) {
    const int y = y0 + row;
    int inset = 0;
    if (r > 0 && y < r) {
      const double dy = static_cast<double>(r - y);
      inset = r - static_cast<int>(std::lround(std::sqrt(std::max(0.0, rr - dy * dy))));
    } else if (r > 0 && y >= winH - r) {
      const double dy = static_cast<double>(y - (winH - 1 - r));
      inset = r - static_cast<int>(std::lround(std::sqrt(std::max(0.0, rr - dy * dy))));
    }
    const int left = std::max(x0, inset);
    const int right = std::min(x0 + w, winW - inset);
    if (left >= right) {
      continue;
    }
    uint32_t* line = bits + static_cast<size_t>(y) * static_cast<size_t>(stride);
    for (int col = left; col < right; ++col) {
      line[col] |= 0xFF000000u;
    }
  }
}

}  // namespace

PreviewBar::~PreviewBar() {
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

bool PreviewBar::Create(HINSTANCE instance, D2DRenderer* renderer) {
  instance_ = instance;
  renderer_ = renderer;
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = &PreviewBar::WndProcThunk;
  wc.hInstance = instance;
  wc.lpszClassName = kPreviewClass;
  wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
  if (::RegisterClassExW(&wc) == 0 && ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
    return false;
  }
  hwnd_ = ::CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                            kPreviewClass, L"XCap", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr,
                            instance, this);
  return hwnd_ != nullptr;
}

void PreviewBar::Show(const MonitorInfo& anchorMonitor, const Rect& capturePhysical, int frameCount,
                      const PreviewImage& image, float decisionWidthDip, float decisionHeightDip,
                      float viewportTopRatio, float viewportHeightRatio) {
  if (hwnd_ == nullptr) {
    return;
  }
  monitor_ = anchorMonitor;
  frameCount_ = std::max(0, frameCount);
  viewportTopRatio_ = std::clamp(viewportTopRatio, 0.f, 1.f);
  viewportHeightRatio_ = std::clamp(viewportHeightRatio, 0.f, 1.f);
  const RectF work = PhysicalToDip(monitor_.physicalWork, monitor_);
  const RectF area = PhysicalToDip(capturePhysical, monitor_);

  LayoutInput in;
  in.sel = RectD{area.x, area.y, area.w, area.h};
  in.workArea = RectD{work.x, work.y, work.w, work.h};
  in.decisionBar = SizeD{static_cast<double>(decisionWidthDip),
                         static_cast<double>(decisionHeightDip)};
  in.frameCount = frameCount_;
  // 缩略图就是真实长图的等比缩小：用它自己的宽高比换算出已拼总高（DIP），
  // 比「选区高 × 帧数」更贴近实际（拼接会重叠，帧数只是上限）
  if (image.pixels != nullptr && image.width > 0 && image.height > 0) {
    in.contentHeight = area.w * static_cast<double>(image.height) / static_cast<double>(image.width);
  }
  // 长图还只有首屏时，初始选区矩形就是整张预览；不画浅蓝遮罩，避免整张预览被染成一层蓝。
  // 留 2% 余量：拼接/DIP 取整会让首帧高度差一两像素，不能因此又把整张预览蒙上
  constexpr double kSelMaskMinGain = 0.02;
  showSelMask_ = in.contentHeight > static_cast<double>(area.h) * (1.0 + kSelMaskMinGain);
  in.longMode = true;
  const LayoutOutput layout = Solve(in);
  place_ = layout.pvPlace;
  scale_ = static_cast<float>(layout.previewScale);
  selBoxDip_ = static_cast<float>(layout.previewSelBox);

  const RectF rect{static_cast<float>(layout.previewPos.x), static_cast<float>(layout.previewPos.y),
                   static_cast<float>(std::max(1.0, layout.previewWidth)),
                   static_cast<float>(std::max(1.0, layout.previewHeight))};
  windowRect_ = DipToPhysical(rect, monitor_);
  ::SetWindowPos(hwnd_, HWND_TOPMOST, windowRect_.x, windowRect_.y, windowRect_.w, windowRect_.h,
                 SWP_NOACTIVATE);
  ::ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
  ::SetWindowPos(hwnd_, HWND_TOPMOST, windowRect_.x, windowRect_.y, windowRect_.w, windowRect_.h,
                 SWP_NOACTIVATE);
  visible_ = true;
  EnsureSurface();
  Paint(image);
}

void PreviewBar::Hide() {
  if (hwnd_ != nullptr) {
    ::ShowWindow(hwnd_, SW_HIDE);
  }
  visible_ = false;
}

void PreviewBar::EnsureSurface() {
  const int width = std::max(1, windowRect_.w);
  const int height = std::max(1, windowRect_.h);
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
  if (bitmap_ == nullptr || bits == nullptr) {
    ::DeleteDC(memoryDc_);
    memoryDc_ = nullptr;
    return;
  }
  oldBitmap_ = ::SelectObject(memoryDc_, bitmap_);
  surfaceBits_ = static_cast<uint32_t*>(bits);
  surfaceWidth_ = width;
  surfaceHeight_ = height;
}

void PreviewBar::Paint(const PreviewImage& image) {
  if (hwnd_ == nullptr || memoryDc_ == nullptr || surfaceBits_ == nullptr || renderer_ == nullptr) {
    return;
  }
  const uint32_t dpi = DpiOf(monitor_);
  const int w = surfaceWidth_;
  const int h = surfaceHeight_;
  // 分层窗按像素 alpha 参与命中：整面填 alpha=1 的黑，保证四角/留白也能吞掉点击
  // （alpha=0 的像素会让鼠标穿透到下面，正是"点一下预览，浮层消失"的来源）
  std::fill_n(surfaceBits_, static_cast<size_t>(w) * static_cast<size_t>(h), 0x01000000u);

  const float radiusPx = tok::Scale(tok::kPreviewRadius, dpi);
  const int insetPx = std::max(1, tok::RoundToPx(tok::kPreviewInset, dpi));
  const int contentW = std::max(1, w - insetPx * 2);
  const int contentH = std::max(1, h - insetPx * 2);
  const bool hasImage = image.pixels != nullptr && image.width > 0 && image.height > 0;

  // GDI 会写满整块矩形：先按圆角裁掉四角，缩放比不一致时用 HALFTONE
  HRGN region = ::CreateRoundRectRgn(0, 0, w + 1, h + 1, static_cast<int>(radiusPx * 2.f),
                                     static_cast<int>(radiusPx * 2.f));
  if (region != nullptr) {
    ::SelectClipRgn(memoryDc_, region);
  }
  if (hasImage) {
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = image.width;
    info.bmiHeader.biHeight = -image.height;  // 负高 = 自上而下
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    ::SetStretchBltMode(memoryDc_, HALFTONE);
    ::SetBrushOrgEx(memoryDc_, 0, 0, nullptr);
    ::StretchDIBits(memoryDc_, insetPx, insetPx, contentW, contentH, 0, 0, image.width, image.height,
                    image.pixels, &info, DIB_RGB_COLORS, SRCCOPY);
  } else {
    // 首帧前的占位：浅色底（横纹在 D2D 层补）
    HBRUSH brush = ::CreateSolidBrush(RGB(0xFB, 0xFC, 0xFE));
    RECT full{0, 0, w, h};
    ::FillRect(memoryDc_, &full, brush);
    ::DeleteObject(brush);
  }
  // 补回不透明：GDI 画上去的像素 alpha 是 0，分层窗会把它们当全透明（预览"透明玻璃"的根因）
  ForceOpaqueKeepingCorners(surfaceBits_, w, w, h, insetPx, insetPx, contentW, contentH,
                            static_cast<int>(std::lround(radiusPx)));
  if (region != nullptr) {
    ::SelectClipRgn(memoryDc_, nullptr);
    ::DeleteObject(region);
  }

  if (!renderer_->BeginFrame(memoryDc_, w, h)) {
    return;
  }
  const float wf = static_cast<float>(w);
  const float hf = static_cast<float>(h);
  if (!hasImage) {
    for (float y = 0.f; y < hf; y += tok::Scale(22.f, dpi)) {
      renderer_->FillRect(0.f, y, wf, tok::Scale(1.f, dpi), tok::kLine3.WithAlpha(0.5f));
    }
  }
  // 原始选区在长图中的位置：贴长图开头，越拼越长它越矮；
  // 只有长图超出首屏后才标出来（首帧时它就是整张预览，画了等于蒙一层蓝）
  const float line = tok::Scale(tok::kOutlineWidth, dpi);
  const tok::Color accent = tok::kSelBoxBorder.WithAlpha(tok::kSelBoxBorderAlpha);
  if (showSelMask_) {
    // 视口矩形：当前可滚动区域看到的是长图的哪一段——滚动时它跟着上下走，不是固定标首屏
    const int maskTopPx = std::clamp(
        insetPx + static_cast<int>(std::lround(viewportTopRatio_ * static_cast<float>(contentH))),
        insetPx, insetPx + contentH - 1);
    float selH = viewportHeightRatio_ > 0.f
                     ? viewportHeightRatio_ * static_cast<float>(contentH)
                     : std::max(tok::Scale(tok::kSelBoxMinH, dpi), tok::Scale(selBoxDip_, dpi));
    const float available = static_cast<float>(insetPx + contentH - maskTopPx);
    selH = std::max(1.f, std::min(selH, available));
    const float boxX = static_cast<float>(insetPx);
    const float boxY = static_cast<float>(maskTopPx);
    const float boxW = static_cast<float>(contentW);
    renderer_->FillRect(boxX, boxY, boxW, selH, tok::kSelBoxFill.WithAlpha(tok::kSelBoxFillAlpha));
    renderer_->FillRect(boxX, boxY, boxW, line, accent);
    renderer_->FillRect(boxX, boxY + selH - line, boxW, line, accent);
    renderer_->FillRect(boxX, boxY, line, selH, accent);
    renderer_->FillRect(boxX + boxW - line, boxY, line, selH, accent);
  }
  // 预览外框与「初始位置矩形」同色：五档定位统一品牌蓝（用户 2026-12-01 指定）
  renderer_->StrokeRoundRect(0.f, 0.f, wf, hf, radiusPx, accent, line);
  renderer_->EndFrame();

  // 提交为分层窗（ULW_ALPHA，预乘 alpha 由渲染器保证）
  HDC screenDc = ::GetDC(nullptr);
  POINT src{0, 0};
  SIZE size{w, h};
  POINT dst{windowRect_.x, windowRect_.y};
  BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
  ::UpdateLayeredWindow(hwnd_, screenDc, &dst, &size, memoryDc_, &src, 0, &blend, ULW_ALPHA);
  ::ReleaseDC(nullptr, screenDc);
}

LRESULT CALLBACK PreviewBar::WndProcThunk(HWND window, UINT message, WPARAM wParam,
                                          LPARAM lParam) {
  PreviewBar* self = reinterpret_cast<PreviewBar*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
  if (message == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
    self = static_cast<PreviewBar*>(create->lpCreateParams);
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

LRESULT PreviewBar::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
  // 纯展示：点击既不响应也不穿透——穿透会让下面的遮罩把点击当成框选/移动，
  // 长截图里出现过"点一下预览，决策条与预览消失"的问题；滚轮仍由全局钩子处理
  switch (message) {
    case WM_NCHITTEST:
      return HTCLIENT;
    case WM_MOUSEACTIVATE:
      return MA_NOACTIVATE;
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
      return 0;
    default:
      break;
  }
  return ::DefWindowProcW(hwnd_, message, wParam, lParam);
}

}  // namespace xcap
