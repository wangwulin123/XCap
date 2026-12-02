// 托盘图标点击语义（C-69/C-71）：同一次点击的多条回调只算一次；再点一次才收起
#include "TrayToggle.h"
#include "TestRunner.h"

using xcap::DecideTrayClick;
using xcap::TrayClickAction;

TEST(tray_click_debounces_duplicate_callbacks) {
  // 一次物理点击会送来多条回调（相隔几毫秒）：只认第一条，否则菜单「弹出→立刻收起」
  EXPECT_TRUE(DecideTrayClick(false, 1000, 1000, 0) == TrayClickAction::Ignore);
  EXPECT_TRUE(DecideTrayClick(false, 1010, 1000, 0) == TrayClickAction::Ignore);
  EXPECT_TRUE(DecideTrayClick(true, 1200, 1000, 0) == TrayClickAction::Ignore);
  // 超过去重窗（250ms）才算新的一次点击
  EXPECT_TRUE(DecideTrayClick(false, 1300, 1000, 0) == TrayClickAction::Show);
}

TEST(tray_click_shows_then_hides_on_separate_clicks) {
  EXPECT_TRUE(DecideTrayClick(false, 5000, 0, 0) == TrayClickAction::Show);   // 首次点击：弹出
  EXPECT_TRUE(DecideTrayClick(true, 5400, 5000, 0) == TrayClickAction::Hide); // 再点一次：收起
}

TEST(tray_click_ignored_when_this_click_already_closed_menu) {
  // 菜单被这一下点击失焦收起：随后到达的图标消息不能把菜单再弹回来
  EXPECT_TRUE(DecideTrayClick(false, 5000, 0, 4950) == TrayClickAction::Ignore);
  // 过了 400ms 窗口就是新的一次点击
  EXPECT_TRUE(DecideTrayClick(false, 5400, 0, 4950) == TrayClickAction::Show);
}

TEST(tray_click_never_swallowed_on_clock_rollback) {
  // 时间戳在未来（时钟回拨）：不吞点击，宁可多弹一次也不要点了没反应
  EXPECT_TRUE(DecideTrayClick(false, 900, 1000, 0) == TrayClickAction::Show);
  EXPECT_TRUE(DecideTrayClick(false, 900, 0, 1000) == TrayClickAction::Show);
}
