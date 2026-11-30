// 托盘图标：添加/更新/删除，并在资源管理器重启后自动恢复（实施计划 T0.7c）
#pragma once

#include <windows.h>

#include <string>

namespace xcap {

class TrayService {
 public:
  TrayService() = default;
  ~TrayService();

  TrayService(const TrayService&) = delete;
  TrayService& operator=(const TrayService&) = delete;

  // 创建托盘图标；callbackMessage 为图标事件回调消息（如 kMsgTrayIcon）
  bool Create(HWND owner, UINT callbackMessage, UINT iconId);
  void Destroy();
  bool IsCreated() const { return created_; }

  void SetTooltip(const std::wstring& text);

  // 收到 TaskbarCreated 广播后调用：先移除残留再把图标加回来
  void RestoreAfterExplorerRestart();

  // "TaskbarCreated" 注册消息 id；资源管理器启动时向所有顶层窗口广播
  static UINT TaskbarCreatedMessage();

 private:
  bool AddIcon();

  HWND owner_ = nullptr;
  UINT callbackMessage_ = 0;
  UINT iconId_ = 0;
  bool created_ = false;
  HICON icon_ = nullptr;
  std::wstring tooltip_ = L"XCap 截图";
};

}  // namespace xcap
