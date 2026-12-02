// 开机自启 Run 值规则（T3.4a）：带空格的路径加引号、解析回原路径、--minimized 判定
#include "TestRunner.h"

#include "AutoStartRules.h"

#include <string>

TEST(autostart_command_quotes_path_with_spaces) {
  const std::string command =
      xcap::BuildAutoStartCommand("C:\\Program Files\\XCap\\XCap.exe");
  EXPECT_EQ(std::string("\"C:\\Program Files\\XCap\\XCap.exe\" --minimized"), command);
}

TEST(autostart_command_rejects_empty_path) {
  EXPECT_EQ(std::string(""), xcap::BuildAutoStartCommand(""));
}

TEST(autostart_parse_roundtrip) {
  const std::string path = "C:\\Users\\张三\\AppData\\Local\\XCap\\XCap.exe";
  const std::string command = xcap::BuildAutoStartCommand(path);
  std::string parsed;
  EXPECT_TRUE(xcap::ParseAutoStartCommand(command, &parsed));
  EXPECT_EQ(path, parsed);
  EXPECT_TRUE(xcap::AutoStartCommandHasMinimizedFlag(command));
}

TEST(autostart_parse_unquoted_path_ignores_arguments) {
  std::string parsed;
  EXPECT_TRUE(xcap::ParseAutoStartCommand("C:\\Tools\\XCap.exe --minimized", &parsed));
  EXPECT_EQ(std::string("C:\\Tools\\XCap.exe"), parsed);
}

TEST(autostart_parse_rejects_empty_and_malformed) {
  std::string parsed = "unchanged";
  EXPECT_FALSE(xcap::ParseAutoStartCommand("", &parsed));
  EXPECT_FALSE(xcap::ParseAutoStartCommand("   ", &parsed));
  EXPECT_FALSE(xcap::ParseAutoStartCommand("\"C:\\XCap.exe", &parsed));  // 引号没闭合
  EXPECT_FALSE(xcap::ParseAutoStartCommand("--minimized", &parsed));    // 只有参数
  EXPECT_EQ(std::string(""), parsed);
}

TEST(autostart_no_minimized_flag_is_not_a_match) {
  const std::string exe = "C:\\XCap\\XCap.exe";
  // 用户手改去掉了 --minimized：不是本程序写入的形态，界面不能显示"已开启"
  EXPECT_FALSE(xcap::AutoStartCommandMatches("\"C:\\XCap\\XCap.exe\"", exe));
  EXPECT_FALSE(xcap::AutoStartCommandMatches("\"C:\\XCap\\XCap.exe\" --silent", exe));
  EXPECT_TRUE(xcap::AutoStartCommandMatches("\"C:\\XCap\\XCap.exe\" --minimized", exe));
}

TEST(autostart_match_is_case_insensitive_and_path_exact) {
  const std::string exe = "C:\\XCap\\XCap.exe";
  // 盘符/目录大小写不敏感（Windows 路径语义）
  EXPECT_TRUE(xcap::AutoStartCommandMatches("\"c:\\xcap\\xcap.exe\" --minimized", exe));
  // 换成别的程序就不算本程序的开机自启
  EXPECT_FALSE(xcap::AutoStartCommandMatches("\"C:\\Other\\XCap.exe\" --minimized", exe));
  EXPECT_FALSE(xcap::AutoStartCommandMatches("", exe));
}
