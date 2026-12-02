#include "shell/TrayMenu.h"

#include <windowsx.h>

#include <algorithm>
#include <cstring>

#include "TrayToggle.h"
#include "ui/D2DRenderer.h"
#include "ui/Icons.h"

namespace xcap {
namespace {

constexpr const wchar_t* kMenuClass = L"XCap.TrayMenu";

int RoundToInt(float value) { return static_cast<int>(value >= 0.f ? value + 0.5f : value - 0.5f); }

// 头部高度 = 上内边距 + 标记 + 下内边距 + 与首项的间距 + 下边线
constexpr float kHeadHeight = tok::kMenuHeadPadTop + tok::kMenuHeadMark +
                              tok::kMenuHeadPadBottom + tok::kMenuHeadMarginBottom + 1.f;

// 分隔线占位 = 1px 线 + 上下各 kMenuSepMargin
constexpr float kSepHeight = tok::kMenuSepH + tok::kMenuSepMargin * 2.f;

IconId IconOf(TrayCommand command) {
  switch (command) {
    case TrayCommand::Screenshot:
      return IconId::Capture;
    case TrayCommand::LongScreenshot:
      return IconId::LongShot;
    case TrayCommand::OpenFolder:
      return IconId::Folder;
    case TrayCommand::Settings:
      return IconId::Settings;
    case TrayCommand::ToggleAutoStart:
      return IconId::AutoStart;
    case TrayCommand::Exit:
      return IconId::Exit;
  }
  return IconId::Unknown;
}

}  // namespace

const wchar_t* TrayMenu::Title() { return L"XCap"; }

const std::array<TrayMenuItem, TrayMenu::kItemCount>& TrayMenu::Items() {
  static const std::array<TrayMenuItem, kItemCount> kItems = {{
      {TrayCommand::Screenshot, L"开始截图", false, false},
      {TrayCommand::LongScreenshot, L"长截图", false, false},
      {TrayCommand::OpenFolder, L"打开截图文件夹", true, false},
      {TrayCommand::Settings, L"设置", false, false},
      {TrayCommand::ToggleAutoStart, L"开机自启", false, true},
      {TrayCommand::Exit, L"退出", true, false},
  }};
  return kItems;
}

bool TrayMenu::IsChecked(TrayCommand command, bool autoStartRegistered) {
  // 只有「开机自启」显示勾选，其余项永不显示
  return command == TrayCommand::ToggleAutoStart && autoStartRegistered;
}

TrayMenuLayout SolveTrayMenuLayout() {
  TrayMenuLayout layout;
  layout.width = tok::kMenuW;
  layout.height = tok::kMenuPad * 2.f + kHeadHeight +
                  tok::kMenuItemH * static_cast<float>(TrayMenu::kItemCount) +
                  kSepHeight * static_cast<float>(TrayMenu::kSeparatorCount);

  layout.headTop = tok::kMenuPad;
  layout.headLineY = tok::kMenuPad + kHeadHeight - 1.f;

  const float itemX = tok::kMenuPad;
  const float itemW = layout.width - tok::kMenuPad * 2.f;
  float y = tok::kMenuPad + kHeadHeight;
  size_t separatorIndex = 0;
  const auto& items = TrayMenu::Items();
  for (size_t i = 0; i < items.size(); ++i) {
    if (items[i].separatorBefore && separatorIndex < layout.separators.size()) {
      // 分隔线画在占位块的中间：上下各留 kMenuSepMargin
      layout.separators[separatorIndex++] = y + tok::kMenuSepMargin;
      y += kSepHeight;
    }
    layout.items[i] = RectF{itemX, y, itemW, tok::kMenuItemH};
    y += tok::kMenuItemH;
  }
  return layout;
}

RectF SolveTrayMenuPosition(const RectF& workAreaDip, const TrayMenuLayout& layout) {
  return RectF{workAreaDip.x + workAreaDip.w - tok::kMenuAnchorRight - layout.width,
               workAreaDip.y + workAreaDip.h - tok::kMenuAnchorGap - layout.height,
               layout.width, layout.height};
}

TrayMenuWindow::~TrayMenuWindow() {
  ReleaseSurface();
  if (hwnd_ != nullptr) {
    ::DestroyWindow(hwnd_);
    hwnd_ = nullptr;
  }
}

bool TrayMenuWindow::Create(HINSTANCE instance, D2DRenderer* renderer) {
  renderer_ = renderer;
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = &TrayMenuWindow::WndProcThunk;
  wc.hInstance = instance;
  wc.lpszClassName = kMenuClass;
  wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
  if (::RegisterClassExW(&wc) == 0 && ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
    return false;
  }
  hwnd_ = ::CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kMenuClass, L"XCap",
                            WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, instance, this);
  return hwnd_ != nullptr;
}

