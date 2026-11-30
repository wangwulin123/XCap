#include "TestRunner.h"
#include "app/TestChannel.h"

#include <windows.h>

#include <string>

namespace {

// 测试客户端：连接命名管道、发一行命令、带超时读一行响应（避免测试挂死）
// 服务线程是异步启动的，连接需要短暂重试，否则会撞上"实例还没创建"的瞬间。
std::string SendCommand(const wchar_t* pipeName, const std::string& request, DWORD timeoutMs = 2000) {
  HANDLE pipe = INVALID_HANDLE_VALUE;
  const DWORD deadline = ::GetTickCount() + timeoutMs;
  while (::GetTickCount() < deadline) {
    pipe = ::CreateFileW(pipeName, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                         FILE_FLAG_OVERLAPPED, nullptr);
    if (pipe != INVALID_HANDLE_VALUE) {
      break;
    }
    ::Sleep(10);
  }
  if (pipe == INVALID_HANDLE_VALUE) {
    return std::string();
  }

  OVERLAPPED overlapped{};
  overlapped.hEvent = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
  std::string response;

  auto writeAll = [&](const std::string& data) {
    DWORD written = 0;
    const BOOL started =
        ::WriteFile(pipe, data.data(), static_cast<DWORD>(data.size()), &written, &overlapped);
    if (started) {
      ::GetOverlappedResult(pipe, &overlapped, &written, FALSE);
    } else if (::GetLastError() == ERROR_IO_PENDING) {
      ::WaitForSingleObject(overlapped.hEvent, timeoutMs);
      ::GetOverlappedResult(pipe, &overlapped, &written, FALSE);
    }
    ::ResetEvent(overlapped.hEvent);
  };

  writeAll(request);

  char buffer[256];
  while (true) {
    DWORD read = 0;
    ::ResetEvent(overlapped.hEvent);
    const BOOL started = ::ReadFile(pipe, buffer, sizeof(buffer), &read, &overlapped);
    if (!started) {
      if (::GetLastError() != ERROR_IO_PENDING) {
        break;
      }
      if (::WaitForSingleObject(overlapped.hEvent, timeoutMs) != WAIT_OBJECT_0) {
        ::CancelIoEx(pipe, &overlapped);
        break;
      }
      if (!::GetOverlappedResult(pipe, &overlapped, &read, FALSE)) {
        break;
      }
    }
    if (read == 0) {
      break;
    }
    response.append(buffer, read);
    if (response.find('\n') != std::string::npos) {
      break;
    }
  }

  ::CloseHandle(overlapped.hEvent);
  ::CloseHandle(pipe);
  return response;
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
  EXPECT_EQ(std::string(), SendCommand(xcap::TestChannel::PipeName(), "ping\n", 500));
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
