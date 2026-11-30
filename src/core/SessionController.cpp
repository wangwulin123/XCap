#include "SessionController.h"

#include <utility>

namespace xcap {

const char* SessionEventName(SessionEvent event) {
  switch (event) {
    case SessionEvent::Activate:
      return "Activate";
    case SessionEvent::HoverMove:
      return "HoverMove";
    case SessionEvent::PrimaryDown:
      return "PrimaryDown";
    case SessionEvent::PrimaryUpLarge:
      return "PrimaryUpLarge";
    case SessionEvent::PrimaryUpTiny:
      return "PrimaryUpTiny";
    case SessionEvent::ClickNoDrag:
      return "ClickNoDrag";
    case SessionEvent::LongShotRequest:
      return "LongShotRequest";
    case SessionEvent::ScrollSelectDone:
      return "ScrollSelectDone";
    case SessionEvent::DecideLongShot:
      return "DecideLongShot";
    case SessionEvent::WheelScroll:
      return "WheelScroll";
    case SessionEvent::SwitchToNormalShot:
      return "SwitchToNormalShot";
    case SessionEvent::ConfirmEnter:
      return "ConfirmEnter";
    case SessionEvent::Cancel:
      return "Cancel";
  }
  return "Unknown";
}

const char* SessionKeyName(SessionKey key) {
  switch (key) {
    case SessionKey::Enter:
      return "Enter";
    case SessionKey::CtrlS:
      return "CtrlS";
    case SessionKey::Esc:
      return "Esc";
    case SessionKey::RightClick:
      return "RightClick";
  }
  return "Unknown";
}

SessionState NextState(SessionState from, SessionEvent event) {
  for (const Transition& transition : DefaultTransitions()) {
    if (transition.from == from && transition.event == event) {
      return transition.to;
    }
  }
  // 契约：非法组合保持原态（不抛错、不猜测）
  return from;
}

bool KeyAllowed(SessionState state, SessionKey key) {
  switch (key) {
    case SessionKey::Enter:
      // Enter＝确认：只在决策/长截图三态有效，遮罩与框选中按 Enter 必须无反应
      return state == SessionState::Decision || state == SessionState::CapLong ||
             state == SessionState::Scrolling;
    case SessionKey::CtrlS:
      return state == SessionState::Decision;
    case SessionKey::Esc:
    case SessionKey::RightClick:
      return state != SessionState::Idle;
  }
  return false;
}

SessionController::SessionController() : table_(DefaultTransitions()) {}

SessionController::SessionController(std::vector<Transition> table) : table_(std::move(table)) {}

const Transition* SessionController::Find(SessionState from, SessionEvent event) const {
  for (const Transition& transition : table_) {
    if (transition.from == from && transition.event == event) {
      return &transition;
    }
  }
  return nullptr;
}

bool SessionController::Dispatch(SessionEvent event) {
  const Transition* transition = Find(session_.state, event);
  if (transition == nullptr) {
    return false;
  }
  session_.state = transition->to;
  if (session_.state == SessionState::Idle) {
    EndSession();
  }
  return true;
}

bool SessionController::DispatchKey(SessionKey key) {
  if (!KeyAllowed(session_.state, key)) {
    return false;
  }
  switch (key) {
    case SessionKey::Enter:
      return Dispatch(SessionEvent::ConfirmEnter);
    case SessionKey::Esc:
    case SessionKey::RightClick:
      return Dispatch(SessionEvent::Cancel);
    case SessionKey::CtrlS:
      // 保存不属于状态迁移（会话保持在决策态），由上层直接执行，这里只报"按键生效"
      return true;
  }
  return false;
}

void SessionController::SetSingleShot(int width, int height, std::vector<uint32_t> pixels) {
  singleShotWidth_ = width;
  singleShotHeight_ = height;
  singleShot_ = std::move(pixels);
}

void SessionController::EndSession() {
  session_.state = SessionState::Idle;
  session_.selectionPhysical = Rect{};
  session_.anchorMonitorId = -1;
  session_.guideShownOnce = false;
  session_.scroll.reset();
  singleShot_.clear();
  singleShot_.shrink_to_fit();
  singleShotWidth_ = 0;
  singleShotHeight_ = 0;
}

}  // namespace xcap
