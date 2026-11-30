// 像素合成：把抓屏结果按物理像素 1:1 裁剪 / 拼合成选区图像（实施计划 D5、D6）
// 纯 C++，禁止包含任何 Windows 头。
//
// 像素格式：32 位 BGRA，行优先，行间无 padding。
// 每个像素在内存中的 4 个字节依次是 B、G、R、A；按小端读成 uint32_t 即 0xAARRGGBB
// （低字节是 B，其次 G、R，高字节是 A）。这与 GDI BitBlt 抓出的 32bpp DIB
// （BI_RGB，内存序 B,G,R,A）完全一致，因此可以整行 memcpy，不需要换序、不做任何重采样。
#pragma once

#include <cstdint>
#include <vector>

#include "geometry.h"
#include "result.h"

namespace xcap {

// BGRA 位图：pixels.size() 必须恰为 width * height
struct Bitmap {
  int width = 0;
  int height = 0;
  std::vector<uint32_t> pixels;  // 0xAARRGGBB；内存字节序 B,G,R,A

  bool Valid() const {
    return width > 0 && height > 0 &&
           pixels.size() == static_cast<size_t>(width) * static_cast<size_t>(height);
  }

  bool operator==(const Bitmap&) const = default;
};

// 一块屏幕的抓屏结果：位图已是物理像素，尺寸须与 physicalRect 一致
struct ScreenFrame {
  Rect physicalRect;  // 物理像素虚拟桌面坐标（可为负，副屏在主屏左侧时）
  Bitmap bitmap;      // 与该矩形同宽同高
};

// 单屏裁剪：把 screen 按 selection 切出，画布尺寸＝选区与该屏的交集尺寸。
// 成功：逐像素等于源切片；失败：CaptureEmptySelection / CaptureComposeFailed。
Result<Bitmap> ComposeSingleScreen(const ScreenFrame& screen, const Rect& selection);

// 跨屏拼合：以 selection 为画布，把各屏按虚拟桌面物理坐标原样贴入。
// 各屏缩放比例可以不同（位图已是物理像素），拼合时不做任何缩放/平滑；
// 接缝处按坐标 1:1 对齐，不重复行也不缺行；无屏幕覆盖的区域保持透明黑(0)，
// 但如果选区与所有屏幕都不相交（一块屏都没覆盖），按失败返回。
// 成功：画布尺寸＝选区物理尺寸；失败：CaptureEmptySelection / CaptureComposeFailed。
Result<Bitmap> ComposeAcrossScreens(const std::vector<ScreenFrame>& screens,
                                    const Rect& selection);

}  // namespace xcap
