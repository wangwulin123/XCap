#include "TestRunner.h"
#include "result.h"

#include <string>

using xcap::ErrorCode;
using xcap::Err;
using xcap::Ok;
using xcap::Result;

TEST(result_ok_carries_value) {
  const Result<int> value = Ok(42);
  EXPECT_TRUE(value.IsOk());
  EXPECT_FALSE(value.IsErr());
  EXPECT_EQ(ErrorCode::None, value.error());
  EXPECT_EQ(42, value.value());
}

TEST(result_err_carries_code) {
  const Result<int> value = Err<int>(ErrorCode::ClipboardBusy);
  EXPECT_FALSE(value.IsOk());
  EXPECT_TRUE(value.IsErr());
  EXPECT_EQ(ErrorCode::ClipboardBusy, value.error());
}

TEST(result_ok_without_value) {
  const Result<void> done = Ok();
  EXPECT_TRUE(done.IsOk());
  EXPECT_EQ(ErrorCode::None, done.error());

  const Result<void> failed = Err<void>(ErrorCode::CaptureFailed);
  EXPECT_TRUE(failed.IsErr());
  EXPECT_EQ(ErrorCode::CaptureFailed, failed.error());
}

TEST(result_moves_payload) {
  Result<std::string> text = Ok(std::string("截图_20260101_120000.png"));
  EXPECT_EQ(std::string("截图_20260101_120000.png"), text.value());
}

TEST(error_code_covers_five_domains) {
  // 五类错误码必须齐全：剪贴板 / 保存 / 捕获 / 配置 / 热键
  EXPECT_NE(ErrorCode::None, ErrorCode::ClipboardBusy);
  EXPECT_NE(ErrorCode::None, ErrorCode::ClipboardWriteFailed);
  EXPECT_NE(ErrorCode::None, ErrorCode::SaveFailed);
  EXPECT_NE(ErrorCode::None, ErrorCode::CaptureFailed);
  EXPECT_NE(ErrorCode::None, ErrorCode::ConfigReadFailed);
  EXPECT_NE(ErrorCode::None, ErrorCode::ConfigWriteFailed);
  EXPECT_NE(ErrorCode::None, ErrorCode::HotkeyConflict);
  EXPECT_NE(ErrorCode::None, ErrorCode::HotkeyRegisterFailed);
}

TEST(error_code_has_message) {
  EXPECT_TRUE(std::string(ErrorMessage(ErrorCode::ClipboardBusy)).size() > 0);
  EXPECT_TRUE(std::string(ErrorMessage(ErrorCode::None)).size() > 0);
}
