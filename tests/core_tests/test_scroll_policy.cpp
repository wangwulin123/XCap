// 滚轮策略（T2.1c / C-75 / C-76）：滚轮后的短暂等待、补抓机会、delta 合并、抓帧节流（≤10 帧/秒）
// 时钟一律由调用方注入（毫秒），测试里不 Sleep。
#include "ScrollPolicy.h"
#include "TestRunner.h"

using xcap::ScrollGate;
using xcap::ScrollPolicy;

TEST(scroll_policy_captures_after_short_settle) {
  ScrollPolicy policy;  // 默认每次滚轮后等约一帧（16ms）
  ScrollGate gate;
  xcap::NoteWheel(gate, 120, 1000, policy);
  // 刚滚完 10ms：目标可能还没开始重绘，先别抓
  EXPECT_FALSE(xcap::ShouldCapture(gate, 1010, policy));
  EXPECT_TRUE(xcap::ShouldCapture(gate, 1020, policy));
  EXPECT_EQ(120, xcap::TakeCapture(gate, 1020));
  // 抓完还有补抓机会（目标重绘慢/平滑滚动），但同样受 100ms 节流
  EXPECT_FALSE(xcap::ShouldCapture(gate, 1080, policy));
  EXPECT_TRUE(xcap::ShouldCapture(gate, 1120, policy));
  EXPECT_EQ(0, xcap::TakeCapture(gate, 1120));  // 补抓没有新增量
}

TEST(scroll_policy_merges_rapid_wheel_deltas) {
  ScrollPolicy policy;
  ScrollGate gate;
  xcap::NoteWheel(gate, 120, 1000, policy);
  xcap::NoteWheel(gate, 120, 1040, policy);
  xcap::NoteWheel(gate, -120, 1080, policy);
  // 连续滚动期间也能抓：抓的时候把这一段的增量代数和取走（120+120-120=120）
  EXPECT_TRUE(xcap::ShouldCapture(gate, 1100, policy));
  EXPECT_EQ(120, xcap::TakeCapture(gate, 1100));
  // 停手后再滚一次，增量只算新的那部分
  xcap::NoteWheel(gate, 240, 1150, policy);
  EXPECT_TRUE(xcap::ShouldCapture(gate, 1260, policy));
  EXPECT_EQ(240, xcap::TakeCapture(gate, 1260));
}

TEST(scroll_policy_throttles_to_ten_frames_per_second) {
  ScrollPolicy policy;
  ScrollGate gate;
  xcap::NoteWheel(gate, 120, 1000, policy);
  EXPECT_EQ(120, xcap::TakeCapture(gate, 1020));
  // 距离上一帧不足 100ms：即使这次滚轮已经等够 settleMs，也不能再抓
  xcap::NoteWheel(gate, 120, 1040, policy);
  EXPECT_FALSE(xcap::ShouldCapture(gate, 1080, policy));
  EXPECT_TRUE(xcap::ShouldCapture(gate, 1120, policy));
  EXPECT_EQ(120, xcap::TakeCapture(gate, 1120));
  // 累加的高度按每次抓帧的增量计
  EXPECT_EQ(240, gate.capturedDelta);
}

// 连续滚动（用户一直不松手）时必须按节流持续抓帧：否则预览图与视口矩形整个滚动过程都不更新，
// 看起来就是"预览和截图区域没同步"（验收反馈 C-75）
TEST(scroll_policy_keeps_capturing_while_user_keeps_scrolling) {
  ScrollPolicy policy;
  ScrollGate gate;
  long long now = 0;
  int captures = 0;
  // 20 次滚轮、每次间隔 60ms（一直不停），期间每 10ms 检查一次（模拟 50ms 定时器）
  for (int i = 0; i < 20; ++i) {
    now += 50;
    xcap::NoteWheel(gate, 120, now, policy);
    for (int tick = 0; tick < 6; ++tick) {
      now += 10;
      if (xcap::ShouldCapture(gate, now, policy)) {
        xcap::TakeCapture(gate, now);
        ++captures;
      }
    }
  }
  // 约 1.7 秒的持续滚动里至少抓到 6 帧（≈4 帧/秒以上），而不是等到停手才抓 1 帧
  EXPECT_TRUE(captures >= 6);
}

// 抓早了（目标还没重绘就抓）也不能漏掉最后一段：补抓机会会用掉，直到内容动起来或预算耗尽；
// 预算有上限，避免在真的没有新内容时空转（C-76）
TEST(scroll_policy_retries_after_early_capture_until_budget) {
  ScrollPolicy policy;
  ScrollGate gate;
  xcap::NoteWheel(gate, 120, 1000, policy);
  ASSERT_TRUE(xcap::ShouldCapture(gate, 1040, policy));
  xcap::TakeCapture(gate, 1040);  // 这一帧抓到旧画面（调用方会判定无变化）
  long long now = 1040;
  int retries = 0;
  for (;;) {
    now += 100;
    if (!xcap::ShouldCapture(gate, now, policy)) {
      break;
    }
    xcap::TakeCapture(gate, now);
    if (++retries > 20) {
      break;
    }
  }
  EXPECT_TRUE(retries >= 3);                    // 补抓几次，覆盖"重绘慢"的目标
  EXPECT_TRUE(retries <= policy.settleCaptures);  // 但必须有上限，不能一直空转
}

TEST(scroll_policy_reset_drops_pending_delta) {
  ScrollGate gate;
  xcap::NoteWheel(gate, 240, 1000);
  xcap::ResetScrollGate(gate);
  EXPECT_FALSE(xcap::ShouldCapture(gate, 2000, ScrollPolicy{}));
  EXPECT_EQ(0, xcap::TakeCapture(gate, 2000));
}

TEST(scroll_policy_marks_capture_tick_even_without_pending) {
  // 首帧由调用方直接抓取（进入 CapLong 立即抓一帧），策略只负责后续滚轮
  ScrollGate gate;
  xcap::MarkCaptured(gate, 5000);
  xcap::NoteWheel(gate, 120, 5050);
  EXPECT_FALSE(xcap::ShouldCapture(gate, 5060, ScrollPolicy{}));   // 滚轮后还没等够 settleMs
  EXPECT_FALSE(xcap::ShouldCapture(gate, 5095, ScrollPolicy{}));   // 距首帧不足 100ms
  EXPECT_TRUE(xcap::ShouldCapture(gate, 5100, ScrollPolicy{}));
}
