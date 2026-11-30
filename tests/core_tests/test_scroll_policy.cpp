// 滚轮策略（T2.1c）：去抖、delta 合并、抓帧节流（≤10 帧/秒）
// 时钟一律由调用方注入（毫秒），测试里不 Sleep。
#include "ScrollPolicy.h"
#include "TestRunner.h"

using xcap::ScrollGate;
using xcap::ScrollPolicy;

TEST(scroll_policy_captures_only_after_debounce) {
  ScrollPolicy policy;  // 默认 100ms 去抖
  ScrollGate gate;
  xcap::NoteWheel(gate, 120, 1000);
  // 滚动过程中（<100ms）不抓帧：目标可能还在重绘
  EXPECT_FALSE(xcap::ShouldCapture(gate, 1050, policy));
  EXPECT_TRUE(xcap::ShouldCapture(gate, 1100, policy));
  EXPECT_EQ(120, xcap::TakeCapture(gate, 1100));
  // 取出后没有待处理增量
  EXPECT_FALSE(xcap::ShouldCapture(gate, 1200, policy));
}

TEST(scroll_policy_merges_rapid_wheel_deltas) {
  ScrollPolicy policy;
  ScrollGate gate;
  xcap::NoteWheel(gate, 120, 1000);
  xcap::NoteWheel(gate, 120, 1040);
  xcap::NoteWheel(gate, -120, 1080);
  // 快速连滚只算一次抓帧，增量按代数和合并（120+120-120=120）
  EXPECT_TRUE(xcap::ShouldCapture(gate, 1180, policy));
  EXPECT_EQ(120, xcap::TakeCapture(gate, 1180));
}

TEST(scroll_policy_throttles_to_ten_frames_per_second) {
  ScrollPolicy policy;
  ScrollGate gate;
  xcap::NoteWheel(gate, 120, 1000);
  EXPECT_EQ(120, xcap::TakeCapture(gate, 1100));
  // 距离上一帧不足 100ms：即使去抖时间已到，也不能再抓
  xcap::NoteWheel(gate, 120, 1120);
  EXPECT_FALSE(xcap::ShouldCapture(gate, 1180, policy));
  EXPECT_TRUE(xcap::ShouldCapture(gate, 1225, policy));
  EXPECT_EQ(120, xcap::TakeCapture(gate, 1225));
  // 累加的高度按每次抓帧的增量计
  EXPECT_EQ(240, gate.capturedDelta);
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
  EXPECT_FALSE(xcap::ShouldCapture(gate, 5100, ScrollPolicy{}));
  EXPECT_TRUE(xcap::ShouldCapture(gate, 5150, ScrollPolicy{}));
}
