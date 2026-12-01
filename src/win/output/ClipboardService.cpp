#include "output/ClipboardService.h"

#include <windows.h>

#include <atomic>
#include <cstring>
#include <limits>
#include <vector>

#include "infra/Log.h"

namespace xcap {
namespace {

// 测试注入：>0 时下一次 OpenClipboard 直接判为"被占用"
std::atomic<int> g_injectedBusy{0};

// 打开剪贴板：被其它程序占用时失败
bool OpenClipboardWithRetry(const ClipboardWriteOptions& options, bool* outBusy) {
  *outBusy = false;
  for (int attempt = 0; attempt <= options.retries; ++attempt) {
    int expected = g_injectedBusy.load();
    while (expected > 0 && !g_injectedBusy.compare_exchange_weak(expected, expected - 1)) {
    }
    const bool injectedBusy = expected > 0;
    if (!injectedBusy && ::OpenClipboard(nullptr) != 0) {
      return true;
    }
    *outBusy = true;
    if (attempt < options.retries) {
      ::Sleep(static_cast<DWORD>(options.retryDelayMs));
    }
  }
  return false;
}

}  // namespace

void SetClipboardBusyInjectionForTest(int failures) { g_injectedBusy.store(failures); }

Result<void> WriteBitmapToClipboard(const CapturedBitmap& bitmap, const ClipboardWriteOptions& options) {
  if (!bitmap.IsValid()) {
    SPDLOG_ERROR("写剪贴板失败：位图无效 {}x{}", bitmap.width, bitmap.height);
    return Err(ErrorCode::ClipboardUnsupported);
  }

  const size_t pixelBytes = bitmap.pixels.size() * sizeof(uint32_t);
  const size_t totalBytes = sizeof(BITMAPV5HEADER) + pixelBytes;

  HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE, totalBytes);
  if (memory == nullptr) {
    SPDLOG_ERROR("写剪贴板失败：分配 {} 字节失败", totalBytes);
    return Err(ErrorCode::ClipboardWriteFailed);
  }

  auto* data = static_cast<uint8_t*>(::GlobalLock(memory));
  if (data == nullptr) {
    SPDLOG_ERROR("写剪贴板失败：锁定内存失败 error={}", ::GetLastError());
    ::GlobalFree(memory);
    return Err(ErrorCode::ClipboardWriteFailed);
  }

  BITMAPV5HEADER header{};
  header.bV5Size = sizeof(BITMAPV5HEADER);
  header.bV5Width = bitmap.width;
  header.bV5Height = -bitmap.height;  // 负数 = 自上而下，与屏幕坐标一致
  header.bV5Planes = 1;
  header.bV5BitCount = 32;
  header.bV5Compression = BI_BITFIELDS;
  header.bV5SizeImage = static_cast<DWORD>(pixelBytes);
  header.bV5RedMask = 0x00FF0000u;
  header.bV5GreenMask = 0x0000FF00u;
  header.bV5BlueMask = 0x000000FFu;
  header.bV5AlphaMask = 0xFF000000u;
  header.bV5CSType = LCS_WINDOWS_COLOR_SPACE;
  header.bV5Intent = LCS_GM_IMAGES;

  std::memcpy(data, &header, sizeof(header));
  std::memcpy(data + sizeof(header), bitmap.pixels.data(), pixelBytes);
  ::GlobalUnlock(memory);

  bool busy = false;
  if (!OpenClipboardWithRetry(options, &busy)) {
    SPDLOG_ERROR("写剪贴板失败：{}（重试 {} 次）", busy ? "剪贴板被占用" : "打开剪贴板失败",
                 options.retries);
    ::GlobalFree(memory);
    return Err(busy ? ErrorCode::ClipboardBusy : ErrorCode::ClipboardWriteFailed);
  }

  ::EmptyClipboard();
  if (::SetClipboardData(CF_DIBV5, memory) == nullptr) {
    SPDLOG_ERROR("写剪贴板失败：SetClipboardData 失败 error={}", ::GetLastError());
    ::CloseClipboard();
    ::GlobalFree(memory);
    return Err(ErrorCode::ClipboardWriteFailed);
  }
  // 所有权已交给剪贴板，不能再 GlobalFree
  ::CloseClipboard();
  return Ok();
}

CapturedBitmap ReadBitmapFromClipboard() {
  CapturedBitmap bitmap;
  if (::OpenClipboard(nullptr) == 0) {
    return bitmap;
  }
  HANDLE handle = ::GetClipboardData(CF_DIBV5);
  bool isV5 = true;
  if (handle == nullptr) {
    handle = ::GetClipboardData(CF_DIB);
    isV5 = false;
  }
  if (handle == nullptr) {
    ::CloseClipboard();
    return bitmap;
  }

  const auto* data = static_cast<const uint8_t*>(::GlobalLock(handle));
  if (data == nullptr) {
    ::CloseClipboard();
    return bitmap;
  }
  const size_t total = ::GlobalSize(handle);

  int width = 0;
  int height = 0;
  int bitCount = 0;
  size_t headerSize = 0;
  if (isV5 && total >= sizeof(BITMAPV5HEADER)) {
    BITMAPV5HEADER header{};
    std::memcpy(&header, data, sizeof(header));
    width = static_cast<int>(header.bV5Width);
    height = static_cast<int>(header.bV5Height);
    bitCount = header.bV5BitCount;
    headerSize = header.bV5Size;
  } else if (total >= sizeof(BITMAPINFOHEADER)) {
    BITMAPINFOHEADER header{};
    std::memcpy(&header, data, sizeof(header));
    width = static_cast<int>(header.biWidth);
    height = static_cast<int>(header.biHeight);
    bitCount = header.biBitCount;
    headerSize = header.biSize;
  }

  // 剪贴板数据来自别的程序：声明尺寸必须与实际字节数自洽。
  // 只校验 total >= headerSize 仍会按声明宽高 memcpy，越界读会把邻堆内容当像素交付。
  const bool heightNegatable = height != std::numeric_limits<int>::min();
  const bool topDown = height < 0;
  const int absHeight = heightNegatable ? (topDown ? -height : height) : 0;
  const bool headerSane = headerSize >= sizeof(BITMAPINFOHEADER) && headerSize <= total &&
                          width > 0 && absHeight > 0 && bitCount == 32;
  if (headerSane) {
    const size_t stride = static_cast<size_t>(width) * 4u;
    // 用除法反算可用行数，避免 stride * absHeight 在乘法处溢出
    if (static_cast<size_t>(absHeight) > (total - headerSize) / stride) {
      SPDLOG_WARN("读剪贴板位图：声明尺寸 {}x{} 超出数据长度 {} 字节，已拒绝", width, absHeight,
                  total);
      ::GlobalUnlock(handle);
      ::CloseClipboard();
      return bitmap;
    }
    bitmap.width = width;
    bitmap.height = absHeight;
    bitmap.pixels.assign(static_cast<size_t>(width) * absHeight, 0);
    const uint8_t* pixels = data + headerSize;
    for (int y = 0; y < absHeight; ++y) {
      const int sourceRow = topDown ? y : (absHeight - 1 - y);
      std::memcpy(bitmap.pixels.data() + static_cast<size_t>(y) * width,
                  pixels + static_cast<size_t>(sourceRow) * stride, stride);
    }
  }

  ::GlobalUnlock(handle);
  ::CloseClipboard();
  return bitmap;
}

}  // namespace xcap

