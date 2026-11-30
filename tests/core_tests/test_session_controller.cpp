// 会话状态机：表驱动迁移（实施计划 §4.2）
#include "TestRunner.h"
#include "SessionController.h"
#include "session.h"

using xcap::SessionController;
using xcap::SessionEvent;
using xcap::SessionState;

TEST(session_transitions_follow_contract_table) {
  // §4.2 逐行：唤起 → 悬停 → 按下 → 松开 → 决策 → 长截图 → 滚轮
  EXPECT_TRUE(xcap::NextState(SessionState::Idle, SessionEvent::Activate) ==
              SessionState::Overlay);
  EXPECT_TRUE(xcap::NextState(SessionState::Overlay, SessionEvent::HoverMove) ==
              SessionState::HoverSelect);
  EXPECT_TRUE(xcap::NextState(SessionState::HoverSelect, SessionEvent::HoverMove) ==
              SessionState::HoverSelect);
  EXPECT_TRUE(xcap::NextState(SessionState::Overlay, SessionEvent::PrimaryDown) ==
              SessionState::Selecting);
  EXPECT_TRUE(xcap::NextState(SessionState::HoverSelect, SessionEvent::PrimaryDown) ==
              SessionState::Selecting);
  EXPECT_TRUE(xcap::NextState(SessionState::Selecting, SessionEvent::PrimaryUpLarge) ==
              SessionState::Decision);
  EXPECT_TRUE(xcap::NextState(SessionState::Selecting, SessionEvent::PrimaryUpTiny) ==
              SessionState::Overlay);
  EXPECT_TRUE(xcap::NextState(SessionState::Overlay, SessionEvent::ClickNoDrag) ==
              SessionState::Decision);
  EXPECT_TRUE(xcap::NextState(SessionState::HoverSelect, SessionEvent::ClickNoDrag) ==
              SessionState::Decision);
  EXPECT_TRUE(xcap::NextState(SessionState::Overlay, SessionEvent::LongShotRequest) ==
              SessionState::ScrollSelect);
  EXPECT_TRUE(xcap::NextState(SessionState::ScrollSelect, SessionEvent::ScrollSelectDone) ==
              SessionState::CapLong);
  EXPECT_TRUE(xcap::NextState(SessionState::Decision, SessionEvent::DecideLongShot) ==
              SessionState::CapLong);
  EXPECT_TRUE(xcap::NextState(SessionState::CapLong, SessionEvent::WheelScroll) ==
              SessionState::Scrolling);
  EXPECT_TRUE(xcap::NextState(SessionState::Scrolling, SessionEvent::WheelScroll) ==
              SessionState::Scrolling);
  EXPECT_TRUE(xcap::NextState(SessionState::CapLong, SessionEvent::SwitchToNormalShot) ==
              SessionState::Decision);
  EXPECT_TRUE(xcap::NextState(SessionState::Scrolling, SessionEvent::SwitchToNormalShot) ==
              SessionState::Decision);
}

TEST(session_confirm_and_cancel_end_the_session) {
  // Enter 在决策/长截图三态都等价「确认」→ 回待机
  EXPECT_TRUE(xcap::NextState(SessionState::Decision, SessionEvent::ConfirmEnter) ==
              SessionState::Idle);
  EXPECT_TRUE(xcap::NextState(SessionState::CapLong, SessionEvent::ConfirmEnter) ==
              SessionState::Idle);
  EXPECT_TRUE(xcap::NextState(SessionState::Scrolling, SessionEvent::ConfirmEnter) ==
              SessionState::Idle);

  // Esc/右键/取消：任意截图态回待机
  const SessionState active[] = {SessionState::Overlay,  SessionState::HoverSelect,
                                 SessionState::Selecting, SessionState::Decision,
                                 SessionState::ScrollSelect, SessionState::CapLong,
                                 SessionState::Scrolling};
  for (const SessionState from : active) {
    EXPECT_TRUE(xcap::NextState(from, SessionEvent::Cancel) == SessionState::Idle);
  }
  // 待机下取消是非法事件：保持原态
  EXPECT_TRUE(xcap::NextState(SessionState::Idle, SessionEvent::Cancel) == SessionState::Idle);
}

