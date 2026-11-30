#include "TestRunner.h"
#include "FileNameGenerator.h"

#include <string>
#include <vector>

using xcap::SaveFormat;

TEST(filename_sequence_suffix_pads_to_four) {
  EXPECT_EQ(std::string("0001"), xcap::FormatSequenceSuffix(1));
  EXPECT_EQ(std::string("0010"), xcap::FormatSequenceSuffix(10));
  EXPECT_EQ(std::string("9999"), xcap::FormatSequenceSuffix(9999));
}

TEST(filename_sequence_name) {
  EXPECT_EQ(std::string("截图_0001.png"), xcap::MakeSequenceFileName("截图", 1, SaveFormat::Png));
  EXPECT_EQ(std::string("截图_0007.jpg"), xcap::MakeSequenceFileName("截图", 7, SaveFormat::Jpg));
}

TEST(filename_next_sequence_in_empty_dir_is_one) {
  EXPECT_EQ(1, xcap::NextSequenceNumber({}, "截图", SaveFormat::Png));
}

TEST(filename_next_sequence_skips_used_numbers) {
  const std::vector<std::string> names = {"截图_0001.png", "截图_0003.png", "截图_0009.png"};
  EXPECT_EQ(10, xcap::NextSequenceNumber(names, "截图", SaveFormat::Png));
}

TEST(filename_next_sequence_ignores_other_prefix_and_extension) {
  const std::vector<std::string> names = {"别的_0005.png", "截图_0002.jpg", "截图_0003.png"};
  EXPECT_EQ(4, xcap::NextSequenceNumber(names, "截图", SaveFormat::Png));
}

TEST(filename_next_sequence_is_case_insensitive) {
  const std::vector<std::string> names = {"SCREEN_0002.PNG"};
  EXPECT_EQ(3, xcap::NextSequenceNumber(names, "screen", SaveFormat::Png));
}

TEST(filename_next_sequence_falls_back_when_exhausted) {
  std::vector<std::string> names;
  names.reserve(9999);
  for (int i = 1; i <= 9999; ++i) {
    names.push_back(xcap::MakeSequenceFileName("截图", i, SaveFormat::Png));
  }
  // 用满返回 0，调用方回退到日期命名
  EXPECT_EQ(0, xcap::NextSequenceNumber(names, "截图", SaveFormat::Png));
}

TEST(filename_next_sequence_skips_invalid_numbers) {
  const std::vector<std::string> names = {"截图_abcd.png", "截图_.png", "截图_0002.png"};
  EXPECT_EQ(3, xcap::NextSequenceNumber(names, "截图", SaveFormat::Png));
}
