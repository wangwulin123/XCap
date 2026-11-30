// 快捷键文本：解析 / 格式化 / 主键名映射
//
// 为什么不放 windows.h：core 层禁止包含 OS 头（实施计划 D13），所以虚拟键码以 unsigned int
// 数值传递，键名表在本文件内用数值常量维护（VK 码是稳定的 ABI 常量）。
#pragma once

#include <string>

namespace xcap {

struct HotkeySpec {
  bool ctrl = false;
  bool alt = false;
  bool shift = false;
  bool win = false;
  unsigned int vk = 0;  // 主键虚拟键码；0 表示未按下主键
};

// 解析 "Ctrl+Shift+A"（大小写不敏感、允许空格、顺序无关；Control/Meta/Cmd 为别名）。
// 只要有任一 token 无法识别就返回 false，不做"猜"。
bool ParseHotkeyText(const std::wstring& text, HotkeySpec& out);

// 规范化输出：固定顺序 Ctrl → Alt → Shift → Win，末段为主键名。
std::wstring FormatHotkeyText(const HotkeySpec& spec);

// vk 是否为修饰键（Ctrl/Shift/Alt/Win 的左右键都算）
bool IsModifierVk(unsigned int vk);

// 主键名 ↔ 虚拟键码；未知键返回 false / 0
bool KeyNameFromVk(unsigned int vk, std::wstring& name);
unsigned int VkFromKeyName(const std::wstring& name);

// 合法快捷键＝至少一个修饰键 + 一个非修饰主键
bool IsValidHotkey(const HotkeySpec& spec);

}  // namespace xcap
