#include "TestRunner.h"
#include "session.h"

using xcap::MonitorInfo;
using xcap::Rect;
using xcap::SessionState;

TEST(session_state_names_are_stable) {
  // 测试通道与日志依赖这些名字，改动会破坏 E2E 断言
  EXPECT_EQ(std::string("Idle"), std::string(xcap::SessionStateName(SessionState::Idle)));
  EXPECT_EQ(std::string("Overlay"), std::string(xcap::SessionStateName(SessionState::Overlay)));
  EXPECT_EQ(std::string("Decision"), std::string(xcap::SessionStateName(SessionState::Decision)));
  EXPECT_EQ(std::string("CapLong"), std::string(xcap::SessionStateName(SessionState::CapLong)));
  EXPECT_EQ(std::string("Scrolling"), std::string(xcap::SessionStateName(SessionState::Scrolling)));
}

TEST(session_default_state_is_idle) {
  xcap::Session session;
  EXPECT_TRUE(session.state == SessionState::Idle);
  EXPECT_TRUE(session.selectionPhysical.Empty());
  EXPECT_EQ(-1, session.anchorMonitorId);
  EXPECT_TRUE(session.scroll == nullptr);
}

TEST(monitor_info_defaults) {
  MonitorInfo monitor;
  monitor.physicalBounds = Rect{0, 0, 3440, 1440};
  monitor.physicalWork = Rect{0, 0, 3440, 1392};
  monitor.scale = 1.5f;
  monitor.primary = true;
  EXPECT_EQ(3440, monitor.physicalBounds.w);
  EXPECT_EQ(1392, monitor.physicalWork.h);
  EXPECT_NEAR(1.5f, monitor.scale, 0.001f);
  EXPECT_TRUE(monitor.primary);
}
