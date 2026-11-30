#include "TestRunner.h"
#include "infra/Log.h"
#include "infra/PathsWin.h"

#include <windows.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace {

// 每个用例用完都关掉日志器，避免把句柄/全局级别泄漏给下一个用例
struct LogGuard {
  ~LogGuard() { xcap::ShutdownLogging(); }
};

std::wstring UniqueTempDir(const wchar_t* tag) {
  static int counter = 0;
  wchar_t temp[MAX_PATH] = {};
  ::GetTempPathW(MAX_PATH, temp);
  const std::wstring dir = std::wstring(temp) + L"xcap-log-" + tag + L"-" +
                           std::to_wstring(::GetCurrentProcessId()) + L"-" +
                           std::to_wstring(++counter);
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
  return dir;
}

std::string ReadAllUtf8(const std::wstring& path) {
  std::ifstream in(std::filesystem::path(path), std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::wstring FileNameOf(const std::wstring& path) {
  const size_t slash = path.find_last_of(L"\\/");
  return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

}  // namespace

// 每次启动一个文件：xcap-日期-时间-p进程号.log，写在给定目录下
TEST(logging_writes_run_scoped_file) {
  const std::wstring dir = UniqueTempDir(L"file");
  LogGuard guard;
  ASSERT_TRUE(xcap::InitializeLogging(dir));
  EXPECT_TRUE(xcap::LoggingActive());

  const std::wstring path = xcap::LogFilePath();
  const std::wstring name = FileNameOf(path);
  EXPECT_TRUE(name.rfind(L"xcap-", 0) == 0);
  EXPECT_TRUE(name.find(L"-p" + std::to_wstring(::GetCurrentProcessId()) + L".log") !=
              std::wstring::npos);
  EXPECT_TRUE(path.find(dir) == 0);

  SPDLOG_INFO("hello-info");
  SPDLOG_WARN("hello-warn {}", 42);
  SPDLOG_ERROR("中文日志 {}", 1);

  xcap::ShutdownLogging();
  EXPECT_FALSE(xcap::LoggingActive());

  const std::string content = ReadAllUtf8(path);
  EXPECT_TRUE(content.find("hello-info") != std::string::npos);
  EXPECT_TRUE(content.find("[info]") != std::string::npos);
  EXPECT_TRUE(content.find("hello-warn 42") != std::string::npos);
  EXPECT_TRUE(content.find("[warning]") != std::string::npos);
  EXPECT_TRUE(content.find("[error]") != std::string::npos);
  // 中文按 UTF-8 落盘，不出现乱码（乱码会变成 '?' 或替换字符）
  EXPECT_TRUE(content.find("中文日志 1") != std::string::npos);

  std::filesystem::remove_all(dir);
}

// 重复初始化沿用第一个文件：不会因为初始化两次就写出两个日志
TEST(logging_initialization_is_idempotent) {
  const std::wstring first = UniqueTempDir(L"idem-a");
  const std::wstring second = UniqueTempDir(L"idem-b");
  LogGuard guard;
  ASSERT_TRUE(xcap::InitializeLogging(first));
  const std::wstring path = xcap::LogFilePath();
  EXPECT_TRUE(xcap::InitializeLogging(second));
  EXPECT_TRUE(xcap::LogFilePath() == path);
  SPDLOG_INFO("only-one-file");
  xcap::ShutdownLogging();

  EXPECT_TRUE(ReadAllUtf8(path).find("only-one-file") != std::string::npos);
  // 第二个目录里不应有任何日志文件
  size_t filesInSecond = 0;
  for (const auto& entry : std::filesystem::directory_iterator(second)) {
    (void)entry;
    ++filesInSecond;
  }
  EXPECT_EQ(size_t{0}, filesInSecond);

  std::filesystem::remove_all(first);
  std::filesystem::remove_all(second);
}

// 日志建不起来时只返回 false，不能崩、也不能挡住后续正常初始化
TEST(logging_failure_is_non_fatal) {
  LogGuard guard;
  EXPECT_FALSE(xcap::InitializeLogging(std::wstring()));
  SPDLOG_ERROR("日志不可用时打日志也不能崩");
  EXPECT_FALSE(xcap::LoggingActive());

  EXPECT_FALSE(xcap::InitializeLogging(L"Z:\\xcap-no-such-dir\\logs"));
  SPDLOG_WARN("写不出文件时要能吃下这条日志");

  const std::wstring dir = UniqueTempDir(L"recover");
  EXPECT_TRUE(xcap::InitializeLogging(dir));
  SPDLOG_INFO("recovered");
  const std::wstring path = xcap::LogFilePath();
  xcap::ShutdownLogging();
  // 关闭后不再对外暴露路径，但文件仍在，内容完整落盘
  EXPECT_TRUE(xcap::LogFilePath().empty());
  EXPECT_TRUE(ReadAllUtf8(path).find("recovered") != std::string::npos);
  std::filesystem::remove_all(dir);
}

// 日志目录规范：%LocalAppData%\XCap\logs，且真实可创建
TEST(logging_directory_is_local_appdata_logs) {
  const std::wstring dir = xcap::EnsureLogsDirectory();
  ASSERT_TRUE(!dir.empty());
  EXPECT_TRUE(dir.find(L"XCap") != std::wstring::npos);
  const std::wstring suffix = L"logs";
  EXPECT_TRUE(dir.size() > suffix.size() &&
              dir.compare(dir.size() - suffix.size(), suffix.size(), suffix) == 0);
  const DWORD attributes = ::GetFileAttributesW(dir.c_str());
  EXPECT_TRUE(attributes != INVALID_FILE_ATTRIBUTES);
  EXPECT_TRUE((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0);
}

TEST(logging_to_utf8_converts_chinese) {
  EXPECT_EQ(std::string("\xE6\x88\xAA\xE5\x9B\xBE"), xcap::ToUtf8(L"截图"));
  EXPECT_TRUE(xcap::ToUtf8(L"").empty());
}
