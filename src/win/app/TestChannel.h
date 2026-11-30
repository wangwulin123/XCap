// 测试控制通道：仅 --test-mode 启动的命名管道，供 E2E 驱动查询状态与下发命令（实施计划 T0.8a）
// 设计要点：所有管道句柄由服务线程独占创建与关闭，Stop 只置停止事件，避免句柄竞争与残留实例。
#pragma once

#include <windows.h>

#include <atomic>
#include <functional>
#include <string>
#include <thread>

namespace xcap {

class TestChannel {
 public:
  // 处理一行命令（不含换行），返回响应文本（应自带换行）
  using Handler = std::function<std::string(const std::string&)>;

  TestChannel() = default;
  ~TestChannel();

  TestChannel(const TestChannel&) = delete;
  TestChannel& operator=(const TestChannel&) = delete;

  bool Start(Handler handler);
  void Stop();
  bool IsRunning() const { return running_; }

  static const wchar_t* PipeName();

 private:
  void ServeLoop();
  bool ServeOne(HANDLE pipe);

  Handler handler_;
  std::atomic<bool> running_{false};
  std::thread thread_;
};

}  // namespace xcap
