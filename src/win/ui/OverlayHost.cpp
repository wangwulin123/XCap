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
    raw->SetOnCursor([this]() {
      POINT cursor{};
      if (::GetCursorPos(&cursor) == 0) {
        return static_cast<HCURSOR>(nullptr);
      }
      return CursorForPoint(Point{cursor.x, cursor.y});
    });
    raw->SetSelection(selection_);
    raw->SetHover(hover_);
    raw->SetDimAlpha(dimAlpha_);
  }
}

namespace {

// 误触阈值：小于该边长的拖拽视为点击，静默退回悬停态（原型 4px）
constexpr int kMinDragPx = 4;
// 边框抓取带宽（DIP）：太窄抓不住，太宽会吃掉"内部整体移动"的手感（T1.15）
constexpr float kResizeBandDip = 6.f;
// 拉伸后的最小宽高（物理像素）：再小就没有可截内容了
constexpr int kMinResizePx = 8;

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
  if (next != hover_) {
    SetHover(next);
  }
  // 唤起后 AppController 会立刻按光标重算悬停，这里顺带把悬浮条摆正（Show 后它先是隐藏的）
  SyncFloatBar();
}

void OverlayHost::SyncFloatBar() {
  if (!floatBarReady_ || !visible_ || monitors_.empty()) {
    return;
  }
  // 抓取态（含悬停到具体窗口）与长截图抓取期间都显示悬浮条；
  // 拖拽框选（P03）、已有选区的决策态（P04）以及抓帧瞬间让位
  const bool show =
      !floatBarCaptureHidden_ && (longShot_ || (selection_.Empty() && dragPhase_ == DragPhase::None));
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

void OverlayHost::SetFloatBarHiddenForCapture(bool hidden) {
  if (floatBarCaptureHidden_ == hidden) {
    return;
  }
  floatBarCaptureHidden_ = hidden;
  SyncFloatBar();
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

namespace {

// 边框抓取带宽按"光标所在屏"的缩放换算，混合 DPI 下不至于一边抓得住一边抓不住
int ResizeBandPxFor(const std::vector<MonitorInfo>& monitors, Point physical) {
  float scale = 1.f;
  for (const MonitorInfo& monitor : monitors) {
    if (monitor.physicalBounds.Contains(physical)) {
      scale = monitor.scale > 0.f ? monitor.scale : 1.f;
      break;
    }
  }
  const int px = static_cast<int>(kResizeBandDip * scale + 0.5f);
  return px < 2 ? 2 : px;
}

}  // namespace

HCURSOR OverlayHost::CursorForPoint(Point physical) const {
  if (!visible_ || selection_.Empty()) {
    return nullptr;
  }
  const SelectionZone zone =
      SelectionZoneAt(selection_, physical, ResizeBandPxFor(monitors_, physical));
  switch (zone) {
    case SelectionZone::Inside:
      // 手型＝可按住整体移动（验收：决策态矩形内 hover 显示手型）
      return ::LoadCursorW(nullptr, IDC_HAND);
    case SelectionZone::Left:
    case SelectionZone::Right:
      return ::LoadCursorW(nullptr, IDC_SIZEWE);
    case SelectionZone::Top:
    case SelectionZone::Bottom:
      return ::LoadCursorW(nullptr, IDC_SIZENS);
    case SelectionZone::TopLeft:
    case SelectionZone::BottomRight:
      return ::LoadCursorW(nullptr, IDC_SIZENWSE);
    case SelectionZone::TopRight:
    case SelectionZone::BottomLeft:
      return ::LoadCursorW(nullptr, IDC_SIZENESW);
    case SelectionZone::Outside:
      return nullptr;
  }
  return nullptr;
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
        // 已经有确定选区（决策态）：
        // 1) 按在边框/角上＝开始拉伸（T1.15）
        // 2) 按在选区内部＝准备整体移动（验收问题 8）
        // 3) 按在选区外面＝忽略（验收问题 6：不重新框选、不回退到悬停）
        const SelectionZone zone =
            SelectionZoneAt(selection_, physical, ResizeBandPxFor(monitors_, physical));
        if (zone != SelectionZone::Inside && zone != SelectionZone::Outside) {
          resizing_ = true;
          resizeZone_ = zone;
          resizeStartRect_ = selection_;
          resizeBounds_ = VirtualDesktopBounds(monitors_);
          captureWindow_ = window->hwnd();
          ::SetCapture(captureWindow_);
          ::SetCursor(CursorForPoint(physical));
          break;
        }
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
      if (resizing_) {
        // 决策态边框拉伸：只有被抓的边跟着光标走，结果夹在虚拟桌面内且不小于最小尺寸；
        // 选区变化会经 onSelectionChanged_ 让决策条同步重摆（T1.15）
        SetSelection(
            ResizeSelection(resizeStartRect_, resizeZone_, physical, resizeBounds_, kMinResizePx));
        ::SetCursor(CursorForPoint(physical));
        if (onSelectionChanged_) {
          onSelectionChanged_(selection_);
        }
        break;
      }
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
        // 显式设置光标：SetCursorPos/合成消息下 WM_SETCURSOR 不一定重发，
        // 不主动设会出现"移出选区后仍停在手型"的残留（T1.15）
        const HCURSOR cursor = CursorForPoint(physical);
        ::SetCursor(cursor != nullptr ? cursor : ::LoadCursorW(nullptr, IDC_ARROW));
        break;
      }
      SetSelection(SelectionFromDrag(physical));
      if (onSelectionChanged_) {
        onSelectionChanged_(selection_);
      }
      break;
    case WM_LBUTTONUP: {
      if (resizing_) {
        resizing_ = false;
        resizeZone_ = SelectionZone::Outside;
        EndDrag();
        dragPhase_ = DragPhase::Decided;  // 拉伸结束仍停在决策态
        if (onSelectionChanged_) {
          onSelectionChanged_(selection_);
        }
        break;
      }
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
  resizing_ = false;
  resizeZone_ = SelectionZone::Outside;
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
  floatBarCaptureHidden_ = false;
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

void OverlayHost::RaiseFloatBar() {
  // 只负责把已经该显示的条重新压到置顶层最前，不参与显隐判定
  if (floatBarReady_ && visible_ && floatBarShown_ && !floatBarCaptureHidden_) {
    floatBar_.Show(PrimaryOrFirstMonitor());
  }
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

void OverlayHost::SetLongShot(bool longShot) {
  longShot_ = longShot;
  const Rect hole = longShot ? selection_ : Rect{};
  for (auto& window : windows_) {
    window->SetHoleRect(hole);
  }
  // 长截图抓取期间保持顶部悬浮条（只作「截图后进入决策态」的入口标识）；
  // 退出长截图回到决策态时由 SyncFloatBar 按"已有选区"重新隐藏
  const bool shownBefore = floatBarShown_;
  SyncFloatBar();
  if (longShot_ && shownBefore && floatBarShown_) {
    // 进长截图前刚抢过焦点，遮罩会压在悬浮条上面；状态没变也要重新压回去
    RaiseFloatBar();
  }
  RepaintAll();
}

void OverlayHost::Hide() {
  EndDrag();
  moveCandidate_ = false;
  movingSelection_ = false;
  resizing_ = false;
  resizeZone_ = SelectionZone::Outside;
  dragPhase_ = DragPhase::None;
  if (longShot_) {
    // 挖洞是窗口区域，收起时必须撤销，否则下次唤起会留下一个透明洞
    longShot_ = false;
    for (auto& window : windows_) {
      window->SetHoleRect(Rect{});
    }
  }
  if (floatBarReady_) {
    floatBar_.Hide();
  }
  floatBarShown_ = false;
  floatBarCaptureHidden_ = false;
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
