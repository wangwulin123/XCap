#include "ConfigStoreWin.h"

#include <windows.h>
#include <shlobj.h>

#include <vector>

#include "infra/Log.h"

namespace xcap {
namespace {

std::string ReadFileBytes(const std::wstring& path, DWORD* errorCode) {
  HANDLE handle = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    *errorCode = ::GetLastError();
    return {};
  }
  std::string out;
  char buffer[8192];
  DWORD read = 0;
  while (::ReadFile(handle, buffer, sizeof(buffer), &read, nullptr) && read > 0) {
    out.append(buffer, read);
  }
  ::CloseHandle(handle);
  *errorCode = ERROR_SUCCESS;
  return out;
}

bool WriteFileBytes(const std::wstring& path, const std::string& content) {
  HANDLE handle = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    return false;
  }
  size_t offset = 0;
  bool ok = true;
  while (offset < content.size()) {
    const DWORD chunk = static_cast<DWORD>(content.size() - offset);
    DWORD written = 0;
    if (!::WriteFile(handle, content.data() + offset, chunk, &written, nullptr) || written == 0) {
      ok = false;
      break;
    }
    offset += written;
  }
  if (ok) {
    ok = ::FlushFileBuffers(handle) != 0;
  }
  ::CloseHandle(handle);
  return ok && offset == content.size();
}

bool EnsureDirectory(const std::wstring& dir) {
  if (dir.empty()) {
    return false;
  }
  const DWORD attributes = ::GetFileAttributesW(dir.c_str());
  if (attributes != INVALID_FILE_ATTRIBUTES) {
    return (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
  }
  const size_t slash = dir.find_last_of(L"\\/");
  if (slash != std::wstring::npos && slash > 0) {
    if (!EnsureDirectory(dir.substr(0, slash))) {
      return false;
    }
  }
  return ::CreateDirectoryW(dir.c_str(), nullptr) != 0 ||
         ::GetLastError() == ERROR_ALREADY_EXISTS;
}

std::wstring ParentDirectory(const std::wstring& path) {
  const size_t slash = path.find_last_of(L"\\/");
  return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

}  // namespace

std::wstring DefaultConfigPath() {
  // 端到端测试/多套配置：XCAP_CONFIG_PATH 指定完整路径时优先，默认仍是
  // %APPDATA%\XCap\config.json（用户真实配置）
  wchar_t overridePath[MAX_PATH] = {};
  const DWORD overrideLength =
      ::GetEnvironmentVariableW(L"XCAP_CONFIG_PATH", overridePath, MAX_PATH);
  if (overrideLength > 0 && overrideLength < MAX_PATH) {
    return overridePath;
  }
  PWSTR appData = nullptr;
  std::wstring base;
  if (SUCCEEDED(::SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appData))) {
    base = appData;
  }
  ::CoTaskMemFree(appData);
  if (base.empty()) {
    wchar_t buffer[MAX_PATH] = {};
    ::GetEnvironmentVariableW(L"APPDATA", buffer, MAX_PATH);
    base = buffer;
  }
  return base + L"\\XCap\\config.json";
}

Result<Config> LoadConfigFromFile(const std::wstring& path) {
  DWORD errorCode = ERROR_SUCCESS;
  const std::string content = ReadFileBytes(path, &errorCode);
  if (errorCode != ERROR_SUCCESS) {
    // 首次启动没有配置文件是正常情况，用 debug 级别，别让日志里全是"错误"
    SPDLOG_DEBUG("读取配置失败 路径={} error={}", xcap::ToUtf8(path), errorCode);
    return Err<Config>(ErrorCode::ConfigReadFailed);
  }
  if (content.empty()) {
    SPDLOG_WARN("配置文件为空，按默认配置处理 路径={}", xcap::ToUtf8(path));
    return Err<Config>(ErrorCode::ConfigInvalid);
  }
  // 允许带 BOM 的 UTF-8（用户手改时编辑器可能加上）
  std::string_view text(content);
  if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
      static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
    text.remove_prefix(3);
  }
  return ConfigFromJson(text);
}

Result<void> SaveConfigToFile(const std::wstring& path, const Config& config) {
  const std::wstring dir = ParentDirectory(path);
  if (!EnsureDirectory(dir)) {
    SPDLOG_ERROR("保存配置失败：创建目录失败 目录={} error={}", xcap::ToUtf8(dir), ::GetLastError());
    return Err(ErrorCode::ConfigWriteFailed);
  }

  const std::wstring temp = path + L".tmp";
  const std::string content = ConfigToJson(config);
  if (!WriteFileBytes(temp, content)) {
    SPDLOG_ERROR("保存配置失败：写临时文件失败 路径={} error={}", xcap::ToUtf8(temp),
                 ::GetLastError());
    ::DeleteFileW(temp.c_str());
    return Err(ErrorCode::ConfigWriteFailed);
  }

  if (!::MoveFileExW(temp.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    SPDLOG_ERROR("保存配置失败：替换目标文件失败 路径={} error={}", xcap::ToUtf8(path),
                 ::GetLastError());
    ::DeleteFileW(temp.c_str());
    return Err(ErrorCode::ConfigWriteFailed);
  }
  return Ok();
}

}  // namespace xcap
