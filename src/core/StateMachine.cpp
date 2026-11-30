// 迁移表：逐条对应实施计划 §4.2 的状态机契约
#include "SessionController.h"

namespace xcap {

const std::vector<Transition>& DefaultTransitions() {
  static const std::vector<Transition> kTable = {
      {SessionState::Idle, SessionEvent::Activate, SessionState::Overlay},
      {SessionState::Overlay, SessionEvent::HoverMove, SessionState::HoverSelect},
      {SessionState::HoverSelect, SessionEvent::HoverMove, SessionState::HoverSelect},
      {SessionState::Overlay, SessionEvent::PrimaryDown, SessionState::Selecting},
      {SessionState::HoverSelect, SessionEvent::PrimaryDown, SessionState::Selecting},
      {SessionState::Selecting, SessionEvent::PrimaryUpLarge, SessionState::Decision},
      {SessionState::Selecting, SessionEvent::PrimaryUpTiny, SessionState::Overlay},
      {SessionState::Overlay, SessionEvent::ClickNoDrag, SessionState::Decision},
      {SessionState::HoverSelect, SessionEvent::ClickNoDrag, SessionState::Decision},
      {SessionState::Overlay, SessionEvent::LongShotRequest, SessionState::ScrollSelect},
      {SessionState::ScrollSelect, SessionEvent::ScrollSelectDone, SessionState::CapLong},
      {SessionState::Decision, SessionEvent::DecideLongShot, SessionState::CapLong},
      {SessionState::CapLong, SessionEvent::WheelScroll, SessionState::Scrolling},
      {SessionState::Scrolling, SessionEvent::WheelScroll, SessionState::Scrolling},
      {SessionState::CapLong, SessionEvent::SwitchToNormalShot, SessionState::Decision},
      {SessionState::Scrolling, SessionEvent::SwitchToNormalShot, SessionState::Decision},
      {SessionState::Decision, SessionEvent::ConfirmEnter, SessionState::Idle},
      {SessionState::CapLong, SessionEvent::ConfirmEnter, SessionState::Idle},
      {SessionState::Scrolling, SessionEvent::ConfirmEnter, SessionState::Idle},
      // 「任意截图态 + Esc/右键/取消 → 待机」逐态展开，避免表驱动里出现通配分支
      {SessionState::Overlay, SessionEvent::Cancel, SessionState::Idle},
      {SessionState::HoverSelect, SessionEvent::Cancel, SessionState::Idle},
      {SessionState::Selecting, SessionEvent::Cancel, SessionState::Idle},
      {SessionState::Decision, SessionEvent::Cancel, SessionState::Idle},
      {SessionState::ScrollSelect, SessionEvent::Cancel, SessionState::Idle},
      {SessionState::CapLong, SessionEvent::Cancel, SessionState::Idle},
      {SessionState::Scrolling, SessionEvent::Cancel, SessionState::Idle},
  };
  return kTable;
}

}  // namespace xcap
