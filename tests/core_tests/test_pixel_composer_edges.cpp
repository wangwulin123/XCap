// T1.6c 边界与异常：空交集、负坐标、部分越界、位图与矩形不一致、空位图/零面积选区。
#include <cstdint>
#include <vector>

#include "PixelComposer.h"
#include "TestRunner.h"

using xcap::Bitmap;
using xcap::ErrorCode;
using xcap::Rect;
using xcap::ScreenFrame;

namespace {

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

// 零面积选区（宽或高 ≤ 0）在调用方就属无效操作，与「越界无交集」区分开
TEST(pixel_composer_zero_area_selection_returns_empty_selection) {
  const ScreenFrame screen{Rect{0, 0, 4, 4}, MakeTaggedBitmap(4, 4, 0x11)};

  const auto zero_width = xcap::ComposeSingleScreen(screen, Rect{1, 1, 0, 3});
  ASSERT_TRUE(zero_width.IsErr());
  EXPECT_EQ(ErrorCode::CaptureEmptySelection, zero_width.error());

  const auto negative = xcap::ComposeAcrossScreens({screen}, Rect{2, 2, -3, 5});
  ASSERT_TRUE(negative.IsErr());
  EXPECT_EQ(ErrorCode::CaptureEmptySelection, negative.error());
}

// 选区与该屏完全不相交（含仅共边）→ 合成失败
TEST(pixel_composer_no_intersection_returns_compose_failed) {
  const ScreenFrame screen{Rect{0, 0, 8, 6}, MakeTaggedBitmap(8, 6, 0x11)};

  const auto far_away = xcap::ComposeSingleScreen(screen, Rect{100, 100, 10, 10});
  ASSERT_TRUE(far_away.IsErr());
  EXPECT_EQ(ErrorCode::CaptureComposeFailed, far_away.error());

  const auto touching = xcap::ComposeSingleScreen(screen, Rect{8, 0, 4, 4});
  ASSERT_TRUE(touching.IsErr());
  EXPECT_EQ(ErrorCode::CaptureComposeFailed, touching.error());

  const auto multi = xcap::ComposeAcrossScreens({screen}, Rect{-10, -10, 5, 5});
  ASSERT_TRUE(multi.IsErr());
  EXPECT_EQ(ErrorCode::CaptureComposeFailed, multi.error());
}

// 没有任何屏幕可拼 → 失败，而不是返回一张全透明的图
TEST(pixel_composer_no_screens_returns_compose_failed) {
  const auto result = xcap::ComposeAcrossScreens({}, Rect{0, 0, 4, 4});
  ASSERT_TRUE(result.IsErr());
  EXPECT_EQ(ErrorCode::CaptureComposeFailed, result.error());
}

// 选区部分越界：只保留与该屏相交的部分，尺寸收缩到可用区域
TEST(pixel_composer_partial_out_of_bounds_is_cropped) {
  const ScreenFrame screen{Rect{0, 0, 8, 6}, MakeTaggedBitmap(8, 6, 0x22)};

  // 选区右下越界：可用区域只剩 x=5..7、y=4..5
  const auto result = xcap::ComposeSingleScreen(screen, Rect{5, 4, 10, 10});
  ASSERT_TRUE(result.IsOk());
  const Bitmap& out = result.value();
  EXPECT_EQ(3, out.width);
  EXPECT_EQ(2, out.height);

  for (int y = 0; y < out.height; ++y) {
    for (int x = 0; x < out.width; ++x) {
      EXPECT_EQ(PixelAt(screen.bitmap, x + 5, y + 4), PixelAt(out, x, y));
    }
  }

  // 选区左上越界：可用区域从屏幕左上角开始
  const auto top_left = xcap::ComposeSingleScreen(screen, Rect{-7, -9, 12, 11});
  ASSERT_TRUE(top_left.IsOk());
  EXPECT_EQ(5, top_left.value().width);
  EXPECT_EQ(2, top_left.value().height);
  EXPECT_EQ(PixelAt(screen.bitmap, 0, 0), PixelAt(top_left.value(), 0, 0));
}

// 跨屏时选区超出所有屏幕的覆盖范围：超出部分保持透明黑，已覆盖部分仍 1:1
TEST(pixel_composer_partial_out_of_bounds_across_screens_leaves_transparent) {
  const ScreenFrame screen{Rect{0, 0, 4, 4}, MakeTaggedBitmap(4, 4, 0x33)};

  const auto result = xcap::ComposeAcrossScreens({screen}, Rect{-2, -2, 8, 8});
  ASSERT_TRUE(result.IsOk());
  const Bitmap& out = result.value();
  EXPECT_EQ(8, out.width);
  EXPECT_EQ(8, out.height);

  // 画布 (2,2) 对应全局 (0,0)，即屏幕左上角
  EXPECT_EQ(PixelAt(screen.bitmap, 0, 0), PixelAt(out, 2, 2));
  EXPECT_EQ(PixelAt(screen.bitmap, 3, 3), PixelAt(out, 5, 5));
  // 屏幕覆盖不到的边缘/角落保持透明黑
  EXPECT_EQ(0u, PixelAt(out, 0, 0));
  EXPECT_EQ(0u, PixelAt(out, 7, 7));
  EXPECT_EQ(0u, PixelAt(out, 6, 2));
  EXPECT_EQ(0u, PixelAt(out, 2, 6));
}

// 副屏在主屏左上方（负坐标）：换算按物理坐标，不留空、不错位
TEST(pixel_composer_negative_origin_secondary_left_of_primary) {
  const ScreenFrame left{Rect{-4, -2, 4, 4}, MakeTaggedBitmap(4, 4, 0x44)};  // x -4..-1
  const ScreenFrame main{Rect{0, -2, 6, 4}, MakeTaggedBitmap(6, 4, 0x55)};   // x 0..5

  // 选区从副屏跨到主屏中部，纵向两块屏都覆盖 y=-1..1
  const auto result = xcap::ComposeAcrossScreens({left, main}, Rect{-4, -1, 10, 3});
  ASSERT_TRUE(result.IsOk());
  const Bitmap& out = result.value();
  EXPECT_EQ(10, out.width);
  EXPECT_EQ(3, out.height);

  // 全局 x=-4..-1 来自副屏，x=0..5 来自主屏；行偏移＝全局 y 相对屏幕 y=-2
  for (int y = 0; y < 3; ++y) {
    const int index_y = y + 1;
    for (int x = 0; x < 4; ++x) {
      EXPECT_EQ(PixelAt(left.bitmap, x, index_y), PixelAt(out, x, y));
    }
    for (int x = 0; x < 6; ++x) {
      EXPECT_EQ(PixelAt(main.bitmap, x, index_y), PixelAt(out, 4 + x, y));
    }
  }
  // 接缝两侧各取自己的最后一列/第一列，中间不空不重
  EXPECT_EQ(PixelAt(left.bitmap, 3, 1), PixelAt(out, 3, 0));
  EXPECT_EQ(PixelAt(main.bitmap, 0, 1), PixelAt(out, 4, 0));
}

// 位图尺寸与物理矩形不一致：宁可用错误码拦下，也不做拉伸
TEST(pixel_composer_frame_inconsistent_returns_compose_failed) {
  const ScreenFrame shorter{Rect{0, 0, 8, 6}, MakeTaggedBitmap(8, 5, 0x66)};
  const auto single = xcap::ComposeSingleScreen(shorter, Rect{0, 0, 8, 5});
  ASSERT_TRUE(single.IsErr());
  EXPECT_EQ(ErrorCode::CaptureComposeFailed, single.error());

  const ScreenFrame wider{Rect{0, 0, 4, 4}, MakeTaggedBitmap(5, 4, 0x66)};
  const auto multi = xcap::ComposeAcrossScreens({wider}, Rect{0, 0, 4, 4});
  ASSERT_TRUE(multi.IsErr());
  EXPECT_EQ(ErrorCode::CaptureComposeFailed, multi.error());
}

// 空位图 / 像素数组长度与宽高不符：同样按错误码处理
TEST(pixel_composer_invalid_bitmap_returns_compose_failed) {
  const ScreenFrame default_bitmap{Rect{0, 0, 4, 4}, Bitmap{}};
  EXPECT_FALSE(default_bitmap.bitmap.Valid());
  const auto single = xcap::ComposeSingleScreen(default_bitmap, Rect{0, 0, 4, 4});
  ASSERT_TRUE(single.IsErr());
  EXPECT_EQ(ErrorCode::CaptureComposeFailed, single.error());

  Bitmap truncated;
  truncated.width = 4;
  truncated.height = 4;
  truncated.pixels.assign(15, 0u);
  EXPECT_FALSE(truncated.Valid());
  const auto multi = xcap::ComposeAcrossScreens({ScreenFrame{Rect{0, 0, 4, 4}, truncated}},
                                                Rect{0, 0, 4, 4});
  ASSERT_TRUE(multi.IsErr());
  EXPECT_EQ(ErrorCode::CaptureComposeFailed, multi.error());
}
