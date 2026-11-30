// 快捷键规则（T3.3a）：合法性、系统保留、常见占用对照。
// 这些规则只决定"能不能保存"和"给用户什么解释"，真正的占用判定仍是 RegisterHotKey。
#include "TestRunner.h"

#include "HotkeyRules.h"
#include "HotkeyText.h"

namespace {

xcap::HotkeySpec Make(bool ctrl, bool alt, bool shift, bool win, unsigned int vk) {
  xcap::HotkeySpec spec;
  spec.ctrl = ctrl;
  spec.alt = alt;
  spec.shift = shift;
  spec.win = win;
  spec.vk = vk;
  return spec;
}

}  // namespace

TEST(hotkey_rules_accept_normal_combination) {
  const xcap::HotkeyCheck check = xcap::CheckHotkey(Make(true, false, true, false, 'A'));
  EXPECT_TRUE(check.problem == xcap::HotkeyProblem::None);
  // Ctrl+Shift+A 是国内 QQ 的经典默认键，合法但会提示占用者
  EXPECT_EQ(std::string("QQ"), std::string(check.owner));
}

TEST(hotkey_rules_reject_single_key) {
  const xcap::HotkeyCheck check = xcap::CheckHotkey(Make(false, false, false, false, 'B'));
  EXPECT_TRUE(check.problem == xcap::HotkeyProblem::MissingModifier);
}

TEST(hotkey_rules_reject_modifier_only) {
  // 只按住修饰键、没有主键
  EXPECT_TRUE(xcap::CheckHotkey(Make(true, false, false, false, 0)).problem ==
              xcap::HotkeyProblem::MissingKey);
  // 主键本身是修饰键也算缺主键
  EXPECT_TRUE(xcap::CheckHotkey(Make(true, false, false, false, 0x11)).problem ==
              xcap::HotkeyProblem::MissingKey);
}

TEST(hotkey_rules_reject_system_reserved) {
  struct Case {
    bool ctrl;
    bool alt;
    bool shift;
    bool win;
    unsigned int vk;
  };
  const Case cases[] = {
      {true, true, false, false, 0x2E},   // Ctrl+Alt+Del
      {false, true, false, false, 0x09},  // Alt+Tab
      {false, false, false, true, 'L'},   // Win+L 锁屏
      {true, false, true, false, 0x1B},   // Ctrl+Shift+Esc
      {false, true, false, false, 0x73},  // Alt+F4
  };
  for (const Case& item : cases) {
    const xcap::HotkeyCheck check =
        xcap::CheckHotkey(Make(item.ctrl, item.alt, item.shift, item.win, item.vk));
    EXPECT_TRUE(check.problem == xcap::HotkeyProblem::Reserved);
  }
  // 相近但合法的组合不能被误判：Ctrl+Shift+Del / Ctrl+Alt+A
  EXPECT_TRUE(xcap::CheckHotkey(Make(true, false, true, false, 0x2E)).problem ==
              xcap::HotkeyProblem::None);
  EXPECT_TRUE(xcap::CheckHotkey(Make(true, true, false, false, 'A')).problem ==
              xcap::HotkeyProblem::None);
}

TEST(hotkey_rules_known_owners) {
  EXPECT_EQ(std::string("QQ"), std::string(xcap::KnownHotkeyOwner(Make(true, true, false, false, 'A'))));
  EXPECT_EQ(std::string("微信"), std::string(xcap::KnownHotkeyOwner(Make(false, true, false, false, 'A'))));
  EXPECT_EQ(std::string("Windows 截图工具"),
            std::string(xcap::KnownHotkeyOwner(Make(false, false, true, true, 'S'))));
  // 不认识的组合返回空串，而不是瞎猜
  EXPECT_EQ(std::string(""), std::string(xcap::KnownHotkeyOwner(Make(true, true, false, false, 'K'))));
}

TEST(hotkey_rules_describe_problems) {
  EXPECT_TRUE(xcap::DescribeHotkeyProblem(xcap::HotkeyProblem::MissingModifier) ==
              L"该快捷键需包含至少一个修饰键（不可为单键）");
  EXPECT_TRUE(!xcap::DescribeHotkeyProblem(xcap::HotkeyProblem::Reserved).empty());
  EXPECT_TRUE(xcap::DescribeHotkeyProblem(xcap::HotkeyProblem::None).empty());
}
