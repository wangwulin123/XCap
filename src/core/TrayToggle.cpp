#include "TrayToggle.h"

namespace xcap {
namespace {

// a 到 b 的间隔是否在窗口内；b 为 0（没发生过）或时间戳在未来（时钟回拨）时一律视为「不在窗口内」
bool Recent(unsigned long long nowMs, unsigned long long stampMs, unsigned int windowMs) {
  if (stampMs == 0 || nowMs < stampMs) {
    return false;
  }
  return nowMs - stampMs <= windowMs;
}

}  // namespace

TrayClickAction DecideTrayClick(bool visible, unsigned long long nowMs,
                                unsigned long long lastHandledMs,
                                unsigned long long focusLossHideMs) {
  // 同一次点击的多条回调：只认第一条
  if (Recent(nowMs, lastHandledMs, kTrayClickDebounceMs)) {
    return TrayClickAction::Ignore;
  }
  if (visible) {
    return TrayClickAction::Hide;
  }
  // 菜单刚因为这一下点击失焦收起：这次点击的净效果已经是「关」，不要再弹回来
  if (Recent(nowMs, focusLossHideMs, kTrayToggleGuardMs)) {
    return TrayClickAction::Ignore;
  }
  return TrayClickAction::Show;
}

}  // namespace xcap
