#include "TestRunner.h"
#include "ConfigModel.h"

#include <string>

using xcap::Config;
using xcap::HotkeyMode;
using xcap::SaveFormat;
using xcap::SuffixMode;

TEST(config_defaults_match_product_rules) {
  const Config config = xcap::ConfigDefaults();
  EXPECT_EQ(std::string("Ctrl+Shift+A"), config.hotkey);
  EXPECT_FALSE(config.autoStart);
  EXPECT_TRUE(config.format == SaveFormat::Png);
  EXPECT_TRUE(config.hotkeyMode == HotkeyMode::Capture);
  EXPECT_EQ(std::string("截图"), config.namePrefix);
  EXPECT_TRUE(config.suffix == SuffixMode::Date);
  EXPECT_EQ(std::string(""), config.lastSaveDir);
}

TEST(config_roundtrip_through_json) {
  Config config = xcap::ConfigDefaults();
  config.hotkey = "Alt+Shift+S";
  config.autoStart = true;
  config.format = SaveFormat::Jpg;
  config.hotkeyMode = HotkeyMode::LongShot;
  config.namePrefix = "工作 截图";
  config.suffix = SuffixMode::Sequence;
  config.lastSaveDir = "D:\\图片\\截图";

  const std::string json = xcap::ConfigToJson(config);
  const xcap::Result<Config> parsed = xcap::ConfigFromJson(json);
  ASSERT_TRUE(parsed.IsOk());

  const Config& back = parsed.value();
  EXPECT_EQ(config.hotkey, back.hotkey);
  EXPECT_EQ(config.autoStart, back.autoStart);
  EXPECT_TRUE(config.format == back.format);
  EXPECT_TRUE(config.hotkeyMode == back.hotkeyMode);
  EXPECT_EQ(config.namePrefix, back.namePrefix);
  EXPECT_TRUE(config.suffix == back.suffix);
  EXPECT_EQ(config.lastSaveDir, back.lastSaveDir);
}

TEST(config_invalid_format_falls_back_to_png) {
  const xcap::Result<Config> parsed = xcap::ConfigFromJson(R"({"format":"bmp"})");
  ASSERT_TRUE(parsed.IsOk());
  EXPECT_TRUE(parsed.value().format == SaveFormat::Png);
}

TEST(config_invalid_suffix_falls_back_to_date) {
  const xcap::Result<Config> parsed = xcap::ConfigFromJson(R"({"suffix":"random"})");
  ASSERT_TRUE(parsed.IsOk());
  EXPECT_TRUE(parsed.value().suffix == SuffixMode::Date);
}

TEST(config_invalid_hotkey_mode_falls_back_to_capture) {
  const xcap::Result<Config> parsed = xcap::ConfigFromJson(R"({"hotkeyMode":"video"})");
  ASSERT_TRUE(parsed.IsOk());
  EXPECT_TRUE(parsed.value().hotkeyMode == HotkeyMode::Capture);
  // 缺字段（老配置文件）同样按普通截图处理
  const xcap::Result<Config> legacy = xcap::ConfigFromJson(R"({"format":"jpg"})");
  ASSERT_TRUE(legacy.IsOk());
  EXPECT_TRUE(legacy.value().hotkeyMode == HotkeyMode::Capture);
}

TEST(config_prefix_longer_than_20_chars_is_truncated) {
  // 中文按字符计数，20 个汉字之后截断（不是按字节）
  const std::string longPrefix = "一二三四五六七八九十一二三四五六七八九十多出来的";
  const xcap::Result<Config> parsed =
      xcap::ConfigFromJson("{\"namePrefix\":\"" + longPrefix + "\"}");
  ASSERT_TRUE(parsed.IsOk());
  EXPECT_EQ(std::string("一二三四五六七八九十一二三四五六七八九十"), parsed.value().namePrefix);
}

TEST(config_prefix_with_illegal_chars_falls_back) {
  // 九个非法字符：\ / : * ? " < > |
  const char* payloads[] = {
      R"({"namePrefix":"a/b"})",        R"({"namePrefix":"a\\b"})",
      R"({"namePrefix":"a:b"})",        R"({"namePrefix":"a*b"})",
      R"({"namePrefix":"a?b"})",        R"({"namePrefix":"a\"b"})",
      R"({"namePrefix":"a<b"})",        R"({"namePrefix":"a>b"})",
      R"({"namePrefix":"a|b"})",
  };
  for (const char* json : payloads) {
    const xcap::Result<Config> parsed = xcap::ConfigFromJson(json);
    ASSERT_TRUE(parsed.IsOk());
    EXPECT_EQ(std::string("截图"), parsed.value().namePrefix);
  }
}

TEST(config_empty_prefix_falls_back) {
  const xcap::Result<Config> parsed = xcap::ConfigFromJson(R"({"namePrefix":"   "})");
  ASSERT_TRUE(parsed.IsOk());
  EXPECT_EQ(std::string("截图"), parsed.value().namePrefix);
}

TEST(config_unknown_fields_are_ignored) {
  const xcap::Result<Config> parsed =
      xcap::ConfigFromJson(R"({"format":"jpg","futureField":123,"nested":{"a":1}})");
  ASSERT_TRUE(parsed.IsOk());
  EXPECT_TRUE(parsed.value().format == SaveFormat::Jpg);
}

TEST(config_broken_json_returns_error_result) {
  const xcap::Result<Config> parsed = xcap::ConfigFromJson("{not json");
  EXPECT_TRUE(parsed.IsErr());
  EXPECT_TRUE(parsed.error() == xcap::ErrorCode::ConfigInvalid);
}

TEST(config_last_save_dir_kept) {
  const xcap::Result<Config> parsed =
      xcap::ConfigFromJson(R"({"lastSaveDir":"E:\\截图目录"})");
  ASSERT_TRUE(parsed.IsOk());
  EXPECT_EQ(std::string("E:\\截图目录"), parsed.value().lastSaveDir);
}

TEST(config_empty_hotkey_falls_back_to_default) {
  const xcap::Result<Config> parsed = xcap::ConfigFromJson(R"({"hotkey":""})");
  ASSERT_TRUE(parsed.IsOk());
  EXPECT_EQ(std::string("Ctrl+Shift+A"), parsed.value().hotkey);
}

// 设置页「恢复默认」：五项回默认，但保留上次保存目录
TEST(config_reset_to_defaults_keeps_last_save_dir) {
  xcap::Config current;
  current.hotkey = "Ctrl+Alt+S";
  current.autoStart = true;
  current.format = xcap::SaveFormat::Jpg;
  current.hotkeyMode = xcap::HotkeyMode::LongShot;
  current.namePrefix = "工作截图";
  current.suffix = xcap::SuffixMode::Sequence;
  current.lastSaveDir = "E:\\截图目录";

  const xcap::Config reset = xcap::ResetConfigToDefaults(current);
  EXPECT_EQ(std::string("Ctrl+Shift+A"), reset.hotkey);
  EXPECT_FALSE(reset.autoStart);
  EXPECT_TRUE(reset.format == xcap::SaveFormat::Png);
  EXPECT_TRUE(reset.hotkeyMode == xcap::HotkeyMode::Capture);
  EXPECT_EQ(std::string("截图"), reset.namePrefix);
  EXPECT_TRUE(reset.suffix == xcap::SuffixMode::Date);
  EXPECT_EQ(std::string("E:\\截图目录"), reset.lastSaveDir);
}
