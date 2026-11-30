#include "TestRunner.h"
#include "output/ImageCodecWic.h"

#include <windows.h>

#include <vector>

namespace {

xcap::CapturedBitmap MakeGradientBitmap(int width, int height) {
  xcap::CapturedBitmap bitmap;
  bitmap.width = width;
  bitmap.height = height;
  bitmap.pixels.resize(static_cast<size_t>(width) * height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const uint32_t b = static_cast<uint32_t>((x * 255) / (width > 1 ? width - 1 : 1));
      const uint32_t g = static_cast<uint32_t>((y * 255) / (height > 1 ? height - 1 : 1));
      const uint32_t r = static_cast<uint32_t>((x + y) & 0xFF);
      bitmap.pixels[static_cast<size_t>(y) * width + x] = 0xFF000000u | (r << 16) | (g << 8) | b;
    }
  }
  return bitmap;
}

}  // namespace

TEST(png_encode_decode_roundtrip) {
  const xcap::CapturedBitmap source = MakeGradientBitmap(64, 48);
  const xcap::Result<std::vector<uint8_t>> encoded = xcap::EncodePng(source);
  ASSERT_TRUE(encoded.IsOk());
  EXPECT_TRUE(encoded.value().size() > 8);  // PNG 签名

  const xcap::Result<xcap::CapturedBitmap> decoded = xcap::DecodePng(encoded.value());
  ASSERT_TRUE(decoded.IsOk());
  EXPECT_EQ(source.width, decoded.value().width);
  EXPECT_EQ(source.height, decoded.value().height);
  ASSERT_TRUE(source.pixels.size() == decoded.value().pixels.size());

  int mismatches = 0;
  for (size_t i = 0; i < source.pixels.size(); ++i) {
    // PNG 32bpp BGRA 无损，逐像素必须完全一致
    if (source.pixels[i] != decoded.value().pixels[i]) {
      ++mismatches;
    }
  }
  EXPECT_EQ(0, mismatches);
}

TEST(png_encode_4k_within_budget) {
  const xcap::CapturedBitmap source = MakeGradientBitmap(3840, 2160);
  const ULONGLONG start = ::GetTickCount64();
  const xcap::Result<std::vector<uint8_t>> encoded = xcap::EncodePng(source);
  const ULONGLONG elapsed = ::GetTickCount64() - start;

  ASSERT_TRUE(encoded.IsOk());
  std::printf("    4K PNG 编码耗时 %llu ms，%zu 字节\n", static_cast<unsigned long long>(elapsed),
              encoded.value().size());
  // Debug 构建允许宽一些，Release 会更快；预算按 500ms 守
  EXPECT_TRUE(elapsed < 500);
}

// 4K 剪贴板预算（T4.1c）：写 DIBV5 + PNG 双格式耗时 <500ms
TEST(clipboard_copy_4k_within_budget) {
  const xcap::CapturedBitmap source = MakeGradientBitmap(3840, 2160);
  const ULONGLONG start = ::GetTickCount64();
  const xcap::Result<void> copied = xcap::CopyBitmapToClipboard(source);
  const ULONGLONG elapsed = ::GetTickCount64() - start;
  std::printf("    4K 写剪贴板耗时 %llu ms\n", static_cast<unsigned long long>(elapsed));
  ASSERT_TRUE(copied.IsOk());
  EXPECT_TRUE(elapsed < 500);
}

TEST(png_written_to_clipboard_alongside_dib) {  const xcap::CapturedBitmap source = MakeGradientBitmap(40, 30);
  ASSERT_TRUE(xcap::CopyBitmapToClipboard(source).IsOk());

  ASSERT_TRUE(::OpenClipboard(nullptr) != 0);
  const UINT pngFormat = ::RegisterClipboardFormatW(L"PNG");
  const bool hasPng = ::IsClipboardFormatAvailable(pngFormat) != 0;
  const bool hasDib = ::IsClipboardFormatAvailable(CF_DIBV5) != 0;
  ::CloseClipboard();

  EXPECT_TRUE(hasDib);
  EXPECT_TRUE(hasPng);
}

TEST(png_clipboard_payload_decodes_to_source) {
  const xcap::CapturedBitmap source = MakeGradientBitmap(24, 16);
  ASSERT_TRUE(xcap::CopyBitmapToClipboard(source).IsOk());

  const UINT pngFormat = ::RegisterClipboardFormatW(L"PNG");
  std::vector<uint8_t> bytes;
  ASSERT_TRUE(::OpenClipboard(nullptr) != 0);
  HANDLE handle = ::GetClipboardData(pngFormat);
  if (handle != nullptr) {
    const size_t size = ::GlobalSize(handle);
    const auto* data = static_cast<const uint8_t*>(::GlobalLock(handle));
    if (data != nullptr) {
      bytes.assign(data, data + size);
      ::GlobalUnlock(handle);
    }
  }
  ::CloseClipboard();
  ASSERT_TRUE(!bytes.empty());

  const xcap::Result<xcap::CapturedBitmap> decoded = xcap::DecodePng(bytes);
  ASSERT_TRUE(decoded.IsOk());
  EXPECT_EQ(source.width, decoded.value().width);
  EXPECT_EQ(source.height, decoded.value().height);
  EXPECT_EQ(source.pixels[0], decoded.value().pixels[0]);
}
