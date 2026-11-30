#include "TestRunner.h"

#include <windows.h>

#include <cmath>
#include <string>

#include "capture/MonitorManager.h"
#include "shell/TrayMenu.h"
#include "ui/D2DRenderer.h"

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

// 尺寸全部由令牌推出：内边距 7 + 头部 44 + 6×36 + 2×11 + 7 = 296；宽 226
TEST(tray_menu_layout_matches_prototype) {
  const xcap::TrayMenuLayout layout = xcap::SolveTrayMenuLayout();
  EXPECT_NEAR(226.f, layout.width, 0.01f);
  EXPECT_NEAR(296.f, layout.height, 0.01f);
  // 首项顶边 = 内边距 + 头部；每项高 36、左右各留 7
  EXPECT_NEAR(51.f, layout.items[0].y, 0.01f);
  EXPECT_NEAR(7.f, layout.items[0].x, 0.01f);
  EXPECT_NEAR(212.f, layout.items[0].w, 0.01f);
  EXPECT_NEAR(36.f, layout.items[0].h, 0.01f);
  for (size_t i = 1; i < layout.items.size(); ++i) {
    const float expected = layout.items[i - 1].y + 36.f +
                           (xcap::TrayMenu::Items()[i].separatorBefore ? 11.f : 0.f);
    EXPECT_NEAR(expected, layout.items[i].y, 0.01f);
  }
  EXPECT_NEAR(253.f, layout.items[5].y, 0.01f);
  // 分隔线在占位块中间：上下各留 5px
  EXPECT_NEAR(128.f, layout.separators[0], 0.01f);
  EXPECT_NEAR(247.f, layout.separators[1], 0.01f);
}

// 贴工作区右下角，与任务栏留 8px、与右缘留 12px
TEST(tray_menu_position_anchors_bottom_right) {
  const xcap::TrayMenuLayout layout = xcap::SolveTrayMenuLayout();
  const xcap::RectF position = xcap::SolveTrayMenuPosition(xcap::RectF{0.f, 0.f, 3440.f, 1368.f}, layout);
  EXPECT_NEAR(3202.f, position.x, 0.01f);
  EXPECT_NEAR(1064.f, position.y, 0.01f);
  EXPECT_NEAR(226.f, position.w, 0.01f);
  EXPECT_NEAR(296.f, position.h, 0.01f);
}

// 真窗：宽度/高度按 150% 换算成物理像素，贴在该屏工作区右下角
TEST(tray_menu_window_geometry_matches_layout) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());

  xcap::TrayMenuWindow menu;
  ASSERT_TRUE(menu.Create(::GetModuleHandleW(nullptr), &renderer));
  EXPECT_FALSE(menu.IsVisible());

  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  const xcap::RectF workArea = xcap::PhysicalToDip(monitor.physicalWork, monitor);
  menu.Show(monitor, workArea, true);
  EXPECT_TRUE(menu.IsVisible());
  EXPECT_TRUE(::IsWindowVisible(menu.hwnd()) != FALSE);

  const xcap::RectF rect = menu.physicalRect();
  const uint32_t dpi = static_cast<uint32_t>(monitor.scale * 96.f + 0.5f);
  EXPECT_TRUE(rect.w == xcap::tok::RoundToPx(xcap::tok::kMenuW, dpi));
  EXPECT_TRUE(std::abs((monitor.physicalWork.Right() - static_cast<int>(rect.x + rect.w)) -
                       xcap::tok::RoundToPx(xcap::tok::kMenuAnchorRight, dpi)) <= 1);
  EXPECT_TRUE(std::abs((monitor.physicalWork.Bottom() - static_cast<int>(rect.y + rect.h)) -
                       xcap::tok::RoundToPx(xcap::tok::kMenuAnchorGap, dpi)) <= 1);

  // 六项自上而下排布，每项高 36 DIP，宽度撑满菜单内边距之内
  for (int i = 0; i < 6; ++i) {
    const xcap::Rect item = menu.ButtonRectForTest(i);
    EXPECT_TRUE(item.w == xcap::tok::RoundToPx(xcap::tok::kMenuW - xcap::tok::kMenuPad * 2.f, dpi));
    EXPECT_TRUE(item.h == xcap::tok::RoundToPx(xcap::tok::kMenuItemH, dpi));
    EXPECT_TRUE(std::abs((item.x - static_cast<int>(rect.x)) -
                         xcap::tok::RoundToPx(xcap::tok::kMenuPad, dpi)) <= 1);
    if (i > 0) {
      const xcap::Rect previous = menu.ButtonRectForTest(i - 1);
      const int gap = xcap::TrayMenu::Items()[static_cast<size_t>(i)].separatorBefore
                          ? xcap::tok::RoundToPx(xcap::tok::kMenuSepH + xcap::tok::kMenuSepMargin * 2.f, dpi)
                          : 0;
      EXPECT_TRUE(std::abs(item.y - (previous.y + previous.h + gap)) <= 1);
    }
  }
  // 越界索引不返回垃圾矩形
  const xcap::Rect none = menu.ButtonRectForTest(9);
  EXPECT_TRUE(none.w == 0 && none.h == 0);

  menu.Hide();
  EXPECT_FALSE(menu.IsVisible());
}

