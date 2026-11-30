#include "HotkeyService.h"

#include "infra/Log.h"

namespace xcap {

HotkeyService::~HotkeyService() { Unregister(); }

bool HotkeyService::Initialize(HWND owner, int hotkeyId) {
  if (owner == nullptr) {
    return false;
  }
  owner_ = owner;
  hotkeyId_ = hotkeyId;
  return true;
}

Result<void> HotkeyService::Register(UINT modifiers, UINT virtualKey) {
  if (owner_ == nullptr) {
    return Err(ErrorCode::HotkeyRegisterFailed);
  }
  Unregister();

  ::SetLastError(ERROR_SUCCESS);
  if (!::RegisterHotKey(owner_, hotkeyId_, modifiers, virtualKey)) {
    const DWORD lastError = ::GetLastError();
    if (lastError == ERROR_HOTKEY_ALREADY_REGISTERED) {
      return Err(ErrorCode::HotkeyConflict);
    }
    SPDLOG_WARN("RegisterHotKey 失败 修饰键=0x{:X} 主键=0x{:X} 系统错误={}", modifiers, virtualKey,
                lastError);
    return Err(ErrorCode::HotkeyRegisterFailed);
  }
  modifiers_ = modifiers;
  virtualKey_ = virtualKey;
  registered_ = true;
  return Ok();
}

Result<void> HotkeyService::TryRegister(UINT modifiers, UINT virtualKey) {
  if (owner_ == nullptr) {
    return Err(ErrorCode::HotkeyRegisterFailed);
  }
  const UINT previousModifiers = modifiers_;
  const UINT previousKey = virtualKey_;
  const bool hadPrevious = registered_;
  // Register 内部会先释放旧组合；失败时旧组合已经不在，必须自己补回去
  const Result<void> attempt = Register(modifiers, virtualKey);
  if (attempt.IsOk()) {
    return attempt;
  }
  if (hadPrevious) {
    const Result<void> rollback = Register(previousModifiers, previousKey);
    if (rollback.IsErr()) {
      SPDLOG_WARN("试注册失败后回滚旧组合也失败 错误码={}", static_cast<int>(rollback.error()));
    }
  }
  return attempt;
}

void HotkeyService::Unregister() {  if (!registered_) {
    return;
  }
  ::UnregisterHotKey(owner_, hotkeyId_);
  registered_ = false;
}

bool HotkeyService::HandleMessage(UINT message, WPARAM wParam) {
  if (message != WM_HOTKEY || static_cast<int>(wParam) != hotkeyId_) {
    return false;
  }
  if (onPressed_) {
    onPressed_();
  }
  return true;
}

}  // namespace xcap
