#include "TestRunner.h"
#include "output/ClipboardService.h"

#include <windows.h>

#include <vector>

namespace {

xcap::CapturedBitmap MakeTestBitmap(int width, int height) {
  xcap::CapturedBitmap bitmap;
  bitmap.width = width;
  bitmap.height = height;
  bitmap.pixels.resize(static_cast<size_t>(width) * height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      // 每像素颜色可预测：低字节 B = x，G = y，R = 128，A = 255
      const uint32_t b = static_cast<uint32_t>(x & 0xFF);
      const uint32_t g = static_cast<uint32_t>(y & 0xFF);
      bitmap.pixels[static_cast<size_t>(y) * width + x] = 0xFF000000u | (128u << 16) | (g << 8) | b;
    }
  }
  return bitmap;
}

// 读回剪贴板上的 CF_DIBV5 头与像素
struct DibSnapshot {
  bool present = false;
  int width = 0;
  int height = 0;
  int bitCount = 0;
  int compression = 0;
  std::vector<uint32_t> pixels;
};

DibSnapshot ReadClipboardDibV5() {
  DibSnapshot snapshot;
  if (::OpenClipboard(nullptr) == 0) {
    return snapshot;
  }
  HANDLE handle = ::GetClipboardData(CF_DIBV5);
  if (handle != nullptr) {
    const auto* data = static_cast<const uint8_t*>(::GlobalLock(handle));
    if (data != nullptr) {
      BITMAPV5HEADER header{};
      std::memcpy(&header, data, sizeof(header));
      snapshot.present = true;
      snapshot.width = static_cast<int>(header.bV5Width);
      snapshot.height = static_cast<int>(header.bV5Height);
      snapshot.bitCount = header.bV5BitCount;
      snapshot.compression = header.bV5Compression;

      const bool topDown = snapshot.height < 0;
      const int absHeight = topDown ? -snapshot.height : snapshot.height;
      const size_t stride = static_cast<size_t>(snapshot.width) * 4u;
      snapshot.pixels.assign(static_cast<size_t>(snapshot.width) * absHeight, 0);
      const uint8_t* pixels = data + header.bV5Size;
      for (int y = 0; y < absHeight; ++y) {
        const int sourceRow = topDown ? y : (absHeight - 1 - y);
        std::memcpy(snapshot.pixels.data() + static_cast<size_t>(y) * snapshot.width,
                    pixels + static_cast<size_t>(sourceRow) * stride, stride);
      }
      ::GlobalUnlock(handle);
    }
  }
  ::CloseClipboard();
  return snapshot;
}

}  // namespace

TEST(clipboard_writes_dibv5_header) {
  xcap::CapturedBitmap bitmap = MakeTestBitmap(9, 5);
  const xcap::Result<void> result = xcap::WriteBitmapToClipboard(bitmap);
  EXPECT_TRUE(result.IsOk());

  const DibSnapshot snapshot = ReadClipboardDibV5();
  ASSERT_TRUE(snapshot.present);
  EXPECT_EQ(9, snapshot.width);
  EXPECT_EQ(-5, snapshot.height);          // 自上而下
  EXPECT_EQ(32, snapshot.bitCount);
  EXPECT_EQ(BI_BITFIELDS, snapshot.compression);
}

TEST(clipboard_roundtrip_pixels_and_stride) {
  xcap::CapturedBitmap bitmap = MakeTestBitmap(6, 4);
  ASSERT_TRUE(xcap::WriteBitmapToClipboard(bitmap).IsOk());

  const DibSnapshot snapshot = ReadClipboardDibV5();
  ASSERT_TRUE(snapshot.present);
  ASSERT_TRUE(snapshot.pixels.size() == bitmap.pixels.size());
  for (size_t i = 0; i < bitmap.pixels.size(); ++i) {
    EXPECT_EQ(bitmap.pixels[i], snapshot.pixels[i]);
  }
}

TEST(clipboard_keeps_alpha_channel) {
  xcap::CapturedBitmap bitmap = MakeTestBitmap(4, 4);
  // 人为写入半透明像素，验证 alpha 不会被抹掉
  bitmap.pixels[0] = 0x80000000u | 0x112233u;
  ASSERT_TRUE(xcap::WriteBitmapToClipboard(bitmap).IsOk());

  const DibSnapshot snapshot = ReadClipboardDibV5();
  ASSERT_TRUE(snapshot.present);
  EXPECT_EQ(0x80000000u | 0x112233u, snapshot.pixels[0]);
}

// 别的程序可能往剪贴板塞「声明尺寸远大于实际像素数据」的 CF_DIB。
// 读取端若照声明尺寸 memcpy，就是堆越界读：必须按 total 反算可用字节后拒绝。
TEST(clipboard_rejects_truncated_dib) {
  const size_t payload = sizeof(BITMAPINFOHEADER) + 16;  // 只给 4 个像素，却声明 100x100
  HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, payload);
  ASSERT_TRUE(memory != nullptr);
  auto* data = static_cast<uint8_t*>(::GlobalLock(memory));
  ASSERT_TRUE(data != nullptr);
  BITMAPINFOHEADER header{};
  header.biSize = sizeof(BITMAPINFOHEADER);
  header.biWidth = 100;
  header.biHeight = 100;
  header.biPlanes = 1;
  header.biBitCount = 32;
  header.biCompression = BI_RGB;
  std::memcpy(data, &header, sizeof(header));
  ::GlobalUnlock(memory);

  ASSERT_TRUE(::OpenClipboard(nullptr) != 0);
  ::EmptyClipboard();
  ASSERT_TRUE(::SetClipboardData(CF_DIB, memory) != nullptr);
  ::CloseClipboard();

  const xcap::CapturedBitmap bitmap = xcap::ReadBitmapFromClipboard();
  EXPECT_EQ(0, bitmap.width);
  EXPECT_EQ(0, bitmap.height);
  EXPECT_TRUE(bitmap.pixels.empty());
}

TEST(clipboard_rejects_invalid_bitmap) {
  xcap::CapturedBitmap empty;
  const xcap::Result<void> result = xcap::WriteBitmapToClipboard(empty);
  EXPECT_TRUE(result.IsErr());
  EXPECT_TRUE(result.error() == xcap::ErrorCode::ClipboardUnsupported);
}
