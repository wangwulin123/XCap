// 运行日志的文件名规则（实施计划 T0.9b）
// 纯函数：时间与进程号都由调用方注入，便于测试；不含任何平台头。
#pragma once

#include <cstdint>
#include <string>

#include "FileNameGenerator.h"

namespace xcap {

// 日志文件名：xcap-20261130-142208-p15872.log
// - 日期+时间：同一台机器上按启动先后可排序，一眼能定位"哪次启动"
// - 进程号：区分同一秒内的多次启动，也方便把日志与任务管理器里的进程对上
std::string MakeLogFileName(const DateTime& now, uint32_t processId);

}  // namespace xcap
