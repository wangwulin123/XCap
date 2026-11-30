#include "TestRunner.h"
#include "app/TestChannel.h"

#include <windows.h>

#include <string>

namespace {

// 单次尝试：连接管道、发一行命令、带超时读一行响应。失败返回空串。
std::string TrySendOnce(const wchar_t* pipeName, const std::string& request, DWORD timeoutMs) {
  HANDLE pipe = ::CreateFileW(pipeName, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                              FILE_FLAG_OVERLAPPED, nullptr);
  if (pipe == INVALID_HANDLE_VALUE) {
    return std::string();
  }

  OVERLAPPED overlapped{};
  overlapped.hEvent = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
  std::string response;

  // 写请求
  DWORD written = 0;
  const BOOL writeStarted =
      ::WriteFile(pipe, request.data(), static_cast<DWORD>(request.size()), &written, &overlapped);
  if (!writeStarted && ::GetLastError() == ERROR_IO_PENDING) {
    if (::WaitForSingleObject(overlapped.hEvent, timeoutMs) != WAIT_OBJECT_0) {
      ::CancelIoEx(pipe, &overlapped);
    }
    ::GetOverlappedResult(pipe, &overlapped, &written, FALSE);
  }
  ::ResetEvent(overlapped.hEvent);

  // 读响应
  char buffer[256];
  while (true) {
    DWORD bytes = 0;
    ::ResetEvent(overlapped.hEvent);
    const BOOL started = ::ReadFile(pipe, buffer, sizeof(buffer), &bytes, &overlapped);
    if (!started) {
      if (::GetLastError() != ERROR_IO_PENDING) {
        break;
      }
      if (::WaitForSingleObject(overlapped.hEvent, timeoutMs) != WAIT_OBJECT_0) {
        ::CancelIoEx(pipe, &overlapped);
        break;
      }
      if (!::GetOverlappedResult(pipe, &overlapped, &bytes, FALSE)) {
        break;
      }
    }
    if (bytes == 0) {
      break;
    }
    response.append(buffer, bytes);
    if (response.find('\n') != std::string::npos) {
      break;
    }
  }

  ::CloseHandle(overlapped.hEvent);
  ::CloseHandle(pipe);
  return response;
}

// 测试客户端：服务端每次请求后重建管道实例，"连上却没拿到响应"属正常竞态，
// 因此整请求重试，直到超时。
std::string SendCommand(const wchar_t* pipeName, const std::string& request, DWORD timeoutMs = 2000) {
  const DWORD deadline = ::GetTickCount() + timeoutMs;
  while (::GetTickCount() < deadline) {
    const std::string response = TrySendOnce(pipeName, request, 400);
    if (!response.empty()) {
      return response;
    }
    ::Sleep(5);
  }
  return std::string();
}

}  // namespace

TEST(test_channel_ping_pong) {
  xcap::TestChannel channel;
  ASSERT_TRUE(channel.Start([](const std::string& command) {
    if (command == "ping") {
      return std::string("pong\n");
    }
    return std::string("unknown\n");
  }));

  EXPECT_EQ(std::string("pong\n"), SendCommand(xcap::TestChannel::PipeName(), "ping\n"));
  EXPECT_EQ(std::string("unknown\n"), SendCommand(xcap::TestChannel::PipeName(), "nope\n"));

  channel.Stop();
}

TEST(test_channel_handles_multiple_sequential_requests) {
  int calls = 0;
  xcap::TestChannel channel;
  ASSERT_TRUE(channel.Start([&calls](const std::string&) {
    ++calls;
    return std::string("ok\n");
  }));

  for (int i = 0; i < 3; ++i) {
    EXPECT_EQ(std::string("ok\n"), SendCommand(xcap::TestChannel::PipeName(), "state\n"));
  }
  EXPECT_EQ(3, calls);

  channel.Stop();
}

TEST(test_channel_stop_releases_pipe) {
  xcap::TestChannel channel;
  ASSERT_TRUE(channel.Start([](const std::string&) { return std::string("ok\n"); }));
  channel.Stop();
  EXPECT_FALSE(channel.IsRunning());
  // 停止后连接应立即失败（说明管道已释放，不会残留实例）
  EXPECT_EQ(std::string(), SendCommand(xcap::TestChannel::PipeName(), "ping\n", 300));
}

TEST(test_channel_start_is_idempotent) {
  xcap::TestChannel channel;
  ASSERT_TRUE(channel.Start([](const std::string&) { return std::string("ok\n"); }));
  EXPECT_TRUE(channel.Start([](const std::string&) { return std::string("ok\n"); }));
  channel.Stop();
}

TEST(test_channel_state_command_reports_text) {
  xcap::TestChannel channel;
  std::string state = "Idle";
  ASSERT_TRUE(channel.Start([&state](const std::string& command) {
    if (command == "state") {
      return "state=" + state + "\n";
    }
    return std::string("unknown\n");
  }));

  EXPECT_EQ(std::string("state=Idle\n"), SendCommand(xcap::TestChannel::PipeName(), "state\n"));
  state = "Overlay";
  EXPECT_EQ(std::string("state=Overlay\n"), SendCommand(xcap::TestChannel::PipeName(), "state\n"));
  channel.Stop();
}
