// 托盘菜单模型（PRD §7.6 / 原型 P06）
//
// 只描述"有哪些项、怎么分组、哪个能勾"，不含任何窗口与绘制；
// 尺寸/配色一律走 core/DesignTokens.h（tok::kMenu*），避免两处数值。
#pragma once

#include <array>
#include <cstddef>

namespace xcap {

enum class TrayCommand {
  Screenshot,       // 开始截图
  LongScreenshot,   // 长截图
  OpenFolder,       // 打开截图文件夹
  Settings,         // 设置
  ToggleAutoStart,  // 开机自启（勾选项）
  Exit,             // 退出
};

struct TrayMenuItem {
  TrayCommand command = TrayCommand::Screenshot;
  const wchar_t* label = L"";
  // 分隔线挂在项的上边：第 3 项与第 6 项各一条，正好把 6 项分成三段
  bool separatorBefore = false;
  bool checkable = false;
};

class TrayMenu {
 public:
  static constexpr size_t kItemCount = 6;
  static constexpr size_t kSeparatorCount = 2;

  // 顶部只显示应用名，不显示版本号（PRD §7.6）
  static const wchar_t* Title();

  static const std::array<TrayMenuItem, kItemCount>& Items();

  // 勾选态是运行时状态（来自开机自启的实际注册状态），不烘进常量表
  static bool IsChecked(TrayCommand command, bool autoStartRegistered);
};

}  // namespace xcap
