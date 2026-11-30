// 消息循环封装：把"处理消息 / 等待事件"这两件事从业务代码里抽出来（实施计划 T0.7b）
#pragma once

#include <windows.h>

namespace xcap {

enum class WakeReason {
  Quit,     // 收到 WM_QUIT
  Message,  // 有窗口/线程消息
  Event,    // 唤醒事件被置位
  Timeout,  // 超时（用于周期性维护）
};

class EventLoop {
 public:
  // 取完当前所有消息；返回 false 表示收到 WM_QUIT（应退出）
  bool Pump();

  // 等待"有消息 / 唤醒事件 / 超时"之一；wakeEvent 可为空
  WakeReason Wait(HANDLE wakeEvent, DWORD timeoutMs);

  // 退出当前线程的消息循环
  static void PostQuitToCurrentThread(int exitCode = 0);

 private:
  bool quit_ = false;
};

}  // namespace xcap
