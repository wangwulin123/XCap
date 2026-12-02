// 拼接引擎（T2.3d）：追加新增行、无变化计数、中断保留
#include "StitchEngine.h"
#include "TestRunner.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <vector>

namespace {

std::filesystem::path MakeTempDir() {
  static int counter = 0;
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  std::filesystem::path dir = std::filesystem::temp_directory_path() /
                              ("xcap_stitch_test_" + std::to_string(stamp) + "_" +
                               std::to_string(++counter));
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  return dir;
}

uint32_t Mix(uint32_t a, uint32_t b) {
  uint32_t h = a * 0x9E3779B1u + b * 0x85EBCA77u;
  h ^= h >> 15;
  h *= 0x2545F491u;
  h ^= h >> 13;
  return h;
}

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
      int v = std::clamp(melody[static_cast<size_t>(y)] + columnBias + noise, 0, 255);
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

TEST(stitch_engine_appends_revealed_rows) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(64, 900);
  const int width = tall.width;

  xcap::StitchEngine engine(dir);
  EXPECT_TRUE(engine.Start(CropRows(tall, 0, 300)));
  EXPECT_EQ(300, engine.totalHeight());
  EXPECT_EQ(1, engine.frameCount());

  EXPECT_TRUE(engine.AddFrame(CropRows(tall, 40, 300)) == xcap::StitchStatus::Appended);
  EXPECT_EQ(340, engine.totalHeight());  // 300 + 40 行新内容
  EXPECT_EQ(2, engine.frameCount());
  EXPECT_EQ(0, engine.noChangeCount());

  // 新增的 40 行就是下一帧底部 40 行（tall 的 300..339 行）
  const std::vector<uint32_t> all = engine.buffer()->Materialize();
  ASSERT_EQ(static_cast<size_t>(width * 340), all.size());
  for (int y = 300; y < 340; ++y) {
    EXPECT_EQ(tall.pixels[static_cast<size_t>(y) * width], all[static_cast<size_t>(y) * width]);
  }

  // 再滚 24 行：继续追加
  EXPECT_TRUE(engine.AddFrame(CropRows(tall, 64, 300)) == xcap::StitchStatus::Appended);
  EXPECT_EQ(364, engine.totalHeight());
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST(stitch_engine_counts_no_change_frames) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(48, 700);
  const xcap::Bitmap frame = CropRows(tall, 0, 300);

  xcap::StitchEngine engine(dir);
  ASSERT_TRUE(engine.Start(frame));
  EXPECT_TRUE(engine.AddFrame(frame) == xcap::StitchStatus::NoChange);
  EXPECT_TRUE(engine.AddFrame(frame) == xcap::StitchStatus::NoChange);
  EXPECT_TRUE(engine.AddFrame(frame) == xcap::StitchStatus::NoChange);
  EXPECT_EQ(3, engine.noChangeCount());
  EXPECT_EQ(300, engine.totalHeight());
  EXPECT_FALSE(engine.broken());

  // 出现新内容后计数清零，继续追加
  const auto probe = xcap::MatchVerticalShift(engine.previous(), CropRows(tall, 30, 300));
  EXPECT_EQ(30, probe.offset);
  EXPECT_TRUE(probe.matched);
  EXPECT_TRUE(engine.AddFrame(CropRows(tall, 30, 300)) == xcap::StitchStatus::Appended);
  EXPECT_EQ(0, engine.noChangeCount());
  EXPECT_EQ(330, engine.totalHeight());
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST(stitch_engine_breaks_on_unmatched_frame_and_keeps_partial) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(48, 700);
  const xcap::Bitmap other = MakeTallImage(48, 700, 2);

  xcap::StitchEngine engine(dir);
  ASSERT_TRUE(engine.Start(CropRows(tall, 0, 300)));
  EXPECT_TRUE(engine.AddFrame(CropRows(tall, 20, 300)) == xcap::StitchStatus::Appended);
  const int heightBeforeBreak = engine.totalHeight();

  // 单帧对不上先跳过（懒加载/动画帧），连续 3 帧都对不上才中断，保留已拼部分
  EXPECT_TRUE(engine.AddFrame(CropRows(other, 300, 300)) == xcap::StitchStatus::NoChange);
  EXPECT_TRUE(engine.AddFrame(CropRows(other, 300, 300)) == xcap::StitchStatus::NoChange);
  EXPECT_TRUE(engine.AddFrame(CropRows(other, 300, 300)) == xcap::StitchStatus::NoChange);
  EXPECT_TRUE(engine.AddFrame(CropRows(other, 300, 300)) == xcap::StitchStatus::Broken);
  EXPECT_TRUE(engine.broken());
  EXPECT_EQ(heightBeforeBreak, engine.totalHeight());
  EXPECT_TRUE(engine.AddFrame(CropRows(tall, 60, 300)) == xcap::StitchStatus::Broken);
  EXPECT_EQ(heightBeforeBreak, engine.totalHeight());
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

// 补抓帧（滚轮已停、只是再确认一次）无变化时不能计入「到末尾」计数，否则每次停手都误报末尾
TEST(stitch_engine_retry_frames_do_not_count_as_no_change) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(48, 700);
  const xcap::Bitmap frame = CropRows(tall, 0, 300);

