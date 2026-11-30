#include "ShellOpen.h"

#include <windows.h>

#include <shellapi.h>

#include "PathRules.h"
#include "infra/Log.h"
#include "infra/PathsWin.h"

namespace xcap {
namespace {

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

bool DirectoryExistsUtf8(const std::string& dir) {
  if (dir.empty()) {
    return false;
  }
  const DWORD attributes = ::GetFileAttributesW(Utf8ToWide(dir).c_str());
  return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

}  // namespace

bool ShellOpenDirectory(const std::wstring& directory) {
  if (directory.empty()) {
    return false;
  }
  const HINSTANCE result =
      ::ShellExecuteW(nullptr, L"open", directory.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  return reinterpret_cast<INT_PTR>(result) > 32;
}

OpenFolderResult OpenScreenshotFolder(const Config& config) {
  OpenFolderResult result;
  const std::string pictures = WideToUtf8(PicturesKnownFolderOrFallback());
  const std::string target =
      ResolveOpenFolderTarget(config.lastSaveDir, pictures, DirectoryExistsUtf8);
  SPDLOG_INFO("打开截图文件夹 解析 记忆目录={} 图片目录={} 目标={}", config.lastSaveDir, pictures,
              target);
  if (target.empty()) {
    SPDLOG_WARN("打开截图文件夹：没有可用的本地目录 记忆目录={}", config.lastSaveDir);
    return result;
  }
  const std::wstring wideTarget = Utf8ToWide(target);
  // 从没保存过截图时默认目录还不存在：先建出来，否则资源管理器会报"找不到"
  if (!DirectoryExistsUtf8(target)) {
    EnsureDirectoryExists(wideTarget);
  }
  if (ShellOpenDirectory(wideTarget)) {
    result.opened = true;
    result.directory = wideTarget;
    SPDLOG_INFO("打开截图文件夹 目录={}", target);
    return result;
  }
  // 回退一次：「图片」根目录总是存在的，至少让用户能自己找
  if (!pictures.empty() && pictures != target && DirectoryExistsUtf8(pictures)) {
    const std::wstring widePictures = Utf8ToWide(pictures);
    if (ShellOpenDirectory(widePictures)) {
      result.opened = true;
      result.directory = widePictures;
      result.fellBack = true;
      SPDLOG_WARN("打开记忆目录失败，已回退图片目录 {}", pictures);
      return result;
    }
  }
  SPDLOG_ERROR("打开截图文件夹失败 目录={}", target);
  return result;
}

}  // namespace xcap
