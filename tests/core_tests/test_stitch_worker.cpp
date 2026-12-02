// 鎷兼帴宸ヤ綔绾跨▼锛圱2.3 鎬ц兘淇锛夛細鏁村抚鍏ラ槦 鈫?鍚庡彴鎷兼帴 鈫?缁撴灉鍥炴姇 鈫?瀵煎嚭
#include "StitchWorker.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <vector>

#include "TestRunner.h"

namespace {

std::filesystem::path MakeTempDir() {
  static int counter = 0;
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  std::filesystem::path dir = std::filesystem::temp_directory_path() /
                              ("xcap_stitch_worker_test_" + std::to_string(stamp) + "_" +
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
      const int noise = static_cast<int>(
                            Mix(static_cast<uint32_t>(x) * 13u + seed, static_cast<uint32_t>(y)) %
                            9u) -
                        4;
      const int v = std::clamp(melody[static_cast<size_t>(y)] + columnBias + noise, 0, 255);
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

// 鎷间竴甯э細椤堕儴鍥哄畾甯?+ 婊氬姩鍐呭绐?+ 搴曢儴鍥哄畾甯︼紙涓婁笅甯︿袱甯ч€愬儚绱犵浉鍚岋級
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

TEST(stitch_worker_appends_queued_frame_and_materializes) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(64, 900);
  xcap::StitchWorker worker;
  std::mutex outcomeMutex;
  std::vector<xcap::StitchFrameOutcome> outcomes;
  worker.SetResultCallback([&](const xcap::StitchFrameOutcome& outcome) {
    std::lock_guard<std::mutex> lock(outcomeMutex);
    outcomes.push_back(outcome);
  });

  ASSERT_TRUE(worker.Start(dir, xcap::StitchConfig{}, CropRows(tall, 0, 300)));
  EXPECT_TRUE(worker.hasSession());
  EXPECT_TRUE(worker.running());
  EXPECT_EQ(300, worker.stats().totalHeight);
  EXPECT_EQ(1, worker.stats().frameCount);

  ASSERT_TRUE(worker.EnqueueFrame(CropRows(tall, 40, 300)));
  worker.WaitIdle();
  EXPECT_EQ(340, worker.stats().totalHeight);
  EXPECT_EQ(2, worker.stats().frameCount);
  EXPECT_EQ(64, worker.stats().width);
  {
    std::lock_guard<std::mutex> lock(outcomeMutex);
    ASSERT_EQ(static_cast<size_t>(1), outcomes.size());
    EXPECT_TRUE(outcomes.front().status == xcap::StitchStatus::Appended);
    EXPECT_EQ(340, outcomes.front().stats.totalHeight);
  }

  std::vector<uint32_t> pixels;
  int width = 0;
  int height = 0;
  ASSERT_TRUE(worker.Materialize(&pixels, &width, &height));
  EXPECT_EQ(64, width);
  EXPECT_EQ(340, height);
  ASSERT_EQ(static_cast<size_t>(64 * 340), pixels.size());
  // 杩藉姞鐨勮蹇呴』灏辨槸涓嬩竴甯у簳閮?40 琛?
  for (int y = 300; y < 340; ++y) {
    EXPECT_EQ(tall.pixels[static_cast<size_t>(y) * 64], pixels[static_cast<size_t>(y) * 64]);
  }

  worker.Reset();
  EXPECT_FALSE(worker.hasSession());
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST(stitch_worker_pause_rejects_frames_and_resume_continues) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(48, 800);
  xcap::StitchWorker worker;
  ASSERT_TRUE(worker.Start(dir, xcap::StitchConfig{}, CropRows(tall, 0, 280)));

  worker.Pause();
  EXPECT_FALSE(worker.running());
  EXPECT_TRUE(worker.hasSession());  // 鏁版嵁淇濈暀锛屽彲缁嫾
  EXPECT_FALSE(worker.EnqueueFrame(CropRows(tall, 30, 280)));

  ASSERT_TRUE(worker.Resume());
  EXPECT_TRUE(worker.EnqueueFrame(CropRows(tall, 30, 280)));
  worker.WaitIdle();
  EXPECT_EQ(310, worker.stats().totalHeight);
  EXPECT_EQ(2, worker.stats().frameCount);

  worker.Reset();
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

// 鍥哄畾涓婁笅杈瑰甫锛圕-70锛夛細瀵煎嚭/娴佸紡璇诲彇/缂╃暐鍥鹃兘蹇呴』鏄€岄《甯?+ 鎷兼帴鍐呭 + 搴曞甫銆嶇殑鏈€缁堥暱鍥?
TEST(stitch_worker_exports_composed_long_image_with_bands) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(64, 1200);
  constexpr int kTop = 40;
  constexpr int kBottom = 60;
  constexpr int kFrameHeight = 300;
  constexpr int kContentRows = kFrameHeight - kTop - kBottom;

  xcap::StitchWorker worker;
  ASSERT_TRUE(
      worker.Start(dir, xcap::StitchConfig{}, MakeFramed(tall, 0, kFrameHeight, kTop, kBottom)));
  EXPECT_EQ(kFrameHeight, worker.stats().totalHeight);

  ASSERT_TRUE(worker.EnqueueFrame(MakeFramed(tall, 40, kFrameHeight, kTop, kBottom)));
  worker.WaitIdle();
  EXPECT_EQ(kFrameHeight + 40, worker.stats().totalHeight);  // 40 椤跺甫 + 240 鍐呭 + 60 搴曞甫
  EXPECT_EQ(64, worker.stats().width);
  EXPECT_EQ(kContentRows + 40, worker.stats().contentHeight);
  EXPECT_EQ(kTop, worker.stats().topBand);
  EXPECT_EQ(kBottom, worker.stats().bottomBand);
  EXPECT_EQ(40, worker.stats().lastOffset);

  std::vector<uint32_t> pixels;
  int width = 0;
  int height = 0;
  ASSERT_TRUE(worker.Materialize(&pixels, &width, &height));
  EXPECT_EQ(64, width);
  EXPECT_EQ(kFrameHeight + 40, height);
  ASSERT_EQ(static_cast<size_t>(64 * (kFrameHeight + 40)), pixels.size());
  EXPECT_EQ(0xFF101010u, pixels[0]);
  for (int y = 0; y < kContentRows + 40; ++y) {
    EXPECT_EQ(tall.pixels[static_cast<size_t>(y) * 64],
              pixels[static_cast<size_t>(kTop + y) * 64]);
  }
  for (int y = 0; y < kBottom; ++y) {
    EXPECT_EQ(0xFF606060u,
              pixels[static_cast<size_t>(kTop + kContentRows + 40 + y) * 64]);
  }

  // 淇濆瓨闀垮浘璧扮殑娴佸紡璇诲彇锛氳法銆屽唴瀹?鈫?搴曞甫銆嶆帴缂濅篃瑕佹寜鏈€缁堣搴忕粰
  std::vector<uint32_t> rows;
  ASSERT_TRUE(worker.ReadRows(kTop + kContentRows + 40 - 5, 10, &rows));
  ASSERT_EQ(static_cast<size_t>(64 * 10), rows.size());
  EXPECT_EQ(tall.pixels[static_cast<size_t>(kContentRows + 40 - 5) * 64], rows[0]);
  EXPECT_EQ(0xFF606060u, rows[static_cast<size_t>(5 * 64)]);

  // 缂╃暐鍥捐鐩栨暣寮犻暱鍥撅紙鍚笂涓嬪甫锛夛紝琛屾暟鎸夋€婚珮鎶樼畻
  xcap::StitchPreview preview;
  ASSERT_TRUE(worker.FetchPreview(&preview));
  EXPECT_TRUE(preview.width > 0 && preview.height > 0);
  EXPECT_EQ(static_cast<size_t>(preview.width) * static_cast<size_t>(preview.height),
            preview.pixels.size());

  worker.Reset();
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

// 鍚戜笂婊氬姩浼氭妸鍐呭鏁翠綋涓嬬Щ锛氱缉鐣ュ浘蹇呴』鏁村紶閲嶇敾锛屼笉鑳芥妸鏂拌鎺ュ湪鏃х殑灏鹃儴锛堜細鐪嬪埌閿欎綅鐨勯瑙堬級
TEST(stitch_worker_preview_follows_upward_scroll) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(64, 1200);

  xcap::StitchWorker worker;
  ASSERT_TRUE(worker.Start(dir, xcap::StitchConfig{}, CropRows(tall, 200, 300)));
  ASSERT_TRUE(worker.EnqueueFrame(CropRows(tall, 240, 300)));  // 鍚戜笅 40
  worker.WaitIdle();
  ASSERT_TRUE(worker.EnqueueFrame(CropRows(tall, 140, 300)));  // 鍚戜笂 100锛氬ご閮ㄦ彃 tall 140..200
  worker.WaitIdle();
  EXPECT_EQ(400, worker.stats().totalHeight);  // tall 140..540

  xcap::StitchPreview preview;
  ASSERT_TRUE(worker.FetchPreview(&preview));
  ASSERT_TRUE(preview.width > 0 && preview.height > 0);
  // 棰勮绗?0 琛屽繀椤绘潵鑷?tall 绗?140 琛岋紙閲嶇敾锛夛紝鑰屼笉鏄噸鐢诲墠娈嬬暀鐨?tall 绗?200 琛?
  const double step = 64.0 / static_cast<double>(preview.width);
  const int x1 = std::max(1, static_cast<int>(std::floor(step)));
  const int y1 = std::max(1, static_cast<int>(std::floor(step)));
  const auto blockAverage = [&](int topRow) {
    uint32_t sumB = 0;
    uint32_t sumG = 0;
    uint32_t sumR = 0;
    uint32_t count = 0;
    for (int y = 0; y < y1; ++y) {
      for (int x = 0; x < x1; ++x) {
        const uint32_t px = tall.pixels[static_cast<size_t>(topRow + y) * 64 + x];
        sumB += px & 0xFFu;
        sumG += (px >> 8) & 0xFFu;
        sumR += (px >> 16) & 0xFFu;
        ++count;
      }
    }
    return (0xFFu << 24) | ((sumR / count) << 16) | ((sumG / count) << 8) | (sumB / count);
  };
  EXPECT_EQ(blockAverage(140), preview.pixels[0]);
  EXPECT_NE(blockAverage(200), preview.pixels[0]);

  worker.Reset();
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

// 棰勮蹇呴』鏄€屽鍑洪暱鍥俱€嶇殑绛夋瘮缂╁皬鐗堬細鎷垮鍑哄浘鑷繁鎸夊悓涓€瑙勫垯闄嶉噰鏍凤紝閫愬潡鍜岄瑙堝儚绱犳瘮瀵广€?
// 搴曢儴鏈夊浐瀹氶〉鑴氭椂濡傛灉棰勮閿欐嫾锛堟瘡甯ф妸椤佃剼鎷间竴娆★級锛岃繖閲屼細绔嬪埢鏆撮湶銆?
TEST(stitch_worker_preview_matches_exported_image) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(64, 1600);
  constexpr int kTop = 0;
  constexpr int kBottom = 60;
  constexpr int kFrameHeight = 300;

  xcap::StitchWorker worker;
  ASSERT_TRUE(
      worker.Start(dir, xcap::StitchConfig{}, MakeFramed(tall, 0, kFrameHeight, kTop, kBottom)));
  for (int offset = 30; offset <= 150; offset += 30) {
    ASSERT_TRUE(worker.EnqueueFrame(MakeFramed(tall, offset, kFrameHeight, kTop, kBottom)));
    worker.WaitIdle();
  }

  std::vector<uint32_t> image;
  int width = 0;
  int height = 0;
  ASSERT_TRUE(worker.Materialize(&image, &width, &height));
  xcap::StitchPreview preview;
  ASSERT_TRUE(worker.FetchPreview(&preview));
  ASSERT_TRUE(preview.width > 0 && preview.height > 0);

  const double step = static_cast<double>(width) / static_cast<double>(preview.width);
  int mismatched = 0;
  for (int py = 0; py < preview.height; ++py) {
    const int y0 = std::min(height - 1, static_cast<int>(std::floor(py * step)));
    const int y1 = std::min(height, std::max(y0 + 1, static_cast<int>(std::floor((py + 1) * step))));
    for (int px = 0; px < preview.width; px += 5) {
      const int x0 = std::min(width - 1, static_cast<int>(std::floor(px * step)));
      const int x1 = std::min(width, std::max(x0 + 1, static_cast<int>(std::floor((px + 1) * step))));
      uint32_t sumB = 0;
      uint32_t sumG = 0;
      uint32_t sumR = 0;
      uint32_t count = 0;
      for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
          const uint32_t px32 = image[static_cast<size_t>(y) * static_cast<size_t>(width) + x];
          sumB += px32 & 0xFFu;
          sumG += (px32 >> 8) & 0xFFu;
          sumR += (px32 >> 16) & 0xFFu;
          ++count;
        }
      }
      if (count == 0) {
        continue;
      }
      const uint32_t expected =
          ((sumR / count) << 16) | ((sumG / count) << 8) | (sumB / count);
      const uint32_t actual = preview.pixels[static_cast<size_t>(py) * preview.width + px] & 0xFFFFFFu;
      if (expected != actual) {
        ++mismatched;
      }
    }
  }
  EXPECT_EQ(0, mismatched);

