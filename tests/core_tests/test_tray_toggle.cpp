// 托盘图标点击语义（C-69）：菜单可见时点击收起；菜单刚因这次点击失焦收起时不再重新弹出
#include "TrayToggle.h"
#include "TestRunner.h"

TEST(tray_click_hides_when_menu_is_visible) {
  // 菜单还开着：点图标就是「关」
  EXPECT_TRUE(xcap::TrayClickHidesMenu(true, 0, 0, xcap::kTrayToggleGuardMs));
  EXPECT_TRUE(xcap::TrayClickHidesMenu(true, 5000, 0, xcap::kTrayToggleGuardMs));
  EXPECT_TRUE(xcap::TrayClickHidesMenu(true, 5000, 4999, xcap::kTrayToggleGuardMs));
}

TEST(tray_click_reopens_when_menu_is_long_gone) {
  // 菜单早就收起了（例如点过桌面）：这次点击是正常「开」
  EXPECT_FALSE(xcap::TrayClickHidesMenu(false, 0, 0, xcap::kTrayToggleGuardMs));
  EXPECT_FALSE(xcap::TrayClickHidesMenu(false, 5000, 1000, xcap::kTrayToggleGuardMs));
}

TEST(tray_click_swallows_reopen_after_this_click_dismissed_menu) {
  // 失焦收起与本消息相差几毫秒：净效果仍是「关」，不能再弹出来
  EXPECT_TRUE(xcap::TrayClickHidesMenu(false, 1005, 1000, xcap::kTrayToggleGuardMs));
  EXPECT_TRUE(xcap::TrayClickHidesMenu(false, 1400, 1000, xcap::kTrayToggleGuardMs));  // 窗口边界
  EXPECT_FALSE(xcap::TrayClickHidesMenu(false, 1401, 1000, xcap::kTrayToggleGuardMs));  // 窗口之外
}

TEST(tray_click_never_swallows_on_clock_rollback) {
  // 时间戳在未来（时钟回拨）：不吞点击，宁可多弹一次也不要点了没反应
  EXPECT_FALSE(xcap::TrayClickHidesMenu(false, 900, 1000, xcap::kTrayToggleGuardMs));
}
