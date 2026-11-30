#include "PixelDiff.h"

#include <algorithm>

namespace xcap_e2e {
namespace {

BITMAPINFOHEADER MakeBiHeader(int width, int height) {
  BITMAPINFOHEADER header{};
  header.biSize = sizeof(header);
  header.biWidth = width;
  header.biHeight = -height;  // 负数 = 自上而下，与 BGRA 行序一致
  header.biPlanes = 1;
  header.biBitCount = 32;
  header.biCompression = BI_RGB;
  header.biSizeImage = static_cast<DWORD>(width) * static_cast<DWORD>(height) * 4u;
  return header;
}

}  // namespace

DiffResult Compare(const Bitmap& actual, const Bitmap& expected) {
  DiffResult result;
  if (!actual.IsValid() || !expected.IsValid() || actual.width != expected.width ||
      actual.height != expected.height) {
    result.sizeMismatch = true;
    result.identical = false;
    result.differingPixels = -1;
    return result;
  }

  result.diffImage = Bitmap(actual.width, actual.height, 0xFF000000u);
  for (int y = 0; y < actual.height; ++y) {
    for (int x = 0; x < actual.width; ++x) {
      const uint32_t left = actual.At(x, y);
      const uint32_t right = expected.At(x, y);
      if (left != right) {
        ++result.differingPixels;
        result.identical = false;
        if (result.firstDiffX < 0) {
          result.firstDiffX = x;
          result.firstDiffY = y;
        }
        result.diffImage.Set(x, y, 0xFF0000FFu);  // 红色（BGRA）
      } else {
        // 相同像素压暗，便于肉眼找差异
        const uint32_t r = ((left >> 16) & 0xFF) / 3;
        const uint32_t g = ((left >> 8) & 0xFF) / 3;
        const uint32_t b = (left & 0xFF) / 3;
        result.diffImage.Set(x, y, 0xFF000000u | (r << 16) | (g << 8) | b);
      }
    }
  }
  return result;
}

Bitmap ReadClipboardDibV5() {
  Bitmap bitmap;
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

  BITMAPV5HEADER v5{};
  BITMAPINFOHEADER info{};
  int width = 0;
  int height = 0;
  int bitCount = 0;
  size_t headerSize = 0;

  if (isV5 && total >= sizeof(BITMAPV5HEADER)) {
    std::memcpy(&v5, data, sizeof(v5));
    width = static_cast<int>(v5.bV5Width);
    height = static_cast<int>(v5.bV5Height);
    bitCount = v5.bV5BitCount;
    headerSize = v5.bV5Size;
  } else if (total >= sizeof(BITMAPINFOHEADER)) {
    std::memcpy(&info, data, sizeof(info));
    width = static_cast<int>(info.biWidth);
    height = static_cast<int>(info.biHeight);
    bitCount = info.biBitCount;
    headerSize = info.biSize;
  }

  const bool topDown = height < 0;
  height = height < 0 ? -height : height;
  if (width > 0 && height > 0 && bitCount == 32 && total >= headerSize) {
    bitmap = Bitmap(width, height, 0);
    const size_t stride = static_cast<size_t>(width) * 4u;
    const uint8_t* pixels = data + headerSize;
    for (int y = 0; y < height; ++y) {
      const int sourceRow = topDown ? y : (height - 1 - y);
      std::memcpy(bitmap.pixels.data() + static_cast<size_t>(y) * width,
                  pixels + static_cast<size_t>(sourceRow) * stride, stride);
    }
    // CF_DIBV5 的像素是 BGRA；若 alpha 全 0（部分程序不写 alpha），按不透明处理
    bool allZeroAlpha = true;
    for (uint32_t value : bitmap.pixels) {
      if ((value >> 24) != 0) {
        allZeroAlpha = false;
        break;
      }
    }
    if (allZeroAlpha) {
      for (uint32_t& value : bitmap.pixels) {
        value |= 0xFF000000u;
      }
    }
  }

  ::GlobalUnlock(handle);
  ::CloseClipboard();
  return bitmap;
}

bool SaveBmp(const std::wstring& path, const Bitmap& bitmap) {
  if (!bitmap.IsValid()) {
    return false;
  }
  const BITMAPINFOHEADER header = MakeBiHeader(bitmap.width, bitmap.height);
  const DWORD pixelBytes = header.biSizeImage;

  BITMAPFILEHEADER fileHeader{};
  fileHeader.bfType = 0x4D42;  // 'BM'
  fileHeader.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
  fileHeader.bfSize = fileHeader.bfOffBits + pixelBytes;

  HANDLE file = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return false;
  }
  DWORD written = 0;
  bool ok = ::WriteFile(file, &fileHeader, sizeof(fileHeader), &written, nullptr) != 0;
  if (ok) {
    ok = ::WriteFile(file, &header, sizeof(header), &written, nullptr) != 0;
  }
  if (ok) {
    ok = ::WriteFile(file, bitmap.pixels.data(), pixelBytes, &written, nullptr) != 0;
  }
  ::CloseHandle(file);
  return ok;
}

}  // namespace xcap_e2e