// 悬停 / ↑↓ / Enter / Esc：键盘与鼠标走同一套 hover 索引
TEST(tray_menu_hover_keyboard_and_escape) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());
  xcap::TrayMenuWindow menu;
  ASSERT_TRUE(menu.Create(::GetModuleHandleW(nullptr), &renderer));
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  const xcap::RectF workArea = xcap::PhysicalToDip(monitor.physicalWork, monitor);

  menu.Show(monitor, workArea, false);
  const xcap::RectF origin = menu.physicalRect();

  // 鼠标移到第 3 项（打开截图文件夹）中心
  const xcap::Rect item2 = menu.ButtonRectForTest(2);
  const LPARAM at2 = MAKELPARAM(item2.x - static_cast<int>(origin.x) + item2.w / 2,
                                item2.y - static_cast<int>(origin.y) + item2.h / 2);
  ::SendMessageW(menu.hwnd(), WM_MOUSEMOVE, 0, at2);
  EXPECT_EQ(2, menu.hoverIndex());

  // ↓ 到第 4 项、↑ 回第 3 项；从首项再 ↑ 应绕到末项
  ::SendMessageW(menu.hwnd(), WM_KEYDOWN, VK_DOWN, 0);
  EXPECT_EQ(3, menu.hoverIndex());
  ::SendMessageW(menu.hwnd(), WM_KEYDOWN, VK_UP, 0);
  EXPECT_EQ(2, menu.hoverIndex());
  ::SendMessageW(menu.hwnd(), WM_KEYDOWN, VK_UP, 0);
  ::SendMessageW(menu.hwnd(), WM_KEYDOWN, VK_UP, 0);
  EXPECT_EQ(0, menu.hoverIndex());
  ::SendMessageW(menu.hwnd(), WM_KEYDOWN, VK_UP, 0);
  EXPECT_EQ(5, menu.hoverIndex());
  ::SendMessageW(menu.hwnd(), WM_KEYDOWN, VK_DOWN, 0);
  EXPECT_EQ(0, menu.hoverIndex());

  // Esc：收起并通知调用方
  bool dismissed = false;
  menu.SetOnDismiss([&dismissed]() { dismissed = true; });
  ::SendMessageW(menu.hwnd(), WM_KEYDOWN, VK_ESCAPE, 0);
  EXPECT_FALSE(menu.IsVisible());
  EXPECT_TRUE(dismissed);

  // 再弹出，Enter 激活当前悬停项（末项＝退出）
  xcap::TrayCommand activated = xcap::TrayCommand::Screenshot;
  bool gotActivate = false;
  menu.SetOnActivate([&](xcap::TrayCommand command) {
    activated = command;
    gotActivate = true;
  });
  menu.Show(monitor, workArea, false);
  ::SendMessageW(menu.hwnd(), WM_KEYDOWN, VK_UP, 0);  // -1 → 末项
  EXPECT_EQ(5, menu.hoverIndex());
  ::SendMessageW(menu.hwnd(), WM_KEYDOWN, VK_RETURN, 0);
  EXPECT_TRUE(gotActivate);
  EXPECT_TRUE(activated == xcap::TrayCommand::Exit);
  EXPECT_FALSE(menu.IsVisible());

  // 鼠标点第 1 项（开始截图）
  menu.Show(monitor, workArea, false);
  const xcap::RectF origin2 = menu.physicalRect();
  const xcap::Rect item0 = menu.ButtonRectForTest(0);
  const LPARAM at0 = MAKELPARAM(item0.x - static_cast<int>(origin2.x) + item0.w / 2,
                                item0.y - static_cast<int>(origin2.y) + item0.h / 2);
  ::SendMessageW(menu.hwnd(), WM_LBUTTONUP, 0, at0);
  EXPECT_TRUE(activated == xcap::TrayCommand::Screenshot);
  EXPECT_FALSE(menu.IsVisible());
}

// DPI 变化：DIP 布局不变，物理尺寸/位置按新缩放重算（200% 下宽高翻倍、仍贴右下）
TEST(tray_menu_adapts_to_dpi_change) {
  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize());
  xcap::TrayMenuWindow menu;
  ASSERT_TRUE(menu.Create(::GetModuleHandleW(nullptr), &renderer));
  const xcap::MonitorInfo monitor = xcap::EnumerateMonitors().front();
  const xcap::RectF workArea = xcap::PhysicalToDip(monitor.physicalWork, monitor);

  menu.Show(monitor, workArea, false);
  ::SendMessageW(menu.hwnd(), WM_DPICHANGED, MAKELPARAM(192, 192), 0);  // 192 dpi ＝ 200%

  const xcap::RectF rect = menu.physicalRect();
  EXPECT_TRUE(rect.w == xcap::tok::RoundToPx(menu.layout().width, 192));
  EXPECT_TRUE(rect.h == xcap::tok::RoundToPx(menu.layout().height, 192));
  // 仍贴同一块 DIP 工作区的右下角：右缘距 DIP 工作区右缘 12、下缘距底 8（按 200% 换算）
  const xcap::RectF expectedPosition = xcap::SolveTrayMenuPosition(workArea, menu.layout());
  const int expectedRightGap = xcap::tok::RoundToPx(
      (workArea.x + workArea.w) - (expectedPosition.x + expectedPosition.w), 192);
  EXPECT_TRUE(std::abs((monitor.physicalBounds.x + xcap::tok::RoundToPx(workArea.w, 192) -
                        static_cast<int>(rect.x + rect.w)) -
                       expectedRightGap) <= 2);
  menu.Hide();
}
