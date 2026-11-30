#include "TestRunner.h"
#include "capture/DpiHelper.h"
#include "capture/MonitorManager.h"

#include <string>
#include <vector>

using xcap::MonitorInfo;
using xcap::Point;
using xcap::Rect;

namespace {

MonitorInfo MakeMonitor(int x, int y, int w, int h, float scale, bool primary, int id) {
  MonitorInfo monitor;
  monitor.physicalBounds = Rect{x, y, w, h};
  monitor.physicalWork = Rect{x, y, w, h - 48};
  monitor.scale = scale;
  monitor.primary = primary;
  monitor.id = id;
  return monitor;
}

}  // namespace

TEST(dpi_roundtrip_is_lossless_at_common_scales) {
  // 150% 主屏：物理 (450, 300) ↔ DIP (300, 200)
  const MonitorInfo monitor = MakeMonitor(0, 0, 3440, 1440, 1.5f, true, 1);
  const xcap::PointF dip = xcap::PhysicalToDip(Point{450, 300}, monitor);
  EXPECT_NEAR(300.0f, dip.x, 0.0001f);
  EXPECT_NEAR(200.0f, dip.y, 0.0001f);

  const Point back = xcap::DipToPhysical(dip, monitor);
  EXPECT_EQ(450, back.x);
  EXPECT_EQ(300, back.y);
}

TEST(dpi_conversion_handles_125_and_200_percent) {
  const MonitorInfo m125 = MakeMonitor(0, 0, 2400, 1350, 1.25f, true, 1);
  const xcap::PointF dip125 = xcap::PhysicalToDip(Point{100, 100}, m125);
  EXPECT_NEAR(80.0f, dip125.x, 0.0001f);
  EXPECT_EQ(100, xcap::DipToPhysical(dip125, m125).x);

  const MonitorInfo m200 = MakeMonitor(0, 0, 3840, 2160, 2.0f, true, 1);
  const xcap::PointF dip200 = xcap::PhysicalToDip(Point{300, 400}, m200);
  EXPECT_NEAR(150.0f, dip200.x, 0.0001f);
  EXPECT_NEAR(200.0f, dip200.y, 0.0001f);
  EXPECT_EQ(300, xcap::DipToPhysical(dip200, m200).x);
}

TEST(dpi_conversion_uses_monitor_origin_for_secondary_screen) {
  // 副屏在主屏左上（负坐标），换算必须以该屏原点为基准
  const MonitorInfo secondary = MakeMonitor(-1920, -200, 1920, 1080, 1.25f, false, 2);
  const xcap::PointF dip = xcap::PhysicalToDip(Point{-1920, -200}, secondary);
  EXPECT_NEAR(0.0f, dip.x, 0.0001f);
  EXPECT_NEAR(0.0f, dip.y, 0.0001f);

  const Point center = xcap::DipToPhysical(xcap::PointF{400.0f, 300.0f}, secondary);
  EXPECT_EQ(-1920 + 500, center.x);
  EXPECT_EQ(-200 + 375, center.y);
}

TEST(dpi_primary_not_at_origin) {
  const MonitorInfo primary = MakeMonitor(1920, 0, 2560, 1440, 1.25f, true, 1);
  const Point point = xcap::DipToPhysical(xcap::PointF{0.0f, 0.0f}, primary);
  EXPECT_EQ(1920, point.x);
  EXPECT_EQ(0, point.y);
}

TEST(anchor_monitor_picks_largest_intersection) {
  const std::vector<MonitorInfo> monitors = {
      MakeMonitor(0, 0, 1920, 1080, 1.0f, true, 1),
      MakeMonitor(1920, 0, 2560, 1440, 1.5f, false, 2),
  };
  // 大部分落在第二块屏
  const Rect selection{1700, 100, 800, 600};
  EXPECT_EQ(1, xcap::AnchorMonitorIndex(monitors, selection, 0));
  // 大部分落在第一块屏
  const Rect selection2{1500, 100, 400, 300};
  EXPECT_EQ(0, xcap::AnchorMonitorIndex(monitors, selection2, 0));
}

TEST(anchor_monitor_tie_prefers_start_monitor) {
  const std::vector<MonitorInfo> monitors = {
      MakeMonitor(0, 0, 1000, 1000, 1.0f, true, 1),
      MakeMonitor(1000, 0, 1000, 1000, 1.5f, false, 2),
  };
  // 左右各 500 宽，交集面积相同 → 取起始屏（从第二块屏开始拖）
  const Rect selection{500, 100, 1000, 200};
  EXPECT_EQ(1, xcap::AnchorMonitorIndex(monitors, selection, 1));
  EXPECT_EQ(0, xcap::AnchorMonitorIndex(monitors, selection, 0));
}

TEST(anchor_monitor_without_intersection_keeps_start) {
  const std::vector<MonitorInfo> monitors = {
      MakeMonitor(0, 0, 1000, 1000, 1.0f, true, 1),
      MakeMonitor(1000, 0, 1000, 1000, 1.5f, false, 2),
  };
  const Rect outside{5000, 5000, 100, 100};
  EXPECT_EQ(0, xcap::AnchorMonitorIndex(monitors, outside, 0));
  EXPECT_EQ(-1, xcap::AnchorMonitorIndex({}, outside, 0));
}

TEST(monitor_enumeration_returns_real_displays) {
  const std::vector<MonitorInfo> monitors = xcap::EnumerateMonitors();
  ASSERT_TRUE(!monitors.empty());
  bool hasPrimary = false;
  for (const MonitorInfo& monitor : monitors) {
    EXPECT_TRUE(monitor.physicalBounds.w > 0);
    EXPECT_TRUE(monitor.physicalBounds.h > 0);
    EXPECT_TRUE(monitor.scale > 0.5f);
    // 工作区必须在屏幕范围内
    EXPECT_TRUE(monitor.physicalWork.w <= monitor.physicalBounds.w);
    EXPECT_TRUE(monitor.physicalWork.h <= monitor.physicalBounds.h);
    if (monitor.primary) {
      hasPrimary = true;
    }
  }
  EXPECT_TRUE(hasPrimary);
}

TEST(virtual_desktop_bounds_cover_all_monitors) {
  const std::vector<MonitorInfo> monitors = xcap::EnumerateMonitors();
  ASSERT_TRUE(!monitors.empty());
  const Rect virtualDesktop = xcap::VirtualDesktopBounds(monitors);
  for (const MonitorInfo& monitor : monitors) {
    EXPECT_TRUE(virtualDesktop.Contains(Point{monitor.physicalBounds.x, monitor.physicalBounds.y}));
  }
  EXPECT_TRUE(virtualDesktop.w >= monitors[0].physicalBounds.w);
}
