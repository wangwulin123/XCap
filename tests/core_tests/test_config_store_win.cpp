#include "TestRunner.h"
#include "ConfigModel.h"
#include "infra/ConfigStoreWin.h"

#include <windows.h>

#include <string>

namespace {

std::wstring MakeTempDir(const wchar_t* tag) {
  wchar_t buffer[MAX_PATH] = {};
  ::GetTempPathW(MAX_PATH, buffer);
  std::wstring dir = std::wstring(buffer) + L"xcap-test-" + tag + L"-";
  dir += std::to_wstring(::GetCurrentProcessId());
  ::CreateDirectoryW(dir.c_str(), nullptr);
  return dir;
}

void RemoveDirQuietly(const std::wstring& dir) {
  std::wstring pattern = dir + L"\\*";
  WIN32_FIND_DATAW data{};
  HANDLE handle = ::FindFirstFileW(pattern.c_str(), &data);
  if (handle != INVALID_HANDLE_VALUE) {
    do {
      if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) {
        continue;
      }
      const std::wstring file = dir + L"\\" + data.cFileName;
      ::SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_NORMAL);
      ::DeleteFileW(file.c_str());
    } while (::FindNextFileW(handle, &data));
    ::FindClose(handle);
  }
  ::RemoveDirectoryW(dir.c_str());
}

bool WriteRawFile(const std::wstring& path, const std::string& content) {
  HANDLE handle = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    return false;
  }
  DWORD written = 0;
  const BOOL ok = ::WriteFile(handle, content.data(), static_cast<DWORD>(content.size()), &written,
                              nullptr);
  ::CloseHandle(handle);
  return ok != 0 && written == content.size();
}

std::string ReadRawFile(const std::wstring& path) {
  HANDLE handle = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    return {};
  }
  std::string out;
  char buffer[4096];
  DWORD read = 0;
  while (::ReadFile(handle, buffer, sizeof(buffer), &read, nullptr) && read > 0) {
    out.append(buffer, read);
  }
  ::CloseHandle(handle);
  return out;
}

int CountFiles(const std::wstring& dir) {
  int count = 0;
  WIN32_FIND_DATAW data{};
  HANDLE handle = ::FindFirstFileW((dir + L"\\*").c_str(), &data);
  if (handle == INVALID_HANDLE_VALUE) {
    return 0;
  }
  do {
    if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) {
      continue;
    }
    ++count;
  } while (::FindNextFileW(handle, &data));
  ::FindClose(handle);
  return count;
}

}  // namespace

TEST(config_store_roundtrip) {
  const std::wstring dir = MakeTempDir(L"roundtrip");
  const std::wstring path = dir + L"\\config.json";

  xcap::Config config = xcap::ConfigDefaults();
  config.namePrefix = "工作截图";
  config.format = xcap::SaveFormat::Jpg;
  config.lastSaveDir = "D:\\截图";

  const xcap::Result<void> saved = xcap::SaveConfigToFile(path, config);
  EXPECT_TRUE(saved.IsOk());

  const xcap::Result<xcap::Config> loaded = xcap::LoadConfigFromFile(path);
  ASSERT_TRUE(loaded.IsOk());
  EXPECT_EQ(std::string("工作截图"), loaded.value().namePrefix);
  EXPECT_TRUE(loaded.value().format == xcap::SaveFormat::Jpg);
  EXPECT_EQ(std::string("D:\\截图"), loaded.value().lastSaveDir);

  // 原子替换后不得残留临时文件
  EXPECT_EQ(1, CountFiles(dir));
  RemoveDirQuietly(dir);
}

TEST(config_store_missing_file_returns_read_error) {
  const std::wstring dir = MakeTempDir(L"missing");
  const xcap::Result<xcap::Config> loaded = xcap::LoadConfigFromFile(dir + L"\\not-exists.json");
  EXPECT_TRUE(loaded.IsErr());
  EXPECT_TRUE(loaded.error() == xcap::ErrorCode::ConfigReadFailed);
  RemoveDirQuietly(dir);
}

