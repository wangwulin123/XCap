#include "TestRunner.h"
#include "FileNameGenerator.h"
#include "Utf8.h"

#include <string>

using xcap::SaveFormat;

TEST(filename_prefix_keeps_chinese_and_spaces) {
  EXPECT_EQ(std::string("工作 截图"), xcap::SanitizeNamePrefix("工作 截图"));
}

TEST(filename_prefix_illegal_chars_fall_back) {
  const char* illegal[] = {"a/b", "a\\b", "a:b", "a*b", "a?b", "a\"b", "a<b", "a>b", "a|b"};
  for (const char* prefix : illegal) {
    EXPECT_EQ(std::string("截图"), xcap::SanitizeNamePrefix(prefix));
  }
}

TEST(filename_prefix_truncates_by_characters_not_bytes) {
  // 30 个汉字 → 保留前 20 个（按字符计，不是按 20 字节）
  const std::string prefix = "一二三四五六七八九十一二三四五六七八九十甲乙丙丁戊己庚辛壬癸";
  const std::string cleaned = xcap::SanitizeNamePrefix(prefix);
  EXPECT_EQ(std::string("一二三四五六七八九十一二三四五六七八九十"), cleaned);
  EXPECT_EQ((size_t)20, xcap::Utf8CharCount(cleaned));
}

TEST(filename_prefix_blank_falls_back) {
  EXPECT_EQ(std::string("截图"), xcap::SanitizeNamePrefix(""));
  EXPECT_EQ(std::string("截图"), xcap::SanitizeNamePrefix("   "));
}

TEST(filename_prefix_trims_surrounding_spaces) {
  EXPECT_EQ(std::string("截图"), xcap::SanitizeNamePrefix("  截图  "));
}
