#include "ui/OverlayHost.h"

#include "PixelComposer.h"
#include "capture/MonitorManager.h"
#include "infra/Log.h"

namespace xcap {

OverlayHost::~OverlayHost() { Destroy(); }

void OverlayHost::Initialize(HINSTANCE instance, CaptureRouter* router) {
  instance_ = instance;
  router_ = router;
  if (!chromeRenderer_.Initialize(D2D1_ALPHA_MODE_IGNORE)) {
    SPDLOG_ERROR("初始化遮罩渲染器失败：描边与尺寸标签将不可见");
  }
  monitors_ = EnumerateMonitors();
  if (monitors_.empty()) {
    SPDLOG_ERROR("没有枚举到任何显示器");
  }
  CreateWindowsForMonitors();
}

bool OverlayHost::InitializeFloatBar(const std::wstring& hotkeyText) {
  if (!renderer_.Initialize()) {
    return false;
  }
  floatBarReady_ = floatBar_.Create(instance_, &renderer_, hotkeyText);
  return floatBarReady_;
}

void OverlayHost::CreateWindowsForMonitors() {
  for (const MonitorInfo& monitor : monitors_) {
    auto window = std::make_unique<OverlayWindow>();
    if (!window->Create(instance_, monitor)) {
      continue;
    }
    window->SetRenderer(&chromeRenderer_);
    windows_.push_back(std::move(window));
  }
  ApplyCallbacks();
}

void OverlayHost::ApplyCallbacks() {
  for (auto& window : windows_) {
    OverlayWindow* raw = window.get();
    raw->SetOnDismiss([this]() {
      Hide();
      if (onDismiss_) {
        onDismiss_();
      }
    });
    raw->SetOnPointer([this, raw](UINT message, WPARAM wParam, Point physical) {
      HandlePointer(raw, message, wParam, physical);
      if (onPointer_) {
        onPointer_(message, wParam, physical);
      }
    });
    raw->SetOnKey([this](UINT virtualKey, bool ctrl) {
      if (onKey_) {
        onKey_(virtualKey, ctrl);
      }
    });
    raw->SetSelection(selection_);
    raw->SetHover(hover_);
    raw->SetDimAlpha(dimAlpha_);
  }
}

namespace {

// 误触阈值：小于该边长的拖拽视为点击，静默退回悬停态（原型 4px）
constexpr int kMinDragPx = 4;

}  // namespace

namespace {

// 悬停重算节流：D2 要求单次命中 ≤16ms，同时避免逐像素移动都枚举窗口
constexpr long long kHoverThrottleUs = 16000;

LARGE_INTEGER QpcFrequency() {
  static const LARGE_INTEGER frequency = [] {
    LARGE_INTEGER value{};
    ::QueryPerformanceFrequency(&value);
    return value;
  }();
  return frequency;
}

// GetTickCount64 只有 ~15.6ms 粒度，节流与耗时都必须用 QPC
long long NowMicros() {
  LARGE_INTEGER counter{};
  ::QueryPerformanceCounter(&counter);
  const LARGE_INTEGER frequency = QpcFrequency();
  return frequency.QuadPart > 0 ? counter.QuadPart * 1000000LL / frequency.QuadPart : 0;
}

int ElapsedMs(LARGE_INTEGER begin, LARGE_INTEGER end) {
  LARGE_INTEGER frequency{};
  ::QueryPerformanceFrequency(&frequency);
  if (frequency.QuadPart <= 0) {
    return 0;
  }
  const long long micros = (end.QuadPart - begin.QuadPart) * 1000000LL / frequency.QuadPart;
  return static_cast<int>(micros / 1000);
}

}  // namespace

void OverlayHost::UpdateHover(Point physical) {
  const long long now = NowMicros();
  if (lastHitTick_ != 0 && now - lastHitTick_ < kHoverThrottleUs) {
    return;
  }
  lastHitTick_ = now;

  LARGE_INTEGER begin{};
  LARGE_INTEGER end{};
  ::QueryPerformanceCounter(&begin);
  const WindowHit hit = hitTest_ ? hitTest_(physical) : HitTestAt(physical);
  ::QueryPerformanceCounter(&end);
  lastHitTestMs_ = ElapsedMs(begin, end);

  Rect next;
  bool isWindow = false;
  if (!monitors_.empty()) {
    const Rect desktop = VirtualDesktopBounds(monitors_);
    // 命中窗口 → 只选该窗口；命中桌面/任务栏等整屏层 → 选中整个虚拟桌面（含任务栏）
    isWindow = !hit.physicalRect.Empty() && !hit.isDesktop;
    next = isWindow ? hit.physicalRect.Intersect(desktop) : desktop;
  }
  hoverIsWindow_ = isWindow;
  if (next != hover_) {
    SetHover(next);
  }
  // 悬停目标在窗口与桌面之间来回切换时，矩形可能恰好相等也要重算悬浮条
  SyncFloatBar();
}

void OverlayHost::SyncFloatBar() {
  if (!floatBarReady_ || !visible_ || monitors_.empty()) {
    return;
  }
  // 只有"纯悬停 + 悬停目标是整块桌面"（P01 默认态）才显示悬浮条：
  // 悬停命中窗口/任务栏时让位（验收问题 9），拖拽框选与已有选区（P03/P04）同样不显示
  const bool show = selection_.Empty() && dragPhase_ == DragPhase::None && !hoverIsWindow_;
  if (show == floatBarShown_) {
    return;
  }
  floatBarShown_ = show;
  if (show) {
    floatBar_.Show(PrimaryOrFirstMonitor());
  } else {
    floatBar_.Hide();
  }
}


void OverlayHost::SetHover(const Rect& hover) {
  hover_ = hover;
  for (auto& window : windows_) {
    window->SetHover(hover);
  }
  if (onHoverChanged_) {
    onHoverChanged_(hover);
  }
}

void OverlayHost::RefreshHoverAt(Point physical) {
  // 唤起/单击的瞬间必须拿到目标：把节流窗口清零，强制做一次命中
  lastHitTick_ = 0;
  UpdateHover(physical);
}

bool OverlayHost::RefreshHoverFromCursor() {
  POINT cursor{};
  if (::GetCursorPos(&cursor) == 0) {
    return false;
  }
  RefreshHoverAt(Point{cursor.x, cursor.y});
  return true;
}

Rect OverlayHost::SelectionFromDrag(Point current) const {
  Rect rect = Rect::FromPoints(dragAnchor_, current);
  if (!dragBounds_.Empty()) {
    rect = rect.Intersect(dragBounds_);
  }
  return rect;
}

void OverlayHost::EndDrag() {
  if (captureWindow_ != nullptr) {
    if (::GetCapture() == captureWindow_) {
      ::ReleaseCapture();
    }
    captureWindow_ = nullptr;
  }
}

void OverlayHost::HandlePointer(OverlayWindow* window, UINT message, WPARAM /*wParam*/,
                                Point physical) {
  switch (message) {
    case WM_LBUTTONDOWN:
      if (dragPhase_ == DragPhase::Dragging) {
        break;
      }
      if (dragPhase_ == DragPhase::Decided || !selection_.Empty()) {
        // 已经有确定选区（决策态）：按在选区内部＝准备整体移动（验收问题 8），
        // 按在选区外面＝忽略（验收问题 6：不重新框选、不回退到悬停）
        if (!selection_.Empty() && selection_.Contains(physical)) {
          moveCandidate_ = true;
          movingSelection_ = false;
          moveStart_ = physical;
          moveStartSelection_ = selection_;
          moveBounds_ = VirtualDesktopBounds(monitors_);
          captureWindow_ = window->hwnd();
          ::SetCapture(captureWindow_);
        }
        break;
      }
      // 先记下按下前的命中目标：下面会清空 hover_，而"单击选中"要用它（T1.12d）
      hoverAtDown_ = hover_;
      dragPhase_ = DragPhase::Dragging;
      dragAnchor_ = physical;
      dragBounds_ = VirtualDesktopBounds(monitors_);
      captureWindow_ = window->hwnd();
      ::SetCapture(captureWindow_);
      // 起始屏接管：跨屏拖拽期间所有鼠标消息都回到这里，锚定屏以它作为并列基准
      dragStartMonitor_ = 0;
      for (size_t i = 0; i < windows_.size(); ++i) {
        if (windows_[i].get() == window) {
          dragStartMonitor_ = static_cast<int>(i);
          break;
        }
      }
      // 拖拽态：清空旧选区与窗口高亮、压暗加深、收起悬浮条
      SetSelection(Rect{});
      SetHover(Rect{});
      SetDimAlpha(tok::kDimAlphaDrag);
      SyncFloatBar();
      RepaintAll();
      break;
    case WM_MOUSEMOVE:
      if (moveCandidate_) {
        // 决策态整体平移选区：超过误触阈值才真正移动，单击仍是无操作
        const int dx = physical.x - moveStart_.x;
        const int dy = physical.y - moveStart_.y;
        if (!movingSelection_ && (std::abs(dx) >= kMinDragPx || std::abs(dy) >= kMinDragPx)) {
          movingSelection_ = true;
        }
        if (movingSelection_) {
          Rect moved{moveStartSelection_.x + dx, moveStartSelection_.y + dy, moveStartSelection_.w,
                     moveStartSelection_.h};
          if (!moveBounds_.Empty()) {
            const int maxX = std::max(moveBounds_.x, moveBounds_.Right() - moved.w);
            const int maxY = std::max(moveBounds_.y, moveBounds_.Bottom() - moved.h);
            moved.x = std::clamp(moved.x, moveBounds_.x, maxX);
            moved.y = std::clamp(moved.y, moveBounds_.y, maxY);
          }
          SetSelection(moved);
          if (onSelectionChanged_) {
            onSelectionChanged_(selection_);
          }
        }
        break;
      }
      if (dragPhase_ != DragPhase::Dragging) {
        UpdateHover(physical);
        break;
      }
      SetSelection(SelectionFromDrag(physical));
      if (onSelectionChanged_) {
        onSelectionChanged_(selection_);
      }
      break;
    case WM_LBUTTONUP: {
      if (moveCandidate_) {
        const bool moved = movingSelection_;
        moveCandidate_ = false;
        movingSelection_ = false;
        EndDrag();
        if (moved) {
          dragPhase_ = DragPhase::Decided;  // 移动结束仍停在决策态
          if (onSelectionChanged_) {
            onSelectionChanged_(selection_);
          }
        }
        break;
      }
      if (dragPhase_ != DragPhase::Dragging) {
        break;
      }
      const Rect rect = SelectionFromDrag(physical);
      EndDrag();
      if (rect.w < kMinDragPx || rect.h < kMinDragPx) {
        // 误触：静默回到悬停态，不弹提示、不进入决策态
        dragPhase_ = DragPhase::None;
        selection_ = Rect{};
        SetSelection(selection_);
        SetDimAlpha(tok::kDimAlpha);
        RepaintAll();
        // 回悬停态时按当前光标重新判定悬浮条：悬停在窗口上仍保持隐藏
        RefreshHoverFromCursor();
        break;
      }
      dragPhase_ = DragPhase::Decided;
      SetSelection(rect);
      if (onSelectionChanged_) {
        onSelectionChanged_(rect);
      }
      SetDimAlpha(tok::kDimAlpha);
      RepaintAll();
      break;
    }
    default:
      break;
  }
}

bool OverlayHost::Show() {
  if (router_ == nullptr) {
    return false;
  }
  if (monitors_.empty()) {
    monitors_ = EnumerateMonitors();
    CreateWindowsForMonitors();
  }

  bool allCaptured = true;
  // 每次唤起都不沿用上次会话的选区与高亮：选中目标由唤起瞬间的鼠标命中决定
  moveCandidate_ = false;
  movingSelection_ = false;
  dragPhase_ = DragPhase::None;
  if (!hover_.Empty()) {
    SetHover(Rect{});
  }
  if (!selection_.Empty()) {
    SetSelection(Rect{});
  }
  for (size_t i = 0; i < windows_.size() && i < monitors_.size(); ++i) {
    const Result<CapturedScreen> captured = router_->capture().CaptureScreen(monitors_[i].physicalBounds);
    if (captured.IsOk()) {
      windows_[i]->SetSnapshot(captured.value().bitmap);
    } else {
      allCaptured = false;
      SPDLOG_ERROR("抓屏失败 屏幕#{} 区域=({},{},{}x{}) 错误码={}", i, monitors_[i].physicalBounds.x,
                   monitors_[i].physicalBounds.y, monitors_[i].physicalBounds.w,
                   monitors_[i].physicalBounds.h, static_cast<int>(captured.error()));
    }
    windows_[i]->SetDimAlpha(dimAlpha_);
    windows_[i]->SetSelection(selection_);
    windows_[i]->Show();
  }
  visible_ = true;
  // 悬浮条不在这里无条件显示：唤起后 AppController 会立刻按光标重算悬停，
  // 由 SyncFloatBar 决定显隐（悬停在窗口上要隐藏，验收问题 9）
  floatBarShown_ = false;
  if (floatBarReady_) {
    floatBar_.Hide();
  }
  return allCaptured;
}

void OverlayHost::SetTemporarilyHidden(bool hidden) {
  if (!visible_) {
    return;
  }
  for (auto& window : windows_) {
    if (hidden) {
      window->Hide();
    } else {
      window->Show();
    }
  }
  if (floatBarReady_ && !monitors_.empty()) {
    if (hidden) {
      floatBar_.Hide();
      floatBarShown_ = false;
    } else {
      // 恢复时按当前悬停/选区重算，而不是无条件显示
      SyncFloatBar();
    }
  }
}

HWND OverlayHost::anchorWindowHandle() const {
  const int index = anchorMonitorIndex();
  if (index >= 0 && index < static_cast<int>(windows_.size())) {
    return windows_[static_cast<size_t>(index)]->hwnd();
  }
  return windows_.empty() ? nullptr : windows_.front()->hwnd();
}

void OverlayHost::FocusOverlay() {
  HWND target = anchorWindowHandle();
  if (target == nullptr) {
    return;
  }
  ::SetForegroundWindow(target);
  ::SetFocus(target);
}

int OverlayHost::anchorMonitorIndex() const {
  if (monitors_.empty()) {
    return -1;
  }
  return AnchorMonitorIndex(monitors_, selection_, dragStartMonitor_);
}

const MonitorInfo* OverlayHost::anchorMonitor() const {
  const int index = anchorMonitorIndex();
  if (index < 0 || index >= static_cast<int>(monitors_.size())) {
    return monitors_.empty() ? nullptr : &monitors_.front();
  }
  return &monitors_[static_cast<size_t>(index)];
}

Result<CapturedBitmap> OverlayHost::ComposeSelection() const {
  if (selection_.Empty()) {
    return Err<CapturedBitmap>(ErrorCode::CaptureEmptySelection);
  }
  std::vector<ScreenFrame> frames;
  frames.reserve(windows_.size());
  for (size_t i = 0; i < windows_.size() && i < monitors_.size(); ++i) {
    const CapturedBitmap& snapshot = windows_[i]->snapshot();
    if (!snapshot.IsValid()) {
      continue;
    }
    ScreenFrame frame;
    frame.physicalRect = monitors_[i].physicalBounds;
    frame.bitmap.width = snapshot.width;
    frame.bitmap.height = snapshot.height;
    frame.bitmap.pixels = snapshot.pixels;
    frames.push_back(std::move(frame));
  }
  const Result<Bitmap> composed = ComposeAcrossScreens(frames, selection_);
  if (composed.IsErr()) {
    return Err<CapturedBitmap>(composed.error());
  }
  CapturedBitmap bitmap;
  bitmap.width = composed.value().width;
  bitmap.height = composed.value().height;
  bitmap.pixels = composed.value().pixels;
  return Ok(std::move(bitmap));
}

const MonitorInfo& OverlayHost::PrimaryOrFirstMonitor() const {  for (const MonitorInfo& monitor : monitors_) {
    if (monitor.primary) {
      return monitor;
    }
  }
  return monitors_.front();
}

void OverlayHost::Hide() {
  EndDrag();
  moveCandidate_ = false;
  movingSelection_ = false;
  dragPhase_ = DragPhase::None;
  hoverIsWindow_ = false;
  if (floatBarReady_) {
    floatBar_.Hide();
  }
  floatBarShown_ = false;
  for (auto& window : windows_) {
    window->Hide();
  }
  visible_ = false;
}

void OverlayHost::Destroy() {
  EndDrag();
  dragPhase_ = DragPhase::None;
  windows_.clear();
  visible_ = false;
}

void OverlayHost::Rebuild() {
  const bool wasVisible = visible_;
  Destroy();
  monitors_ = EnumerateMonitors();
  SPDLOG_INFO("显示器变化，重建遮罩 屏幕数={} 可见={}", monitors_.size(), wasVisible ? 1 : 0);
  if (monitors_.empty()) {
    SPDLOG_ERROR("显示器变化后没有枚举到任何显示器");
  }
  CreateWindowsForMonitors();
  if (wasVisible) {
    Show();
  }
}

OverlayWindow* OverlayHost::windowAt(size_t index) {
  return index < windows_.size() ? windows_[index].get() : nullptr;
}

void OverlayHost::SetSelection(const Rect& selection) {
  selection_ = selection;
  for (auto& window : windows_) {
    window->SetSelection(selection);
  }
  // 有选区（框选完成 / 单击选中）＝进入决策态：悬浮条让位给决策条
  SyncFloatBar();
}

void OverlayHost::SetDimAlpha(float alpha) {
  dimAlpha_ = alpha;
  for (auto& window : windows_) {
    window->SetDimAlpha(alpha);
  }
}

void OverlayHost::RepaintAll() {
  for (auto& window : windows_) {
    window->Repaint();
  }
}

}  // namespace xcap
