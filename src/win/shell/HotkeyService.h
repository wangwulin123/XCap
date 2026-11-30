// 全局快捷键：注册/释放与冲突返回（实施计划 T0.7d，试注册逻辑见 T3.3b）
#pragma once

#include <windows.h>

#include <functional>

#include "result.h"

namespace xcap {

inline constexpr UINT kModAlt = MOD_ALT;
inline constexpr UINT kModControl = MOD_CONTROL;
inline constexpr UINT kModShift = MOD_SHIFT;
inline constexpr UINT kModWin = MOD_WIN;
// 允许系统"重复热键覆盖"以外的常规行为
inline constexpr UINT kModNoRepeat = MOD_NOREPEAT;

class HotkeyService {
 public:
  HotkeyService() = default;
  ~HotkeyService();

  HotkeyService(const HotkeyService&) = delete;
  HotkeyService& operator=(const HotkeyService&) = delete;

  // owner 接收 WM_HOTKEY 的窗口；hotkeyId 在应用内唯一即可
  bool Initialize(HWND owner, int hotkeyId);

  // 注册失败时：被占用返回 HotkeyConflict，其它失败返回 HotkeyRegisterFailed
  Result<void> Register(UINT modifiers, UINT virtualKey);
  // 试注册（设置页录制用）：先释放旧组合 → 注册新组合 → 失败则回滚旧组合并返回错误；
  // 成功时新组合保持注册，调用方决定是否再释放（设置窗打开期间要求挂起）
  Result<void> TryRegister(UINT modifiers, UINT virtualKey);
  void Unregister();
  bool IsRegistered() const { return registered_; }
  UINT modifiers() const { return modifiers_; }
  UINT virtualKey() const { return virtualKey_; }

  // WM_HOTKEY 分发：命中本服务 id 时触发回调并返回 true
  bool HandleMessage(UINT message, WPARAM wParam);

  void SetOnPressed(std::function<void()> callback) { onPressed_ = std::move(callback); }

 private:
  HWND owner_ = nullptr;
  int hotkeyId_ = 0;
  UINT modifiers_ = 0;
  UINT virtualKey_ = 0;
  bool registered_ = false;
  std::function<void()> onPressed_;
};

}  // namespace xcap
