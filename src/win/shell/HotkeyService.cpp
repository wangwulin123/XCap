#include "HotkeyService.h"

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
    return Err(ErrorCode::HotkeyRegisterFailed);
  }
  modifiers_ = modifiers;
  virtualKey_ = virtualKey;
  registered_ = true;
  return Ok();
}

void HotkeyService::Unregister() {
  if (!registered_) {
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
