// 配置文件存储（win）：原子写 + 损坏回退（实施计划 T0.4c / D12）
#pragma once

#include <string>

#include "ConfigModel.h"
#include "result.h"

namespace xcap {

// %AppData%\XCap\config.json
std::wstring DefaultConfigPath();

// 读取：文件缺失返回 ConfigReadFailed；内容损坏返回 ConfigInvalid（不改动原文件）
Result<Config> LoadConfigFromFile(const std::wstring& path);

// 写入：先写同目录临时文件再原子替换，避免断电/崩溃留下半截配置
Result<void> SaveConfigToFile(const std::wstring& path, const Config& config);

}  // namespace xcap
