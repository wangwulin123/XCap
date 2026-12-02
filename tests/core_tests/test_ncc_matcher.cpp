// 拼接匹配（T2.3a-c）：灰度/降采样、粗筛候选、NCC 精配与阈值
#include "NccMatcher.h"
#include "TestRunner.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace {

// 把 [y0, y1) 行刷成"固定内容"：两帧同位置逐像素相同，模拟页头/页脚/工具栏这类不滚动的区域
void StampStaticBand(xcap::Bitmap& prev, xcap::Bitmap& next, int y0, int y1) {
  for (int y = y0; y < y1; ++y) {
    for (int x = 0; x < prev.width; ++x) {
      const uint32_t value =
          0xFF000000u | (static_cast<uint32_t>((y * 7) & 0x7Fu) << 16) |
          (static_cast<uint32_t>((x * 5) & 0x7Fu) << 8) | 0x40u;
      prev.pixels[static_cast<size_t>(y) * prev.width + x] = value;
      next.pixels[static_cast<size_t>(y) * next.width + x] = value;
    }
  }
}

uint32_t Mix(uint32_t a, uint32_t b) {
  uint32_t h = a * 0x9E3779B1u + b * 0x85EBCA77u;
  h ^= h >> 15;
  h *= 0x2545F491u;
  h ^= h >> 13;
  return h;
}

// 类网页内容：行主旋律是随机游走（局部平滑、相距远时不相关），
// 叠加每列固定偏置与少量噪声；这样 ±2px 内相关度仍高、真实位移处相关度 1
xcap::Bitmap MakeTallImage(int width, int height, uint32_t seed = 1) {
  std::vector<int> melody(static_cast<size_t>(height));
  int value = 128;
  for (int y = 0; y < height; ++y) {
    const int step = static_cast<int>(Mix(seed, static_cast<uint32_t>(y)) % 11u) - 5;
    value = std::clamp(value + step, 8, 248);
    melody[static_cast<size_t>(y)] = value;
  }
  xcap::Bitmap bitmap;
  bitmap.width = width;
  bitmap.height = height;
  bitmap.pixels.resize(static_cast<size_t>(width) * height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const int columnBias =
          static_cast<int>(Mix(seed * 7u + static_cast<uint32_t>(x), 99) % 13u) - 6;
      const int noise =
          static_cast<int>(Mix(static_cast<uint32_t>(x) * 13u + seed, static_cast<uint32_t>(y)) % 9u) -
          4;
      int v = melody[static_cast<size_t>(y)] + columnBias + noise;
      v = std::clamp(v, 0, 255);
      bitmap.pixels[static_cast<size_t>(y) * width + x] =
          (0xFFu << 24) | (static_cast<uint32_t>(v) << 16) | (static_cast<uint32_t>(v) << 8) |
          static_cast<uint32_t>(v);
    }
  }
  return bitmap;
}

xcap::Bitmap CropRows(const xcap::Bitmap& source, int y0, int height) {
  xcap::Bitmap out;
  out.width = source.width;
  out.height = height;
  out.pixels.resize(static_cast<size_t>(source.width) * height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < source.width; ++x) {
      out.pixels[static_cast<size_t>(y) * source.width + x] =
          source.pixels[static_cast<size_t>(y0 + y) * source.width + x];
    }
  }
  return out;
}

}  // namespace

TEST(ncc_gray_uses_standard_luma_weights) {
  // 0xAARRGGBB：纯红/纯绿/纯蓝/白/黑
  EXPECT_EQ(76, static_cast<int>(xcap::LumaOf(0xFFFF0000u)));   // 红 0.299
  EXPECT_EQ(150, static_cast<int>(xcap::LumaOf(0xFF00FF00u)));  // 绿 0.587（四舍五入）
  EXPECT_EQ(29, static_cast<int>(xcap::LumaOf(0xFF0000FFu)));   // 蓝 0.114
  EXPECT_EQ(255, static_cast<int>(xcap::LumaOf(0xFFFFFFFFu)));
  EXPECT_EQ(0, static_cast<int>(xcap::LumaOf(0xFF000000u)));
}

TEST(ncc_downsample_averages_two_by_two_blocks) {
  xcap::Bitmap bitmap;
  bitmap.width = 4;
  bitmap.height = 4;
  bitmap.pixels.assign(16, 0xFF000000u);
  // 左上 2×2 = 白（255），其余黑（0）
  bitmap.pixels[0] = bitmap.pixels[1] = bitmap.pixels[4] = bitmap.pixels[5] = 0xFFFFFFFFu;
  const xcap::GrayImage gray = xcap::ToGray(bitmap, 2);
  ASSERT_EQ(2, gray.width);
  ASSERT_EQ(2, gray.height);
  EXPECT_EQ(255, static_cast<int>(gray.At(0, 0)));
  EXPECT_EQ(0, static_cast<int>(gray.At(1, 0)));
  EXPECT_EQ(0, static_cast<int>(gray.At(0, 1)));
}