TEST(session_illegal_events_keep_state) {
  // §4.2 最后一行：Overlay/HoverSelect/Selecting 下 Enter 无效
  EXPECT_TRUE(xcap::NextState(SessionState::Overlay, SessionEvent::ConfirmEnter) ==
              SessionState::Overlay);
  EXPECT_TRUE(xcap::NextState(SessionState::HoverSelect, SessionEvent::ConfirmEnter) ==
              SessionState::HoverSelect);
  EXPECT_TRUE(xcap::NextState(SessionState::Selecting, SessionEvent::ConfirmEnter) ==
              SessionState::Selecting);

  // 其它明显非法组合
  EXPECT_TRUE(xcap::NextState(SessionState::Idle, SessionEvent::HoverMove) == SessionState::Idle);
  EXPECT_TRUE(xcap::NextState(SessionState::Idle, SessionEvent::PrimaryDown) ==
              SessionState::Idle);
  EXPECT_TRUE(xcap::NextState(SessionState::Decision, SessionEvent::HoverMove) ==
              SessionState::Decision);
  EXPECT_TRUE(xcap::NextState(SessionState::Scrolling, SessionEvent::Activate) ==
              SessionState::Scrolling);
}

TEST(session_controller_dispatches_and_tracks_state) {
  SessionController controller;
  EXPECT_TRUE(controller.state() == SessionState::Idle);

  // 合法事件：返回 true 并改状态
  EXPECT_TRUE(controller.Dispatch(SessionEvent::Activate));
  EXPECT_TRUE(controller.state() == SessionState::Overlay);

  // 非法事件：返回 false 且状态不变
  EXPECT_FALSE(controller.Dispatch(SessionEvent::Activate));
  EXPECT_TRUE(controller.state() == SessionState::Overlay);

  EXPECT_TRUE(controller.Dispatch(SessionEvent::HoverMove));
  EXPECT_TRUE(controller.Dispatch(SessionEvent::PrimaryDown));
  EXPECT_TRUE(controller.Dispatch(SessionEvent::PrimaryUpLarge));
  EXPECT_TRUE(controller.state() == SessionState::Decision);

  EXPECT_TRUE(controller.Dispatch(SessionEvent::ConfirmEnter));
  EXPECT_TRUE(controller.state() == SessionState::Idle);
}

TEST(session_controller_can_use_injected_table) {
  std::vector<xcap::Transition> table = {
      xcap::Transition{SessionState::Idle, SessionEvent::Activate, SessionState::Decision}};
  SessionController controller(table);
  EXPECT_TRUE(controller.Dispatch(SessionEvent::Activate));
  EXPECT_TRUE(controller.state() == SessionState::Decision);
  // 表里没有的事件不会被接受
  EXPECT_FALSE(controller.Dispatch(SessionEvent::Cancel));
  EXPECT_TRUE(controller.state() == SessionState::Decision);
}

TEST(session_event_names_are_stable) {
  EXPECT_EQ(std::string("Activate"), std::string(xcap::SessionEventName(SessionEvent::Activate)));
  EXPECT_EQ(std::string("PrimaryDown"),
            std::string(xcap::SessionEventName(SessionEvent::PrimaryDown)));
  EXPECT_EQ(std::string("Cancel"), std::string(xcap::SessionEventName(SessionEvent::Cancel)));
}

TEST(session_key_gating_covers_all_states) {
  using xcap::SessionKey;
  const SessionState all[] = {SessionState::Idle,     SessionState::Overlay,
                              SessionState::HoverSelect, SessionState::Selecting,
                              SessionState::Decision, SessionState::ScrollSelect,
                              SessionState::CapLong,  SessionState::Scrolling};

  for (const SessionState state : all) {
    // Enter 只在决策/长截图三态有效
    const bool enterExpected = state == SessionState::Decision || state == SessionState::CapLong ||
                               state == SessionState::Scrolling;
    EXPECT_EQ(enterExpected, xcap::KeyAllowed(state, SessionKey::Enter));
    // Esc / 右键：除待机外都有效
    const bool cancelExpected = state != SessionState::Idle;
    EXPECT_EQ(cancelExpected, xcap::KeyAllowed(state, SessionKey::Esc));
    EXPECT_EQ(cancelExpected, xcap::KeyAllowed(state, SessionKey::RightClick));
    // Ctrl+S 只在决策态有效（保存）
    EXPECT_EQ(state == SessionState::Decision, xcap::KeyAllowed(state, SessionKey::CtrlS));
  }
}