void TrayMenuWindow::ReleaseSurface() {
  if (memoryDc_ != nullptr) {
    ::SelectObject(memoryDc_, oldBitmap_);
    ::DeleteDC(memoryDc_);
    memoryDc_ = nullptr;
  }
  if (bitmap_ != nullptr) {
    ::DeleteObject(bitmap_);
    bitmap_ = nullptr;
  }
  bits_ = nullptr;
  surfaceWidth_ = 0;
  surfaceHeight_ = 0;
}

void TrayMenuWindow::EnsureSurface() {
  const float scale = monitor_.scale > 0.f ? monitor_.scale : 1.f;
  const int width = RoundToInt(layout_.width * scale);
  const int height = RoundToInt(layout_.height * scale);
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

  bitmap_ = ::CreateDIBSection(memoryDc_, &info, DIB_RGB_COLORS, &bits_, nullptr, 0);
  if (bitmap_ == nullptr) {
    return;
  }
  oldBitmap_ = ::SelectObject(memoryDc_, bitmap_);
  surfaceWidth_ = width;
  surfaceHeight_ = height;
}

void TrayMenuWindow::Paint() {
  if (memoryDc_ == nullptr || hwnd_ == nullptr || bits_ == nullptr) {
    return;
  }
  const float scale = monitor_.scale > 0.f ? monitor_.scale : 1.f;
  const float width = static_cast<float>(surfaceWidth_);
  const float height = static_cast<float>(surfaceHeight_);
  std::memset(bits_, 0,
              static_cast<size_t>(surfaceWidth_) * static_cast<size_t>(surfaceHeight_) * 4u);

  if (renderer_ != nullptr && renderer_->BeginFrame(memoryDc_, surfaceWidth_, surfaceHeight_)) {
    const float radius = tok::kMenuRadius * scale;
    // 卡片：白 94% + 1px 白色描边（原型 .traymenu；模糊背景无法在分层窗复现，登记为已接受差异）
    renderer_->FillRoundRect(0.f, 0.f, width, height, radius,
                             tok::kTrayMenuBg.WithAlpha(tok::kTrayMenuAlpha));
    renderer_->StrokeRoundRect(0.f, 0.f, width - 1.f, height - 1.f, radius,
                               tok::kCard.WithAlpha(0.7f), 1.f);

    // 头部：应用标记（原型为蓝渐变，渐变在 DC 目标上不可用，取品牌蓝实色）
    const float markX = (tok::kMenuPad + 8.f) * scale;
    const float markY = (layout_.headTop + tok::kMenuHeadPadTop) * scale;
    const float mark = tok::kMenuHeadMark * scale;
    renderer_->FillRoundRect(markX, markY, mark, mark, tok::kMenuHeadMarkRadius * scale,
                             tok::kAccent);
    DrawIcon(*renderer_, IconId::BrandMark, markX + mark * 0.25f, markY + mark * 0.25f,
             mark * 0.5f, tok::kCard);
    const float titleX = markX + mark + 9.f * scale;
    renderer_->DrawText(TrayMenu::Title(), titleX, markY, width - titleX - tok::kMenuPad * scale,
                        mark, tok::kFontMenuHead * scale, tok::kTxt, 0);

    // 头部下边线
    const float inset = tok::kMenuPad * scale;
    renderer_->FillRect(inset, layout_.headLineY * scale, width - inset * 2.f, tok::kMenuSepH * scale,
                        tok::kLine);

    const auto& items = TrayMenu::Items();
    for (size_t i = 0; i < items.size(); ++i) {
      const RectF& item = layout_.items[i];
      const float x = item.x * scale;
      const float y = item.y * scale;
      const float w = item.w * scale;
      const float h = item.h * scale;
      const bool hovered = hoverIndex_ == static_cast<int>(i);
      const bool isExit = items[i].command == TrayCommand::Exit;

      if (hovered) {
        renderer_->FillRoundRect(x, y, w, h, tok::kRadiusSm * scale,
                                 isExit ? tok::kDangerSoft : tok::kAccentSoft);
      }

      const tok::Color textColor =
          hovered ? (isExit ? tok::kMenuDangerInk : tok::kAccentDeep) : tok::kMenuText;
      const tok::Color iconColor =
          hovered ? (isExit ? tok::kDanger : tok::kAccent) : tok::kMenuIconInk;

      const float iconSize = tok::kMenuIcon * scale;
      const float iconX = x + tok::kMenuItemPadX * scale + 0.5f * scale;
      const float iconY = y + (h - iconSize) / 2.f;
      DrawIcon(*renderer_, IconOf(items[i].command), iconX, iconY, iconSize, iconColor);

      const float textX = x + tok::kMenuItemPadX * scale + 18.f * scale + tok::kMenuItemGap * scale;
      const float checkW = tok::kMenuCheck * scale;
      const float textW = w - (textX - x) - tok::kMenuItemPadX * scale * 2.f - checkW;
      renderer_->DrawText(items[i].label, textX, y, textW, h, tok::kFontMenu * scale, textColor, 0);

      if (TrayMenu::IsChecked(items[i].command, autoStartChecked_)) {
        const float checkX = x + w - tok::kMenuItemPadX * scale - checkW;
        const float checkY = y + (h - checkW) / 2.f;
        DrawIcon(*renderer_, IconId::Check, checkX, checkY, checkW, tok::kAccent);
      }
    }

    for (float separatorY : layout_.separators) {
      const float x = (tok::kMenuPad + 7.f) * scale;
      renderer_->FillRect(x, separatorY * scale, width - x * 2.f, tok::kMenuSepH * scale, tok::kLine);
    }

    renderer_->EndFrame();
  }

  HDC screenDc = ::GetDC(nullptr);
  POINT destination{RoundToInt(physicalRect_.x), RoundToInt(physicalRect_.y)};
  SIZE size{surfaceWidth_, surfaceHeight_};
  POINT source{0, 0};
  BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
  ::UpdateLayeredWindow(hwnd_, screenDc, &destination, &size, memoryDc_, &source, 0, &blend,
                        ULW_ALPHA);
  ::ReleaseDC(nullptr, screenDc);
}

