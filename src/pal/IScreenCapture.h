// 屏幕捕获接口（PAL）：core 只依赖此接口，GDI/DXGI 实现留在 win 层
#pragma once

#include <cstdint>
#include <vector>

#include "geometry.h"
#include "result.h"

namespace xcap {

// BGRA 位图，行优先、无 padding；uint32 低字节为 B
struct CapturedBitmap {
  int width = 0;
  int height = 0;
  std::vector<uint32_t> pixels;

  bool IsValid() const { return width > 0 && height > 0 && pixels.size() == static_cast<size_t>(width) * height; }
  uint32_t At(int x, int y) const { return pixels[static_cast<size_t>(y) * width + x]; }
};

struct CapturedScreen {
  Rect physicalRect;
  CapturedBitmap bitmap;
};

class IScreenCapture {
 public:
  virtual ~IScreenCapture() = default;

  // 抓取指定物理矩形（通常是一整块屏幕）
  virtual Result<CapturedScreen> CaptureRect(const Rect& physicalRect) = 0;

  // 抓取整块显示器
  virtual Result<CapturedScreen> CaptureScreen(const Rect& monitorPhysicalBounds) = 0;
};

}  // namespace xcap
