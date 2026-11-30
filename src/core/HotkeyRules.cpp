#include "HotkeyRules.h"

namespace xcap {
namespace {

// VK 码（与 HotkeyText.cpp 同一套数值常量；core 不引 windows.h）
constexpr unsigned int kVkTab = 0x09;
constexpr unsigned int kVkEscape = 0x1B;
constexpr unsigned int kVkSpace = 0x20;
constexpr unsigned int kVkDelete = 0x2E;
constexpr unsigned int kVkSnapshot = 0x2C;
constexpr unsigned int kVkF4 = 0x73;

struct ReservedRule {
  bool ctrl;
  bool alt;
  bool shift;
  bool win;
  unsigned int vk;
};

// 按 Windows 官方/实测"注册不上或永远被系统截走"的组合维护；
// 只列单主键组合，避免把 Win+方向键这类家族展开成几十条。
constexpr ReservedRule kReserved[] = {
    {true, true, false, false, kVkDelete},   // Ctrl+Alt+Del（安全界面）
    {false, true, false, false, kVkTab},     // Alt+Tab 切换窗口
    {false, true, false, false, kVkEscape},  // Alt+Esc
    {false, true, false, false, kVkF4},      // Alt+F4 关闭窗口
    {false, true, false, false, kVkSpace},   // Alt+Space 系统菜单
    {true, false, false, false, kVkEscape},  // Ctrl+Esc 开始菜单
    {true, true, false, false, kVkEscape},   // Ctrl+Alt+Esc
    {true, true, false, false, kVkTab},      // Ctrl+Alt+Tab
    {true, true, false, false, kVkSnapshot}, // Ctrl+Alt+PrtSc
    {true, true, false, false, kVkF4},       // Ctrl+Alt+F4 远程桌面
    {true, false, true, false, kVkEscape},   // Ctrl+Shift+Esc 任务管理器
    {false, false, false, true, 0x4C},       // Win+L 锁屏
    {false, false, false, true, 0x44},       // Win+D 显示桌面
    {false, false, false, true, 0x45},       // Win+E 资源管理器
    {false, false, false, true, 0x52},       // Win+R 运行
    {false, false, false, true, kVkTab},     // Win+Tab 任务视图
    {false, false, false, true, kVkSpace},   // Win+Space 输入法切换
};

struct OwnerRule {
  bool ctrl;
  bool alt;
  bool shift;
  bool win;
  unsigned int vk;
  const char* owner;
};

// 国内最常见的截图/唤起默认键（QQ、微信、Windows 自带）；表只作提示，不参与拦截。
constexpr OwnerRule kOwners[] = {
    {true, false, true, false, 0x41, "QQ"},              // Ctrl+Shift+A
    {true, true, false, false, 0x41, "QQ"},              // Ctrl+Alt+A
    {true, false, true, false, 0x58, "QQ"},              // Ctrl+Shift+X
    {false, true, false, false, 0x41, "微信"},            // Alt+A
    {true, true, false, false, 0x57, "微信"},             // Ctrl+Alt+W
    {true, false, true, false, 0x53, "微信"},             // Ctrl+Shift+S
    {false, false, false, true, kVkSnapshot, "Windows 截图"},  // Win+PrtSc（截图存盘）
    {false, false, false, false, kVkSnapshot, "Windows 系统截图"},  // PrtSc
};

bool Matches(const HotkeySpec& spec, bool ctrl, bool alt, bool shift, bool win, unsigned int vk) {
  return spec.ctrl == ctrl && spec.alt == alt && spec.shift == shift && spec.win == win &&
         spec.vk == vk;
}

}  // namespace

bool IsSystemReservedHotkey(const HotkeySpec& spec) {
  for (const ReservedRule& rule : kReserved) {
    if (Matches(spec, rule.ctrl, rule.alt, rule.shift, rule.win, rule.vk)) {
      return true;
    }
  }
  return false;
}

const char* KnownHotkeyOwner(const HotkeySpec& spec) {
  // Win+Shift+S 是 Windows 自带的截图快捷键，单独判断
  if (spec.win && !spec.ctrl && !spec.alt && spec.shift && spec.vk == 0x53) {
    return "Windows 截图工具";
  }
  for (const OwnerRule& rule : kOwners) {
    if (Matches(spec, rule.ctrl, rule.alt, rule.shift, rule.win, rule.vk)) {
      return rule.owner;
    }
  }
  return "";
}

HotkeyCheck CheckHotkey(const HotkeySpec& spec) {
  HotkeyCheck check;
  if (spec.vk == 0 || IsModifierVk(spec.vk)) {
    check.problem = HotkeyProblem::MissingKey;
    return check;
  }
  if (!spec.ctrl && !spec.alt && !spec.shift && !spec.win) {
    check.problem = HotkeyProblem::MissingModifier;
    return check;
  }
  if (IsSystemReservedHotkey(spec)) {
    check.problem = HotkeyProblem::Reserved;
    return check;
  }
  check.owner = KnownHotkeyOwner(spec);
  return check;
}

std::wstring DescribeHotkeyProblem(HotkeyProblem problem) {
  switch (problem) {
    case HotkeyProblem::MissingKey:
      return L"请在按住修饰键的同时按一个普通键";
    case HotkeyProblem::MissingModifier:
      return L"该快捷键需包含至少一个修饰键（不可为单键）";
    case HotkeyProblem::Reserved:
      return L"这是 Windows 保留组合，无法注册";
    case HotkeyProblem::None:
    default:
      return std::wstring();
  }
}

}  // namespace xcap
