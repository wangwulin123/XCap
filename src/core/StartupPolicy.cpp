#include "StartupPolicy.h"

namespace xcap {

bool ShouldInvokeOverlayOnStartup(const StartupContext& context) {
  if (context.testMode || context.minimized) {
    return false;
  }
  // 双击启动就等于按了一次快捷键：不再区分首次/非首次启动（C-39）
  return context.hotkeyRegistered;
}

}  // namespace xcap