void TrayMenuWindow::Show(const MonitorInfo& anchorMonitor, const RectF& workAreaDip,
                          bool autoStartChecked) {
  if (hwnd_ == nullptr) {
    return;
  }
  monitor_ = anchorMonitor;
  workAreaDip_ = workAreaDip;
  autoStartChecked_ = autoStartChecked;
  hoverIndex_ = -1;
  layout_ = SolveTrayMenuLayout();

  const RectF position = SolveTrayMenuPosition(workAreaDip, layout_);
  const Rect physical = DipToPhysical(position, monitor_);
  physicalRect_ = RectF{static_cast<float>(physical.x), static_cast<float>(physical.y),
                        static_cast<float>(physical.w), static_cast<float>(physical.h)};
  scale_ = monitor_.scale > 0.f ? monitor_.scale : 1.f;

  EnsureSurface();
  Paint();
  ::ShowWindow(hwnd_, SW_SHOW);
  // 与其它分层浮层同口径：显式置顶，避免被置顶的遮罩压住
  ::SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
  // 菜单要能接键盘（↑↓/Enter/Esc），因此显式要焦点
  ::SetForegroundWindow(hwnd_);
  ::SetFocus(hwnd_);
  visible_ = true;
  // 新的一次弹出：上一次失焦收起的记录不再参与托盘点击判定
  lastFocusLossHideMs_ = 0;
  shownAtMs_ = ::GetTickCount64();
}

void TrayMenuWindow::Hide() {
  // 先落 visible_ 再收窗：ShowWindow 会立刻派发 WM_KILLFOCUS，否则会被当成"点了外面"再收一次
  visible_ = false;
  hoverIndex_ = -1;
  trackingLeave_ = false;
  if (hwnd_ != nullptr) {
    ::ShowWindow(hwnd_, SW_HIDE);
  }
}

Rect TrayMenuWindow::ButtonRectForTest(int index) const {
  if (index < 0 || index >= static_cast<int>(layout_.items.size())) {
    return Rect{};
  }
  const RectF& item = layout_.items[static_cast<size_t>(index)];
  const Rect physical = DipToPhysical(item, monitor_);
  return Rect{RoundToInt(physicalRect_.x) + physical.x, RoundToInt(physicalRect_.y) + physical.y,
              physical.w, physical.h};
}

int TrayMenuWindow::HitTestItem(int screenX, int screenY) const {
  for (int i = 0; i < static_cast<int>(layout_.items.size()); ++i) {
    const Rect rect = ButtonRectForTest(i);
    if (screenX >= rect.x && screenX < rect.x + rect.w && screenY >= rect.y &&
        screenY < rect.y + rect.h) {
      return i;
    }
  }
  return -1;
}

void TrayMenuWindow::SetHover(int index) {
  if (hoverIndex_ == index) {
    return;
  }
  hoverIndex_ = index;
  Paint();
}

