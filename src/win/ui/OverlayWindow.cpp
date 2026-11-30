#include "ui/OverlayWindow.h"

#include <algorithm>

namespace xcap {
namespace {

constexpr const wchar_t* kOverlayClass = L"XCap.Overlay";

int RoundClamp(float value) { return static_cast<int>(value >= 0.f ? value + 0.5f : value - 0.5f); }

}  // namespace

OverlayWindow::~OverlayWindow() {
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
  EnsureBackBuffer(nullptr);
  // 尺寸变化时重建后备位图
  if (backWidth_ != snapshot_.width || backHeight_ != snapshot_.height) {
    if (backDc_ != nullptr) {
      ::SelectObject(backDc_, backOld_);
      ::DeleteDC(backDc_);
      backDc_ = nullptr;
    }
    if (backBitmap_ != nullptr) {
      ::DeleteObject(backBitmap_);
      backBitmap_ = nullptr;
    }
  }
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
  backWidth_ = snapshot_.width;
  backHeight_ = snapshot_.height;
  std::memcpy(bits, snapshot_.pixels.data(), snapshot_.pixels.size() * sizeof(uint32_t));
}

void OverlayWindow::SetSelection(const Rect& selection) {
  selection_ = selection;
  Repaint();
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
    case WM_KEYDOWN:
      if (wParam == VK_ESCAPE) {
        Dismiss();
        return 0;
      }
      break;
    case WM_RBUTTONUP:
      Dismiss();
      return 0;
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
      if (onPointer_) {
        onPointer_(message, wParam, ToPhysical(lParam));
      }
      return 0;
    default:
      break;
  }
  return ::DefWindowProcW(window, message, wParam, lParam);
}

void OverlayWindow::Paint(HDC dc) {
  RECT client{};
  ::GetClientRect(hwnd_, &client);

  if (backDc_ != nullptr && backWidth_ > 0 && backHeight_ > 0) {
    // 快照 1:1 拷贝，不做任何缩放
    ::BitBlt(dc, 0, 0, backWidth_, backHeight_, backDc_, 0, 0, SRCCOPY);
  } else {
    ::FillRect(dc, &client, static_cast<HBRUSH>(::GetStockObject(BLACK_BRUSH)));
  }

  if (dimAlpha_ <= 0.f) {
    return;
  }

  // 压暗层：仅压选区以外的部分（选区保持原样），T1.1d 会换成 D2D 的精确版本
  RECT selectionClient = client;
  if (!selection_.Empty()) {
    const Rect local = selection_.Intersect(monitor_.physicalBounds);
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
  HBRUSH dimBrush = ::CreateSolidBrush(RGB(4, 8, 16));
  if (selection_.Empty() || selectionClient.right <= selectionClient.left) {
    BLENDFUNCTION blend{AC_SRC_OVER, 0, static_cast<BYTE>(alpha), 0};
    // 用 AlphaBlend 让压暗层可透出快照
    HDC dimDc = ::CreateCompatibleDC(dc);
    HBITMAP dimBitmap = ::CreateCompatibleBitmap(dc, client.right, client.bottom);
    HGDIOBJ oldDim = ::SelectObject(dimDc, dimBitmap);
    ::FillRect(dimDc, &client, dimBrush);
    ::AlphaBlend(dc, 0, 0, client.right, client.bottom, dimDc, 0, 0, client.right, client.bottom, blend);
    ::SelectObject(dimDc, oldDim);
    ::DeleteObject(dimBitmap);
    ::DeleteDC(dimDc);
  } else {
    RECT parts[4] = {
        {client.left, client.top, client.right, selectionClient.top},
        {client.left, selectionClient.bottom, client.right, client.bottom},
        {client.left, selectionClient.top, selectionClient.left, selectionClient.bottom},
        {selectionClient.right, selectionClient.top, client.right, selectionClient.bottom},
    };
    for (const RECT& part : parts) {
      if (part.right <= part.left || part.bottom <= part.top) {
        continue;
      }
      const int partW = part.right - part.left;
      const int partH = part.bottom - part.top;
      HDC dimDc = ::CreateCompatibleDC(dc);
      HBITMAP dimBitmap = ::CreateCompatibleBitmap(dc, partW, partH);
      HGDIOBJ oldDim = ::SelectObject(dimDc, dimBitmap);
      RECT localPart{0, 0, partW, partH};
      ::FillRect(dimDc, &localPart, dimBrush);
      BLENDFUNCTION blend{AC_SRC_OVER, 0, static_cast<BYTE>(alpha), 0};
      ::AlphaBlend(dc, part.left, part.top, partW, partH, dimDc, 0, 0, partW, partH, blend);
      ::SelectObject(dimDc, oldDim);
      ::DeleteObject(dimBitmap);
      ::DeleteDC(dimDc);
    }
  }
  ::DeleteObject(dimBrush);
}

}  // namespace xcap