  worker.Reset();
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

// 视口矩形（预览里跟随滚动的那块）＝当前可滚动区域看到的长图那一段（C-74）
TEST(stitch_worker_viewport_follows_scroll_position) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(64, 1200);

  xcap::StitchWorker worker;
  ASSERT_TRUE(worker.Start(dir, xcap::StitchConfig{}, CropRows(tall, 0, 300)));
  EXPECT_EQ(0, worker.stats().viewportTop);
  EXPECT_EQ(300, worker.stats().viewportHeight);

  ASSERT_TRUE(worker.EnqueueFrame(CropRows(tall, 100, 300)));  // 向下 100：视口落到长图 [100,400)
  worker.WaitIdle();
  EXPECT_EQ(400, worker.stats().totalHeight);
  EXPECT_EQ(100, worker.stats().viewportTop);
  EXPECT_EQ(300, worker.stats().viewportHeight);

  // 向上 60：内容都在已拼范围内（不追加），但视口必须跟着回到 [40,340)
  ASSERT_TRUE(worker.EnqueueFrame(CropRows(tall, 40, 300)));
  worker.WaitIdle();
  EXPECT_EQ(400, worker.stats().totalHeight);
  EXPECT_EQ(40, worker.stats().viewportTop);

  // 再向下 120：越过已拼下边，长到 460，视口 [160,460)
  ASSERT_TRUE(worker.EnqueueFrame(CropRows(tall, 160, 300)));
  worker.WaitIdle();
  EXPECT_EQ(460, worker.stats().totalHeight);
  EXPECT_EQ(160, worker.stats().viewportTop);
  EXPECT_EQ(300, worker.stats().viewportHeight);

  worker.Reset();
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST(stitch_worker_reset_while_frame_in_flight_does_not_leak) {
  const std::filesystem::path dir = MakeTempDir();
  const xcap::Bitmap tall = MakeTallImage(48, 800);
  xcap::StitchWorker worker;
  ASSERT_TRUE(worker.Start(dir, xcap::StitchConfig{}, CropRows(tall, 0, 280)));
  ASSERT_TRUE(worker.EnqueueFrame(CropRows(tall, 30, 280)));

  // 涓嶇瓑缁撴灉鐩存帴閲嶇疆锛氱嚎绋嬭鍦ㄦ瀽鏋勫墠鍋滀笅锛屼复鏃跺垎鐗囦笉鑳界暀鍦ㄧ鐩樹笂
  worker.Reset();
  EXPECT_FALSE(worker.hasSession());
  EXPECT_FALSE(worker.running());
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

