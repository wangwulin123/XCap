#include "AutoStartService.h"

#include <cstdlib>

#include "AutoStartRules.h"
#include "infra/Log.h"

namespace xcap {
namespace {

constexpr const wchar_t* kDefaultRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t* kDefaultValueName = L"XCap";

std::string WideToUtf8(const std::wstring& text) {
  if (text.empty()) {
    return std::string();
  }
  const int size = ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
  if (size <= 0) {
    return std::string();
  }
  std::string out(static_cast<size_t>(size), '\0');
  ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
  return out;
}

std::wstring Utf8ToWide(const std::string& text) {
  if (text.empty()) {
    return std::wstring();
  }
  const int size = ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0);
  if (size <= 0) {
    return std::wstring();
  }
  std::wstring out(static_cast<size_t>(size), L'\0');
  ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
  return out;
}

// 测试钩子：把键路径/值名指到临时键（E2E 用它验证"写入失败回滚开关"）
std::wstring EnvironmentOverride(const wchar_t* name) {
  wchar_t buffer[1024] = {};
  const DWORD length = ::GetEnvironmentVariableW(name, buffer, 1024);
  if (length == 0 || length >= 1024) {
    return std::wstring();
  }
  return buffer;
}

}  // namespace

AutoStartService::AutoStartService() : AutoStartService(std::wstring(), std::wstring()) {}

AutoStartService::AutoStartService(std::wstring keyPath, std::wstring valueName) {
  keyPath_ = keyPath.empty() ? EnvironmentOverride(L"XCAP_AUTOSTART_KEY") : keyPath;
  if (keyPath_.empty()) {
    keyPath_ = kDefaultRunKey;
  }
  valueName_ = valueName.empty() ? EnvironmentOverride(L"XCAP_AUTOSTART_VALUE") : valueName;
  if (valueName_.empty()) {
    valueName_ = kDefaultValueName;
  }
}

Result<void> AutoStartService::Enable(const std::wstring& exePath) {
  const std::string command = BuildAutoStartCommand(WideToUtf8(exePath));
  if (command.empty()) {
    SPDLOG_WARN("开机自启：可执行文件路径为空");
    return Err(ErrorCode::AutoStartWriteFailed);
  }
  HKEY key = nullptr;
  const LSTATUS opened = ::RegCreateKeyExW(HKEY_CURRENT_USER, keyPath_.c_str(), 0, nullptr, 0,
                                           KEY_SET_VALUE, nullptr, &key, nullptr);
  if (opened != ERROR_SUCCESS) {
    SPDLOG_WARN("开机自启：打开注册表键失败 路径={} 系统错误={}", xcap::ToUtf8(keyPath_),
                static_cast<int>(opened));
    return Err(ErrorCode::AutoStartWriteFailed);
  }
  const std::wstring wideCommand = Utf8ToWide(command);
  const DWORD bytes = static_cast<DWORD>((wideCommand.size() + 1) * sizeof(wchar_t));
  const LSTATUS written =
      ::RegSetValueExW(key, valueName_.c_str(), 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(wideCommand.c_str()), bytes);
  ::RegCloseKey(key);
  if (written != ERROR_SUCCESS) {
    SPDLOG_WARN("开机自启：写注册表值失败 值名={} 系统错误={}", xcap::ToUtf8(valueName_),
                static_cast<int>(written));
    return Err(ErrorCode::AutoStartWriteFailed);
  }
  SPDLOG_INFO("开机自启已写入 值={}", command);
  return Ok();
}

Result<void> AutoStartService::Disable() {
  HKEY key = nullptr;
  const LSTATUS opened = ::RegOpenKeyExW(HKEY_CURRENT_USER, keyPath_.c_str(), 0, KEY_SET_VALUE,
                                         &key);
  if (opened == ERROR_FILE_NOT_FOUND) {
    return Ok();  // 键都没有，等于已经没有自启项
  }
  if (opened != ERROR_SUCCESS) {
    SPDLOG_WARN("开机自启：打开注册表键失败 路径={} 系统错误={}", xcap::ToUtf8(keyPath_),
                static_cast<int>(opened));
    return Err(ErrorCode::AutoStartWriteFailed);
  }
  const LSTATUS removed = ::RegDeleteValueW(key, valueName_.c_str());
  ::RegCloseKey(key);
  if (removed != ERROR_SUCCESS && removed != ERROR_FILE_NOT_FOUND) {
    SPDLOG_WARN("开机自启：删除注册表值失败 值名={} 系统错误={}", xcap::ToUtf8(valueName_),
                static_cast<int>(removed));
    return Err(ErrorCode::AutoStartWriteFailed);
  }
  SPDLOG_INFO("开机自启已移除");
  return Ok();
}

std::wstring AutoStartService::CurrentCommand() const {
  HKEY key = nullptr;
  if (::RegOpenKeyExW(HKEY_CURRENT_USER, keyPath_.c_str(), 0, KEY_QUERY_VALUE, &key) !=
      ERROR_SUCCESS) {
    return std::wstring();
  }
  DWORD type = 0;
  DWORD bytes = 0;
  LSTATUS status = ::RegQueryValueExW(key, valueName_.c_str(), nullptr, &type, nullptr, &bytes);
  if (status != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || bytes == 0) {
    ::RegCloseKey(key);
    return std::wstring();
  }
  std::wstring value(bytes / sizeof(wchar_t), L'\0');
  status = ::RegQueryValueExW(key, valueName_.c_str(), nullptr, &type,
                              reinterpret_cast<LPBYTE>(value.data()), &bytes);
  ::RegCloseKey(key);
  if (status != ERROR_SUCCESS) {
    return std::wstring();
  }
  const size_t end = value.find(L'\0');
  if (end != std::wstring::npos) {
    value.resize(end);
  }
  return value;
}

bool AutoStartService::IsEnabledFor(const std::wstring& exePath) const {
  return AutoStartCommandMatches(WideToUtf8(CurrentCommand()), WideToUtf8(exePath));
}

}  // namespace xcap
