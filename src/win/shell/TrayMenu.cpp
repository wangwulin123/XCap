#include "shell/TrayMenu.h"

namespace xcap {

const wchar_t* TrayMenu::Title() { return L"XCap"; }

const std::array<TrayMenuItem, TrayMenu::kItemCount>& TrayMenu::Items() {
  static const std::array<TrayMenuItem, kItemCount> kItems = {{
      {TrayCommand::Screenshot, L"开始截图", false, false},
      {TrayCommand::LongScreenshot, L"长截图", false, false},
      {TrayCommand::OpenFolder, L"打开截图文件夹", true, false},
      {TrayCommand::Settings, L"设置", false, false},
      {TrayCommand::ToggleAutoStart, L"开机自启", false, true},
      {TrayCommand::Exit, L"退出", true, false},
  }};
  return kItems;
}

bool TrayMenu::IsChecked(TrayCommand command, bool autoStartRegistered) {
  // 只有「开机自启」显示勾选，其余项永不显示
  return command == TrayCommand::ToggleAutoStart && autoStartRegistered;
}

}  // namespace xcap