TEST(ncc_matches_known_vertical_shift) {
  const xcap::Bitmap tall = MakeTallImage(96, 400);
  const xcap::Bitmap prev = CropRows(tall, 0, 160);
  const xcap::Bitmap next = CropRows(tall, 37, 160);
  const xcap::MatchOutcome result = xcap::MatchVerticalShift(prev, next);
  EXPECT_TRUE(result.matched);
  EXPECT_EQ(37, result.offset);
  EXPECT_TRUE(result.score >= 0.92);
}

TEST(ncc_identical_frames_match_at_zero_offset) {
  const xcap::Bitmap prev = CropRows(MakeTallImage(64, 300), 0, 120);
  const xcap::MatchOutcome result = xcap::MatchVerticalShift(prev, prev);
  EXPECT_TRUE(result.matched);
  EXPECT_EQ(0, result.offset);
  EXPECT_TRUE(result.score >= 0.99);
}

TEST(ncc_rejects_unrelated_frames) {
  const xcap::Bitmap prev = CropRows(MakeTallImage(64, 300, 1), 0, 120);
  const xcap::Bitmap other = CropRows(MakeTallImage(64, 300, 2), 71, 120);
  const xcap::MatchOutcome result = xcap::MatchVerticalShift(prev, other);
  EXPECT_FALSE(result.matched);
  EXPECT_TRUE(result.score < 0.92);
}

TEST(ncc_accepts_uniform_bands_with_shifting_grid_lines) {
  // 大面积纯色 + 纵向网格线：网格线随滚动横移，NCC 方差很小，
  // 但行剖面几乎逐行相同 → 必须靠「平均差兜底」判为匹配（真机验收发现）
  const uint32_t bands[] = {0xFF3E3EE8u, 0xFF3394F0u, 0xFF3FD6F6u, 0xFF5CC45Eu, 0xFFA8B038u,
                            0xFFB0B038u};
  const int width = 800;
  const int viewHeight = 400;
  auto render = [&](int offset) {
    xcap::Bitmap bitmap;
    bitmap.width = width;
    bitmap.height = viewHeight;
    bitmap.pixels.resize(static_cast<size_t>(width) * viewHeight);
    for (int y = 0; y < viewHeight; ++y) {
      const int absolute = y + offset;
      const uint32_t band = bands[(absolute / 80) % 6];
      for (int x = 0; x < width; ++x) {
        bitmap.pixels[static_cast<size_t>(y) * width + x] = band;
      }
      // 纵向网格线：与真实目标窗口一致，x 随偏移移动
      const int firstLine = (offset / 100) * 100;
      for (int lx = firstLine - offset; lx < width; lx += 100) {
        if (lx >= 0) {
          bitmap.pixels[static_cast<size_t>(y) * width + lx] = 0xFF202020u;
        }
      }
    }
    return bitmap;
  };
  const xcap::MatchOutcome result = xcap::MatchVerticalShift(render(0), render(40));
  EXPECT_TRUE(result.matched);
  EXPECT_EQ(40, result.offset);
}

// 每行都有一块等宽亮块，水平位置按行号伪随机（两帧用不同种子）：逐行亮度总和完全相同
//（行剖面一模一样），但画面内容完全不同。只看行均值会把「内容不同」判成完美匹配，
// 必须有逐点一致率这类看真实像素的口径挡在门外。
TEST(ncc_rejects_same_rows_different_columns) {
  const int width = 160;
  const int height = 160;
  auto render = [&](uint32_t seed) {
    xcap::Bitmap bitmap;
    bitmap.width = width;
    bitmap.height = height;
    bitmap.pixels.resize(static_cast<size_t>(width) * height);
    for (int y = 0; y < height; ++y) {
      const int blockStart = static_cast<int>(Mix(static_cast<uint32_t>(y), seed) % (width - 24));
      for (int x = 0; x < width; ++x) {
        const bool bright = x >= blockStart && x < blockStart + 24;
        const uint32_t v = bright ? 230u : 20u;
        bitmap.pixels[static_cast<size_t>(y) * width + x] =
            (0xFFu << 24) | (v << 16) | (v << 8) | v;
      }
    }
    return bitmap;
  };
  const xcap::MatchOutcome result = xcap::MatchVerticalShift(render(11), render(29));
  EXPECT_FALSE(result.matched);
}

