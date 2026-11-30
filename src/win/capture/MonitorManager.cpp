#include "capture/MonitorManager.h"

#include <windows.h>
#include <shellscalingapi.h>

namespace xcap {
namespace {

BOOL CALLBACK MonitorEnumProc(HMONITOR handle, HDC, LPRECT, LPARAM context) {
  auto* monitors = reinterpret_cast<std::vector<MonitorInfo>*>(context);

  MONITORINFOEXW info{};
  info.cbSize = sizeof(info);
  if (!::GetMonitorInfoW(handle, &info)) {
    return TRUE;
  }

  MonitorInfo monitor;
  monitor.physicalBounds = Rect{info.rcMonitor.left, info.rcMonitor.top,
                                info.rcMonitor.right - info.rcMonitor.left,
                                info.rcMonitor.bottom - info.rcMonitor.top};
  monitor.physicalWork = Rect{info.rcWork.left, info.rcWork.top, info.rcWork.right - info.rcWork.left,
                              info.rcWork.bottom - info.rcWork.top};
  monitor.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
  monitor.id = static_cast<int>(reinterpret_cast<intptr_t>(handle));

  // 每显示器 DPI：必须在 PerMonitorV2 进程里取，否则会拿到系统 DPI
  UINT dpiX = 96;
  UINT dpiY = 96;
  if (SUCCEEDED(::GetDpiForMonitor(handle, MDT_EFFECTIVE_DPI, &dpiX, &dpiY))) {
    monitor.scale = dpiY > 0 ? static_cast<float>(dpiY) / 96.f : 1.f;
  } else {
    monitor.scale = 1.f;
  }

  monitors->push_back(monitor);
  return TRUE;
}

}  // namespace

std::vector<MonitorInfo> EnumerateMonitors() {
  std::vector<MonitorInfo> monitors;
  ::EnumDisplayMonitors(nullptr, nullptr, MonitorEnumProc, reinterpret_cast<LPARAM>(&monitors));
  return monitors;
}

Rect VirtualDesktopBounds(const std::vector<MonitorInfo>& monitors) {
  Rect bounds{};
  for (const MonitorInfo& monitor : monitors) {
    bounds = bounds.Union(monitor.physicalBounds);
  }
  return bounds;
}

int AnchorMonitorIndex(const std::vector<MonitorInfo>& monitors, const Rect& selection, int startIndex) {
  if (monitors.empty()) {
    return -1;
  }
  const int count = static_cast<int>(monitors.size());
  const int start = (startIndex >= 0 && startIndex < count) ? startIndex : 0;

  int bestIndex = start;
  int64_t bestArea = -1;
  for (int offset = 0; offset < count; ++offset) {
    // 从起始屏开始遍历，保证"面积并列时取起始屏"
    const int index = (start + offset) % count;
    const int64_t area = monitors[static_cast<size_t>(index)].physicalBounds.Intersect(selection).Area();
    if (area > bestArea) {
      bestArea = area;
      bestIndex = index;
    }
  }
  return bestIndex;
}

const MonitorInfo* FindMonitorById(const std::vector<MonitorInfo>& monitors, int id) {
  for (const MonitorInfo& monitor : monitors) {
    if (monitor.id == id) {
      return &monitor;
    }
  }
  return nullptr;
}

}  // namespace xcap
