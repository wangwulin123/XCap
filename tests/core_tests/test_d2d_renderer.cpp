// D2DRenderer 直接绘制到 32 位 DIB（遮罩描边/尺寸标签走这条路径）
#include "TestRunner.h"
#include "ui/D2DRenderer.h"

#include <windows.h>

namespace {

struct DibSurface {
  HDC dc = nullptr;
  HBITMAP bitmap = nullptr;
  HGDIOBJ old = nullptr;
  uint32_t* bits = nullptr;
  int width = 0;
  int height = 0;

  bool Create(int w, int h, uint32_t fill) {
    width = w;
    height = h;
    HDC screen = ::GetDC(nullptr);
    dc = ::CreateCompatibleDC(screen);
    ::ReleaseDC(nullptr, screen);
    if (dc == nullptr) {
      return false;
    }
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* raw = nullptr;
    bitmap = ::CreateDIBSection(dc, &info, DIB_RGB_COLORS, &raw, nullptr, 0);
    if (bitmap == nullptr || raw == nullptr) {
      return false;
    }
    old = ::SelectObject(dc, bitmap);
    bits = static_cast<uint32_t*>(raw);
    for (int i = 0; i < w * h; ++i) {
      bits[i] = fill;
    }
    return true;
  }

  ~DibSurface() {
    if (dc != nullptr) {
      ::SelectObject(dc, old);
      ::DeleteDC(dc);
    }
    if (bitmap != nullptr) {
      ::DeleteObject(bitmap);
    }
  }
};

}  // namespace

TEST(d2d_renderer_draws_opaque_rect_into_dib) {
  DibSurface surface;
  ASSERT_TRUE(surface.Create(64, 64, 0xFFFFFFFFu));  // 白

  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  ASSERT_TRUE(renderer.BeginFrame(surface.dc, 64, 64));
  renderer.FillRect(0.f, 0.f, 32.f, 32.f, xcap::tok::kAccent);
  renderer.EndFrame();

  // DIB 内存序 B,G,R,A；kAccent = #2F6BF6
  const uint32_t pixel = surface.bits[0];
  EXPECT_EQ(0xF6u, pixel & 0xFFu);
  EXPECT_EQ(0x6Bu, (pixel >> 8) & 0xFFu);
  EXPECT_EQ(0x2Fu, (pixel >> 16) & 0xFFu);

  // 未绘制区域保持原白
  EXPECT_EQ(0xFFFFFFu, surface.bits[63 * 64 + 63] & 0xFFFFFFu);

  // 再经 BitBlt 读一遍：遮罩窗就是「D2D 画进后备 DIB → BitBlt 到窗口」这条路径
  DibSurface copy;
  ASSERT_TRUE(copy.Create(64, 64, 0u));
  ::BitBlt(copy.dc, 0, 0, 64, 64, surface.dc, 0, 0, SRCCOPY);
  EXPECT_EQ(0xF6u, copy.bits[0] & 0xFFu);
  EXPECT_EQ(0x2Fu, (copy.bits[0] >> 16) & 0xFFu);
}

TEST(d2d_renderer_stroke_round_rect_lands_on_surface) {
  DibSurface surface;
  ASSERT_TRUE(surface.Create(96, 96, 0xFFFFFFFFu));  // 白

  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  ASSERT_TRUE(renderer.BeginFrame(surface.dc, 96, 96));
  renderer.FillRect(2.f, 2.f, 10.f, 10.f, xcap::tok::kAccent);  // 对照：同一帧内直接填
  renderer.StrokeRoundRect(20.f, 20.f, 56.f, 56.f, 6.f, xcap::tok::kAccent, 2.f);
  renderer.EndFrame();

  // 上边中点（描边宽 2 → 落在 y=19..21）：取"最蓝"像素（B 远大于 R）
  int bestDiff = -1000;
  int bestBlue = 0;
  int bestRed = 255;
  for (int dy = 18; dy <= 22; ++dy) {
    const uint32_t pixel = surface.bits[static_cast<size_t>(dy) * 96 + 48];
    const int b = static_cast<int>(pixel & 0xFFu);
    const int r = static_cast<int>((pixel >> 16) & 0xFFu);
    if (b - r > bestDiff) {
      bestDiff = b - r;
      bestBlue = b;
      bestRed = r;
    }
  }
  std::printf("    描边 B=%d R=%d\n", bestBlue, bestRed);
  EXPECT_TRUE(bestBlue > 150);
  EXPECT_TRUE(bestDiff > 60);
}

TEST(d2d_renderer_text_and_round_rect_land_on_surface) {
  DibSurface surface;
  ASSERT_TRUE(surface.Create(160, 40, 0xFF0A0F1Au));  // 深色标签底

  xcap::D2DRenderer renderer;
  ASSERT_TRUE(renderer.Initialize(D2D1_ALPHA_MODE_IGNORE));
  ASSERT_TRUE(renderer.BeginFrame(surface.dc, 160, 40));
  renderer.FillRoundRect(0.f, 0.f, 160.f, 40.f, 6.f, xcap::tok::kAccent);
  renderer.DrawText(L"320 × 200", 9.f, 0.f, 140.f, 40.f, 11.5f, xcap::tok::kGlassTextDim, 1);
  renderer.EndFrame();

  int bright = 0;
  for (int i = 0; i < 160 * 40; ++i) {
    const int r = static_cast<int>((surface.bits[i] >> 16) & 0xFFu);
    const int g = static_cast<int>((surface.bits[i] >> 8) & 0xFFu);
    const int b = static_cast<int>(surface.bits[i] & 0xFFu);
    if (r > 180 && g > 180 && b > 180) {
      ++bright;
    }
  }
  // 文字笔画应留下足够多的亮像素（等宽字体 9 字符、11.5px）
  EXPECT_TRUE(bright > 30);

  const float measured = renderer.MeasureText(L"320 × 200", 11.5f);
  EXPECT_TRUE(measured > 50.f);
}
