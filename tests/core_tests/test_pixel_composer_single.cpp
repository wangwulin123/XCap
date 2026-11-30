// T1.6a 单屏选区裁剪：合成图尺寸＝选区物理尺寸，逐像素等于源切片，零插值。
#include <chrono>
#include <cstdint>
#include <cstdio>

#include "PixelComposer.h"
#include "TestRunner.h"

using xcap::Bitmap;
using xcap::Rect;
using xcap::ScreenFrame;

namespace {

// 确定性图案：A=FF，R=0x10+y，G=0x20+x，B=0x30+x+y
// 像素按 0xAARRGGBB 组织，相邻像素三个通道都不同，插值/平滑一定会被断言抓到。
uint32_t PatternAt(int x, int y) {
  return (0xFFu << 24) | (static_cast<uint32_t>(0x10 + y) << 16) |
         (static_cast<uint32_t>(0x20 + x) << 8) | static_cast<uint32_t>(0x30 + x + y);
}

Bitmap MakePatternBitmap(int w, int h) {
  Bitmap bmp;
  bmp.width = w;
  bmp.height = h;
  bmp.pixels.resize(static_cast<size_t>(w) * static_cast<size_t>(h));
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      bmp.pixels[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] =
          PatternAt(x, y);
    }
  }
  return bmp;
}

uint32_t PixelAt(const Bitmap& bmp, int x, int y) {
  return bmp.pixels[static_cast<size_t>(y) * static_cast<size_t>(bmp.width) +
                    static_cast<size_t>(x)];
}

int ByteAt(const Bitmap& bmp, size_t index) {
  return static_cast<int>(reinterpret_cast<const uint8_t*>(bmp.pixels.data())[index]);
}

}  // namespace

// 内存布局必须与 GDI 32bpp DIB 一致：4 字节依次是 B、G、R、A（小端读成 0xAARRGGBB）
TEST(pixel_composer_bitmap_memory_order_is_bgra) {
  Bitmap bmp;
  bmp.width = 1;
  bmp.height = 1;
  bmp.pixels.assign(1, 0xFF123456u);  // A=FF, R=12, G=34, B=56

  EXPECT_EQ(0x56, ByteAt(bmp, 0));  // 低字节 = B
  EXPECT_EQ(0x34, ByteAt(bmp, 1));
  EXPECT_EQ(0x12, ByteAt(bmp, 2));
  EXPECT_EQ(0xFF, ByteAt(bmp, 3));
}

TEST(pixel_composer_single_crop_size_equals_selection) {
  const ScreenFrame screen{Rect{0, 0, 8, 6}, MakePatternBitmap(8, 6)};
  const Rect selection{2, 1, 4, 3};

  const auto result = xcap::ComposeSingleScreen(screen, selection);

  ASSERT_TRUE(result.IsOk());
  const Bitmap& out = result.value();
  EXPECT_EQ(selection.w, out.width);
  EXPECT_EQ(selection.h, out.height);
  EXPECT_TRUE(out.Valid());
}

TEST(pixel_composer_single_crop_pixels_match_source_slice) {
  const ScreenFrame screen{Rect{0, 0, 8, 6}, MakePatternBitmap(8, 6)};
  const Rect selection{2, 1, 4, 3};

  const auto result = xcap::ComposeSingleScreen(screen, selection);
  ASSERT_TRUE(result.IsOk());
  const Bitmap& out = result.value();

  bool all_equal = true;
  for (int y = 0; y < selection.h; ++y) {
    for (int x = 0; x < selection.w; ++x) {
      const uint32_t expected = PixelAt(screen.bitmap, selection.x + x, selection.y + y);
      if (PixelAt(out, x, y) != expected) {
        all_equal = false;
      }
    }
  }
  EXPECT_TRUE(all_equal);
}

