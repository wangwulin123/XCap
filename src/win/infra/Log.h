// 运行日志（实施计划 T0.9）：业务代码唯一需要包含的日志头
//
// 为什么不在这里再包一层 INFO/WARN/ERROR 宏：spdlog 已经提供了
// SPDLOG_INFO / SPDLOG_WARN / SPDLOG_ERROR（含编译期格式检查），再包一层只会多一层间接、
// 丢掉 fmt 的静态格式串检查。本头负责的是"用哪个日志器、写到哪个文件、什么级别"，
// 以及把宽字符串（路径、窗口标题）转成可读的 UTF-8。
//
// 用法：
//   #include "infra/Log.h"
//   SPDLOG_INFO("唤起遮罩 光标=({},{})", x, y);
//   SPDLOG_ERROR("抓屏失败 屏幕={} 错误码={}", ToUtf8(path), static_cast<int>(code));
//
// 规范：
// - 每次启动一个文件：<日志目录>\xcap-YYYYMMDD-HHMMSS-p<pid>.log（见 core/LogFile.h）
// - 目录：%LocalAppData%\XCap\logs（见 infra/PathsWin.h）
// - 只记"异常分支 + 关键分支"：逐帧路径（悬停命中、遮罩重绘）不许打日志，避免拖慢 16ms 预算
#pragma once

#include <spdlog/spdlog.h>

#include <string>
#include <string_view>

namespace xcap {

// 初始化文件日志；directory 为空或建不起文件时返回 false（只影响日志，不影响主流程）
bool InitializeLogging(const std::wstring& directory);
// 落盘并释放日志器；进程退出前调用。之后仍可安全打日志，只是不再写文件
void ShutdownLogging();
// 当前日志文件完整路径；未初始化返回空串
std::wstring LogFilePath();
// 是否已成功初始化（未初始化时 SPDLOG_* 走空日志器，静默丢弃）
bool LoggingActive();

// 宽字符串转 UTF-8（日志里打路径/标题用）；非法输入返回空串
std::string ToUtf8(std::wstring_view text);

namespace detail {

// 静默默认日志器：任何包含本头的翻译单元在静态初始化期就装上它。
// 目的：初始化日志之前（以及没有日志目录的测试进程）打日志既不写 stdout 也不丢进默认日志器，
// 避免 spdlog 默认日志器污染 GUI/测试输出。
struct SilentDefaultLogger {
  SilentDefaultLogger();
};
inline SilentDefaultLogger g_silentDefaultLogger;

}  // namespace detail

}  // namespace xcap
