#include "ui/PreviewBar.h"

#include <algorithm>
#include <cstring>

#include "ui/Icons.h"

namespace xcap {
namespace {

constexpr const wchar_t* kPreviewClass = L"XCap.PreviewBar";
// 原型 .lf-head 固定高度（LFP_LABEL）：头部行 + 底部 6 间距
constexpr float kLabelDip = 36.f;
constexpr float kHeadPadBottom = 6.f;
constexpr float kMinThumbDip = 80.f;

int RoundToInt(float value) { return static_cast<int>(value >= 0.f ? value + 0.5f : value - 0.5f); }

uint32_t DpiOf(const MonitorInfo& monitor) {
  return static_cast<uint32_t>((monitor.scale > 0.f ? monitor.scale : 1.f) * 96.f + 0.5f);
}

}  // namespace

PreviewBarSize SolvePreviewBarSize(int frameCount, float captureAreaHeightDip) {
  PreviewBarSize size;
  const int frames = std::max(0, frameCount);
  const float want = tok::kPreviewBase + static_cast<float>(frames) * tok::kPreviewPerFrame;
  float maxThumb = 1e9f;
  if (captureAreaHeightDip > 0.f) {
    maxThumb = captureAreaHeightDip - kLabelDip - tok::kPreviewSafe * 2.f;
  }
  size.thumbDip = std::min(want, std::max(kMinThumbDip, maxThumb));
  size.totalDip = size.thumbDip + kLabelDip;
  return size;
}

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

void PreviewBar::Show(const MonitorInfo& anchorMonitor, const Rect& capturePhysical, int frameCount) {
  if (hwnd_ == nullptr) {
    return;
  }
  monitor_ = anchorMonitor;
  frameCount_ = std::max(0, frameCount);
  const RectF work = PhysicalToDip(monitor_.physicalWork, monitor_);
  const RectF area = PhysicalToDip(capturePhysical, monitor_);

  size_ = SolvePreviewBarSize(frameCount_, area.h);

  LayoutInput in;
  in.sel = RectD{area.x, area.y, area.w, area.h};
  in.workArea = RectD{work.x, work.y, work.w, work.h};
  in.frameCount = frameCount_;
  in.longMode = true;
  in.preview = SizeD{tok::kPreviewW, size_.thumbDip};
  in.statePill = SizeD{0.0, tok::kPillH};
  const LayoutOutput layout = Solve(in);
  place_ = layout.pvPlace;
  size_.mini = place_ == LayoutOutput::PVPlace::Mini;
  if (size_.mini) {
    size_.thumbDip = tok::kPreviewMiniBadge;
    size_.totalDip = tok::kPreviewMiniBadge;
  }

  const float widthDip = size_.mini ? tok::kPreviewMiniBadge : tok::kPreviewW;
  float y = static_cast<float>(layout.previewPos.y);
  // 布局按缩略图高度算位置；窗口还带 36 的头部，向下再夹一次保证整窗不出工作区
  const float maxY = work.y + work.h - tok::kPreviewSafe - size_.totalDip;
  y = std::clamp(y, work.y + tok::kPreviewSafe, std::max(work.y + tok::kPreviewSafe, maxY));
  const RectF rect{static_cast<float>(layout.previewPos.x), y, widthDip, size_.totalDip};

  windowRect_ = DipToPhysical(rect, monitor_);
  ::SetWindowPos(hwnd_, HWND_TOPMOST, windowRect_.x, windowRect_.y, windowRect_.w, windowRect_.h,
                 SWP_NOACTIVATE);
  ::ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
  ::SetWindowPos(hwnd_, HWND_TOPMOST, windowRect_.x, windowRect_.y, windowRect_.w, windowRect_.h,
                 SWP_NOACTIVATE);
  visible_ = true;
  EnsureSurface();
  Paint();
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

void PreviewBar::Paint() {
  if (hwnd_ == nullptr || memoryDc_ == nullptr || surfaceBits_ == nullptr || renderer_ == nullptr) {
    return;
  }
  const uint32_t dpi = DpiOf(monitor_);
  std::memset(surfaceBits_, 0,
              static_cast<size_t>(surfaceWidth_) * static_cast<size_t>(surfaceHeight_) *
                  sizeof(uint32_t));
  if (!renderer_->BeginFrame(memoryDc_, surfaceWidth_, surfaceHeight_)) {
    return;
  }

  const float w = static_cast<float>(surfaceWidth_);
  const float h = static_cast<float>(surfaceHeight_);
  const bool mini = size_.mini;
  const bool inside = place_ == LayoutOutput::PVPlace::Inside;
  const float radius = tok::Scale(mini ? tok::kRadiusSm : tok::kPreviewRadius, dpi);

  const tok::Color bg = tok::kPreviewBg.WithAlpha(inside ? 0.94f : 0.86f);
  renderer_->FillRoundRect(0.f, 0.f, w, h, radius, bg);
  const tok::Color border = inside ? tok::kAccentSoft : tok::kCard.WithAlpha(0.13f);
  renderer_->StrokeRoundRect(0.f, 0.f, w, h, radius, border, tok::Scale(1.f, dpi));

  if (!mini) {
    const float pad = tok::Scale(tok::kPreviewPad, dpi);
    const float headH = tok::Scale(kLabelDip - kHeadPadBottom, dpi);
    const float fontSize = tok::Scale(10.f, dpi);
    std::wstring frames = std::to_wstring(frameCount_) + L" 屏";
    // 头部：左「预览」、右「N 屏」（右对齐）
    renderer_->DrawText(L"预览", pad + tok::Scale(1.f, dpi), 0.f, w - pad * 2.f, headH, fontSize,
                        tok::kGlassTextDim.WithAlpha(0.48f), 0);
    renderer_->DrawText(frames, pad, 0.f, w - pad * 2.f, headH, fontSize, tok::kAccentSoft, 2);

    // 缩略图：浅色底 + 每 16 DIP 的横纹 + 底部 3px 蓝色进度
    const float thumbY = headH;
    const float thumbH = h - headH - pad;
    const float thumbR = tok::Scale(tok::kRadiusXs + 1.f, dpi);
    renderer_->FillRoundRect(pad, thumbY, w - pad * 2.f, thumbH, thumbR, tok::kCard);
    const float stripe = tok::Scale(16.f, dpi);
    for (float y = thumbY + stripe; y < thumbY + thumbH; y += stripe) {
      renderer_->FillRect(pad, y, w - pad * 2.f, tok::Scale(1.f, dpi),
                          tok::kGlassTextDim.WithAlpha(0.18f));
    }
    const float progressH = tok::Scale(tok::kPreviewProgressH, dpi);
    renderer_->FillRoundRect(pad, thumbY + thumbH - progressH, w - pad * 2.f, progressH,
                             tok::Scale(1.5f, dpi), tok::kAccent);
  } else {
    // 迷你徽标：白色双折角，提示「预览条放不下」（降级到 32×32）
    DrawIcon(*renderer_, IconId::BrandMark, 0.f, 0.f, w, tok::kAccentSoft);
  }

  renderer_->EndFrame();

  // 提交为分层窗（ULW_ALPHA，预乘 alpha 由渲染器保证）
  HDC screenDc = ::GetDC(nullptr);
  POINT src{0, 0};
  SIZE size{surfaceWidth_, surfaceHeight_};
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
  // 纯展示：不抢焦点、不吃点击（点穿到遮罩，滚轮照常落到滚轮钩子）
  if (message == WM_NCHITTEST) {
    return HTTRANSPARENT;
  }
  return ::DefWindowProcW(hwnd_, message, wParam, lParam);
}

}  // namespace xcap
