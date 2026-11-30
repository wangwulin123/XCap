// 像素比对与剪贴板读取：截图输出的"0 差异"判定靠这里（实施计划 T0.8d）
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace xcap_e2e {

// 32 位 BGRA 位图（与 DIB / D2D 像素顺序一致，行优先、无填充）
struct Bitmap {
  int width = 0;
  int height = 0;
  std::vector<uint32_t> pixels;

  Bitmap() = default;
  Bitmap(int w, int h, uint32_t fill = 0xFF000000u)
      : width(w), height(h), pixels(static_cast<size_t>(w) * static_cast<size_t>(h), fill) {}

  bool IsValid() const { return width > 0 && height > 0 && pixels.size() == PixelCount(); }
  size_t PixelCount() const { return static_cast<size_t>(width) * static_cast<size_t>(height); }

  uint32_t At(int x, int y) const { return pixels[static_cast<size_t>(y) * width + x]; }
  void Set(int x, int y, uint32_t value) { pixels[static_cast<size_t>(y) * width + x] = value; }
};

struct DiffResult {
  bool sizeMismatch = false;
  bool identical = true;
  int differingPixels = 0;
  int firstDiffX = -1;
  int firstDiffY = -1;
  // 差异可视化：相同像素压暗，不同像素标红
  Bitmap diffImage;
};

// 逐像素比对（不忽略任何通道，含 alpha）
DiffResult Compare(const Bitmap& actual, const Bitmap& expected);

// 读取剪贴板上的 CF_DIBV5（截图粘贴的主格式）；无图片时返回空位图
Bitmap ReadClipboardDibV5();

// 把位图写入 24/32 位 BMP（用于差异图存档）
bool SaveBmp(const std::wstring& path, const Bitmap& bitmap);

}  // namespace xcap_e2e
