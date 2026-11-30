#include "SingleInstance.h"

namespace xcap {
namespace {

constexpr const wchar_t* kMutexName = L"Local\\XCap.SingleInstance";
constexpr const wchar_t* kWakeEventName = L"Local\\XCap.Wake";

}  // namespace

SingleInstance::~SingleInstance() { Release(); }

bool SingleInstance::Acquire() {
  if (mutex_ != nullptr) {
    return primary_;
  }
  mutex_ = ::CreateMutexW(nullptr, FALSE, kMutexName);
  if (mutex_ == nullptr) {
    return false;
  }
  const DWORD lastError = ::GetLastError();
  primary_ = (lastError != ERROR_ALREADY_EXISTS);
  wakeEvent_ = ::CreateEventW(nullptr, FALSE, FALSE, kWakeEventName);
  return primary_;
}

void SingleInstance::SignalPrimary() {
  if (wakeEvent_ != nullptr) {
    ::SetEvent(wakeEvent_);
  }
}

void SingleInstance::ResetWakeEvent() {
  if (wakeEvent_ != nullptr) {
    ::ResetEvent(wakeEvent_);
  }
}

void SingleInstance::Release() {
  if (wakeEvent_ != nullptr) {
    ::CloseHandle(wakeEvent_);
    wakeEvent_ = nullptr;
  }
  if (mutex_ != nullptr) {
    if (primary_) {
      ::ReleaseMutex(mutex_);
    }
    ::CloseHandle(mutex_);
    mutex_ = nullptr;
  }
  primary_ = false;
}

}  // namespace xcap
