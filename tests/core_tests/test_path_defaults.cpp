#include "TestRunner.h"
#include "PathRules.h"

#include <string>
#include <vector>

TEST(path_default_screenshot_dir_under_pictures) {
  std::vector<std::string> created;
  const std::string dir = xcap::ResolveScreenshotDir(
      "C:\\Users\\wangwulin\\Pictures", [&created](const std::string& path) {
        created.push_back(path);
        return true;
      });
  EXPECT_EQ(std::string("C:\\Users\\wangwulin\\Pictures\\Screenshots"), dir);
  ASSERT_TRUE(created.size() == 1);
  EXPECT_EQ(std::string("C:\\Users\\wangwulin\\Pictures\\Screenshots"), created[0]);
}

TEST(path_default_screenshot_dir_tolerates_trailing_separator) {
  const std::string dir = xcap::ResolveScreenshotDir("D:\\图片\\", [](const std::string&) {
    return true;
  });
  EXPECT_EQ(std::string("D:\\图片\\Screenshots"), dir);
}

TEST(path_default_screenshot_dir_falls_back_to_pictures_when_create_fails) {
  // 目录创建失败（只读/权限）时退回「图片」根目录，不让用户保存失败
  const std::string dir = xcap::ResolveScreenshotDir("C:\\Pictures", [](const std::string&) {
    return false;
  });
  EXPECT_EQ(std::string("C:\\Pictures"), dir);
}

TEST(path_default_screenshot_dir_rejects_unsafe_pictures_dir) {
  const std::string dir = xcap::ResolveScreenshotDir("\\\\host\\share", [](const std::string&) {
    return true;
  });
  EXPECT_EQ(std::string(""), dir);
}

TEST(path_pick_save_directory_prefers_remembered) {
  const std::string dir = xcap::PickSaveDirectory("D:\\截图", "C:\\Pictures\\Screenshots",
                                                  [](const std::string&) { return true; });
  EXPECT_EQ(std::string("D:\\截图"), dir);
}

TEST(path_pick_save_directory_falls_back_when_missing) {
  const std::string dir = xcap::PickSaveDirectory("D:\\已删除的目录", "C:\\Pictures\\Screenshots",
                                                  [](const std::string&) { return false; });
  EXPECT_EQ(std::string("C:\\Pictures\\Screenshots"), dir);
}

TEST(path_pick_save_directory_falls_back_when_unsafe) {
  // 记忆目录被改成网络路径 → 一律当作"没有记忆"，回默认目录
  const std::string dir = xcap::PickSaveDirectory("\\\\evil\\share", "C:\\Pictures\\Screenshots",
                                                  [](const std::string&) { return true; });
  EXPECT_EQ(std::string("C:\\Pictures\\Screenshots"), dir);
}

TEST(path_pick_save_directory_falls_back_when_empty) {
  const std::string dir =
      xcap::PickSaveDirectory("", "C:\\Pictures\\Screenshots", [](const std::string&) { return true; });
  EXPECT_EQ(std::string("C:\\Pictures\\Screenshots"), dir);
}

TEST(path_default_subdir_name) {
  EXPECT_EQ(std::string("Screenshots"), std::string(xcap::DefaultScreenshotSubdirName()));
}
