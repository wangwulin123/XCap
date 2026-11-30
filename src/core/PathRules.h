// 路径规则（纯 C++）：拦截网络路径与目录穿越，避免"打开文件夹"把用户带到共享盘
// 或让配置里的恶意路径被当作真实目录使用（实施计划 T0.6）
#pragma once

#include <functional>
#include <string>
#include <string_view>

namespace xcap {

// 判定是否为「安全的本地绝对路径」：
// - 允许 C:\...、D:/...、\\?\C:\...（本地长路径）
// - 拒绝 UNC（\\host\share、\\?\UNC\...）、相对路径、盘符裸写（C:）、含 .. 的穿越、控制字符
bool IsSafeLocalAbsolutePath(std::string_view path);

// 默认截图目录名（挂在系统「图片」下）
const char* DefaultScreenshotSubdirName();  // "Screenshots"

// 解析并确保默认截图目录可用：
// picturesDir 为空或不安全 → 返回空串（调用方回退到其它目录）
// 创建失败 → 回退到 picturesDir 本身
std::string ResolveScreenshotDir(std::string_view picturesDir,
                                 const std::function<bool(const std::string&)>& ensureDir);

// 在已记忆的目录与新目录之间做选择：记忆目录不可用（不安全/不存在）时使用默认目录
std::string PickSaveDirectory(std::string_view rememberedDir, std::string_view defaultDir,
                              const std::function<bool(const std::string&)>& dirExists);

// 「打开截图文件夹」的目标目录：
// - 记忆目录安全且存在 → 用它
// - 记忆目录是 UNC/相对/含 ..（不安全）或不存在 → 视为无记录，用 图片\Screenshots
// - 图片目录本身不安全 → 返回空串（调用方提示失败，绝不打开网络路径）
std::string ResolveOpenFolderTarget(std::string_view rememberedDir, std::string_view picturesDir,
                                    const std::function<bool(const std::string&)>& dirExists);

}  // namespace xcap
