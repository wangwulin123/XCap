#include "PixelComposer.h"

#include <cstring>
#include <utility>

namespace xcap {
namespace {

// 整行拷贝：一屏内同一行的像素是连续的，按行 memcpy 比逐像素调用快一个量级，
// 同时天然保证「值原样、无插值」。
void CopyRows(const Bitmap& source, int source_x, int source_y, int width, int height,
              Bitmap& dest, int dest_x, int dest_y) {
  const size_t row_bytes = static_cast<size_t>(width) * sizeof(uint32_t);
  for (int row = 0; row < height; ++row) {
    const uint32_t* src = source.pixels.data() +
                          static_cast<size_t>(source_y + row) * static_cast<size_t>(source.width) +
                          static_cast<size_t>(source_x);
    uint32_t* dst = dest.pixels.data() +
                    static_cast<size_t>(dest_y + row) * static_cast<size_t>(dest.width) +
                    static_cast<size_t>(dest_x);
    std::memcpy(dst, src, row_bytes);
  }
}

Bitmap MakeCanvas(int width, int height) {
  Bitmap canvas;
  canvas.width = width;
  canvas.height = height;
  canvas.pixels.assign(static_cast<size_t>(width) * static_cast<size_t>(height), 0u);
  return canvas;
}

// 屏幕帧自检：位图必须是合法位图，且尺寸与物理矩形严格相等，
// 否则「物理像素 1:1」的前提被破坏，宁可报错也不做拉伸。
bool FrameConsistent(const ScreenFrame& screen) {
  return screen.bitmap.Valid() && !screen.physicalRect.Empty() &&
         screen.bitmap.width == screen.physicalRect.w &&
         screen.bitmap.height == screen.physicalRect.h;
}

}  // namespace

Result<Bitmap> ComposeSingleScreen(const ScreenFrame& screen, const Rect& selection) {
  if (!FrameConsistent(screen)) {
    return Err<Bitmap>(ErrorCode::CaptureComposeFailed);
  }

  const Rect hit = selection.Intersect(screen.physicalRect);
  if (hit.Empty()) {
    return Err<Bitmap>(ErrorCode::CaptureComposeFailed);
  }

  Bitmap out = MakeCanvas(hit.w, hit.h);
  CopyRows(screen.bitmap, hit.x - screen.physicalRect.x, hit.y - screen.physicalRect.y, hit.w,
           hit.h, out, 0, 0);
  return Ok(std::move(out));
}

}  // namespace xcap
