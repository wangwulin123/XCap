#include "SingleInstance.h"

#include "infra/Log.h"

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
    // 建不出互斥量：按"不是主实例"处理，避免两个进程同时抢托盘/热键
    SPDLOG_ERROR("创建单实例互斥量失败 error={}", ::GetLastError());
    return false;
  }
  const DWORD lastError = ::GetLastError();
  primary_ = (lastError != ERROR_ALREADY_EXISTS);
  wakeEvent_ = ::CreateEventW(nullptr, FALSE, FALSE, kWakeEventName);
  if (wakeEvent_ == nullptr) {
    SPDLOG_WARN("创建唤醒事件失败 error={}", ::GetLastError());
  }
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
