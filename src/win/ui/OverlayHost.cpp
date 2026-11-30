#include "ui/OverlayHost.h"

#include "capture/MonitorManager.h"

namespace xcap {

OverlayHost::~OverlayHost() { Destroy(); }

void OverlayHost::Initialize(HINSTANCE instance, CaptureRouter* router) {
  instance_ = instance;
  router_ = router;
  chromeRenderer_.Initialize(D2D1_ALPHA_MODE_IGNORE);
  monitors_ = EnumerateMonitors();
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
    raw->SetSelection(selection_);
    raw->SetDimAlpha(dimAlpha_);
  }
}

namespace {

// 误触阈值：小于该边长的拖拽视为点击，静默退回悬停态（原型 4px）
constexpr int kMinDragPx = 4;

}  // namespace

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
      // 拖拽态：清空旧选区、压暗加深、收起悬浮条
      SetSelection(Rect{});
      SetDimAlpha(tok::kDimAlphaDrag);
      if (floatBarReady_) {
        floatBar_.Hide();
      }
      RepaintAll();
      break;
    case WM_MOUSEMOVE:
      if (dragPhase_ != DragPhase::Dragging) {
        break;
      }
      SetSelection(SelectionFromDrag(physical));
      if (onSelectionChanged_) {
        onSelectionChanged_(selection_);
      }
      break;
    case WM_LBUTTONUP: {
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
        if (floatBarReady_ && !monitors_.empty()) {
          floatBar_.Show(PrimaryOrFirstMonitor());
        }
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
  for (size_t i = 0; i < windows_.size() && i < monitors_.size(); ++i) {
    const Result<CapturedScreen> captured = router_->capture().CaptureScreen(monitors_[i].physicalBounds);
    if (captured.IsOk()) {
      windows_[i]->SetSnapshot(captured.value().bitmap);
    } else {
      allCaptured = false;
    }
    windows_[i]->SetDimAlpha(dimAlpha_);
    windows_[i]->SetSelection(selection_);
    windows_[i]->Show();
  }
  visible_ = true;
  // 悬浮条：出现在主屏（或首块屏）顶部居中
  if (floatBarReady_ && !monitors_.empty()) {
    const MonitorInfo& anchor = PrimaryOrFirstMonitor();
    floatBar_.Show(anchor);
  }
  return allCaptured;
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

const MonitorInfo& OverlayHost::PrimaryOrFirstMonitor() const {  for (const MonitorInfo& monitor : monitors_) {
    if (monitor.primary) {
      return monitor;
    }
  }
  return monitors_.front();
}

void OverlayHost::Hide() {
  EndDrag();
  dragPhase_ = DragPhase::None;
  if (floatBarReady_) {
    floatBar_.Hide();
  }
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
