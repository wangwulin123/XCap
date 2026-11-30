// 统一结果类型与错误码：core 层不抛异常、不依赖系统错误码字符串。
#pragma once

#include <string>
#include <utility>
#include <variant>

namespace xcap {

enum class ErrorCode {
  None = 0,

  // 剪贴板
  ClipboardBusy = 10,          // 被其它程序占用，重试后仍失败
  ClipboardWriteFailed = 11,   // 写入失败（非占用原因）
  ClipboardUnsupported = 12,   // 目标格式不被支持

  // 保存
  SaveFailed = 20,
  SavePathInvalid = 21,
  SaveCanceled = 22,

  // 捕获
  CaptureFailed = 30,
  CaptureEmptySelection = 31,
  CaptureComposeFailed = 32,

  // 配置
  ConfigReadFailed = 40,
  ConfigWriteFailed = 41,
  ConfigInvalid = 42,

  // 热键
  HotkeyConflict = 50,
  HotkeyRegisterFailed = 51,
  HotkeyInvalid = 52,

  // 开机自启（注册表）
  AutoStartWriteFailed = 60,
  AutoStartReadFailed = 61,

  // 通用
  NotSupported = 90,
  Canceled = 91,
  Unknown = 99,
};

const char* ErrorMessage(ErrorCode code);

// Result<T>：要么携带值（Ok），要么携带错误码（Err）
template <class T>
class Result {
 public:
  Result() : data_(ErrorCode::Unknown) {}

  explicit Result(T value) : data_(std::move(value)) {}
  explicit Result(ErrorCode error) : data_(error) {}

  static Result Success(T value) { return Result(std::move(value)); }
  static Result Failure(ErrorCode error) { return Result(error); }

  bool IsOk() const { return data_.index() == 0; }
  bool IsErr() const { return data_.index() != 0; }

  ErrorCode error() const {
    return data_.index() == 0 ? ErrorCode::None : std::get<1>(data_);
  }

  // 仅在 IsOk() 时可用；否则调用方属逻辑错误，直接终止更安全
  T& value() { return std::get<0>(data_); }
  const T& value() const { return std::get<0>(data_); }

 private:
  std::variant<T, ErrorCode> data_;
};

// Result<void>：只表达成功/失败
template <>
class Result<void> {
 public:
  Result() : error_(ErrorCode::None) {}
  explicit Result(ErrorCode error) : error_(error) {}

  static Result Success() { return Result(); }
  static Result Failure(ErrorCode error) { return Result(error); }

  bool IsOk() const { return error_ == ErrorCode::None; }
  bool IsErr() const { return error_ != ErrorCode::None; }
  ErrorCode error() const { return error_; }

 private:
  ErrorCode error_;
};

template <class T>
Result<T> Ok(T value) {
  return Result<T>::Success(std::move(value));
}

inline Result<void> Ok() {
  return Result<void>();
}

template <class T>
Result<T> Err(ErrorCode code) {
  return Result<T>::Failure(code);
}

inline Result<void> Err(ErrorCode code) {
  return Result<void>(code);
}

}  // namespace xcap
