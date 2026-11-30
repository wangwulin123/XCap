#include "output/SaveService.h"

#include <windows.h>

#include <string>

#include "PathRules.h"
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

// 图片目录\Screenshots；图片目录非法时返回空串（与 PathRules 的默认目录口径一致）
std::string DefaultScreenshotDir(const std::string& picturesDir) {
  if (!IsSafeLocalAbsolutePath(picturesDir)) {
    return std::string();
  }
  std::string base = picturesDir;
  while (!base.empty() && (base.back() == '\\' || base.back() == '/')) {
    base.pop_back();
  }
  if (base.empty()) {
    return std::string();
  }
  return base + "\\" + DefaultScreenshotSubdirName();
}

}  // namespace

std::string ResolveSaveDirectory(const std::string& lastSaveDir, const std::string& picturesDir,
                                 const DirectoryExistsFn& dirExists) {
  const std::string fallback = DefaultScreenshotDir(picturesDir);
  if (lastSaveDir.empty() || !IsSafeLocalAbsolutePath(lastSaveDir)) {
    return fallback;
  }
  // 记忆目录可能已被用户删除或改名：预填一个不存在的目录会让对话框直接报错
  if (dirExists && !dirExists(lastSaveDir)) {
    return fallback;
  }
  return lastSaveDir;
}

std::string MakeDefaultSaveFileName(const Config& config, const DateTime& now,
                                    const std::vector<std::string>& existingNames) {
  if (config.suffix == SuffixMode::Sequence) {
    const int next = NextSequenceNumber(existingNames, config.namePrefix, config.format);
    if (next > 0) {  // 0 表示序号已用尽，回退日期命名
      return MakeSequenceFileName(config.namePrefix, next, config.format);
    }
  }
  return MakeDateFileName(config.namePrefix, now, config.format);
}

std::string ResolveInitialSaveDirectory(const Config& config) {
  const std::string pictures = WideToUtf8(PicturesKnownFolderOrFallback());
  std::string dir =
      ResolveSaveDirectory(config.lastSaveDir, pictures, &DirectoryExistsUtf8);
  if (dir.empty()) {
    return dir;
  }
  // 默认目录首次保存前并不存在，这里补建；建不出来（只读/权限）就退回「图片」根目录
  if (!EnsureDirectoryExists(Utf8ToWide(dir))) {
    const std::string picturesFallback = WideToUtf8(PicturesKnownFolderOrFallback());
    dir = DirectoryExistsUtf8(picturesFallback) ? picturesFallback : std::string();
  }
  return dir;
}

std::vector<std::string> ListFileNamesUtf8(const std::wstring& directory) {
  std::vector<std::string> names;
  if (directory.empty()) {
    return names;
  }
  WIN32_FIND_DATAW data{};
  HANDLE handle = ::FindFirstFileW((directory + L"\\*").c_str(), &data);
  if (handle == INVALID_HANDLE_VALUE) {
    return names;  // 目录不可读按空目录处理：序号从 0001 重新开始，不阻断保存
  }
  do {
    if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
      names.push_back(WideToUtf8(data.cFileName));
    }
  } while (::FindNextFileW(handle, &data));
  ::FindClose(handle);
  return names;
}

}  // namespace xcap