  xcap::StitchEngine engine(dir);
  ASSERT_TRUE(engine.Start(frame));
  EXPECT_TRUE(engine.AddFrame(frame, false) == xcap::StitchStatus::NoChange);
  EXPECT_EQ(0, engine.noChangeCount());
  EXPECT_TRUE(engine.AddFrame(frame, false) == xcap::StitchStatus::NoChange);
  EXPECT_EQ(0, engine.noChangeCount());
  // 真正由滚轮驱动的一帧才算
  EXPECT_TRUE(engine.AddFrame(frame, true) == xcap::StitchStatus::NoChange);
  EXPECT_EQ(1, engine.noChangeCount());
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

// 方向先验（C-77）：滚轮向下时，若这一帧只匹配得上"往回"的位移（重复内容别名），
// 跳过它等下一帧，绝不把视口往回跳；连续多帧都不行才判中断
TEST(stitch_engine_skips_frames_that_only_match_backwards) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(48, 900);

  xcap::StitchEngine engine(dir);
  ASSERT_TRUE(engine.Start(CropRows(tall, 100, 300)));
  engine.SetPreferredDirection(1);  // 滚轮向下：只接受向前（offset>0）
  const int heightBefore = engine.totalHeight();

  // 新帧内容在上一帧之前（等价于向上滚）：与方向先验冲突 → 跳过
  EXPECT_TRUE(engine.AddFrame(CropRows(tall, 40, 300)) == xcap::StitchStatus::NoChange);
  EXPECT_EQ(heightBefore, engine.totalHeight());
  EXPECT_FALSE(engine.broken());
  EXPECT_EQ(0, engine.noChangeCount());  // 跳过不算「到末尾」

  // 连续多次仍不一致：才判中断（避免一直空转）
  EXPECT_TRUE(engine.AddFrame(CropRows(tall, 40, 300)) == xcap::StitchStatus::NoChange);
  EXPECT_TRUE(engine.AddFrame(CropRows(tall, 40, 300)) == xcap::StitchStatus::NoChange);
  EXPECT_TRUE(engine.AddFrame(CropRows(tall, 40, 300)) == xcap::StitchStatus::Broken);

  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

// 吸顶栏"滚动时隐藏、回滚时又出现"（知乎这类）：隐藏时帧顶部是正文，
// 不能按首帧锁定的顶带高度把这几行真实内容丢掉，否则长图会错位（C-78）
namespace {
xcap::Bitmap MakeFramed(const xcap::Bitmap& tall, int contentY0, int frameHeight, int topRows,
                        int bottomRows);
}

TEST(stitch_engine_handles_top_band_hiding_and_reappearing) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(64, 1200);
  constexpr int kHeader = 40;
  constexpr int kFrame = 300;

  // 顶栏可见：40 行固定页头 + 内容
  const auto framed = [&](int contentY0) { return MakeFramed(tall, contentY0, kFrame, kHeader, 0); };
  // 顶栏隐藏：整帧都是内容（比 framed 多 40 行内容）
  const auto bare = [&](int contentY0) { return CropRows(tall, contentY0, kFrame); };

  xcap::StitchEngine engine(dir);
  ASSERT_TRUE(engine.Start(framed(0)));                                    // 内容窗 tall[0..260)
  ASSERT_TRUE(engine.AddFrame(framed(60)) == xcap::StitchStatus::Appended);  // tall[60..320)
  EXPECT_EQ(kHeader + 320, engine.totalHeight());

  // 顶栏隐藏：内容窗整体上移 40 行后仍是同一段内容（tall[60..320) -> tall[100..400)）
  ASSERT_TRUE(engine.AddFrame(bare(100)) == xcap::StitchStatus::Appended);
  EXPECT_EQ(kHeader + 400, engine.totalHeight());  // 顶带 40 + 内容 400

