#include "PathsWin.h"

#include <windows.h>
#include <shlobj.h>

namespace xcap {
namespace {

std::wstring EnvironmentPath(const wchar_t* name) {
  wchar_t buffer[MAX_PATH * 4] = {};
  const DWORD length = ::GetEnvironmentVariableW(name, buffer, MAX_PATH * 4);
  if (length == 0 || length >= MAX_PATH * 4) {
    return std::wstring();
  }
  return std::wstring(buffer, length);
}

std::wstring KnownFolder(REFKNOWNFOLDERID id) {
  PWSTR path = nullptr;
  std::wstring result;
  if (SUCCEEDED(::SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &path))) {
    result = path;
  }
  ::CoTaskMemFree(path);
  return result;
}

}  // namespace

std::wstring AppDataXCapDir() {
  const std::wstring appData = KnownFolder(FOLDERID_RoamingAppData);
  if (!appData.empty()) {
    return appData + L"\\XCap";
  }
  const std::wstring fallback = EnvironmentPath(L"APPDATA");
  return fallback.empty() ? std::wstring(L"C:\\XCap") : fallback + L"\\XCap";
}

std::wstring TempWorkDir() {
  wchar_t buffer[MAX_PATH] = {};
  const DWORD length = ::GetTempPathW(MAX_PATH, buffer);
  std::wstring base = length > 0 ? std::wstring(buffer, length) : std::wstring(L"C:\\Windows\\Temp\\");
  if (!base.empty() && base.back() == L'\\') {
    base.pop_back();
  }
  return base + L"\\XCap";
}

std::wstring EnsureLogsDirectory() {
  const std::wstring localAppData = KnownFolder(FOLDERID_LocalAppData);
  std::wstring base = localAppData;
  if (base.empty()) {
    // 已知文件夹查询失败时回退环境变量；再失败就退回漫游目录，总之别让日志把程序拖垮
    base = EnvironmentPath(L"LOCALAPPDATA");
    if (base.empty()) {
      return EnsureDirectoryExists(AppDataXCapDir() + L"\\logs")
                 ? AppDataXCapDir() + L"\\logs"
                 : std::wstring();
    }
  }
  const std::wstring dir = base + L"\\XCap\\logs";
  return EnsureDirectoryExists(dir) ? dir : std::wstring();
}


std::wstring PicturesKnownFolder() { return KnownFolder(FOLDERID_Pictures); }

std::wstring PicturesKnownFolderOrFallback() {
  const std::wstring pictures = PicturesKnownFolder();
  if (!pictures.empty()) {
    return pictures;
  }
  const std::wstring profile = EnvironmentPath(L"USERPROFILE");
  return profile.empty() ? std::wstring(L"C:\\Pictures") : profile + L"\\Pictures";
}

bool EnsureDirectoryExists(const std::wstring& dir) {
  if (dir.empty()) {
    return false;
  }
  const DWORD attributes = ::GetFileAttributesW(dir.c_str());
  if (attributes != INVALID_FILE_ATTRIBUTES) {
    return (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
  }
  const size_t slash = dir.find_last_of(L"\\/");
  if (slash != std::wstring::npos && slash > 0 &&
      !(slash == 2 && dir[1] == L':')) {  // "C:\" 不再向上递归
    if (!EnsureDirectoryExists(dir.substr(0, slash))) {
      return false;
    }
  }
  if (::CreateDirectoryW(dir.c_str(), nullptr) != 0) {
    return true;
  }
  return ::GetLastError() == ERROR_ALREADY_EXISTS;
}

}  // namespace xcap
