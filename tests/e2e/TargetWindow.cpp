#include "TargetWindow.h"

#include <algorithm>
#include <cwchar>
#include <string>

namespace xcap {
namespace {

constexpr const wchar_t* kTargetClass = L"XCap.E2E.TargetWindow";

// 十色横带（每 80px 一条），颜色固定便于像素比对
const COLORREF kBands[] = {
    RGB(232, 62, 62),  RGB(240, 148, 51), RGB(246, 214, 63), RGB(94, 196, 92), RGB(56, 176, 168),
    RGB(56, 132, 224), RGB(96, 104, 216), RGB(150, 96, 216), RGB(216, 96, 168), RGB(120, 120, 120),
};
constexpr int kBandHeight = 80;
constexpr int kBandCount = static_cast<int>(sizeof(kBands) / sizeof(kBands[0]));
// 固定页脚底色：与内容色板不重合，便于像素断言「页脚只出现一次且在长图最下方」
constexpr COLORREF kFooterColor = RGB(24, 32, 48);

}  // namespace

COLORREF TargetWindow::FooterColor() { return kFooterColor; }

const wchar_t* TargetWindow::ClassName() { return kTargetClass; }

TargetWindow::~TargetWindow() { Destroy(); }

bool TargetWindow::Create(HINSTANCE instance, const Options& options, const wchar_t* title) {
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = &TargetWindow::WndProcThunk;
  wc.hInstance = instance;
  wc.lpszClassName = kTargetClass;
  wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = static_cast<HBRUSH>(::GetStockObject(WHITE_BRUSH));
  if (::RegisterClassExW(&wc) == 0 && ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
    return false;
  }

  width_ = options.width;
  height_ = options.height;
  contentHeight_ = options.contentHeight;
  background_ = options.background;
  solid_ = options.solid;
  footerHeight_ = options.footerHeight;

  hwnd_ = ::CreateWindowExW(0, kTargetClass, title, WS_OVERLAPPEDWINDOW, 100, 100, width_, height_,
                            nullptr, nullptr, instance, this);
  if (hwnd_ == nullptr) {
    return false;
  }
  ::ShowWindow(hwnd_, SW_SHOW);
  ::UpdateWindow(hwnd_);
  return true;
}

void TargetWindow::Destroy() {
  if (hwnd_ != nullptr) {
    HWND window = hwnd_;
    hwnd_ = nullptr;
    ::DestroyWindow(window);
  }
}

bool TargetWindow::IsVisible() const { return hwnd_ != nullptr && ::IsWindowVisible(hwnd_) != 0; }

void TargetWindow::SetScrollOffset(int offset) {
  const int maxOffset = std::max(0, contentHeight_ - height_);
  scrollOffset_ = std::min(std::max(0, offset), maxOffset);
  if (hwnd_ != nullptr) {
    ::InvalidateRect(hwnd_, nullptr, FALSE);
    ::UpdateWindow(hwnd_);
  }
}

LRESULT CALLBACK TargetWindow::WndProcThunk(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  TargetWindow* self = reinterpret_cast<TargetWindow*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
  if (message == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
    self = static_cast<TargetWindow*>(create->lpCreateParams);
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

LRESULT TargetWindow::HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  switch (message) {
    case WM_MOUSEWHEEL: {
      const short delta = GET_WHEEL_DELTA_WPARAM(wParam);
      // 向上滚（正 delta）内容向下移动 → 偏移减小
      SetScrollOffset(scrollOffset_ - (delta / WHEEL_DELTA) * scrollStep_);
      return 0;
    }
    case WM_PAINT: {
      PAINTSTRUCT paint{};
      HDC dc = ::BeginPaint(window, &paint);
      RECT client{};
      ::GetClientRect(window, &client);
      Paint(dc, client);
      ::EndPaint(window, &paint);
      return 0;
    }
    case WM_ERASEBKGND:
      return 1;  // 交给 WM_PAINT 全量绘制，避免闪烁
    default:
      break;
  }
  return ::DefWindowProcW(window, message, wParam, lParam);
}

void TargetWindow::Paint(HDC dc, const RECT& client) {
  HBRUSH back = ::CreateSolidBrush(background_);
  ::FillRect(dc, &client, back);
  ::DeleteObject(back);

  if (solid_) {
    return;
  }

  // 页脚占底部的固定高度：可滚动内容只画到它上沿，页脚本身每帧都画在同一位置
  const int contentBottom = std::max(client.top, client.bottom - footerHeight_);
  const int bandHeight = kBandHeight;
  const int cycle = bandHeight * kBandCount;
  for (int y = client.top; y < contentBottom; ++y) {
    const int absolute = y + scrollOffset_;
    const int index = (absolute / bandHeight) % kBandCount;
    HBRUSH brush = ::CreateSolidBrush(kBands[index]);
    // RECT 顺序是 (left, top, right, bottom)
    RECT line{client.left, y, client.right, y + 1};
    ::FillRect(dc, &line, brush);
    ::DeleteObject(brush);
    (void)cycle;
  }

  // 100px 竖线，滚动时随之移动 → 可用于验证拼接位移
  const int gridStep = 100;
  HPEN pen = ::CreatePen(PS_SOLID, 1, RGB(32, 32, 32));
  HGDIOBJ oldPen = ::SelectObject(dc, pen);
  const int firstLine = (scrollOffset_ / gridStep) * gridStep;
  for (int x = firstLine - scrollOffset_; x < client.right; x += gridStep) {
    if (x < 0) {
      continue;
    }
    ::MoveToEx(dc, x, client.top, nullptr);
    ::LineTo(dc, x, contentBottom);
  }
  ::SelectObject(dc, oldPen);
  ::DeleteObject(pen);

  // 行号文字：每 200px 一行，随滚动移动
  ::SetBkMode(dc, TRANSPARENT);
  ::SetTextColor(dc, RGB(16, 20, 32));
  const int textStep = 200;
  const int firstText = (scrollOffset_ / textStep) * textStep;
  for (int y = firstText - scrollOffset_; y < contentBottom + textStep; y += textStep) {
    if (y < client.top - textStep) {
      continue;
    }
    const std::wstring label = std::to_wstring(y + scrollOffset_);
    ::TextOutW(dc, 8, y + 4, label.c_str(), static_cast<int>(label.size()));
  }

  // 固定页脚：不随滚动移动，长截图里必须只出现一次并留在最下方
  if (footerHeight_ > 0) {
    RECT footer{client.left, contentBottom, client.right, client.bottom};
    HBRUSH brush = ::CreateSolidBrush(kFooterColor);
    ::FillRect(dc, &footer, brush);
    ::DeleteObject(brush);
    ::SetTextColor(dc, RGB(240, 244, 250));
    const wchar_t* label = L"XCap fixed footer";
    ::TextOutW(dc, 12, contentBottom + 10, label, static_cast<int>(wcslen(label)));
  }
}

}  // namespace xcap