TEST(session_controller_gates_keys_by_state) {
  using xcap::SessionKey;
  SessionController controller;
  controller.Dispatch(SessionEvent::Activate);  // Overlay

  // Overlay 下 Enter 不改状态
  EXPECT_FALSE(controller.DispatchKey(SessionKey::Enter));
  EXPECT_TRUE(controller.state() == SessionState::Overlay);

  controller.Dispatch(SessionEvent::HoverMove);
  controller.Dispatch(SessionEvent::PrimaryDown);  // Selecting
  EXPECT_FALSE(controller.DispatchKey(SessionKey::Enter));
  EXPECT_TRUE(controller.state() == SessionState::Selecting);

  controller.Dispatch(SessionEvent::PrimaryUpLarge);  // Decision
  EXPECT_TRUE(controller.DispatchKey(SessionKey::Enter));
  EXPECT_TRUE(controller.state() == SessionState::Idle);
}

TEST(session_ctrl_s_saves_without_leaving_decision) {
  SessionController controller;
  controller.Dispatch(SessionEvent::Activate);
  controller.Dispatch(SessionEvent::PrimaryDown);
  controller.Dispatch(SessionEvent::PrimaryUpLarge);
  ASSERT_TRUE(controller.state() == SessionState::Decision);

  // 保存不结束会话：仍然停在决策态，可继续复制或进长截图
  EXPECT_TRUE(controller.DispatchKey(xcap::SessionKey::CtrlS));
  EXPECT_TRUE(controller.state() == SessionState::Decision);

  // 待机下 Ctrl+S 无效
  controller.Dispatch(SessionEvent::Cancel);
  EXPECT_TRUE(controller.state() == SessionState::Idle);
  EXPECT_FALSE(controller.DispatchKey(xcap::SessionKey::CtrlS));
}

TEST(session_end_releases_captured_resources) {
  SessionController controller;
  controller.Dispatch(SessionEvent::Activate);
  controller.Dispatch(SessionEvent::PrimaryDown);
  controller.Dispatch(SessionEvent::PrimaryUpLarge);
  ASSERT_TRUE(controller.state() == SessionState::Decision);

  // 会话中的典型残留：选区、锚定屏、单图位图、长截图缓存
  controller.session().selectionPhysical = xcap::Rect{10, 20, 300, 200};
  controller.session().anchorMonitorId = 1;
  controller.session().guideShownOnce = true;
  controller.session().scroll = std::make_unique<xcap::ScrollSession>();
  controller.session().scroll->frameCount = 5;
  controller.session().scroll->totalHeight = 4800;
  controller.SetSingleShot(2, 2, {0xFF112233u, 0xFF445566u, 0xFF778899u, 0xFFAABBCCu});
  ASSERT_TRUE(controller.HasSingleShot());

  controller.EndSession();

  EXPECT_TRUE(controller.state() == SessionState::Idle);
  EXPECT_TRUE(controller.session().selectionPhysical.Empty());
  EXPECT_EQ(-1, controller.session().anchorMonitorId);
  EXPECT_FALSE(controller.session().guideShownOnce);
  EXPECT_TRUE(controller.session().scroll == nullptr);
  EXPECT_FALSE(controller.HasSingleShot());
  EXPECT_TRUE(controller.singleShot().empty());
  EXPECT_EQ(0, controller.singleShotWidth());
  EXPECT_EQ(0, controller.singleShotHeight());
}

TEST(session_dispatch_to_idle_also_releases_resources) {
  SessionController controller;
  controller.Dispatch(SessionEvent::Activate);
  controller.Dispatch(SessionEvent::PrimaryDown);
  controller.Dispatch(SessionEvent::PrimaryUpLarge);
  controller.session().selectionPhysical = xcap::Rect{0, 0, 100, 100};
  controller.SetSingleShot(1, 1, {0xFF000000u});

  // Enter＝确认：迁移到 Idle 的同时必须把截图资源一起释放
  ASSERT_TRUE(controller.DispatchKey(xcap::SessionKey::Enter));
  EXPECT_TRUE(controller.state() == SessionState::Idle);
  EXPECT_TRUE(controller.session().selectionPhysical.Empty());
  EXPECT_FALSE(controller.HasSingleShot());
  EXPECT_TRUE(controller.session().scroll == nullptr);
}

TEST(session_right_click_cancels_any_active_state) {
  SessionController controller;
  controller.Dispatch(SessionEvent::Activate);  // Overlay
  EXPECT_TRUE(controller.DispatchKey(xcap::SessionKey::RightClick));
  EXPECT_TRUE(controller.state() == SessionState::Idle);
  // 待机下右键无效
  EXPECT_FALSE(controller.DispatchKey(xcap::SessionKey::RightClick));
}
