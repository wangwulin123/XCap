// 目录与路径解析（win）：配置目录、临时工作目录、图片已知文件夹（实施计划 T0.4d）
#pragma once

#include <string>

namespace xcap {

// %AppData%\XCap
std::wstring AppDataXCapDir();

// 长图分片与临时帧目录：%TEMP%\XCap
std::wstring TempWorkDir();

// 系统「图片」已知文件夹；查询失败时返回空串
std::wstring PicturesKnownFolder();

// 系统「图片」已知文件夹；查询失败时回退到 %USERPROFILE%\Pictures
std::wstring PicturesKnownFolderOrFallback();

// 逐级创建目录；已存在返回 true
bool EnsureDirectoryExists(const std::wstring& dir);

}  // namespace xcap