TEST(ncc_pyramid_and_flat_search_agree) {
  // 金字塔只是提速手段，位移结果必须与全分辨率搜索一致（含非 4 的倍数位移）
  const xcap::Bitmap tall = MakeTallImage(96, 400);
  const xcap::Bitmap prev = CropRows(tall, 0, 160);
  const xcap::Bitmap next = CropRows(tall, 37, 160);

  xcap::MatchConfig flat;
  flat.usePyramid = false;
  const xcap::MatchOutcome withPyramid = xcap::MatchVerticalShift(prev, next);
  const xcap::MatchOutcome withoutPyramid = xcap::MatchVerticalShift(prev, next, flat);

  EXPECT_TRUE(withPyramid.matched);
  EXPECT_TRUE(withoutPyramid.matched);
  EXPECT_EQ(37, withPyramid.offset);
  EXPECT_EQ(withoutPyramid.offset, withPyramid.offset);
}

TEST(ncc_excludes_sticky_header_from_voting) {
  // 两帧顶部 64 行是固定的页头（内容相同），正文滚动 24px：
  // 不排除页头会被“页头完全重合”误导成 0 位移
  xcap::Bitmap prev = CropRows(MakeTallImage(80, 400), 0, 180);
  xcap::Bitmap next = CropRows(MakeTallImage(80, 400), 24, 180);
  for (int y = 0; y < 64; ++y) {
    for (int x = 0; x < 80; ++x) {
      prev.pixels[static_cast<size_t>(y) * 80 + x] = 0xFF204060u;
      next.pixels[static_cast<size_t>(y) * 80 + x] = 0xFF204060u;
    }
  }
  const xcap::MatchOutcome result = xcap::MatchVerticalShift(prev, next);
  EXPECT_TRUE(result.matched);
  EXPECT_EQ(24, result.offset);
}

// 周期内容：每 80 行重复一次。滚动整周期后画面与上一帧完全相同，0/80/160 同分；
// 必须固定选最小位移（否则会凭空多拼一段重复内容）
TEST(ncc_prefers_smallest_offset_when_scores_tie) {
  const int width = 64;
  const int height = 240;
  auto render = [&](int y0) {
    xcap::Bitmap bitmap;
    bitmap.width = width;
    bitmap.height = height;
    bitmap.pixels.resize(static_cast<size_t>(width) * height);
    for (int y = 0; y < height; ++y) {
      const int v = 40 + ((y0 + y) % 80) * 2;
      for (int x = 0; x < width; ++x) {
        bitmap.pixels[static_cast<size_t>(y) * width + x] =
            (0xFFu << 24) | (static_cast<uint32_t>(v) << 16) | (static_cast<uint32_t>(v) << 8) |
            static_cast<uint32_t>(v);
      }
    }
    return bitmap;
  };
  const xcap::MatchOutcome result = xcap::MatchVerticalShift(render(0), render(80));
  EXPECT_EQ(0, result.offset);
}

// ---- 固定上下边带（C-70）----

// 选区底部有不可滚动的固定区域（页脚/状态栏）时，固定行两帧逐点相同，
// 若不排除会把位移投票拉向 0、NCC/一致率也被拉垮，最终判成"拼接失败"
TEST(ncc_detects_static_bottom_band_and_matches_content) {
  const xcap::Bitmap tall = MakeTallImage(96, 700);
  xcap::Bitmap prev = CropRows(tall, 0, 300);
  xcap::Bitmap next = CropRows(tall, 40, 300);
  StampStaticBand(prev, next, 180, 300);  // 底部 120 行固定

  const xcap::MatchOutcome result = xcap::MatchVerticalShift(prev, next);
  EXPECT_TRUE(result.matched);
  EXPECT_EQ(40, result.offset);
  EXPECT_EQ(0, result.topBand);
  EXPECT_EQ(120, result.bottomBand);
}

// 上下都有固定区域：两边都不投票，中间的滚动区照常求出位移
TEST(ncc_detects_static_top_and_bottom_bands) {
  const xcap::Bitmap tall = MakeTallImage(96, 800);
  xcap::Bitmap prev = CropRows(tall, 0, 300);
  xcap::Bitmap next = CropRows(tall, 30, 300);
  StampStaticBand(prev, next, 0, 50);    // 顶部 50 行固定（粘性页头）
  StampStaticBand(prev, next, 220, 300);  // 底部 80 行固定

  const xcap::MatchOutcome result = xcap::MatchVerticalShift(prev, next);
  EXPECT_TRUE(result.matched);
  EXPECT_EQ(30, result.offset);
  EXPECT_EQ(50, result.topBand);
  EXPECT_EQ(80, result.bottomBand);
}

// 向上滚动：新帧内容整体下移，位移必须是有符号的负数（负号＝在顶部追加）
TEST(ncc_reports_negative_offset_for_upward_scroll) {
  const xcap::Bitmap tall = MakeTallImage(96, 700);
  const xcap::Bitmap prev = CropRows(tall, 40, 300);
  const xcap::Bitmap next = CropRows(tall, 10, 300);

  const xcap::MatchOutcome result = xcap::MatchVerticalShift(prev, next);
  EXPECT_TRUE(result.matched);
  EXPECT_EQ(-30, result.offset);
  EXPECT_EQ(0, result.topBand);
  EXPECT_EQ(0, result.bottomBand);
}

