// 剪贴板：以 CF_DIBV5 写入截图，PNG 与占用重试见 T1.7b/T1.7c
#pragma once

#include <string>

#include "IScreenCapture.h"
#include "result.h"

namespace xcap {

struct ClipboardWriteOptions {
  int retries = 2;        // 占用重试次数（不含首次）
  int retryDelayMs = 100; // 每次重试间隔
};

// 写入 CF_DIBV5（BITMAPV5HEADER + BGRA，自上而下）；被占用时按 options 重试
Result<void> WriteBitmapToClipboard(const CapturedBitmap& bitmap,
                                    const ClipboardWriteOptions& options = {});

// 读取剪贴板位图（用于测试与"粘贴校验"）；无图片返回空位图
CapturedBitmap ReadBitmapFromClipboard();

// 仅测试用：模拟"剪贴板被别的程序占用" N 次（每次 OpenClipboard 失败一次后递减）
void SetClipboardBusyInjectionForTest(int failures);

}  // namespace xcap
