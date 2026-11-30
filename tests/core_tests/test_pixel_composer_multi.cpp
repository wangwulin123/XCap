// T1.6b 跨屏拼合：按物理像素把多块屏幕拼进以选区为画布的图里，
// 各屏缩放不同也不缩放、不平滑，接缝处不重复行、不缺行、不错位。
#include <cstdint>

#include "PixelComposer.h"
#include "TestRunner.h"

using xcap::Bitmap;
using xcap::Rect;
using xcap::ScreenFrame;

namespace {

// 每块屏幕给一个 tag，像素编码为 A=FF | tag<<16 | y<<8 | x，
// 这样「某个像素来自哪块屏的哪一行哪一列」可以直接从值里看出来，错位/重复行都会被抓到。
uint32_t TaggedPixel(int tag, int x, int y) {
  return (0xFFu << 24) | (static_cast<uint32_t>(tag) << 16) | (static_cast<uint32_t>(y) << 8) |
         static_cast<uint32_t>(x);
}

Bitmap MakeTaggedBitmap(int w, int h, int tag) {
  Bitmap bmp;
  bmp.width = w;
  bmp.height = h;
  bmp.pixels.resize(static_cast<size_t>(w) * static_cast<size_t>(h));
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      bmp.pixels[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] =
          TaggedPixel(tag, x, y);
    }
  }
  return bmp;
}

uint32_t PixelAt(const Bitmap& bmp, int x, int y) {
  return bmp.pixels[static_cast<size_t>(y) * static_cast<size_t>(bmp.width) +
                    static_cast<size_t>(x)];
}

}  // namespace

// 双屏并排（同 DPI）：画布尺寸＝选区物理尺寸，接缝两侧各取自己屏幕的原像素
TEST(pixel_composer_multi_side_by_side_same_dpi) {
  const ScreenFrame left{Rect{0, 0, 8, 6}, MakeTaggedBitmap(8, 6, 0x11)};
  const ScreenFrame right{Rect{8, 0, 6, 6}, MakeTaggedBitmap(6, 6, 0x22)};
  const Rect selection{4, 1, 10, 4};

  const auto result = xcap::ComposeAcrossScreens({left, right}, selection);
  ASSERT_TRUE(result.IsOk());
  const Bitmap& out = result.value();

  EXPECT_EQ(selection.w, out.width);
  EXPECT_EQ(selection.h, out.height);
  EXPECT_TRUE(out.Valid());

  bool all_equal = true;
  for (int y = 0; y < selection.h; ++y) {
    for (int x = 0; x < selection.w; ++x) {
      const int global_x = selection.x + x;
      const int global_y = selection.y + y;
      const uint32_t expected = global_x < 8 ? PixelAt(left.bitmap, global_x, global_y)
                                             : PixelAt(right.bitmap, global_x - 8, global_y);
      if (PixelAt(out, x, y) != expected) {
        all_equal = false;
      }
    }
  }
  EXPECT_TRUE(all_equal);

  // 接缝：左屏最后一列（全局 x=7）→ 画布第 3 列；右屏第一列（全局 x=8）→ 画布第 4 列
  EXPECT_EQ(PixelAt(left.bitmap, 7, 1), PixelAt(out, 3, 0));
  EXPECT_EQ(PixelAt(right.bitmap, 0, 1), PixelAt(out, 4, 0));
  EXPECT_EQ(PixelAt(left.bitmap, 7, 4), PixelAt(out, 3, 3));
  EXPECT_EQ(PixelAt(right.bitmap, 0, 4), PixelAt(out, 4, 3));
  EXPECT_NE(PixelAt(out, 3, 0), PixelAt(out, 4, 0));
}

// 双屏不同 DPI：左屏 100%（10x8 物理），右屏 150%（10x8 DIP → 15x12 物理）。
// 位图本身已是物理像素，拼合时不得按 DPI 缩放任何一屏。
TEST(pixel_composer_multi_mixed_dpi_uses_physical_pixels) {
  const ScreenFrame left{Rect{0, 0, 10, 8}, MakeTaggedBitmap(10, 8, 0x33)};
  const ScreenFrame right{Rect{10, 0, 15, 12}, MakeTaggedBitmap(15, 12, 0x44)};
  const Rect selection{5, 1, 15, 6};

  const auto result = xcap::ComposeAcrossScreens({left, right}, selection);
  ASSERT_TRUE(result.IsOk());
  const Bitmap& out = result.value();

  EXPECT_EQ(15, out.width);
  EXPECT_EQ(6, out.height);

  bool all_equal = true;
  for (int y = 0; y < selection.h; ++y) {
    for (int x = 0; x < selection.w; ++x) {
      const int global_x = selection.x + x;
      const int global_y = selection.y + y;
      const uint32_t expected = global_x < 10 ? PixelAt(left.bitmap, global_x, global_y)
                                              : PixelAt(right.bitmap, global_x - 10, global_y);
      if (PixelAt(out, x, y) != expected) {
        all_equal = false;
      }
    }
  }
  EXPECT_TRUE(all_equal);

  // 右屏第一个物理像素正好落在画布第 5 列；右屏第 10 个物理像素落在画布第 14 列。
  // 若被按 1.5 倍缩放，这两处会落到别的源像素上。
  EXPECT_EQ(PixelAt(right.bitmap, 0, 1), PixelAt(out, 5, 0));
  EXPECT_EQ(PixelAt(right.bitmap, 9, 6), PixelAt(out, 14, 5));
  // 左屏最后一个物理像素留在画布第 4 列（接缝左侧）
  EXPECT_EQ(PixelAt(left.bitmap, 9, 1), PixelAt(out, 4, 0));
}

