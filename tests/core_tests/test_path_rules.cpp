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

// 「打开截图文件夹」目标解析（T3.5a）：安全且存在的记忆目录优先，否则默认「图片\Screenshots」
TEST(open_folder_prefers_valid_remembered_directory) {
  const std::string pictures = "C:\\Users\\张三\\Pictures";
  const auto existsAlways = [](const std::string&) { return true; };
  EXPECT_EQ(std::string("E:\\截图 目录\\2026"),
            xcap::ResolveOpenFolderTarget("E:\\截图 目录\\2026", pictures, existsAlways));
  // 长路径（\\?\C:\...）也能直接用
  EXPECT_EQ(std::string("\\\\?\\C:\\very\\long\\screenshots"),
            xcap::ResolveOpenFolderTarget("\\\\?\\C:\\very\\long\\screenshots", pictures,
                                          existsAlways));
}

TEST(open_folder_treats_unsafe_remembered_as_no_record) {
  const std::string pictures = "C:\\Users\\张三\\Pictures";
  const std::string expected = pictures + "\\Screenshots";
  const auto existsAlways = [](const std::string&) { return true; };
  EXPECT_EQ(expected, xcap::ResolveOpenFolderTarget("\\\\evil\\share", pictures, existsAlways));
  EXPECT_EQ(expected, xcap::ResolveOpenFolderTarget("//evil/share", pictures, existsAlways));
  EXPECT_EQ(expected, xcap::ResolveOpenFolderTarget("Screenshots", pictures, existsAlways));
  EXPECT_EQ(expected, xcap::ResolveOpenFolderTarget("C:\\a\\..\\..\\b", pictures, existsAlways));
  EXPECT_EQ(expected, xcap::ResolveOpenFolderTarget("", pictures, existsAlways));
}

TEST(open_folder_falls_back_when_remembered_missing) {
  const std::string pictures = "D:\\图片";
  const auto onlyDefault = [](const std::string& dir) { return dir.find("Screenshots") != std::string::npos; };
  EXPECT_EQ(std::string("D:\\图片\\Screenshots"),
            xcap::ResolveOpenFolderTarget("D:\\旧目录\\已删除", pictures, onlyDefault));
}

TEST(open_folder_normalizes_trailing_separator_and_rejects_unsafe_pictures) {
  EXPECT_EQ(std::string("C:\\Users\\张三\\Pictures\\Screenshots"),
            xcap::ResolveOpenFolderTarget("", "C:\\Users\\张三\\Pictures\\",
                                          [](const std::string&) { return true; }));
  // 图片目录本身是网络路径 / 相对路径：返回空串，绝不打开网络位置（T3.5c）
  const auto existsAlways = [](const std::string&) { return true; };
  EXPECT_EQ(std::string(""), xcap::ResolveOpenFolderTarget("", "\\\\evil\\share", existsAlways));
  EXPECT_EQ(std::string(""), xcap::ResolveOpenFolderTarget("", "", existsAlways));
}

// T3.5c 零联网：配置被写成网络路径（哪怕共享当前可访问）也只能落到本地目录
TEST(open_folder_never_targets_network_share_from_config) {
  const std::string pictures = "C:\\Users\\张三\\Pictures";
  const std::string expected = pictures + "\\Screenshots";
  // 故意让"存在性"永远为真：模拟共享可达，解析也不该选它
  const auto reachable = [](const std::string&) { return true; };
  const char* hostile[] = {"\\\\evil\\share\\xcap", "\\\\10.0.0.5\\d$", "\\\\?\\UNC\\evil\\share",
                           "//evil/share"};
  for (const char* path : hostile) {
    const std::string target = xcap::ResolveOpenFolderTarget(path, pictures, reachable);
    EXPECT_EQ(expected, target);
    EXPECT_TRUE(target.rfind("\\\\", 0) != 0);
    EXPECT_TRUE(target.rfind("//", 0) != 0);
  }
}