// 屏幕原点不在 (0,0) 时，切片偏移必须按物理坐标换算
TEST(pixel_composer_single_screen_not_at_origin) {
  const ScreenFrame screen{Rect{-1920, -120, 10, 8}, MakePatternBitmap(10, 8)};
  const Rect selection{-1915, -115, 3, 3};

  const auto result = xcap::ComposeSingleScreen(screen, selection);
  ASSERT_TRUE(result.IsOk());
  const Bitmap& out = result.value();
  EXPECT_EQ(3, out.width);
  EXPECT_EQ(3, out.height);

  // 选区左上角 (-1915,-115) 在屏幕内的偏移是 (5,5)
  EXPECT_EQ(PixelAt(screen.bitmap, 5, 5), PixelAt(out, 0, 0));
  EXPECT_EQ(PixelAt(screen.bitmap, 7, 7), PixelAt(out, 2, 2));
}

TEST(pixel_composer_single_bottom_right_pixel) {
  const ScreenFrame screen{Rect{0, 0, 8, 6}, MakePatternBitmap(8, 6)};
  const Rect selection{5, 3, 3, 3};  // 右下角恰好落在屏幕右下角

  const auto result = xcap::ComposeSingleScreen(screen, selection);
  ASSERT_TRUE(result.IsOk());
  const Bitmap& out = result.value();

  EXPECT_EQ(PixelAt(screen.bitmap, 7, 5), PixelAt(out, 2, 2));
  EXPECT_EQ(PatternAt(7, 5), PixelAt(out, 2, 2));
}

// 相邻像素值必须原样保留：任何插值/平滑都会产生源中不存在的中间色
TEST(pixel_composer_single_no_interpolation) {
  Bitmap source;
  source.width = 6;
  source.height = 4;
  source.pixels.assign(static_cast<size_t>(6) * 4, 0);
  const uint32_t palette[4] = {0xFF000000u, 0xFFFFFFFFu, 0xFF0000FFu, 0xFFFF0000u};
  for (int y = 0; y < source.height; ++y) {
    for (int x = 0; x < source.width; ++x) {
      source.pixels[static_cast<size_t>(y) * 6 + static_cast<size_t>(x)] =
          palette[(x & 1) | ((y & 1) << 1)];
    }
  }

  const auto result = xcap::ComposeSingleScreen(ScreenFrame{Rect{0, 0, 6, 4}, source},
                                                Rect{1, 1, 4, 2});
  ASSERT_TRUE(result.IsOk());
  const Bitmap& out = result.value();

  bool only_palette = true;
  for (uint32_t value : out.pixels) {
    bool found = false;
    for (uint32_t allowed : palette) {
      if (value == allowed) {
        found = true;
      }
    }
    if (!found) {
      only_palette = false;
    }
  }
  EXPECT_TRUE(only_palette);

  // 相邻像素保持强反差：结果与源切片逐点一致，且上下左右相邻值互不相同
  EXPECT_EQ(PixelAt(source, 1, 1), PixelAt(out, 0, 0));
  EXPECT_EQ(PixelAt(source, 2, 1), PixelAt(out, 1, 0));
  EXPECT_EQ(PixelAt(source, 1, 2), PixelAt(out, 0, 1));
  EXPECT_EQ(PixelAt(source, 2, 2), PixelAt(out, 1, 1));
  EXPECT_NE(PixelAt(out, 0, 0), PixelAt(out, 1, 0));
  EXPECT_NE(PixelAt(out, 0, 0), PixelAt(out, 0, 1));
}

// 4K 尺寸自检：只打印耗时，不设硬阈值（本用例总耗时需仍在 1s 内）
TEST(pixel_composer_single_4k_perf_selfcheck) {
  const int width = 3840;
  const int height = 2160;
  const ScreenFrame screen{Rect{0, 0, width, height}, MakePatternBitmap(width, height)};

  const auto begin = std::chrono::steady_clock::now();
  const auto result = xcap::ComposeSingleScreen(screen, Rect{100, 100, 3200, 1800});
  const auto end = std::chrono::steady_clock::now();

  ASSERT_TRUE(result.IsOk());
  EXPECT_EQ(3200, result.value().width);
  const double ms = std::chrono::duration<double, std::milli>(end - begin).count();
  std::printf("[perf] 单屏 3200x1800 裁剪：%.2f ms\n", ms);
}
