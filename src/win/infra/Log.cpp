#include "infra/Log.h"

#include <windows.h>

#include <chrono>
#include <memory>
#include <string>

#include "LogFile.h"
#include "infra/PathsWin.h"
#include "spdlog/sinks/basic_file_sink.h"
#include "spdlog/sinks/null_sink.h"

namespace xcap {
namespace {

// 日志格式：时间精确到毫秒、级别 5 字符对齐、线程号——出问题时先看"哪条线程在什么时候做了什么"
constexpr const char* kPattern = "[%Y-%m-%d %H:%M:%S.%e] [%l] [%t] %v";

bool g_initialized = false;
std::wstring g_logPath;

DateTime LocalNow() {
  SYSTEMTIME now{};
  ::GetLocalTime(&now);
  DateTime time;
  time.year = now.wYear;
  time.month = now.wMonth;
  time.day = now.wDay;
  time.hour = now.wHour;
  time.minute = now.wMinute;
  time.second = now.wSecond;
  return time;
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

// 日志器内部出错（写盘失败等）不抛给业务，只丢到调试器输出，避免日志把程序带崩
void OnSpdlogError(const std::string& message) {
  const std::string line = "[xcap][log] " + message + "\n";
  ::OutputDebugStringA(line.c_str());
}

std::shared_ptr<spdlog::logger> MakeNullLogger() {
  return std::make_shared<spdlog::logger>("null", std::make_shared<spdlog::sinks::null_sink_mt>());
}

spdlog::level::level_enum BuildDefaultLevel() {
#ifdef NDEBUG
  return spdlog::level::info;
#else
  return spdlog::level::debug;
#endif
}

}  // namespace

namespace detail {

SilentDefaultLogger::SilentDefaultLogger() {
  // 静态初始化期：空日志器 + 关闭级别，初始化日志之前的日志静默丢弃
  spdlog::set_default_logger(MakeNullLogger());
  spdlog::set_level(spdlog::level::off);
}

}  // namespace detail

std::string ToUtf8(std::wstring_view text) {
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

bool InitializeLogging(const std::wstring& directory) {
  if (g_initialized) {
    return true;  // 幂等：重复初始化沿用第一个日志文件
  }
  if (directory.empty()) {
    return false;
  }

  spdlog::set_error_handler(&OnSpdlogError);

  const std::string fileName = MakeLogFileName(LocalNow(), ::GetCurrentProcessId());
  const std::wstring path = directory + L"\\" + Utf8ToWide(fileName);

  try {
    auto logger = spdlog::basic_logger_mt("xcap", ToUtf8(path), /*truncate=*/true);
    logger->set_pattern(kPattern);
    logger->set_level(BuildDefaultLevel());
    logger->flush_on(spdlog::level::warn);
    spdlog::set_default_logger(logger);
    // 每 1s 兜底刷一次：崩溃前最后几条（最值钱的那几条）不至于丢在用户态缓冲里
    spdlog::flush_every(std::chrono::seconds(1));
  } catch (const spdlog::spdlog_ex& error) {
    OnSpdlogError(std::string("初始化日志文件失败: ") + error.what());
    spdlog::set_default_logger(MakeNullLogger());
    spdlog::set_level(spdlog::level::off);
    return false;
  }

  g_logPath = path;
  g_initialized = true;
  return true;
}

void ShutdownLogging() {
  if (!g_initialized) {
    return;
  }
  // 停掉 flush 线程并释放注册表里的日志器（日志内容在 drop 前已 flush）
  spdlog::shutdown();
  // 之后还可能有人打日志（退出路径/析构），塞一个空日志器，既不写盘也不报错
  spdlog::set_default_logger(MakeNullLogger());
  spdlog::set_level(spdlog::level::off);
  g_logPath.clear();
  g_initialized = false;
}

std::wstring LogFilePath() { return g_logPath; }

bool LoggingActive() { return g_initialized; }

}  // namespace xcap
