#include "ui/ConflictDialog.h"

#include <algorithm>
#include <cstring>

#include "ui/Icons.h"

namespace xcap {
namespace {

constexpr const wchar_t* kDialogClass = L"XCap.ConflictDialog";

// 原型 .dialog 的排版细节（令牌里没有的量集中在此并注明出处）
constexpr float kTitlePadLeft = 18.f;     // .wb-title{padding:0 10px 0 18px}
constexpr float kTitlePadRight = 10.f;
constexpr float kCloseSize = 30.f;        // .wb-x{width:30px;height:30px}
constexpr float kFootPadX = 18.f;         // .wb-foot{padding:0 18px}
constexpr float kFootGap = 10.f;          // .wb-foot{gap:10px}
constexpr float kBtnPadX = 16.f;          // .btn{padding:0 16px}
constexpr float kBtnHeight = 32.f;        // .btn{height:32px}
constexpr float kBtnRadius = tok::kRadiusSm;
constexpr float kIconRadius = 11.f;       // .dlg-ico{border-radius:11px}
constexpr float kTitleLineDip = 18.f;     // .dlg-txt b（13.5 × 1.35）
constexpr float kBodyLineDip = 20.f;      // .dlg-txt p（12 × 1.7）
constexpr float kTitleGap = 7.f;          // .dlg-txt b{margin-bottom:7px}
constexpr float kKeycapH = 16.f;
constexpr float kKeycapPadX = 5.f;        // .dlg-txt .kbd i{padding:1px 5px}
constexpr float kKeycapGap = 3.f;         // .dlg-txt .kbd{gap:3px}
constexpr float kKeycapToBody = 6.f;
constexpr float kIconGlyphW = 20.f;       // 键盘图标（24 网格里 rect 20×12）
constexpr float kIconGlyphH = 12.f;
constexpr const wchar_t* kTitle = L"快捷键冲突";
constexpr const wchar_t* kHeadline = L"唤起快捷键已被占用";
constexpr const wchar_t* kBodyLine1 = L"已被其他程序占用，无法通过快捷键唤起截图。";
constexpr const wchar_t* kBodyLine2 = L"你可以立即修改快捷键，或取消后改用托盘图标截图。";
constexpr const wchar_t* kFootNote = L"取消后应用将隐藏到系统托盘";
constexpr const wchar_t* kCancelText = L"取消";
constexpr const wchar_t* kModifyText = L"修改快捷键";

int RoundToInt(float value) { return static_cast<int>(value >= 0.f ? value + 0.5f : value - 0.5f); }

uint32_t DpiOf(const MonitorInfo& monitor) {
  const float scale = monitor.scale > 0.f ? monitor.scale : 1.f;
  return static_cast<uint32_t>(scale * 96.f + 0.5f);
}

float ScaleOf(const MonitorInfo& monitor) {
  return monitor.scale > 0.f ? monitor.scale : 1.f;
}

// 对话框内各块的 DIP 高度：标题行 + 键帽行 + 两行正文
constexpr float kTextBlockDip =
    kTitleLineDip + kTitleGap + kKeycapH + kKeycapToBody + kBodyLineDip * 2.f;
constexpr float kBodyDip = tok::kDialogPad + kTextBlockDip + 6.f;
constexpr float kHeightDip = tok::kDialogTitleH + kBodyDip + tok::kDialogFootH;

}  // namespace

ConflictDialog::~ConflictDialog() {
  ReleaseSurface();
  if (hwnd_ != nullptr) {
    ::DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
}

void ConflictDialog::ReleaseSurface() {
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
  surfaceWidth_ = 0;
  surfaceHeight_ = 0;
}

bool ConflictDialog::Create(HINSTANCE instance, D2DRenderer* renderer) {
  instance_ = instance;
  renderer_ = renderer;

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = &ConflictDialog::WndProcThunk;
  wc.hInstance = instance;
  wc.lpszClassName = kDialogClass;
  wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
  if (::RegisterClassExW(&wc) == 0 && ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
    return false;
  }
  hwnd_ = ::CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kDialogClass, L"XCap",
                            WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, instance, this);
  return hwnd_ != nullptr;
}

void ConflictDialog::MeasureContent() {
  const float scale = ScaleOf(monitor_);
  const float width = tok::kDialogW;

  const float bodyTop = tok::kDialogTitleH + tok::kDialogPad;

  const float footTop = kHeightDip - tok::kDialogFootH;
  const float buttonY = footTop + (tok::kDialogFootH - kBtnHeight) / 2.f;
  const float modifyTextW =
      renderer_ != nullptr ? renderer_->MeasureText(kModifyText, tok::kFontBtn) : 70.f;
  const float cancelTextW =
      renderer_ != nullptr ? renderer_->MeasureText(kCancelText, tok::kFontBtn) : 28.f;
  const float modifyW = modifyTextW + kBtnPadX * 2.f;
  const float cancelW = cancelTextW + kBtnPadX * 2.f;

  const float modifyX = width - kFootPadX - modifyW;
  const float cancelX = modifyX - kFootGap - cancelW;

  const auto toPhysical = [scale, this](float x, float y, float w, float h) {
    return Rect{windowRect_.x + RoundToInt(x * scale), windowRect_.y + RoundToInt(y * scale),
                RoundToInt(w * scale), RoundToInt(h * scale)};
  };
  cancelRect_ = toPhysical(cancelX, buttonY, cancelW, kBtnHeight);
  modifyRect_ = toPhysical(modifyX, buttonY, modifyW, kBtnHeight);
  closeRect_ = toPhysical(width - kTitlePadRight - kCloseSize,
                          (tok::kDialogTitleH - kCloseSize) / 2.f, kCloseSize, kCloseSize);
}

void ConflictDialog::EnsureSurface() {
  const float scale = ScaleOf(monitor_);
  const int width = RoundToInt(tok::kDialogW * scale);
  const int height = RoundToInt(kHeightDip * scale);
  if (memoryDc_ != nullptr && surfaceWidth_ == width && surfaceHeight_ == height) {
    return;
  }
  ReleaseSurface();

  HDC screenDc = ::GetDC(nullptr);
  memoryDc_ = ::CreateCompatibleDC(screenDc);
  ::ReleaseDC(nullptr, screenDc);
  if (memoryDc_ == nullptr) {
    return;
  }

  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = width;
  info.bmiHeader.biHeight = -height;  // 自上而下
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

void ConflictDialog::Paint() {
  if (memoryDc_ == nullptr || surfaceBits_ == nullptr || hwnd_ == nullptr) {
    return;
  }
  std::memset(surfaceBits_, 0,
              static_cast<size_t>(surfaceWidth_) * static_cast<size_t>(surfaceHeight_) * 4u);
  // 预乘 alpha 下不透明卡片直接用不透明色；窗口整体不做圆角裁剪（分层窗四角为卡片本色）
  const float scale = ScaleOf(monitor_);
  const float w = tok::kDialogW;
  const float h = kHeightDip;

  if (renderer_ != nullptr && renderer_->BeginFrame(memoryDc_, surfaceWidth_, surfaceHeight_)) {
    renderer_->FillRoundRect(0.f, 0.f, w * scale, h * scale, tok::kRadiusXl * scale, tok::kCard);
    renderer_->StrokeRoundRect(0.5f * scale, 0.5f * scale, (w - 1.f) * scale, (h - 1.f) * scale,
                               tok::kRadiusXl * scale, tok::kLine2, 1.f);

    // ---- 标题栏 ----
    renderer_->DrawText(kTitle, kTitlePadLeft * scale, 0.f, (w - kTitlePadLeft - 60.f) * scale,
                        tok::kDialogTitleH * scale, tok::kFontTitle * scale, tok::kTxt, 0);
    if (hoverIndex_ == 2) {
      renderer_->FillRoundRect((w - kTitlePadRight - kCloseSize) * scale,
                               (tok::kDialogTitleH - kCloseSize) / 2.f * scale, kCloseSize * scale,
                               kCloseSize * scale, tok::kRadiusSm * scale, tok::kDangerSoft);
    }
    renderer_->DrawText(L"×", (w - kTitlePadRight - kCloseSize) * scale, 0.f, kCloseSize * scale,
                        tok::kDialogTitleH * scale, 14.f * scale,
                        hoverIndex_ == 2 ? tok::kDanger : tok::kTxt3, 1);
    renderer_->FillRect(0.f, (tok::kDialogTitleH - 1.f) * scale, w * scale, 1.f * scale, tok::kLine);

    // ---- 正文 ----
    const float bodyTop = tok::kDialogTitleH + tok::kDialogPad;
    const float iconX = tok::kDialogPad;
    renderer_->FillRoundRect(iconX * scale, bodyTop * scale, tok::kDialogIcon * scale,
                             tok::kDialogIcon * scale, kIconRadius * scale, tok::kWarnSoft);
    renderer_->StrokeRoundRect(iconX * scale, bodyTop * scale, tok::kDialogIcon * scale,
                               tok::kDialogIcon * scale, kIconRadius * scale, tok::kWarnLine, 1.f);
    // 键盘图形：外框 + 四个按键点 + 空格条（原型 P08 的 inline SVG 简化）
    const float glyphX = (iconX + (tok::kDialogIcon - kIconGlyphW) / 2.f) * scale;
    const float glyphY = (bodyTop + (tok::kDialogIcon - kIconGlyphH) / 2.f) * scale;
    renderer_->StrokeRoundRect(glyphX, glyphY, kIconGlyphW * scale, kIconGlyphH * scale,
                               2.5f * scale, tok::kWarnInk, 1.6f * scale);
    for (int i = 0; i < 4; ++i) {
      renderer_->FillRect(glyphX + (3.f + static_cast<float>(i) * 4.f) * scale,
                          glyphY + 3.f * scale, 1.6f * scale, 1.6f * scale, tok::kWarnInk);
    }
    renderer_->FillRect(glyphX + 4.f * scale, glyphY + 8.f * scale, 12.f * scale, 1.6f * scale,
                        tok::kWarnInk);

    const float textLeft = tok::kDialogPad + tok::kDialogIcon + tok::kDialogGap;
    const float textWidth = w - textLeft - tok::kDialogPad;
    renderer_->DrawText(kHeadline, textLeft * scale, bodyTop * scale, textWidth * scale,
                        kTitleLineDip * scale, tok::kFontTitle * scale, tok::kTxt, 0);

    // 键帽行：白底 + 细边（原型 .kbd i 为白底 1px 边框、圆角 4）
    float keycapX = textLeft * scale;
    const float keycapY = bodyTop + kTitleLineDip + kTitleGap;
    for (const std::wstring& keycap : keycaps_) {
      const float chipW = renderer_->MeasureText(keycap, tok::kFontKeycapSmall * scale) +
                          kKeycapPadX * 2.f * scale;
      renderer_->FillRoundRect(keycapX, keycapY * scale, chipW, kKeycapH * scale, 4.f * scale,
                               tok::kCard);
      renderer_->StrokeRoundRect(keycapX, keycapY * scale, chipW, kKeycapH * scale, 4.f * scale,
                                 tok::kLine2, 1.f);
      renderer_->DrawText(keycap, keycapX, keycapY * scale, chipW, kKeycapH * scale,
                          tok::kFontKeycapSmall * scale, tok::kTxt2, 1);
      keycapX += chipW + kKeycapGap * scale;
    }

    const float lineY = keycapY + kKeycapH + kKeycapToBody;
    renderer_->DrawText(kBodyLine1, textLeft * scale, lineY * scale, textWidth * scale,
                        kBodyLineDip * scale, tok::kFontDialogBody * scale, tok::kTxt2, 0);
    renderer_->DrawText(kBodyLine2, textLeft * scale, (lineY + kBodyLineDip) * scale,
                        textWidth * scale, kBodyLineDip * scale, tok::kFontDialogBody * scale,
                        tok::kTxt2, 0);

    // ---- 底栏 ----
    const float footTop = h - tok::kDialogFootH;
    renderer_->FillRect(0.f, footTop * scale, w * scale, 1.f * scale, tok::kLine);
    renderer_->DrawText(kFootNote, kFootPadX * scale, footTop * scale,
                        (w - kFootPadX * 2.f - 200.f) * scale, tok::kDialogFootH * scale,
                        tok::kFontDialogNote * scale, tok::kTxt3, 0);

    const float buttonY = footTop + (tok::kDialogFootH - kBtnHeight) / 2.f;
    const float cancelW = (cancelRect_.w / scale);
    const float cancelX = (cancelRect_.x - windowRect_.x) / scale;
    const float modifyW = (modifyRect_.w / scale);
    const float modifyX = (modifyRect_.x - windowRect_.x) / scale;

    renderer_->FillRoundRect(cancelX * scale, buttonY * scale, cancelW * scale,
                             kBtnHeight * scale, kBtnRadius * scale,
                             hoverIndex_ == 0 ? tok::kPaper : tok::kCard);
    renderer_->StrokeRoundRect(cancelX * scale, buttonY * scale, cancelW * scale,
                               kBtnHeight * scale, kBtnRadius * scale, tok::kLine2, 1.f);
    renderer_->DrawText(kCancelText, cancelX * scale, buttonY * scale, cancelW * scale,
                        kBtnHeight * scale, tok::kFontBtn * scale, tok::kTxt2, 1);

    renderer_->FillRoundRect(modifyX * scale, buttonY * scale, modifyW * scale,
                             kBtnHeight * scale, kBtnRadius * scale,
                             hoverIndex_ == 1 ? tok::kAccentHi : tok::kAccent);
    renderer_->DrawText(kModifyText, modifyX * scale, buttonY * scale, modifyW * scale,
                        kBtnHeight * scale, tok::kFontBtn * scale, tok::kCard, 1);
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

Rect ConflictDialog::ButtonRectForTest(int index) const {
  switch (index) {
    case 0:
      return cancelRect_;
    case 1:
      return modifyRect_;
    case 2:
      return closeRect_;
    default:
      return Rect{};
  }
}

int ConflictDialog::HitTest(Point physical) const {
  if (closeRect_.Contains(physical)) {
    return 2;
  }
  if (cancelRect_.Contains(physical)) {
    return 0;
  }
  if (modifyRect_.Contains(physical)) {
    return 1;
  }
  return -1;
}

void ConflictDialog::ApplyHover(int index) {
  if (hoverIndex_ == index) {
    return;
  }
  hoverIndex_ = index;
  Paint();
}

void ConflictDialog::Show(const MonitorInfo& anchorMonitor, const std::wstring& hotkeyText) {
  if (hwnd_ == nullptr) {
    return;
  }
  monitor_ = anchorMonitor;
  hotkeyText_ = hotkeyText;
  // 键帽按「Ctrl+Shift+A」拆开；解析不到就退回默认三键
  keycaps_[0] = L"Ctrl";
  keycaps_[1] = L"Shift";
  keycaps_[2] = L"A";
  {
    std::wstring text = hotkeyText;
    for (wchar_t& ch : text) {
      if (ch == L'+') {
        ch = L' ';
      }
    }
    size_t begin = 0;
    int index = 0;
    while (begin <= text.size() && index < 3) {
      const size_t space = text.find(L' ', begin);
      const std::wstring part =
          text.substr(begin, space == std::wstring::npos ? std::wstring::npos : space - begin);
      if (!part.empty() && index < 3) {
        keycaps_[index] = part;
        ++index;
      }
      if (space == std::wstring::npos) {
        break;
      }
      begin = space + 1;
    }
  }

  const float scale = ScaleOf(monitor_);
  const int widthPx = RoundToInt(tok::kDialogW * scale);
  const int heightPx = RoundToInt(kHeightDip * scale);
  const Rect& work = monitor_.physicalWork;
  windowRect_ = Rect{work.x + (work.w - widthPx) / 2, work.y + (work.h - heightPx) / 2, widthPx,
                     heightPx};

  MeasureContent();
  EnsureSurface();
  hoverIndex_ = -1;
  Paint();
  ::ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
  ::SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
  // 弹窗需要键盘（Esc 取消 / Enter 修改），因此主动抢前台与焦点
  ::SetForegroundWindow(hwnd_);
  ::SetFocus(hwnd_);
  visible_ = true;
}

void ConflictDialog::Hide() {
  if (hwnd_ != nullptr) {
    ::ShowWindow(hwnd_, SW_HIDE);
  }
  visible_ = false;
  hoverIndex_ = -1;
}

LRESULT CALLBACK ConflictDialog::WndProcThunk(HWND window, UINT message, WPARAM wParam,
                                              LPARAM lParam) {
  ConflictDialog* self = reinterpret_cast<ConflictDialog*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
  if (message == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
    self = static_cast<ConflictDialog*>(create->lpCreateParams);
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

LRESULT ConflictDialog::HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  switch (message) {
    case WM_MOUSEACTIVATE:
      return MA_ACTIVATE;
    case WM_KEYDOWN:
      if (wParam == VK_ESCAPE) {
        if (onCancel_) {
          onCancel_();
        }
        return 0;
      }
      if (wParam == VK_RETURN) {
        if (onModify_) {
          onModify_();
        }
        return 0;
      }
      return 0;
    case WM_SETCURSOR: {
      if (LOWORD(lParam) == HTCLIENT) {
        POINT cursor{};
        if (::GetCursorPos(&cursor) != 0 && HitTest(Point{cursor.x, cursor.y}) >= 0) {
          ::SetCursor(::LoadCursorW(nullptr, IDC_HAND));
          return TRUE;
        }
      }
      break;
    }
    case WM_MOUSEMOVE: {
      POINT point{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
      ::ClientToScreen(window, &point);
      const int index = HitTest(Point{point.x, point.y});
      if (index >= 0 && hoverIndex_ != index) {
        ApplyHover(index);
      } else if (index < 0 && hoverIndex_ >= 0) {
        ApplyHover(-1);
      }
      TRACKMOUSEEVENT track{};
      track.cbSize = sizeof(track);
      track.dwFlags = TME_LEAVE;
      track.hwndTrack = window;
      ::TrackMouseEvent(&track);
      return 0;
    }
    case WM_MOUSELEAVE:
      ApplyHover(-1);
      return 0;
    case WM_LBUTTONUP: {
      POINT point{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
      ::ClientToScreen(window, &point);
      const int index = HitTest(Point{point.x, point.y});
      if (index == 0 || index == 2) {
        if (onCancel_) {
          onCancel_();
        }
      } else if (index == 1) {
        if (onModify_) {
          onModify_();
        }
      }
      return 0;
    }
    default:
      break;
  }
  return ::DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace xcap
