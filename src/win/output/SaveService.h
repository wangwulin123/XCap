// 另存为：默认文件名与初始目录（实施计划 T1.8a）
// 目录回退与命名是纯逻辑，磁盘存在性通过回调注入，测试不依赖机器状态。
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ConfigModel.h"
#include "FileNameGenerator.h"
#include "IScreenCapture.h"
#include "output/ImageCodecWic.h"
#include "result.h"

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

// 另存为对话框（实施计划 T1.8b）
struct SaveDialogOptions {
  std::wstring initialDirectory;         // 初始目录
  std::wstring defaultFileName;          // 预填文件名（不含路径）
  SaveFormat format = SaveFormat::Png;   // 初始类型：决定过滤器与扩展名

  // 测试注入：非空时不创建任何窗口，直接把它当作用户确认的路径返回
  std::wstring presetPathForTest;
  // 测试注入：true 时不创建任何窗口，直接返回"用户取消"
  bool simulateCancelForTest = false;

  // 对话框的属主窗口（HWND，避免头文件引入 windows.h 用 void*）：
  // 遮罩/浮层都是 WS_EX_TOPMOST，不设属主时系统对话框会被压在最下面（用户以为没反应）
  void* ownerWindow = nullptr;
};

struct SaveDialogResult {
  std::wstring path;
  SaveFormat format = SaveFormat::Png;
};

// 让扩展名与所存格式一致（纯函数）：
// 没有扩展名 → 追加；还是另一截图扩展名（png/jpg/jpeg）→ 替换；
// 用户自己写的其它扩展名（如 .txt）保持不动，不擅自改写用户输入。
std::wstring EnsureExtension(const std::wstring& path, SaveFormat format);

// 弹出系统另存为对话框（PNG/JPEG 两种类型，切换时扩展名联动）；
// 用户取消返回 ErrorCode::SaveCanceled，不当作失败处理。
Result<SaveDialogResult> ShowSaveDialog(const SaveDialogOptions& options);

// 原子保存（实施计划 T1.8c）：先编码到同目录 .tmp，再 MoveFileEx 覆盖目标，
// 中途失败（编码/写入/替换）都不留下半张图或 0 字节残留。
// 成功后把所在目录记入 config->lastSaveDir 并落盘；configFilePath 为空时用默认配置路径。
// 记忆目录失败不影响"图已经存好"这个事实，因此不向上报错。
Result<void> SaveScreenshot(const CapturedBitmap& bitmap, const std::wstring& targetPath,
                            SaveFormat format, Config* config = nullptr,
                            const std::wstring& configFilePath = std::wstring());

// 流式保存（超长图专用）：逐行取像素直接编码进 .tmp，再原子替换目标。
// 与 SaveScreenshot 的原子性、记忆目录语义一致；要求编码期间 width/height 不变
Result<void> SaveScreenshotStreaming(int width, int height, const std::wstring& targetPath,
                                     SaveFormat format, const StreamRowSource& rows,
                                     Config* config = nullptr,
                                     const std::wstring& configFilePath = std::wstring());

}  // namespace xcap
