#include "TestRunner.h"
#include "StartupPolicy.h"

using xcap::ShouldInvokeOverlayOnStartup;
using xcap::StartupContext;

// 双击启动（热键可用）→ 直接进截图遮罩，等同按了快捷键（C-39：不再区分首次/非首次）
TEST(startup_with_hotkey_invokes_overlay) {
  StartupContext context;
  context.testMode = false;
  context.hotkeyRegistered = true;
  EXPECT_TRUE(ShouldInvokeOverlayOnStartup(context));
}

// 热键被别人占用：进了遮罩也唤不回来，宁可留在托盘并弹冲突提示（F03）
TEST(startup_hotkey_conflict_stays_in_tray) {
  StartupContext context;
  context.hotkeyRegistered = false;
  EXPECT_FALSE(ShouldInvokeOverlayOnStartup(context));
}

// 测试模式由控制通道驱动状态，启动时不得自动唤起，否则 E2E 场景不可重复
TEST(startup_test_mode_never_auto_invokes) {
  StartupContext context;
  context.testMode = true;
  context.hotkeyRegistered = true;
  EXPECT_FALSE(ShouldInvokeOverlayOnStartup(context));
}

// 开机自启（--minimized）必须安静待在托盘，否则每次登录都铺满遮罩
TEST(startup_minimized_never_auto_invokes) {
  StartupContext context;
  context.minimized = true;
  context.hotkeyRegistered = true;
  EXPECT_FALSE(ShouldInvokeOverlayOnStartup(context));
}
