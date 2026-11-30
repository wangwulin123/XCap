// E2E 管道客户端：与 XCap 的测试控制通道通信（实施计划 T0.8c）
#pragma once

#include <string>

namespace xcap_e2e {

class PipeClient {
 public:
  // 发送一行命令并读取一行响应；连接失败或超时返回空串
  static std::string Send(const std::string& command, int timeoutMs = 3000);

  // 轮询等待控制通道可用（进程启动需要时间）
  static bool WaitUntilReady(int timeoutMs = 5000, int pollMs = 20);
};

}  // namespace xcap_e2e
