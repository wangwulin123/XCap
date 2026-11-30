#include "ui/OverlayHost.h"

#include "capture/MonitorManager.h"

namespace xcap {

OverlayHost::~OverlayHost() { Destroy(); }

void OverlayHost::Initialize(HINSTANCE instance, CaptureRouter* router) {
  instance_ = instance;
  router_ = router;
  monitors_ = EnumerateMonitors();
  CreateWindowsForMonitors();
}

void OverlayHost::CreateWindowsForMonitors() {
  for (const MonitorInfo& monitor : monitors_) {
    auto window = std::make_unique<OverlayWindow>();
    if (!window->Create(instance_, monitor)) {
      continue;
    }
    windows_.push_back(std::move(window));
  }
  ApplyCallbacks();
}

void OverlayHost::ApplyCallbacks() {
  for (auto& window : windows_) {
    window->SetOnDismiss([this]() {
      Hide();
      if (onDismiss_) {
        onDismiss_();
      }
    });
    window->SetOnPointer([this](UINT message, WPARAM wParam, Point physical) {
      if (onPointer_) {
        onPointer_(message, wParam, physical);
      }
    });
    window->SetSelection(selection_);
    window->SetDimAlpha(dimAlpha_);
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
  return allCaptured;
}

void OverlayHost::Hide() {
  for (auto& window : windows_) {
    window->Hide();
  }
  visible_ = false;
}

void OverlayHost::Destroy() {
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