// 向上滚动 + 上下固定区域：固定区不参与投票，位移仍是负数
TEST(ncc_upward_scroll_with_static_bands) {
  const xcap::Bitmap tall = MakeTallImage(96, 800);
  xcap::Bitmap prev = CropRows(tall, 40, 300);
  xcap::Bitmap next = CropRows(tall, 10, 300);
  StampStaticBand(prev, next, 0, 40);
  StampStaticBand(prev, next, 210, 300);

  const xcap::MatchOutcome result = xcap::MatchVerticalShift(prev, next);
  EXPECT_TRUE(result.matched);
  EXPECT_EQ(-30, result.offset);
  EXPECT_EQ(40, result.topBand);
  EXPECT_EQ(90, result.bottomBand);
}

// 方向先验（C-77）：内容等距重复时，「往回一个周期」也能拿到接近满分，
// 结果会让预览视口往回跳。给定滚轮方向后必须只在那个方向里找。
TEST(ncc_preferred_direction_rejects_backward_alias) {
  const int width = 64;
  const int height = 320;
  const int period = 60;
  const auto render = [&](int y0) {
    xcap::Bitmap bitmap;
    bitmap.width = width;
    bitmap.height = height;
    bitmap.pixels.resize(static_cast<size_t>(width) * height);
    for (int y = 0; y < height; ++y) {
      const int phase = (y0 + y) % period;
      const int v = 40 + phase * 3;  // 60 行一个周期，周期内单调，便于出现「周期别名」
      for (int x = 0; x < width; ++x) {
        bitmap.pixels[static_cast<size_t>(y) * width + x] =
            (0xFFu << 24) | (static_cast<uint32_t>(v) << 16) | (static_cast<uint32_t>(v) << 8) |
            static_cast<uint32_t>(v);
      }
    }
    return bitmap;
  };
  const xcap::Bitmap prev = render(0);
  const xcap::Bitmap next = render(100);  // 真实位移 +100，但 60 行一周期 → -20 也是满分

  xcap::MatchConfig free;
  const xcap::MatchOutcome aliased = xcap::MatchVerticalShift(prev, next, free);
  // 不加先验时会被周期别名带偏（命中 40 或 -20 之类的假位移，而不是真实的 100）
  EXPECT_TRUE(aliased.offset != 100);

  xcap::MatchConfig forward = free;
  forward.preferredSign = 1;
  const xcap::MatchOutcome preferred = xcap::MatchVerticalShift(prev, next, forward);
  EXPECT_TRUE(preferred.matched);
  EXPECT_TRUE(preferred.offset > 0);

  // 反方向先验：即使真实内容在向前，也只在负半轴里找（用于滚轮向上）
  xcap::MatchConfig backward = free;
  backward.preferredSign = -1;
  const xcap::MatchOutcome back = xcap::MatchVerticalShift(prev, next, backward);
  EXPECT_TRUE(back.matched);
  EXPECT_TRUE(back.offset <= 0);
}

// 纯滚动画面（没有固定区）不能误判出边带，否则固定区会被当成"不变"，长图顶部/底部被冻住
TEST(ncc_reports_no_static_bands_for_pure_scroll) {
  const xcap::Bitmap tall = MakeTallImage(96, 700);
  const xcap::MatchOutcome result =
      xcap::MatchVerticalShift(CropRows(tall, 0, 300), CropRows(tall, 40, 300));
  EXPECT_TRUE(result.matched);
  EXPECT_EQ(0, result.topBand);
  EXPECT_EQ(0, result.bottomBand);
}

// C-80：重叠太小时 NCC 不可信——PDF 页间空隙、白底页这类大片空白，
// 「多跳很远、只剩几十行重叠」的伪峰也能拿到 0.92+，把单帧位移放大成几倍，
// 长图里就会整段重复。位移上限按内容窗比例限制后，这种伪峰不允许被选中。
TEST(ncc_rejects_shift_with_too_little_overlap) {
  const xcap::Bitmap tall = MakeTallImage(96, 900);
  const xcap::Bitmap prev = CropRows(tall, 0, 300);
  const xcap::Bitmap next = CropRows(tall, 250, 300);  // 真实位移 250，只剩 50 行重叠
  const xcap::MatchOutcome result = xcap::MatchVerticalShift(prev, next);
  // 保留 25% 重叠下限：最多允许 225px；伪峰要么被排除，要么整帧判为不可匹配
  EXPECT_TRUE(!result.matched || (result.offset <= 225 && result.offset >= -225));
}