void TrayMenuWindow::Activate(int index) {
  if (index < 0 || index >= static_cast<int>(TrayMenu::Items().size())) {
    return;
  }
  const TrayCommand command = TrayMenu::Items()[static_cast<size_t>(index)].command;
  // 先收起再执行：动作里可能弹出遮罩/设置窗，菜单必须已经不在屏幕上
  Hide();
  if (onActivate_) {
    onActivate_(command);
  }
}

LRESULT CALLBACK TrayMenuWindow::WndProcThunk(HWND window, UINT message, WPARAM wParam,
                                              LPARAM lParam) {
  TrayMenuWindow* self =
      reinterpret_cast<TrayMenuWindow*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
  if (message == WM_NCCREATE) {
    auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
    self = static_cast<TrayMenuWindow*>(create->lpCreateParams);
    ::SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    // 创建期就要有 hwnd_：WM_NCCREATE 里若回落到 DefWindowProc(nullptr) 会创建失败
    if (self != nullptr) {
      self->hwnd_ = window;
    }
  }
  if (self != nullptr) {
    return self->HandleMessage(message, wParam, lParam);
  }
  return ::DefWindowProcW(window, message, wParam, lParam);
}

LRESULT TrayMenuWindow::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
  switch (message) {
    case WM_DPICHANGED: {
      // 菜单可能开在正被拖动 DPI 的屏上：按新缩放重算表面尺寸与物理位置，DIP 布局不变
      const float scale = static_cast<float>(HIWORD(wParam)) / 96.f;
      if (scale > 0.f) {
        monitor_.scale = scale;
        const RectF position = SolveTrayMenuPosition(workAreaDip_, layout_);
        const Rect physical = DipToPhysical(position, monitor_);
        physicalRect_ = RectF{static_cast<float>(physical.x), static_cast<float>(physical.y),
                              static_cast<float>(physical.w), static_cast<float>(physical.h)};
        EnsureSurface();
        Paint();
      }
      return 0;
    }
    case WM_MOUSEACTIVATE:
      return MA_ACTIVATE;
    case WM_MOUSEMOVE: {
      if (!trackingLeave_) {
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd_, 0};
        trackingLeave_ = ::TrackMouseEvent(&track) != FALSE;
      }
      POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      ::ClientToScreen(hwnd_, &pt);
      SetHover(HitTestItem(pt.x, pt.y));
      return 0;
    }
    case WM_MOUSELEAVE:
      trackingLeave_ = false;
      SetHover(-1);
      return 0;
    case WM_SETCURSOR: {
      if (LOWORD(lParam) == HTCLIENT) {
        POINT pt{};
        ::GetCursorPos(&pt);
        const bool overItem = HitTestItem(pt.x, pt.y) >= 0;
        ::SetCursor(::LoadCursorW(nullptr, overItem ? IDC_HAND : IDC_ARROW));
        return TRUE;
      }
      break;
    }
    case WM_LBUTTONUP: {
      POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
      ::ClientToScreen(hwnd_, &pt);
      Activate(HitTestItem(pt.x, pt.y));
      return 0;
    }
    case WM_KEYDOWN:
      switch (wParam) {
        case VK_DOWN:
          SetHover((hoverIndex_ + 1) % static_cast<int>(layout_.items.size()));
          return 0;
        case VK_UP:
          SetHover((hoverIndex_ <= 0 ? static_cast<int>(layout_.items.size()) : hoverIndex_) - 1);
          return 0;
        case VK_RETURN:
          if (hoverIndex_ >= 0) {
            Activate(hoverIndex_);
          }
          return 0;
        case VK_ESCAPE:
          Hide();
          if (onDismiss_) {
            onDismiss_();
          }
          return 0;
        default:
          break;
      }
      break;
    case WM_KILLFOCUS:
    case WM_ACTIVATE:
      // 点到菜单外面（或切走焦点）＝收起：与系统菜单的手感一致。
      // 点托盘图标本身也会先走这条路径：记下时间，让随后的图标点击不把菜单重新弹出来
      if (visible_ && (message == WM_KILLFOCUS || LOWORD(wParam) == WA_INACTIVE)) {
        const unsigned long long now = ::GetTickCount64();
        // 刚弹出的「激活安定期」内失焦是外壳在抢前台，不是用户点走：此时收起就是
        //「点一下托盘图标，菜单闪一下就没了」。等过了安定期再按正常规则收起
        if (shownAtMs_ != 0 && now >= shownAtMs_ && now - shownAtMs_ < kTrayMenuSettleMs) {
          return 0;
        }
        lastFocusLossHideMs_ = now;
        Hide();
        if (onDismiss_) {
          onDismiss_();
        }
        return 0;
      }
      break;
    default:
      break;
  }
  return ::DefWindowProcW(hwnd_, message, wParam, lParam);
}

}  // namespace xcap