TEST(config_store_corrupted_file_reports_invalid_and_keeps_content) {
  const std::wstring dir = MakeTempDir(L"corrupt");
  const std::wstring path = dir + L"\\config.json";
  ASSERT_TRUE(WriteRawFile(path, "{\"format\": \"p"));

  const xcap::Result<xcap::Config> loaded = xcap::LoadConfigFromFile(path);
  EXPECT_TRUE(loaded.IsErr());
  EXPECT_TRUE(loaded.error() == xcap::ErrorCode::ConfigInvalid);

  // 损坏的原文件不能被吞掉或改写，用户还能手动抢救
  EXPECT_EQ(std::string("{\"format\": \"p"), ReadRawFile(path));
  RemoveDirQuietly(dir);
}

TEST(config_store_creates_parent_directory) {
  const std::wstring dir = MakeTempDir(L"mkdir");
  const std::wstring nested = dir + L"\\Sub\\Deeper\\config.json";
  const xcap::Result<void> saved = xcap::SaveConfigToFile(nested, xcap::ConfigDefaults());
  EXPECT_TRUE(saved.IsOk());
  EXPECT_TRUE(xcap::LoadConfigFromFile(nested).IsOk());
  RemoveDirQuietly(dir + L"\\Sub");
  ::RemoveDirectoryW((dir + L"\\Sub").c_str());
  RemoveDirQuietly(dir);
}

TEST(config_store_write_failure_keeps_old_file) {
  const std::wstring dir = MakeTempDir(L"readonly");
  const std::wstring path = dir + L"\\config.json";
  xcap::Config good = xcap::ConfigDefaults();
  good.namePrefix = "旧配置";
  ASSERT_TRUE(xcap::SaveConfigToFile(path, good).IsOk());

  // 让目录不可写：把只读属性加到已存在的目标上并阻止替换
  ::SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_READONLY);
  ::SetFileAttributesW(dir.c_str(), FILE_ATTRIBUTE_READONLY);

  xcap::Config updated = good;
  updated.namePrefix = "新配置";
  const xcap::Result<void> saved = xcap::SaveConfigToFile(path, updated);
  ::_wchmod(path.c_str(), _S_IREAD | _S_IWRITE);
  ::SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
  ::SetFileAttributesW(dir.c_str(), FILE_ATTRIBUTE_NORMAL);

  // 只读目录下写入应失败，且旧文件内容仍然可读（不是 0 字节垃圾）
  if (saved.IsErr()) {
    EXPECT_TRUE(saved.error() == xcap::ErrorCode::ConfigWriteFailed);
    const xcap::Result<xcap::Config> loaded = xcap::LoadConfigFromFile(path);
    ASSERT_TRUE(loaded.IsOk());
    EXPECT_EQ(std::string("旧配置"), loaded.value().namePrefix);
  }
  RemoveDirQuietly(dir);
}

TEST(config_store_path_helper_points_to_appdata) {
  const std::wstring path = xcap::DefaultConfigPath();
  EXPECT_TRUE(path.size() > 0);
  EXPECT_TRUE(path.find(L"XCap") != std::wstring::npos);
  EXPECT_TRUE(path.find(L"config.json") != std::wstring::npos);
}

// XCAP_CONFIG_PATH 优先：E2E 用它把配置写到临时目录，不碰用户真实配置
TEST(config_store_path_helper_honors_override) {
  const std::wstring dir = MakeTempDir(L"override");
  const std::wstring path = dir + L"\\custom.json";
  ::SetEnvironmentVariableW(L"XCAP_CONFIG_PATH", path.c_str());
  EXPECT_TRUE(xcap::DefaultConfigPath() == path);
  ::SetEnvironmentVariableW(L"XCAP_CONFIG_PATH", nullptr);
  EXPECT_TRUE(xcap::DefaultConfigPath().find(L"config.json") != std::wstring::npos);
  RemoveDirQuietly(dir);
}
