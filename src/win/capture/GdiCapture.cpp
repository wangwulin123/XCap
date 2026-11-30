#include "capture/GdiCapture.h"

#include <windows.h>

namespace xcap {
namespace {

BITMAPINFO MakeBitmapInfo(int width, int height) {
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = width;
  info.bmiHeader.biHeight = -height;  // 负数 = 自上而下，与屏幕坐标一致
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  info.bmiHeader.biSizeImage = static_cast<DWORD>(width) * static_cast<DWORD>(height) * 4u;
  return info;
}

}  // namespace

Result<CapturedScreen> GdiCapture::CaptureRect(const Rect& physicalRect) {
  if (physicalRect.Empty()) {
    return Err<CapturedScreen>(ErrorCode::CaptureEmptySelection);
  }

  HDC screenDc = ::GetDC(nullptr);
  if (screenDc == nullptr) {
    return Err<CapturedScreen>(ErrorCode::CaptureFailed);
  }

  HDC memoryDc = ::CreateCompatibleDC(screenDc);
  if (memoryDc == nullptr) {
    ::ReleaseDC(nullptr, screenDc);
    return Err<CapturedScreen>(ErrorCode::CaptureFailed);
  }

  BITMAPINFO info = MakeBitmapInfo(physicalRect.w, physicalRect.h);
  void* bits = nullptr;
  HBITMAP bitmap = ::CreateDIBSection(screenDc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (bitmap == nullptr || bits == nullptr) {
    ::DeleteDC(memoryDc);
    ::ReleaseDC(nullptr, screenDc);
    return Err<CapturedScreen>(ErrorCode::CaptureFailed);
  }

  HGDIOBJ oldBitmap = ::SelectObject(memoryDc, bitmap);
  // CAPTUREBLT：把分层窗口也一并抓到；GDI 在 RDP/无 D3D 环境下同样可用
  const BOOL copied = ::BitBlt(memoryDc, 0, 0, physicalRect.w, physicalRect.h, screenDc, physicalRect.x,
                               physicalRect.y, SRCCOPY | CAPTUREBLT);

  CapturedScreen screen;
  screen.physicalRect = physicalRect;
  if (copied) {
    screen.bitmap.width = physicalRect.w;
    screen.bitmap.height = physicalRect.h;
    screen.bitmap.pixels.assign(static_cast<size_t>(physicalRect.w) * physicalRect.h, 0u);
    std::memcpy(screen.bitmap.pixels.data(), bits, screen.bitmap.pixels.size() * sizeof(uint32_t));
    // GDI 的 32 位 DIB alpha 恒为 0；截图应当不透明
    for (uint32_t& pixel : screen.bitmap.pixels) {
      pixel |= 0xFF000000u;
    }
  }

  ::SelectObject(memoryDc, oldBitmap);
  ::DeleteObject(bitmap);
  ::DeleteDC(memoryDc);
  ::ReleaseDC(nullptr, screenDc);

  if (!copied) {
    return Err<CapturedScreen>(ErrorCode::CaptureFailed);
  }
  return Ok(std::move(screen));
}

Result<CapturedScreen> GdiCapture::CaptureScreen(const Rect& monitorPhysicalBounds) {
  return CaptureRect(monitorPhysicalBounds);
}

}  // namespace xcap
