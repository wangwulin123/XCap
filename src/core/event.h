// 平台无关输入事件：Win32 消息在 win 层转换成这里的结构，core 层只处理语义。
#pragma once

#include <cstdint>

#include "geometry.h"

namespace xcap {

enum class Modifier : uint32_t {
  None = 0,
  Control = 1u << 0,
  Shift = 1u << 1,
  Alt = 1u << 2,
  Win = 1u << 3,
};

inline Modifier operator|(Modifier a, Modifier b) {
  return static_cast<Modifier>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
}

inline Modifier operator&(Modifier a, Modifier b) {
  return static_cast<Modifier>(static_cast<uint32_t>(a) & static_cast<uint32_t>(b));
}

inline bool HasModifier(Modifier value, Modifier which) {
  return (static_cast<uint32_t>(value) & static_cast<uint32_t>(which)) != 0;
}

// 只列本产品会用到的键（决策键 + 快捷键字母 + 修饰键）
enum class KeyCode {
  Unknown = 0,
  Enter,
  Escape,
  Space,
  Tab,
  Left,
  Right,
  Up,
  Down,
  Delete,
  A, B, C, D, E, F, G, H, I, J, K, L, M,
  N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
  D0, D1, D2, D3, D4, D5, D6, D7, D8, D9,
  F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
  PrintScreen,
};

enum class MouseButton {
  None = 0,
  Left,
  Right,
  Middle,
};

enum class EventKind {
  Unknown = 0,
  Key,
  Mouse,
  Wheel,
};

struct KeyEvent {
  KeyCode key = KeyCode::Unknown;
  Modifier modifiers = Modifier::None;
  bool isKeyDown = true;
  // 自动重复（长按）事件：界面上的"按一下"语义应忽略重复
  bool isRepeat = false;

  bool HasModifier(Modifier which) const { return xcap::HasModifier(modifiers, which); }
  bool Is(KeyCode expected) const { return key == expected; }
};

struct MouseEvent {
  MouseButton button = MouseButton::None;
  bool isDown = false;
  Point position;  // 物理像素虚拟桌面坐标
  Modifier modifiers = Modifier::None;

  bool IsLeftDown() const { return button == MouseButton::Left && isDown; }
  bool IsLeftUp() const { return button == MouseButton::Left && !isDown; }
  bool IsRightDown() const { return button == MouseButton::Right && isDown; }
  bool IsRightUp() const { return button == MouseButton::Right && !isDown; }
};

struct WheelEvent {
  // 累计滚动量，单位与 Win32 WM_MOUSEWHEEL 一致（一格 120）
  int delta = 0;
  Point position;
  Modifier modifiers = Modifier::None;

  bool IsEmpty() const { return delta == 0; }
  void Reset() { delta = 0; }
};

inline KeyEvent MakeKeyDown(KeyCode key, Modifier modifiers = Modifier::None) {
  KeyEvent event;
  event.key = key;
  event.modifiers = modifiers;
  event.isKeyDown = true;
  return event;
}

inline KeyEvent MakeKeyUp(KeyCode key, Modifier modifiers = Modifier::None) {
  KeyEvent event;
  event.key = key;
  event.modifiers = modifiers;
  event.isKeyDown = false;
  return event;
}

// 把新到的滚轮增量并入待处理事件（快速连滚合并为一次处理）
inline void AccumulateWheel(WheelEvent& event, int delta) {
  event.delta += delta;
}

}  // namespace xcap
