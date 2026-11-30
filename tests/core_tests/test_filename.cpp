#include "TestRunner.h"
#include "FileNameGenerator.h"

#include <string>

using xcap::DateTime;
using xcap::SaveFormat;

TEST(filename_date_suffix_format) {
  const DateTime tm{2026, 1, 1, 12, 0, 0};
  EXPECT_EQ(std::string("20260101_120000"), xcap::FormatDateSuffix(tm));

  const DateTime tm2{2026, 11, 29, 17, 35, 12};
  EXPECT_EQ(std::string("20261129_173512"), xcap::FormatDateSuffix(tm2));
}

TEST(filename_date_suffix_pads_single_digits) {
  const DateTime tm{2026, 3, 7, 9, 5, 4};
  EXPECT_EQ(std::string("20260307_090504"), xcap::FormatDateSuffix(tm));
}

TEST(filename_date_name_uses_prototype_underscore_style) {
  const DateTime tm{2026, 1, 1, 12, 0, 0};
  EXPECT_EQ(std::string("截图_20260101_120000.png"),
            xcap::MakeDateFileName("截图", tm, SaveFormat::Png));
  EXPECT_EQ(std::string("screen_20260101_120000.jpg"),
            xcap::MakeDateFileName("screen", tm, SaveFormat::Jpg));
}

TEST(filename_extension_follows_format) {
  EXPECT_EQ(std::string("png"), xcap::SaveFormatExtension(SaveFormat::Png));
  EXPECT_EQ(std::string("jpg"), xcap::SaveFormatExtension(SaveFormat::Jpg));
}

TEST(filename_prefix_is_sanitized_before_use) {
  const DateTime tm{2026, 1, 1, 12, 0, 0};
  // 非法字符前缀回退默认
  EXPECT_EQ(std::string("截图_20260101_120000.png"),
            xcap::MakeDateFileName("a/b", tm, SaveFormat::Png));
  // 超长前缀截断到 20 个字符
  EXPECT_EQ(std::string("一二三四五六七八九十一二三四五六七八九十_20260101_120000.png"),
            xcap::MakeDateFileName("一二三四五六七八九十一二三四五六七八九十多余", tm, SaveFormat::Png));
}