  const std::vector<uint32_t> image = engine.Materialize();
  ASSERT_EQ(static_cast<size_t>(64 * (kHeader + 400)), image.size());
  EXPECT_EQ(0xFF101010u, image[0]);  // 顶带仍在最上面、只出现一次
  for (int y = 0; y < 400; ++y) {
    EXPECT_EQ(tall.pixels[static_cast<size_t>(y) * 64],
              image[static_cast<size_t>(kHeader + y) * 64]);
  }
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST(stitch_engine_rejects_invalid_frames) {
  xcap::StitchEngine engine;
  xcap::Bitmap empty;
  EXPECT_FALSE(engine.Start(empty));
  EXPECT_EQ(0, engine.totalHeight());
}

namespace {

// 拼一帧：顶部固定带 + 滚动内容窗 + 底部固定带。上下带两帧逐像素相同（不可滚动区域）
xcap::Bitmap MakeFramed(const xcap::Bitmap& tall, int contentY0, int frameHeight, int topRows,
                        int bottomRows) {
  const int width = tall.width;
  const int contentRows = frameHeight - topRows - bottomRows;
  xcap::Bitmap out;
  out.width = width;
  out.height = frameHeight;
  out.pixels.assign(static_cast<size_t>(width) * frameHeight, 0u);
  const auto fillRow = [&](int y, uint32_t value) {
    for (int x = 0; x < width; ++x) {
      out.pixels[static_cast<size_t>(y) * width + x] = value;
    }
  };
  for (int y = 0; y < topRows; ++y) {
    fillRow(y, 0xFF101010u);
  }
  for (int y = 0; y < contentRows; ++y) {
    for (int x = 0; x < width; ++x) {
      out.pixels[static_cast<size_t>(topRows + y) * width + x] =
          tall.pixels[static_cast<size_t>(contentY0 + y) * width + x];
    }
  }
  for (int y = 0; y < bottomRows; ++y) {
    fillRow(frameHeight - bottomRows + y, 0xFF606060u);
  }
  return out;
}

}  // namespace

// 固定上下边带（C-70）：长图＝首帧顶带 + 拼接出来的滚动内容 + 首帧底带，
// 上下不可滚动区域在长图里始终原样、只出现一次
TEST(stitch_engine_keeps_static_bands_and_stitches_content) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(64, 1200);
  constexpr int kTop = 40;
  constexpr int kBottom = 60;
  constexpr int kFrameHeight = 300;
  constexpr int kContentRows = kFrameHeight - kTop - kBottom;

  xcap::StitchEngine engine(dir);
  ASSERT_TRUE(engine.Start(MakeFramed(tall, 0, kFrameHeight, kTop, kBottom)));
  EXPECT_EQ(kFrameHeight, engine.totalHeight());  // 还没滚动：输出就是首帧
  EXPECT_FALSE(engine.bandsLocked());

  ASSERT_TRUE(engine.AddFrame(MakeFramed(tall, 30, kFrameHeight, kTop, kBottom)) ==
              xcap::StitchStatus::Appended);
  EXPECT_EQ(kFrameHeight + 30, engine.totalHeight());
  EXPECT_EQ(kTop, engine.topBandHeight());
  EXPECT_EQ(kBottom, engine.bottomBandHeight());

  ASSERT_TRUE(engine.AddFrame(MakeFramed(tall, 90, kFrameHeight, kTop, kBottom)) ==
              xcap::StitchStatus::Appended);
  EXPECT_EQ(kTop + (kContentRows + 90) + kBottom, engine.totalHeight());  // 390

  const std::vector<uint32_t> image = engine.Materialize();
  ASSERT_EQ(static_cast<size_t>(64 * 390), image.size());
  EXPECT_EQ(0xFF101010u, image[0]);
  // 内容：tall 的 0..289 行连续（90 行新内容接在首帧内容之后）
  for (int y = 0; y < kContentRows + 90; ++y) {
    EXPECT_EQ(tall.pixels[static_cast<size_t>(y) * 64],
              image[static_cast<size_t>(kTop + y) * 64]);
  }
  // 底带：首帧底带原样，只出现一次
  for (int y = 0; y < kBottom; ++y) {
    EXPECT_EQ(0xFF606060u,
              image[static_cast<size_t>(kTop + kContentRows + 90 + y) * 64]);
  }
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

// 向上滚动：新内容插到已拼内容之前，长图从上往下仍是内容顺序
TEST(stitch_engine_prepends_rows_when_scrolling_up) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(64, 1200);

  xcap::StitchEngine engine(dir);
  ASSERT_TRUE(engine.Start(CropRows(tall, 100, 300)));
  EXPECT_EQ(300, engine.totalHeight());
  ASSERT_TRUE(engine.AddFrame(CropRows(tall, 70, 300)) == xcap::StitchStatus::Appended);
  EXPECT_EQ(330, engine.totalHeight());

