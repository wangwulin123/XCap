// 会话状态名：用于测试通道 state=xxx 与日志
#include "session.h"

namespace xcap {

const char* SessionStateName(SessionState state) {
  switch (state) {
    case SessionState::Idle:
      return "Idle";
    case SessionState::Overlay:
      return "Overlay";
    case SessionState::HoverSelect:
      return "HoverSelect";
    case SessionState::Selecting:
      return "Selecting";
    case SessionState::Decision:
      return "Decision";
    case SessionState::ScrollSelect:
      return "ScrollSelect";
    case SessionState::CapLong:
      return "CapLong";
    case SessionState::Scrolling:
      return "Scrolling";
  }
  return "Unknown";
}

}  // namespace xcap
