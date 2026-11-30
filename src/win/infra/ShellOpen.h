// 打开截图文件夹（T3.5b/T3.5c）：解析目标目录并用资源管理器打开，失败回退「图片」目录
#pragma once

#include <string>

#include "ConfigModel.h"

namespace xcap {

struct OpenFolderResult {
  bool opened = false;
  std::wstring directory;  // 实际打开的目录；失败为空
  bool fellBack = false;   // 是否回退到了「图片」根目录
};

// 目标：上次保存目录（安全且存在）→ 否则「图片\Screenshots」；绝不打开 UNC/网络路径
OpenFolderResult OpenScreenshotFolder(const Config& config);

// 用系统默认方式打开一个目录；返回是否成功（ShellExecute 返回值 > 32）
bool ShellOpenDirectory(const std::wstring& directory);

}  // namespace xcap
