#include "TestChannel.h"

namespace xcap {
namespace {

constexpr const wchar_t* kPipeName = L"\\\\.\\pipe\\XCap.TestChannel";
constexpr DWORD kPollMs = 50;
constexpr DWORD kReadTimeoutMs = 3000;

// 等待重叠操作完成，期间每 kPollMs 检查一次是否要求停止
bool WaitOverlapped(HANDLE pipe, OVERLAPPED* overlapped, DWORD timeoutMs, const std::atomic<bool>& running) {
  DWORD waited = 0;
  while (waited < timeoutMs) {
    const DWORD result = ::WaitForSingleObject(overlapped->hEvent, kPollMs);
    if (result == WAIT_OBJECT_0) {
      DWORD transferred = 0;
      return ::GetOverlappedResult(pipe, overlapped, &transferred, FALSE) != 0;
    }
    if (!running) {
      ::CancelIoEx(pipe, overlapped);
      return false;
    }
    waited += kPollMs;
  }
  ::CancelIoEx(pipe, overlapped);
  return false;
}

}  // namespace

const wchar_t* TestChannel::PipeName() { return kPipeName; }

TestChannel::~TestChannel() { Stop(); }

bool TestChannel::Start(Handler handler) {
  if (running_) {
    return true;  // 幂等
  }
  handler_ = std::move(handler);
  running_ = true;
  thread_ = std::thread([this]() { ServeLoop(); });
  return true;
}

void TestChannel::Stop() {
  running_ = false;
  if (thread_.joinable()) {
    thread_.join();  // 服务线程每 50ms 检查一次停止标记，句柄由它自己关闭
  }
}

bool TestChannel::ServeOne(HANDLE pipe) {
  OVERLAPPED overlapped{};
  overlapped.hEvent = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (overlapped.hEvent == nullptr) {
    return false;
  }

  bool handled = false;
  bool connected = false;
  if (::ConnectNamedPipe(pipe, &overlapped)) {
    connected = true;
  } else {
    const DWORD error = ::GetLastError();
    if (error == ERROR_PIPE_CONNECTED) {
      connected = true;
    } else if (error == ERROR_IO_PENDING) {
      connected = WaitOverlapped(pipe, &overlapped, kReadTimeoutMs, running_);
    }
  }

  if (connected && running_) {
    // 读一行命令
    std::string request;
    char byte = 0;
    while (running_ && request.find('\n') == std::string::npos && request.size() < 4096) {
      ::ResetEvent(overlapped.hEvent);
      DWORD read = 0;
      if (::ReadFile(pipe, &byte, 1, &read, &overlapped)) {
        if (read == 0) {
          break;
        }
      } else if (::GetLastError() == ERROR_IO_PENDING) {
        if (!WaitOverlapped(pipe, &overlapped, kReadTimeoutMs, running_)) {
          break;
        }
        if (!::GetOverlappedResult(pipe, &overlapped, &read, FALSE) || read == 0) {
          break;
        }
      } else {
        break;
      }
      if (byte == '\r') {
        continue;
      }
      request.push_back(byte);
    }
    if (!request.empty() && request.back() == '\n') {
      request.pop_back();
    }

    std::string response = "unknown\n";
    if (!request.empty() && handler_) {
      response = handler_(request);
    }

    ::ResetEvent(overlapped.hEvent);
    DWORD written = 0;
    if (::WriteFile(pipe, response.data(), static_cast<DWORD>(response.size()), &written, &overlapped)) {
      handled = true;
    } else if (::GetLastError() == ERROR_IO_PENDING) {
      handled = WaitOverlapped(pipe, &overlapped, kReadTimeoutMs, running_);
    }
    ::FlushFileBuffers(pipe);
  }

  ::CloseHandle(overlapped.hEvent);
  ::DisconnectNamedPipe(pipe);
  return handled;
}

void TestChannel::ServeLoop() {
  while (running_) {
    HANDLE pipe = ::CreateNamedPipeW(kPipeName, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
                                     PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 4096, 4096,
                                     0, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) {
      ::Sleep(kPollMs);
      continue;
    }
    ServeOne(pipe);
    ::CloseHandle(pipe);
  }
}

}  // namespace xcap
