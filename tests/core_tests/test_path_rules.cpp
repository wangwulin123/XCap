#include "TestRunner.h"
#include "PathRules.h"

#include <string>

TEST(path_rejects_unc_and_network_paths) {
  EXPECT_FALSE(xcap::IsSafeLocalAbsolutePath("\\\\host\\share"));
  EXPECT_FALSE(xcap::IsSafeLocalAbsolutePath("\\\\10.0.0.5\\screenshots"));
  EXPECT_FALSE(xcap::IsSafeLocalAbsolutePath("\\\\?\\UNC\\host\\share"));
  // 反斜杠与正斜杠混用也要识别
  EXPECT_FALSE(xcap::IsSafeLocalAbsolutePath("//host/share"));
}

TEST(path_rejects_relative_and_parent_traversal) {
  EXPECT_FALSE(xcap::IsSafeLocalAbsolutePath(""));
  EXPECT_FALSE(xcap::IsSafeLocalAbsolutePath("Screenshots"));
  EXPECT_FALSE(xcap::IsSafeLocalAbsolutePath("..\\.."));
  EXPECT_FALSE(xcap::IsSafeLocalAbsolutePath("C:\\a\\..\\..\\b"));
  EXPECT_FALSE(xcap::IsSafeLocalAbsolutePath("C:\\a\\.."));
  EXPECT_FALSE(xcap::IsSafeLocalAbsolutePath(".\\sub"));
}

TEST(path_rejects_bare_drive) {
  EXPECT_FALSE(xcap::IsSafeLocalAbsolutePath("C:"));
  EXPECT_FALSE(xcap::IsSafeLocalAbsolutePath("D:"));
  EXPECT_FALSE(xcap::IsSafeLocalAbsolutePath("1:\\x"));
}

TEST(path_accepts_normal_local_absolute) {
  EXPECT_TRUE(xcap::IsSafeLocalAbsolutePath("C:\\"));
  EXPECT_TRUE(xcap::IsSafeLocalAbsolutePath("C:\\Users\\wangwulin\\Pictures\\Screenshots"));
  EXPECT_TRUE(xcap::IsSafeLocalAbsolutePath("D:/截图/工作"));
  EXPECT_TRUE(xcap::IsSafeLocalAbsolutePath("E:\\图片\\2026-11-30"));
}

TEST(path_accepts_extended_local_drive) {
  // \\?\C:\... 是本地长路径形式，允许
  EXPECT_TRUE(xcap::IsSafeLocalAbsolutePath("\\\\?\\C:\\very\\long\\path"));
}

TEST(path_handles_spaces_and_unicode) {
  EXPECT_TRUE(xcap::IsSafeLocalAbsolutePath("C:\\Users\\张三\\图片\\截图 目录"));
  EXPECT_FALSE(xcap::IsSafeLocalAbsolutePath("C:\\Users\\张三\\图片\\..\\..\\Windows"));
}

TEST(path_rejects_control_characters) {
  EXPECT_FALSE(xcap::IsSafeLocalAbsolutePath("C:\\a\nb"));
  EXPECT_FALSE(xcap::IsSafeLocalAbsolutePath("C:\\a\tb"));
}
