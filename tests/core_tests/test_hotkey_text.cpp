// 快捷键文本：解析 / 格式化 / 主键名映射（T3.2b 录制控件的地基，T3.3a 的 HotkeyRules 复用）
//
// 这些函数刻意不依赖 windows.h（core 层不许引 OS 头，D13），虚拟键码以数值传入。
#include "TestRunner.h"

#include <string>

#include "HotkeyText.h"

namespace {

xcap::HotkeySpec Spec(bool ctrl, bool alt, bool shift, bool win, unsigned int vk) {
  xcap::HotkeySpec spec;
  spec.ctrl = ctrl;
  spec.alt = alt;
  spec.shift = shift;
  spec.win = win;
  spec.vk = vk;
  return spec;
}

bool Same(const xcap::HotkeySpec& a, const xcap::HotkeySpec& b) {
  return a.ctrl == b.ctrl && a.alt == b.alt && a.shift == b.shift && a.win == b.win && a.vk == b.vk;
}

}  // namespace

TEST(hotkey_text_parses_default_combination) {
  xcap::HotkeySpec spec;
  ASSERT_TRUE(xcap::ParseHotkeyText(L"Ctrl+Shift+A", spec));
  EXPECT_TRUE(Same(Spec(true, false, true, false, 'A'), spec));
}

TEST(hotkey_text_parse_is_case_and_space_tolerant) {
  xcap::HotkeySpec spec;
  EXPECT_TRUE(xcap::ParseHotkeyText(L"  ctrl + shift + a  ", spec));
  EXPECT_TRUE(Same(Spec(true, false, true, false, 'A'), spec));
  // 顺序无关
  EXPECT_TRUE(xcap::ParseHotkeyText(L"Shift+Ctrl+A", spec));
  EXPECT_TRUE(Same(Spec(true, false, true, false, 'A'), spec));
  // 别名：Control / Win 系的 Meta、Cmd
  EXPECT_TRUE(xcap::ParseHotkeyText(L"Control+Alt+Meta+J", spec));
  EXPECT_TRUE(Same(Spec(true, true, false, true, 'J'), spec));
}

TEST(hotkey_text_parse_rejects_incomplete_input) {
  xcap::HotkeySpec spec;
  EXPECT_FALSE(xcap::ParseHotkeyText(L"", spec));
  EXPECT_FALSE(xcap::ParseHotkeyText(L"Ctrl", spec));
  EXPECT_FALSE(xcap::ParseHotkeyText(L"Ctrl+", spec));
  EXPECT_FALSE(xcap::ParseHotkeyText(L"+A", spec));
  EXPECT_FALSE(xcap::ParseHotkeyText(L"Ctrl+Nope", spec));
  // 单键解析成功，但不是合法快捷键（由 IsValidHotkey 判定）
  EXPECT_TRUE(xcap::ParseHotkeyText(L"A", spec));
  EXPECT_FALSE(xcap::IsValidHotkey(spec));
}

TEST(hotkey_text_formats_in_canonical_order) {
  // 固定顺序 Ctrl → Alt → Shift → Win，便于比较与落库后回显一致
  EXPECT_TRUE(std::wstring(L"Ctrl+Alt+Shift+Win+K") ==
              xcap::FormatHotkeyText(Spec(true, true, true, true, 'K')));
  EXPECT_TRUE(std::wstring(L"Ctrl+Shift+A") ==
              xcap::FormatHotkeyText(Spec(true, false, true, false, 'A')));
  // 往返一致
  xcap::HotkeySpec parsed;
  ASSERT_TRUE(xcap::ParseHotkeyText(L"Ctrl+Alt+Shift+Win+K", parsed));
  EXPECT_TRUE(std::wstring(L"Ctrl+Alt+Shift+Win+K") == xcap::FormatHotkeyText(parsed));
}

TEST(hotkey_validity_requires_one_modifier_and_one_main_key) {
  EXPECT_TRUE(xcap::IsValidHotkey(Spec(true, false, false, false, 'A')));
  EXPECT_TRUE(xcap::IsValidHotkey(Spec(false, false, false, true, 'A')));
  // 只有主键：不合法
  EXPECT_FALSE(xcap::IsValidHotkey(Spec(false, false, false, false, 'A')));
  // 只有修饰键：不合法
  EXPECT_FALSE(xcap::IsValidHotkey(Spec(true, true, false, false, 0)));
  // 主键本身是修饰键：不合法
  EXPECT_FALSE(xcap::IsValidHotkey(Spec(true, false, false, false, 0x11)));
}

TEST(hotkey_key_names_cover_common_keys) {
  std::wstring name;
  EXPECT_TRUE(xcap::KeyNameFromVk('A', name) && name == L"A");
  EXPECT_TRUE(xcap::KeyNameFromVk('7', name) && name == L"7");
  EXPECT_TRUE(xcap::KeyNameFromVk(0x70, name) && name == L"F1");
  EXPECT_TRUE(xcap::KeyNameFromVk(0x87, name) && name == L"F24");
  EXPECT_TRUE(xcap::KeyNameFromVk(0x20, name) && name == L"Space");
  EXPECT_TRUE(xcap::KeyNameFromVk(0x25, name) && name == L"Left");
  EXPECT_TRUE(xcap::KeyNameFromVk(0x22, name) && name == L"PageDown");
  EXPECT_FALSE(xcap::KeyNameFromVk(0x00, name));
  EXPECT_FALSE(xcap::KeyNameFromVk(0xFF, name));

  // 名字 → 键码 往返
  EXPECT_TRUE(xcap::VkFromKeyName(L"F9") == 0x78);
  EXPECT_TRUE(xcap::VkFromKeyName(L"space") == 0x20);
  EXPECT_TRUE(xcap::VkFromKeyName(L"PageUp") == 0x21);
  EXPECT_TRUE(xcap::VkFromKeyName(L"不存在") == 0);
  for (unsigned int vk : {0x41u, 0x39u, 0x70u, 0x20u, 0x25u, 0x2Eu}) {
    std::wstring round;
    ASSERT_TRUE(xcap::KeyNameFromVk(vk, round));
    EXPECT_TRUE(xcap::VkFromKeyName(round) == vk);
  }
}

// 配置是用户可手改的文本：F 后面跟超长数字不能让 std::stoi 抛 out_of_range 冲出 core 层。
TEST(hotkey_text_huge_function_key_number_is_rejected) {
  EXPECT_TRUE(xcap::VkFromKeyName(L"F99999999999999999999") == 0);
  xcap::HotkeySpec spec;
  EXPECT_FALSE(xcap::ParseHotkeyText(L"Ctrl+F99999999999999999999", spec));
}
