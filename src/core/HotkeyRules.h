// 快捷键规则（纯逻辑，不引 windows.h）：组合合法性、系统保留、常见占用对照
//
// 真正的"是否被占用"只能靠 RegisterHotKey 的返回值判定（见 shell/HotkeyService），
// 这里的占用对照表只用来把"谁在用"告诉用户，未命中不会阻止用户尝试。
#pragma once

#include <string>

#include "HotkeyText.h"

namespace xcap {

enum class HotkeyProblem {
  None = 0,
  MissingKey,       // 只按了修饰键，没有主键
  MissingModifier,  // 单键（原型 P07：必须含 Ctrl / Alt / Shift / Win 之一）
  Reserved,         // Windows 保留组合，注册必然失败或永远唤不出
};

struct HotkeyCheck {
  HotkeyProblem problem = HotkeyProblem::None;
  const char* owner = "";  // 常见占用者名（UTF-8，中文）；空表示未知
};

// 校验组合；合法时 owner 仍可能非空（提示用户"这个组合常被谁占着"）
HotkeyCheck CheckHotkey(const HotkeySpec& spec);

// 系统保留：Ctrl+Alt+Del、Alt+Tab、Win+L 这类，注册不上或者截走按键
bool IsSystemReservedHotkey(const HotkeySpec& spec);

// 常见截图快捷键的默认占用者（QQ / 微信 / Windows 截图工具…）；查不到返回空串
const char* KnownHotkeyOwner(const HotkeySpec& spec);

// 把规则结果拼成给用户看的中文说明（真的注册失败时展示）
std::wstring DescribeHotkeyProblem(HotkeyProblem problem);

}  // namespace xcap
