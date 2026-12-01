#include "HotkeyText.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cwctype>
#include <vector>

namespace xcap {
namespace {

// VK 码（避开 windows.h）：只列录制器允许的单键
constexpr unsigned int kVkBackspace = 0x08;
constexpr unsigned int kVkTab = 0x09;
constexpr unsigned int kVkReturn = 0x0D;
constexpr unsigned int kVkShift = 0x10;
constexpr unsigned int kVkControl = 0x11;
constexpr unsigned int kVkMenu = 0x12;  // Alt
constexpr unsigned int kVkEscape = 0x1B;
constexpr unsigned int kVkSpace = 0x20;
constexpr unsigned int kVkPageUp = 0x21;
constexpr unsigned int kVkPageDown = 0x22;
constexpr unsigned int kVkEnd = 0x23;
constexpr unsigned int kVkHome = 0x24;
constexpr unsigned int kVkLeft = 0x25;
constexpr unsigned int kVkUp = 0x26;
constexpr unsigned int kVkRight = 0x27;
constexpr unsigned int kVkDown = 0x28;
constexpr unsigned int kVkInsert = 0x2D;
constexpr unsigned int kVkDelete = 0x2E;
constexpr unsigned int kVkLWin = 0x5B;
constexpr unsigned int kVkRWin = 0x5C;
constexpr unsigned int kVkF1 = 0x70;
constexpr unsigned int kVkF24 = 0x87;

struct NamedKey {
  unsigned int vk;
  const wchar_t* name;
};

constexpr NamedKey kNamedKeys[] = {
    {kVkBackspace, L"Backspace"}, {kVkTab, L"Tab"},     {kVkReturn, L"Enter"},
    {kVkEscape, L"Esc"},          {kVkSpace, L"Space"}, {kVkPageUp, L"PageUp"},
    {kVkPageDown, L"PageDown"},   {kVkEnd, L"End"},     {kVkHome, L"Home"},
    {kVkLeft, L"Left"},           {kVkUp, L"Up"},       {kVkRight, L"Right"},
    {kVkDown, L"Down"},           {kVkInsert, L"Insert"}, {kVkDelete, L"Delete"},
};

std::wstring Lower(std::wstring text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
  return text;
}

std::wstring Trim(const std::wstring& text) {
  size_t begin = 0;
  size_t end = text.size();
  while (begin < end && std::iswspace(text[begin]) != 0) {
    ++begin;
  }
  while (end > begin && std::iswspace(text[end - 1]) != 0) {
    --end;
  }
  return text.substr(begin, end - begin);
}

std::vector<std::wstring> SplitTokens(const std::wstring& text) {
  std::vector<std::wstring> tokens;
  std::wstring current;
  for (wchar_t ch : text) {
    if (ch == L'+') {
      tokens.push_back(Trim(current));
      current.clear();
      continue;
    }
    current.push_back(ch);
  }
  tokens.push_back(Trim(current));
  return tokens;
}

bool ModifierOf(const std::wstring& token, HotkeySpec& spec) {
  const std::wstring lower = Lower(token);
  if (lower == L"ctrl" || lower == L"control") {
    spec.ctrl = true;
    return true;
  }
  if (lower == L"alt") {
    spec.alt = true;
    return true;
  }
  if (lower == L"shift") {
    spec.shift = true;
    return true;
  }
  if (lower == L"win" || lower == L"meta" || lower == L"cmd") {
    spec.win = true;
    return true;
  }
  return false;
}

}  // namespace

bool IsModifierVk(unsigned int vk) {
  return vk == kVkControl || vk == kVkShift || vk == kVkMenu || vk == kVkLWin || vk == kVkRWin ||
         vk == 0xA0 || vk == 0xA1 || vk == 0xA2 || vk == 0xA3 || vk == 0xA4 || vk == 0xA5;
}

bool KeyNameFromVk(unsigned int vk, std::wstring& name) {
  if (vk >= 'A' && vk <= 'Z') {
    name.assign(1, static_cast<wchar_t>(vk));
    return true;
  }
  if (vk >= '0' && vk <= '9') {
    name.assign(1, static_cast<wchar_t>(vk));
    return true;
  }
  if (vk >= kVkF1 && vk <= kVkF24) {
    name = std::wstring(L"F") + std::to_wstring(vk - kVkF1 + 1);
    return true;
  }
  for (const NamedKey& key : kNamedKeys) {
    if (key.vk == vk) {
      name = key.name;
      return true;
    }
  }
  return false;
}

unsigned int VkFromKeyName(const std::wstring& name) {
  const std::wstring trimmed = Trim(name);
  if (trimmed.size() == 1) {
    const wchar_t upper = static_cast<wchar_t>(std::towupper(trimmed[0]));
    if ((upper >= L'A' && upper <= L'Z') || (upper >= L'0' && upper <= L'9')) {
      return static_cast<unsigned int>(upper);
    }
    return 0;
  }
  const std::wstring lower = Lower(trimmed);
  for (const NamedKey& key : kNamedKeys) {
    if (lower == Lower(key.name)) {
      return key.vk;
    }
  }
  // F1..F24
  if (lower.size() >= 2 && lower[0] == L'f') {
    const std::wstring digits = lower.substr(1);
    if (std::all_of(digits.begin(), digits.end(),
                    [](wchar_t ch) { return ch >= L'0' && ch <= L'9'; })) {
      // 配置是用户可手改的文本：逐位累加并在越过 F24 时立刻判无效，
      // 不用 std::stoi（超长数字会抛 out_of_range，而 core 层约定不抛异常）
      int number = 0;
      for (const wchar_t ch : digits) {
        number = number * 10 + static_cast<int>(ch - L'0');
        if (number > 24) {
          return 0;
        }
      }
      if (number >= 1) {
        return kVkF1 + static_cast<unsigned int>(number) - 1;
      }
    }
  }
  return 0;
}

bool ParseHotkeyText(const std::wstring& text, HotkeySpec& out) {
  const std::vector<std::wstring> tokens = SplitTokens(text);
  if (tokens.size() < 2) {
    // 单键（如 "A"）也解析：调用方用 IsValidHotkey 判断是否可用
    if (tokens.size() == 1 && !tokens[0].empty()) {
      HotkeySpec single;
      const unsigned int vk = VkFromKeyName(tokens[0]);
      if (vk == 0 || IsModifierVk(vk)) {
        return false;
      }
      single.vk = vk;
      out = single;
      return true;
    }
    return false;
  }

  HotkeySpec spec;
  for (size_t i = 0; i < tokens.size(); ++i) {
    if (tokens[i].empty()) {
      return false;
    }
    const bool isLast = i + 1 == tokens.size();
    if (!isLast) {
      if (!ModifierOf(tokens[i], spec)) {
        return false;  // 修饰键位置出现未知 token
      }
      continue;
    }
    // 末段必须是非修饰主键
    const unsigned int vk = VkFromKeyName(tokens[i]);
    if (vk == 0 || IsModifierVk(vk)) {
      return false;
    }
    spec.vk = vk;
  }
  out = spec;
  return true;
}

std::wstring FormatHotkeyText(const HotkeySpec& spec) {
  std::wstring text;
  if (spec.ctrl) {
    text += L"Ctrl";
  }
  if (spec.alt) {
    text += text.empty() ? L"" : L"+";
    text += L"Alt";
  }
  if (spec.shift) {
    text += text.empty() ? L"" : L"+";
    text += L"Shift";
  }
  if (spec.win) {
    text += text.empty() ? L"" : L"+";
    text += L"Win";
  }
  std::wstring keyName;
  if (KeyNameFromVk(spec.vk, keyName)) {
    text += text.empty() ? L"" : L"+";
    text += keyName;
  }
  return text;
}

bool IsValidHotkey(const HotkeySpec& spec) {
  const bool hasModifier = spec.ctrl || spec.alt || spec.shift || spec.win;
  return hasModifier && spec.vk != 0 && !IsModifierVk(spec.vk);
}

}  // namespace xcap
