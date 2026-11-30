#include "capture/GdiCapture.h"

#include <windows.h>

#include <cstring>

#include "infra/Log.h"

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
  // 测试钩子（A5）：XCAP_FORCE_CAPTURE_FAIL=1 时抓屏一律失败，
  // E2E 用它验证「无法获取屏幕画面」提示与不残留遮罩；正常使用不设置该变量
  wchar_t forced[8] = {};
  if (::GetEnvironmentVariableW(L"XCAP_FORCE_CAPTURE_FAIL", forced, 8) > 0 && forced[0] == L'1') {
    SPDLOG_WARN("抓屏失败：测试钩子 XCAP_FORCE_CAPTURE_FAIL 生效");
    return Err<CapturedScreen>(ErrorCode::CaptureFailed);
  }
  if (physicalRect.Empty()) {
    SPDLOG_WARN("抓屏请求的矩形为空 ({},{},{}x{})", physicalRect.x, physicalRect.y, physicalRect.w,
                physicalRect.h);
    return Err<CapturedScreen>(ErrorCode::CaptureEmptySelection);
  }

  HDC screenDc = ::GetDC(nullptr);
  if (screenDc == nullptr) {
    SPDLOG_ERROR("抓屏失败：取屏幕 DC 失败 error={}", ::GetLastError());
    return Err<CapturedScreen>(ErrorCode::CaptureFailed);
  }

  HDC memoryDc = ::CreateCompatibleDC(screenDc);
  if (memoryDc == nullptr) {
    SPDLOG_ERROR("抓屏失败：创建内存 DC 失败 error={}", ::GetLastError());
    ::ReleaseDC(nullptr, screenDc);
    return Err<CapturedScreen>(ErrorCode::CaptureFailed);
  }

  BITMAPINFO info = MakeBitmapInfo(physicalRect.w, physicalRect.h);
  void* bits = nullptr;
  HBITMAP bitmap = ::CreateDIBSection(screenDc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (bitmap == nullptr || bits == nullptr) {
    SPDLOG_ERROR("抓屏失败：创建 DIB 失败 {}x{} error={}", physicalRect.w, physicalRect.h,
                 ::GetLastError());
    ::DeleteDC(memoryDc);
    ::ReleaseDC(nullptr, screenDc);
    return Err<CapturedScreen>(ErrorCode::CaptureFailed);
  }

  HGDIOBJ oldBitmap = ::SelectObject(memoryDc, bitmap);
  // CAPTUREBLT：把分层窗口也一并抓到；GDI 在 RDP/无 D3D 环境下同样可用
  const BOOL copied = ::BitBlt(memoryDc, 0, 0, physicalRect.w, physicalRect.h, screenDc, physicalRect.x,
                               physicalRect.y, SRCCOPY | CAPTUREBLT);
  const DWORD bltError = copied ? ERROR_SUCCESS : ::GetLastError();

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
    SPDLOG_ERROR("抓屏失败：BitBlt 失败 区域=({},{},{}x{}) error={}", physicalRect.x, physicalRect.y,
                 physicalRect.w, physicalRect.h, bltError);
    return Err<CapturedScreen>(ErrorCode::CaptureFailed);
  }
  return Ok(std::move(screen));
}

Result<CapturedScreen> GdiCapture::CaptureScreen(const Rect& monitorPhysicalBounds) {
  return CaptureRect(monitorPhysicalBounds);
}

}  // namespace xcap
