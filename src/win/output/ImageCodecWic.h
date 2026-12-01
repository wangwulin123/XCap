// WIC 编解码：PNG 编码/解码（实施计划 T1.7b）
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "ConfigModel.h"
#include "IScreenCapture.h"
#include "result.h"

namespace xcap {

// 流式编码的逐行像素源：(y0, rows) 输出 rows 行 BGRA（每行 width 个像素）。
// 超长图导出用它边读分片边编码，整幅图不进内存（技术方案 §15「流式编码」）
using StreamRowSource = std::function<bool(int y0, int rows, std::vector<uint32_t>* out)>;

// 编码为 PNG 字节流（BGRA 输入，带 alpha）
Result<std::vector<uint8_t>> EncodePng(const CapturedBitmap& bitmap);

// 编码为 JPEG 字节流（质量 0..100，默认 90）；JPEG 无 alpha 通道，透明像素按不透明处理
Result<std::vector<uint8_t>> EncodeJpeg(const CapturedBitmap& bitmap, int quality = 90);

// 直接流式编码到文件（不做原子替换，原子性由调用方用 .tmp + MoveFileEx 保证）
Result<void> EncodeFileStreaming(const std::wstring& path, SaveFormat format, int width, int height,
                                 const StreamRowSource& source, int quality = 90);

// 解码 PNG 字节流；失败返回错误
Result<CapturedBitmap> DecodePng(const std::vector<uint8_t>& bytes);

// 把 PNG 以 "PNG" 注册格式写入剪贴板（与 CF_DIBV5 并存，兼容更愿意读 PNG 的程序）
Result<void> WritePngToClipboard(const std::vector<uint8_t>& pngBytes, int retries = 2,
                                 int retryDelayMs = 100);

// 一次复制：先写 CF_DIBV5（幂等快速），再追加 PNG 格式；编码在剪贴板锁之外完成
Result<void> CopyBitmapToClipboard(const CapturedBitmap& bitmap);

}  // namespace xcap
