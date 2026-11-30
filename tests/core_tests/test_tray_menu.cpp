#include "TestRunner.h"

#include <string>

#include "shell/TrayMenu.h"

using xcap::TrayCommand;
using xcap::TrayMenu;

// PRD §7.6：6 项、两组分隔线分三段〔开始截图/长截图〕｜〔打开截图文件夹/设置/开机自启〕｜〔退出〕
TEST(tray_menu_items_match_product_order) {
  const auto& items = TrayMenu::Items();
  ASSERT_EQ(static_cast<size_t>(6), items.size());
  EXPECT_TRUE(items[0].command == TrayCommand::Screenshot);
  EXPECT_TRUE(items[1].command == TrayCommand::LongScreenshot);
  EXPECT_TRUE(items[2].command == TrayCommand::OpenFolder);
  EXPECT_TRUE(items[3].command == TrayCommand::Settings);
  EXPECT_TRUE(items[4].command == TrayCommand::ToggleAutoStart);
  EXPECT_TRUE(items[5].command == TrayCommand::Exit);

  EXPECT_TRUE(std::wstring(L"开始截图") == items[0].label);
  EXPECT_TRUE(std::wstring(L"长截图") == items[1].label);
  EXPECT_TRUE(std::wstring(L"打开截图文件夹") == items[2].label);
  EXPECT_TRUE(std::wstring(L"设置") == items[3].label);
  EXPECT_TRUE(std::wstring(L"开机自启") == items[4].label);
  EXPECT_TRUE(std::wstring(L"退出") == items[5].label);
}

// 分隔线挂在"下一项的上边"：第 3 项与第 6 项各一条，正好三段
TEST(tray_menu_separators_split_three_groups) {
  const auto& items = TrayMenu::Items();
  int separators = 0;
  for (size_t i = 0; i < items.size(); ++i) {
    if (items[i].separatorBefore) {
      ++separators;
      const bool expected = (i == 2 || i == 5);
      EXPECT_TRUE(expected);
    }
  }
  EXPECT_EQ(2, separators);
}

// 只有「开机自启」是勾选项，且勾选态由注册表实际值决定（不烘进常量表）
TEST(tray_menu_only_autostart_is_checkable) {
  const auto& items = TrayMenu::Items();
  for (size_t i = 0; i < items.size(); ++i) {
    const bool expected = items[i].command == TrayCommand::ToggleAutoStart;
    EXPECT_TRUE(expected == items[i].checkable);
  }
  EXPECT_TRUE(TrayMenu::IsChecked(TrayCommand::ToggleAutoStart, true));
  EXPECT_FALSE(TrayMenu::IsChecked(TrayCommand::ToggleAutoStart, false));
  // 非勾选项无论自启状态如何都不显示勾
  EXPECT_FALSE(TrayMenu::IsChecked(TrayCommand::Screenshot, true));
  EXPECT_FALSE(TrayMenu::IsChecked(TrayCommand::Settings, true));
}

// 顶部只显示应用名，不显示版本号
TEST(tray_menu_title_has_no_version) {
  const std::wstring title = TrayMenu::Title();
  EXPECT_TRUE(title == L"XCap");
  EXPECT_TRUE(title.find_first_of(L"0123456789") == std::wstring::npos);
}
