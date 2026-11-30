// 开机自启：读写 HKCU\...\Run（实施计划 T3.4b/T3.4c）
//
// 值名固定 "XCap"、内容由 core/AutoStartRules 生成（带引号 + --minimized）。
// 键路径与值名可注入：单测用临时键，E2E 用环境变量指向不可写的键验证失败回滚。
#pragma once

#include <windows.h>

#include <string>

#include "result.h"

namespace xcap {

class AutoStartService {
 public:
  AutoStartService();
  // 测试用：指定 HKCU 下的键路径与值名
  AutoStartService(std::wstring keyPath, std::wstring valueName);

  // 写入 `"<exe>" --minimized`；键不可写时返回 AutoStartWriteFailed
  Result<void> Enable(const std::wstring& exePath);
  // 删除值；值本来不存在也算成功
  Result<void> Disable();

  // 按注册表实际值回显：只有「就是本程序 + 带 --minimized」才算开启
  bool IsEnabledFor(const std::wstring& exePath) const;
  // 当前实际值（空表示没有）；日志与排查用
  std::wstring CurrentCommand() const;

  const std::wstring& keyPath() const { return keyPath_; }
  const std::wstring& valueName() const { return valueName_; }

 private:
  std::wstring keyPath_;
  std::wstring valueName_;
};

}  // namespace xcap
