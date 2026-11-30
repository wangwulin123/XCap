// 遮罩宿主：每块显示器一个遮罩窗，负责抓快照、显示/隐藏、显示器热插拔重建（实施计划 T1.1c）
#pragma once

#include <windows.h>

#include <functional>
#include <memory>
#include <vector>

#include "capture/CaptureRouter.h"
#include "session.h"
#include "ui/D2DRenderer.h"
#include "ui/FloatBar.h"
#include "ui/OverlayWindow.h"

namespace xcap {

class OverlayHost {
 public:
  OverlayHost() = default;
  ~OverlayHost();

  OverlayHost(const OverlayHost&) = delete;
  OverlayHost& operator=(const OverlayHost&) = delete;

  void Initialize(HINSTANCE instance, CaptureRouter* router);
  // 悬浮条由宿主统一管理：遮罩显示时出现在锚定屏顶部
  bool InitializeFloatBar(const std::wstring& hotkeyText);
  FloatBar* floatBar() { return floatBarReady_ ? &floatBar_ : nullptr; }

  // 抓取每屏快照并显示遮罩；返回是否全部成功
  bool Show();
  void Hide();
  void Destroy();

  bool IsVisible() const { return visible_; }
  size_t windowCount() const { return windows_.size(); }
  OverlayWindow* windowAt(size_t index);

  // 显示器变化（插拔/分辨率变更）后重建
  void Rebuild();

  void SetOnDismiss(std::function<void()> callback) { onDismiss_ = std::move(callback); }
  void SetOnPointer(std::function<void(UINT, WPARAM, Point)> callback) { onPointer_ = std::move(callback); }

  // 选区（虚拟桌面物理坐标），同步到各屏遮罩
  void SetSelection(const Rect& selection);
  const Rect& selection() const { return selection_; }

  void SetDimAlpha(float alpha);
  void RepaintAll();

  const std::vector<MonitorInfo>& monitors() const { return monitors_; }

 private:
  void CreateWindowsForMonitors();
  void ApplyCallbacks();
  const MonitorInfo& PrimaryOrFirstMonitor() const;

  HINSTANCE instance_ = nullptr;
  CaptureRouter* router_ = nullptr;
  std::vector<std::unique_ptr<OverlayWindow>> windows_;
  std::vector<MonitorInfo> monitors_;
  Rect selection_;
  bool visible_ = false;
  float dimAlpha_ = 0.f;
  std::function<void()> onDismiss_;
  std::function<void(UINT, WPARAM, Point)> onPointer_;
  D2DRenderer renderer_;
  FloatBar floatBar_;
  bool floatBarReady_ = false;
};

}  // namespace xcap

