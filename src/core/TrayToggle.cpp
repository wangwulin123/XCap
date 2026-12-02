#include "TrayToggle.h"

namespace xcap {

bool TrayClickHidesMenu(bool visible, unsigned long long nowMs, unsigned long long focusLossHideMs,
                        unsigned int guardMs) {
  // 菜单还开着：这次点击就是把菜单关掉
  if (visible) {
    return true;
  }
  if (focusLossHideMs == 0) {
    return false;
  }
  if (nowMs < focusLossHideMs) {
    return false;
  }
  // 菜单刚刚因为这次点击失去焦点而收起：本次点击的净效果已经是「关」，不要再弹回来
  return nowMs - focusLossHideMs <= guardMs;
}

}  // namespace xcap
