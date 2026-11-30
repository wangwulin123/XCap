// 单实例：命名 Mutex 保证只跑一份；命名事件用于"再次启动时唤醒已有实例"（实施计划 T0.7a）
#pragma once

#include <windows.h>

namespace xcap {

class SingleInstance {
 public:
  SingleInstance() = default;
  ~SingleInstance();

  SingleInstance(const SingleInstance&) = delete;
  SingleInstance& operator=(const SingleInstance&) = delete;

  // 返回 true 表示本进程是首个实例；false 表示已有实例在运行（此时应 SignalPrimary 后退出）
  bool Acquire();

  bool IsPrimary() const { return primary_; }

  // 唤醒事件：首个实例在消息循环中等待它；非首个实例用它通知已有实例
  HANDLE WakeEvent() const { return wakeEvent_; }
  void SignalPrimary();
  void ResetWakeEvent();

  void Release();

 private:
  HANDLE mutex_ = nullptr;
  HANDLE wakeEvent_ = nullptr;
  bool primary_ = false;
};

}  // namespace xcap
