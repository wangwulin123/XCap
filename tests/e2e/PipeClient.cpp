#include "PipeClient.h"

#include <windows.h>

namespace xcap_e2e {
namespace {

constexpr const wchar_t* kPipeName = L"\\\\.\\pipe\\XCap.TestChannel";

}  // namespace

std::string PipeClient::Send(const std::string& command, int timeoutMs) {
  HANDLE pipe = INVALID_HANDLE_VALUE;
  const DWORD deadline = ::GetTickCount() + static_cast<DWORD>(timeoutMs);
  while (::GetTickCount() < deadline) {
    pipe = ::CreateFileW(kPipeName, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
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

  const std::string request = command + "\n";
  DWORD written = 0;
  if (::WriteFile(pipe, request.data(), static_cast<DWORD>(request.size()), &written, &overlapped)) {
    // 同步完成
  } else if (::GetLastError() == ERROR_IO_PENDING) {
    if (::WaitForSingleObject(overlapped.hEvent, static_cast<DWORD>(timeoutMs)) != WAIT_OBJECT_0) {
      ::CancelIoEx(pipe, &overlapped);
    }
    ::GetOverlappedResult(pipe, &overlapped, &written, FALSE);
  }

  char buffer[512];
  while (true) {
    DWORD read = 0;
    ::ResetEvent(overlapped.hEvent);
    const BOOL started = ::ReadFile(pipe, buffer, sizeof(buffer), &read, &overlapped);
    if (!started) {
      if (::GetLastError() != ERROR_IO_PENDING) {
        break;
      }
      if (::WaitForSingleObject(overlapped.hEvent, static_cast<DWORD>(timeoutMs)) != WAIT_OBJECT_0) {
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

bool PipeClient::WaitUntilReady(int timeoutMs, int pollMs) {
  const DWORD deadline = ::GetTickCount() + static_cast<DWORD>(timeoutMs);
  while (::GetTickCount() < deadline) {
    if (Send("ping", 500) == "pong\n") {
      return true;
    }
    ::Sleep(static_cast<DWORD>(pollMs));
  }
  return false;
}

}  // namespace xcap_e2e
