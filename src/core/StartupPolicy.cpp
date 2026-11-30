#include "StartupPolicy.h"

namespace xcap {

bool ShouldInvokeOverlayOnStartup(const StartupContext& context) {
  if (context.testMode) {
    return false;
  }
  if (context.configFileExists) {
    return false;  // 只有首次启动才直接进遮罩
  }
  return context.hotkeyRegistered;
}

}  // namespace xcap
