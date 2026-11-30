#include "OverlayWindow.h"

namespace xcap {
namespace {

constexpr const wchar_t* kOverlayClass = L"XCap.Overlay.Placeholder";

RECT VirtualScreenRect() {
  RECT rect{};
  rect.left = ::GetSystemMetrics(SM_XVIRTUALSCREEN);
  rect.top = ::GetSystemMetrics(SM_YVIRTUALSCREEN);
  rect.right = rect.left + ::GetSystemMetrics(SM_CXVIRTUALSCREEN);
  rect.bottom = rect.top + ::GetSystemMetrics(SM_CYVIRTUALSCREEN);
  return rect;
}

}  // namespace

OverlayWindow::~OverlayWindow() {
  if (hwnd_ != nullptr) {
    ::DestroyWindow(hwnd_);
    hwnd_ = nullptr;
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
    case WM_KEYDOWN:
      if (wParam == VK_ESCAPE) {
        Dismiss();
        return 0;
      }
      break;
    case WM_RBUTTONUP:
      Dismiss();
      return 0;
    case WM_ERASEBKGND: {
      // 占位实现：直接填黑，透明度由分层窗 alpha 控制
      RECT rect{};
      ::GetClientRect(window, &rect);
      ::FillRect(reinterpret_cast<HDC>(wParam), &rect,
                 static_cast<HBRUSH>(::GetStockObject(BLACK_BRUSH)));
      return 1;
    }
    default:
      break;
  }
  return ::DefWindowProcW(window, message, wParam, lParam);
}

bool OverlayWindow::Create(HINSTANCE instance) {
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = &OverlayWindow::WndProcThunk;
  wc.hInstance = instance;
  wc.lpszClassName = kOverlayClass;
  wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = static_cast<HBRUSH>(::GetStockObject(BLACK_BRUSH));
  if (::RegisterClassExW(&wc) == 0 && ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
    return false;
  }

  const RECT bounds = VirtualScreenRect();
  hwnd_ = ::CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kOverlayClass, L"XCap",
                            WS_POPUP, bounds.left, bounds.top, bounds.right - bounds.left,
                            bounds.bottom - bounds.top, nullptr, nullptr, instance, this);
  if (hwnd_ == nullptr) {
    return false;
  }
  // 50% 黑色遮罩（T1.1 会替换为按屏幕快照绘制的真实遮罩）
  ::SetLayeredWindowAttributes(hwnd_, 0, 128, LWA_ALPHA);
  return true;
}

void OverlayWindow::Show() {
  if (hwnd_ == nullptr) {
    return;
  }
  const RECT bounds = VirtualScreenRect();
  ::SetWindowPos(hwnd_, HWND_TOPMOST, bounds.left, bounds.top, bounds.right - bounds.left,
                 bounds.bottom - bounds.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
  ::ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
  ::SetForegroundWindow(hwnd_);
  ::SetFocus(hwnd_);
  visible_ = true;
}

void OverlayWindow::Hide() {
  if (hwnd_ == nullptr || !visible_) {
    visible_ = false;
    return;
  }
  ::ShowWindow(hwnd_, SW_HIDE);
  visible_ = false;
}

void OverlayWindow::Dismiss() {
  Hide();
  if (onDismiss_) {
    onDismiss_();
  }
}

}  // namespace xcap