// 上下双屏：水平接缝处不得重复上一屏末行、也不得丢掉下一屏首行
TEST(pixel_composer_multi_vertical_seam_has_no_duplicate_or_missing_rows) {
  const ScreenFrame top{Rect{0, 0, 6, 5}, MakeTaggedBitmap(6, 5, 0x55)};
  const ScreenFrame bottom{Rect{0, 5, 6, 4}, MakeTaggedBitmap(6, 4, 0x66)};
  const Rect selection{1, 3, 4, 4};  // 全局 y=3,4 属上屏；y=5,6 属下屏

  const auto result = xcap::ComposeAcrossScreens({top, bottom}, selection);
  ASSERT_TRUE(result.IsOk());
  const Bitmap& out = result.value();

  EXPECT_EQ(4, out.width);
  EXPECT_EQ(4, out.height);

  for (int x = 0; x < 4; ++x) {
    EXPECT_EQ(PixelAt(top.bitmap, x + 1, 3), PixelAt(out, x, 0));
    EXPECT_EQ(PixelAt(top.bitmap, x + 1, 4), PixelAt(out, x, 1));
    EXPECT_EQ(PixelAt(bottom.bitmap, x + 1, 0), PixelAt(out, x, 2));
    EXPECT_EQ(PixelAt(bottom.bitmap, x + 1, 1), PixelAt(out, x, 3));
  }

  // 四行互不相同：接缝上下的两行分别来自不同屏幕、不同物理行
  for (int y = 1; y < 4; ++y) {
    EXPECT_NE(PixelAt(out, 0, y - 1), PixelAt(out, 0, y));
  }
}

// 三屏 L 形布局（含负坐标副屏）：避免实现里默认「屏幕从 (0,0) 开始铺」
TEST(pixel_composer_multi_three_screens_l_shape) {
  const ScreenFrame left_top{Rect{-20, 0, 10, 6}, MakeTaggedBitmap(10, 6, 0x77)};
  const ScreenFrame main{Rect{0, 0, 12, 8}, MakeTaggedBitmap(12, 8, 0x88)};
  const ScreenFrame right{Rect{12, 0, 8, 8}, MakeTaggedBitmap(8, 8, 0x99)};
  const Rect selection{-18, 2, 40, 4};

  const auto result = xcap::ComposeAcrossScreens({main, right, left_top}, selection);
  ASSERT_TRUE(result.IsOk());
  const Bitmap& out = result.value();

  EXPECT_EQ(40, out.width);
  EXPECT_EQ(4, out.height);

  bool all_equal = true;
  for (int y = 0; y < selection.h; ++y) {
    for (int x = 0; x < selection.w; ++x) {
      const int global_x = selection.x + x;
      const int global_y = selection.y + y;
      uint32_t expected = 0;
      if (global_x < -10) {
        expected = PixelAt(left_top.bitmap, global_x + 20, global_y);
      } else if (global_x < 0) {
        // 左屏(-20..-11) 与主屏(0..11) 之间是 (-10..-1) 的空隙，无屏幕覆盖 → 保持透明黑
        expected = 0;
      } else if (global_x < 12) {
        expected = PixelAt(main.bitmap, global_x, global_y);
      } else if (global_x < 20) {
        expected = PixelAt(right.bitmap, global_x - 12, global_y);
      } else {
        expected = 0;  // 右屏(12..19) 之外的尾部同样无覆盖
      }
      if (PixelAt(out, x, y) != expected) {
        all_equal = false;
      }
    }
  }
  EXPECT_TRUE(all_equal);
  // 左侧副屏（负坐标）确实被拼进来了
  EXPECT_EQ(PixelAt(left_top.bitmap, 9, 2), PixelAt(out, 7, 0));
  EXPECT_EQ(PixelAt(main.bitmap, 0, 2), PixelAt(out, 18, 0));
  EXPECT_EQ(PixelAt(right.bitmap, 0, 2), PixelAt(out, 30, 0));
  EXPECT_EQ(PixelAt(right.bitmap, 7, 4), PixelAt(out, 37, 2));
}
