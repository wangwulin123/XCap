#include "TestRunner.h"
#include "output/ClipboardService.h"

#include <windows.h>

namespace {

xcap::CapturedBitmap MakeSmallBitmap() {
  xcap::CapturedBitmap bitmap;
  bitmap.width = 8;
  bitmap.height = 8;
  bitmap.pixels.assign(64, 0xFF3366CCu);
  return bitmap;
}

}  // namespace

TEST(clipboard_succeeds_without_contention) {
  xcap::SetClipboardBusyInjectionForTest(0);
  const xcap::Result<void> result = xcap::WriteBitmapToClipboard(MakeSmallBitmap());
  EXPECT_TRUE(result.IsOk());
}

TEST(clipboard_retries_once_then_succeeds) {
  xcap::SetClipboardBusyInjectionForTest(1);
  const xcap::Result<void> result = xcap::WriteBitmapToClipboard(MakeSmallBitmap());
  xcap::SetClipboardBusyInjectionForTest(0);
  EXPECT_TRUE(result.IsOk());
}

TEST(clipboard_retries_twice_then_succeeds) {
  xcap::SetClipboardBusyInjectionForTest(2);
  const xcap::Result<void> result = xcap::WriteBitmapToClipboard(MakeSmallBitmap());
  xcap::SetClipboardBusyInjectionForTest(0);
  EXPECT_TRUE(result.IsOk());
}

TEST(clipboard_gives_up_after_retries_with_busy_error) {
  // 默认重试 2 次 ⇒ 共 3 次机会；注入 3 次必然失败
  xcap::SetClipboardBusyInjectionForTest(3);
  const xcap::Result<void> result = xcap::WriteBitmapToClipboard(MakeSmallBitmap());
  xcap::SetClipboardBusyInjectionForTest(0);
  EXPECT_TRUE(result.IsErr());
  EXPECT_TRUE(result.error() == xcap::ErrorCode::ClipboardBusy);
}

TEST(clipboard_retry_delay_is_configurable) {
  xcap::ClipboardWriteOptions options;
  options.retries = 1;
  options.retryDelayMs = 10;
  xcap::SetClipboardBusyInjectionForTest(1);

  const ULONGLONG start = ::GetTickCount64();
  const xcap::Result<void> result = xcap::WriteBitmapToClipboard(MakeSmallBitmap(), options);
  const ULONGLONG elapsed = ::GetTickCount64() - start;
  xcap::SetClipboardBusyInjectionForTest(0);

  EXPECT_TRUE(result.IsOk());
  // 一次重试只等 10ms，说明重试间隔可注入且不会长时间阻塞界面
  EXPECT_TRUE(elapsed < 200);
}

TEST(clipboard_zero_retries_fails_immediately) {
  xcap::ClipboardWriteOptions options;
  options.retries = 0;
  xcap::SetClipboardBusyInjectionForTest(1);
  const xcap::Result<void> result = xcap::WriteBitmapToClipboard(MakeSmallBitmap(), options);
  xcap::SetClipboardBusyInjectionForTest(0);
  EXPECT_TRUE(result.IsErr());
  EXPECT_TRUE(result.error() == xcap::ErrorCode::ClipboardBusy);
}
