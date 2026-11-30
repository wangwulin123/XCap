// 启动策略（纯函数）：启动后要不要直接进截图遮罩（实施计划 T1.12c / C-39）
// 纯 C++，环境由调用方注入，便于穷举测试。
#pragma once

namespace xcap {

struct StartupContext {
  bool testMode = false;          // E2E/测试通道驱动：会话状态由测试自己控制，不自动唤起
  bool hotkeyRegistered = false;  // 热键被占用时不进遮罩：唤得进去、唤不回来等于把用户关在遮罩里
  bool minimized = false;         // 开机自启（--minimized）：安静常驻托盘，不铺遮罩
};

// 非测试模式 + 未要求最小化 + 热键可用 → 启动即唤起（双击 exe 等同按了快捷键）
bool ShouldInvokeOverlayOnStartup(const StartupContext& context);

}  // namespace xcap
