#include "TestRunner.h"
#include "infra/PathsWin.h"

#include <windows.h>

#include <string>

namespace {

bool LooksLikeLocalAbsolutePath(const std::wstring& path) {
  if (path.size() < 3) {
    return false;
  }
  if (path[0] == L'\\' || path[0] == L'/') {  // UNC 或根相对
    return false;
  }
  const bool driveLetter = (path[0] >= L'A' && path[0] <= L'Z') || (path[0] >= L'a' && path[0] <= L'z');
  return driveLetter && path[1] == L':' && (path[2] == L'\\' || path[2] == L'/');
}

}  // namespace

TEST(paths_appdata_dir_is_local_absolute) {
  const std::wstring dir = xcap::AppDataXCapDir();
  EXPECT_TRUE(LooksLikeLocalAbsolutePath(dir));
  EXPECT_TRUE(dir.find(L"XCap") != std::wstring::npos);
}

TEST(paths_ensure_directory_creates_nested) {
  wchar_t buffer[MAX_PATH] = {};
  ::GetTempPathW(MAX_PATH, buffer);
  const std::wstring root = std::wstring(buffer) + L"xcap-paths-" +
                            std::to_wstring(::GetCurrentProcessId());
  const std::wstring nested = root + L"\\a\\b\\c";
  ::RemoveDirectoryW(nested.c_str());
  ::RemoveDirectoryW((root + L"\\a\\b").c_str());
  ::RemoveDirectoryW((root + L"\\a").c_str());
  ::RemoveDirectoryW(root.c_str());

  EXPECT_TRUE(xcap::EnsureDirectoryExists(nested));
  const DWORD attributes = ::GetFileAttributesW(nested.c_str());
  EXPECT_TRUE(attributes != INVALID_FILE_ATTRIBUTES);
  EXPECT_TRUE((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0);

  // 幂等：目录已存在时仍然返回成功
  EXPECT_TRUE(xcap::EnsureDirectoryExists(nested));

  ::RemoveDirectoryW(nested.c_str());
  ::RemoveDirectoryW((root + L"\\a\\b").c_str());
  ::RemoveDirectoryW((root + L"\\a").c_str());
  ::RemoveDirectoryW(root.c_str());
}

TEST(paths_unicode_directory_can_be_created) {
  wchar_t buffer[MAX_PATH] = {};
  ::GetTempPathW(MAX_PATH, buffer);
  const std::wstring dir = std::wstring(buffer) + L"截图 目录-测试-" +
                           std::to_wstring(::GetCurrentProcessId());
  ::RemoveDirectoryW(dir.c_str());

  EXPECT_TRUE(xcap::EnsureDirectoryExists(dir));
  EXPECT_TRUE(::GetFileAttributesW(dir.c_str()) != INVALID_FILE_ATTRIBUTES);
  ::RemoveDirectoryW(dir.c_str());
}

TEST(paths_temp_work_dir_under_temp) {
  const std::wstring dir = xcap::TempWorkDir();
  EXPECT_TRUE(LooksLikeLocalAbsolutePath(dir));
  wchar_t tempBuffer[MAX_PATH] = {};
  ::GetTempPathW(MAX_PATH, tempBuffer);
  const std::wstring tempRoot = tempBuffer;
  EXPECT_TRUE(dir.find(tempRoot) == 0);
}

TEST(paths_pictures_folder_resolves) {
  const std::wstring pictures = xcap::PicturesKnownFolder();
  EXPECT_TRUE(LooksLikeLocalAbsolutePath(pictures));
  EXPECT_TRUE(::GetFileAttributesW(pictures.c_str()) != INVALID_FILE_ATTRIBUTES);
}

TEST(paths_pictures_folder_falls_back_when_unavailable) {
  // 已知文件夹查询失败时必须给出可用的本地绝对路径，而不是空串
  const std::wstring pictures = xcap::PicturesKnownFolderOrFallback();
  EXPECT_TRUE(LooksLikeLocalAbsolutePath(pictures));
  EXPECT_TRUE(pictures.size() > 3);
}
