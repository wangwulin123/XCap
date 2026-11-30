#include "EventLoopWin.h"

#include "infra/Log.h"

namespace xcap {

bool EventLoop::Pump() {
  MSG message{};
  while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
    if (message.message == WM_QUIT) {
      quit_ = true;
      return false;
    }
    ::TranslateMessage(&message);
    ::DispatchMessageW(&message);
  }
  return !quit_;
}

WakeReason EventLoop::Wait(HANDLE wakeEvent, DWORD timeoutMs) {
  const DWORD count = wakeEvent != nullptr ? 1 : 0;
  const DWORD result = ::MsgWaitForMultipleObjectsEx(count, wakeEvent != nullptr ? &wakeEvent : nullptr,
                                                    timeoutMs, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
  if (result == WAIT_OBJECT_0 && count == 1) {
    return WakeReason::Event;
  }
  if (result == WAIT_OBJECT_0 + count) {
    // 有消息：即便只是 WM_QUIT 也交给 Pump 判定
    MSG peek{};
    if (::PeekMessageW(&peek, nullptr, 0, 0, PM_NOREMOVE) && peek.message == WM_QUIT) {
      return WakeReason::Quit;
    }
    return WakeReason::Message;
  }
  if (result == WAIT_TIMEOUT) {
    return WakeReason::Timeout;
  }
  // 其余（WAIT_FAILED / WAIT_ABANDONED 等）按退出处理，至少留一条痕迹便于排查
  SPDLOG_WARN("消息循环等待异常 result={} error={}", result, ::GetLastError());
  return WakeReason::Quit;
}

void EventLoop::PostQuitToCurrentThread(int exitCode) {
  ::PostThreadMessageW(::GetCurrentThreadId(), WM_QUIT, static_cast<WPARAM>(exitCode), 0);
}

}  // namespace xcap