  const std::vector<uint32_t> image = engine.Materialize();
  ASSERT_EQ(static_cast<size_t>(64 * 330), image.size());
  for (int y = 0; y < 330; ++y) {
    EXPECT_EQ(tall.pixels[static_cast<size_t>(70 + y) * 64], image[static_cast<size_t>(y) * 64]);
  }
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

// 上下来回滚：滚回已拼过的区域不重复插行，越过已拼范围才补新内容。
// 首帧内容＝tall[200..500)：向下 40 → [200,540)；向上 100 → [140,540)（只有 tall 140..200 是新的）；
// 再向下 140 → [140,580)（新内容只有 tall 540..580）。
TEST(stitch_engine_supports_alternating_scroll_direction) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(64, 1400);

  xcap::StitchEngine engine(dir);
  ASSERT_TRUE(engine.Start(CropRows(tall, 200, 300)));
  ASSERT_TRUE(engine.AddFrame(CropRows(tall, 240, 300)) == xcap::StitchStatus::Appended);
  EXPECT_EQ(340, engine.totalHeight());
  ASSERT_TRUE(engine.AddFrame(CropRows(tall, 140, 300)) == xcap::StitchStatus::Appended);
  EXPECT_EQ(400, engine.totalHeight());  // 向上 100：只有 tall 140..200 插到顶部
  ASSERT_TRUE(engine.AddFrame(CropRows(tall, 280, 300)) == xcap::StitchStatus::Appended);
  EXPECT_EQ(440, engine.totalHeight());  // 向下 140：只补 tall 540..580

  const std::vector<uint32_t> image = engine.Materialize();
  ASSERT_EQ(static_cast<size_t>(64 * 440), image.size());
  for (int y = 0; y < 440; ++y) {
    EXPECT_EQ(tall.pixels[static_cast<size_t>(140 + y) * 64], image[static_cast<size_t>(y) * 64]);
  }
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

// 往回滚到已经拼过的区域：不能把已拼内容重复插进来（长度不变，状态为 NoChange）
TEST(stitch_engine_scrolling_back_within_captured_area_adds_nothing) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(64, 1200);

  xcap::StitchEngine engine(dir);
  ASSERT_TRUE(engine.Start(CropRows(tall, 0, 300)));
  ASSERT_TRUE(engine.AddFrame(CropRows(tall, 40, 300)) == xcap::StitchStatus::Appended);
  EXPECT_EQ(340, engine.totalHeight());

  // 帧 tall[20..320) 里的内容都已在缓冲里（缓冲＝tall[0..340)）
  EXPECT_TRUE(engine.AddFrame(CropRows(tall, 20, 300)) == xcap::StitchStatus::NoChange);
  EXPECT_EQ(340, engine.totalHeight());
  EXPECT_EQ(0, engine.noChangeCount());  // 画面确实在动，不能算「到末尾」

  // 再往回滚到首帧位置：同样不插行
  EXPECT_TRUE(engine.AddFrame(CropRows(tall, 0, 300)) == xcap::StitchStatus::NoChange);
  EXPECT_EQ(340, engine.totalHeight());

  const std::vector<uint32_t> image = engine.Materialize();
  ASSERT_EQ(static_cast<size_t>(64 * 340), image.size());
  for (int y = 0; y < 340; ++y) {
    EXPECT_EQ(tall.pixels[static_cast<size_t>(y) * 64], image[static_cast<size_t>(y) * 64]);
  }
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

// 向上滚动发生在固定边带之间：顶带/底带不动，只有中间内容往前插
TEST(stitch_engine_prepends_inside_static_bands) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(64, 1200);
  constexpr int kTop = 40;
  constexpr int kBottom = 60;
  constexpr int kFrameHeight = 300;

  xcap::StitchEngine engine(dir);
  ASSERT_TRUE(engine.Start(MakeFramed(tall, 100, kFrameHeight, kTop, kBottom)));
  ASSERT_TRUE(engine.AddFrame(MakeFramed(tall, 70, kFrameHeight, kTop, kBottom)) ==
              xcap::StitchStatus::Appended);
  EXPECT_EQ(kTop + 230 + kBottom, engine.totalHeight());  // 330

  const std::vector<uint32_t> image = engine.Materialize();
  ASSERT_EQ(static_cast<size_t>(64 * 330), image.size());
  EXPECT_EQ(0xFF101010u, image[0]);  // 顶带原样
  for (int y = 0; y < 230; ++y) {
    EXPECT_EQ(tall.pixels[static_cast<size_t>(70 + y) * 64],
              image[static_cast<size_t>(kTop + y) * 64]);
  }
  EXPECT_EQ(0xFF606060u, image[static_cast<size_t>(kTop + 230) * 64]);  // 底带原样
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}
