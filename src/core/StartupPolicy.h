// 启动策略（纯函数）：首次启动是否直接进入截图遮罩（实施计划 T1.12c）
// 纯 C++，时间/环境由调用方注入，便于穷举测试。
#pragma once

namespace xcap {

struct StartupContext {
  bool testMode = false;          // E2E/测试通道驱动：会话状态由测试自己控制，不自动唤起
  bool configFileExists = true;   // 配置已存在＝不是首次启动
  bool hotkeyRegistered = false;  // 热键被占用时不进遮罩：唤得进去、唤不回来等于把用户关在遮罩里
};

// 只有"首次启动 + 非测试模式 + 热键可用"同时成立才自动唤起
bool ShouldInvokeOverlayOnStartup(const StartupContext& context);

}  // namespace xcap
