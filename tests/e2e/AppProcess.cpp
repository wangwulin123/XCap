#include "AppProcess.h"

#include <vector>

namespace xcap_e2e {

AppProcess::~AppProcess() {
  if (process_.hProcess != nullptr) {
    ::CloseHandle(process_.hProcess);
    process_.hProcess = nullptr;
  }
  if (process_.hThread != nullptr) {
    ::CloseHandle(process_.hThread);
    process_.hThread = nullptr;
  }
}

std::wstring AppProcess::DefaultExePath() {
  wchar_t module[MAX_PATH] = {};
  ::GetModuleFileNameW(nullptr, module, MAX_PATH);
  std::wstring path(module);
  const size_t slash = path.find_last_of(L"\\/");
  const std::wstring dir = slash == std::wstring::npos ? std::wstring() : path.substr(0, slash + 1);
  return dir + L"XCap.exe";
}

bool AppProcess::Launch(const std::wstring& exePath, bool testMode) {
  const std::wstring exe = exePath.empty() ? DefaultExePath() : exePath;
  std::wstring commandLine = L"\"" + exe + L"\"";
  if (testMode) {
    commandLine += L" --test-mode";
  }

  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  if (!::CreateProcessW(exe.c_str(), commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr,
                        &startup, &process_)) {
    return false;
  }
  return true;
}

bool AppProcess::IsRunning() const {
  if (process_.hProcess == nullptr) {
    return false;
  }
  return ::WaitForSingleObject(process_.hProcess, 0) == WAIT_TIMEOUT;
}

unsigned long AppProcess::pid() const {
  if (process_.hProcess == nullptr) {
    return 0;
  }
  return ::GetProcessId(process_.hProcess);
}

int AppProcess::WaitForExit(int timeoutMs) {
  if (process_.hProcess == nullptr) {
    return -1;
  }
  if (::WaitForSingleObject(process_.hProcess, static_cast<DWORD>(timeoutMs)) != WAIT_OBJECT_0) {
    return -1;
  }
  DWORD exitCode = 0;
  if (!::GetExitCodeProcess(process_.hProcess, &exitCode)) {
    return -1;
  }
  return static_cast<int>(exitCode);
}

void AppProcess::Kill() {
  if (process_.hProcess != nullptr && IsRunning()) {
    ::TerminateProcess(process_.hProcess, 1);
    ::WaitForSingleObject(process_.hProcess, 3000);
  }
}

}  // namespace xcap_e2e
