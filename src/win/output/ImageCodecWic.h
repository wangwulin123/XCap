// WIC 编解码：PNG 编码/解码（实施计划 T1.7b）
#pragma once

#include <cstdint>
#include <vector>

#include "IScreenCapture.h"
#include "result.h"

namespace xcap {

// 编码为 PNG 字节流（BGRA 输入，带 alpha）
Result<std::vector<uint8_t>> EncodePng(const CapturedBitmap& bitmap);

// 编码为 JPEG 字节流（质量 0..100，默认 90）；JPEG 无 alpha 通道，透明像素按不透明处理
Result<std::vector<uint8_t>> EncodeJpeg(const CapturedBitmap& bitmap, int quality = 90);

// 解码 PNG 字节流；失败返回错误
Result<CapturedBitmap> DecodePng(const std::vector<uint8_t>& bytes);

// 把 PNG 以 "PNG" 注册格式写入剪贴板（与 CF_DIBV5 并存，兼容更愿意读 PNG 的程序）
Result<void> WritePngToClipboard(const std::vector<uint8_t>& pngBytes, int retries = 2,
                                 int retryDelayMs = 100);

// 一次复制：先写 CF_DIBV5（幂等快速），再追加 PNG 格式；编码在剪贴板锁之外完成
Result<void> CopyBitmapToClipboard(const CapturedBitmap& bitmap);

}  // namespace xcap
