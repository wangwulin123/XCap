#include "TestRunner.h"
#include "StartupPolicy.h"

using xcap::ShouldInvokeOverlayOnStartup;
using xcap::StartupContext;

// 首次启动（无配置文件）+ 热键可用 → 直接进遮罩
TEST(startup_first_run_with_hotkey_invokes_overlay) {
  StartupContext context;
  context.testMode = false;
  context.configFileExists = false;
  context.hotkeyRegistered = true;
  EXPECT_TRUE(ShouldInvokeOverlayOnStartup(context));
}

// 已经启动过（配置文件存在）→ 只常驻托盘，不打断用户
TEST(startup_configured_run_stays_in_tray) {
  StartupContext context;
  context.configFileExists = true;
  context.hotkeyRegistered = true;
  EXPECT_FALSE(ShouldInvokeOverlayOnStartup(context));
}

// 热键被别人占用：进了遮罩也唤不回来，宁可留在托盘（F03）
TEST(startup_hotkey_conflict_stays_in_tray) {
  StartupContext context;
  context.configFileExists = false;
  context.hotkeyRegistered = false;
  EXPECT_FALSE(ShouldInvokeOverlayOnStartup(context));
}

// 测试模式由控制通道驱动状态，启动时不得自动唤起，否则 E2E 场景不可重复
TEST(startup_test_mode_never_auto_invokes) {
  StartupContext context;
  context.testMode = true;
  context.configFileExists = false;
  context.hotkeyRegistered = true;
  EXPECT_FALSE(ShouldInvokeOverlayOnStartup(context));
}
