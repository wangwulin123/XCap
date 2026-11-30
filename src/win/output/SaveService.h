// 另存为：默认文件名与初始目录（实施计划 T1.8a）
// 目录回退与命名是纯逻辑，磁盘存在性通过回调注入，测试不依赖机器状态。
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ConfigModel.h"
#include "FileNameGenerator.h"

namespace xcap {

// 目录存在性判定：测试注入假实现；生产路径传空则默认相信记忆目录可用
using DirectoryExistsFn = std::function<bool(const std::string&)>;

// 解析保存初始目录（UTF-8）：
// - lastSaveDir 为空、非本地绝对路径、或 dirExists 判定不存在 → 图片目录\Screenshots
// - 否则沿用 lastSaveDir
// - 图片目录本身非法（空/UNC/相对）→ 返回空串，由调用方兜底
std::string ResolveSaveDirectory(const std::string& lastSaveDir, const std::string& picturesDir,
                                 const DirectoryExistsFn& dirExists = {});

// 默认文件名：日期模式用注入时间；自增模式扫描既有文件名取下一个序号，
// 序号用尽时回退日期命名——任何情况下都要有一个能直接用的名字。
std::string MakeDefaultSaveFileName(const Config& config, const DateTime& now,
                                    const std::vector<std::string>& existingNames);

// 生产环境初始目录：解析 + 确保目录真实存在（默认 Screenshots 可能还没建过）
std::string ResolveInitialSaveDirectory(const Config& config);

// 读取目录内文件名（UTF-8，供自增序号扫描）；目录不可读返回空列表
std::vector<std::string> ListFileNamesUtf8(const std::wstring& directory);

}  // namespace xcap
