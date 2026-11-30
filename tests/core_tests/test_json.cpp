#include "TestRunner.h"
#include "Json.h"

#include <string>

using xcap::JsonValue;

TEST(json_roundtrip_object) {
  JsonValue root = JsonValue::MakeObject();
  root.Set("hotkey", JsonValue::MakeString("Ctrl+Shift+A"));
  root.Set("autoStart", JsonValue::MakeBool(true));
  root.Set("format", JsonValue::MakeString("png"));
  root.Set("lastSaveDir", JsonValue::MakeString("C:\\Users\\wangwulin\\Pictures\\Screenshots"));

  std::string error;
  const JsonValue parsed = JsonValue::Parse(root.Dump(), &error);
  EXPECT_TRUE(error.empty());

  EXPECT_EQ(std::string("Ctrl+Shift+A"), parsed.Get("hotkey").AsString());
  EXPECT_TRUE(parsed.Get("autoStart").AsBool());
  EXPECT_EQ(std::string("png"), parsed.Get("format").AsString());
  EXPECT_EQ(std::string("C:\\Users\\wangwulin\\Pictures\\Screenshots"),
            parsed.Get("lastSaveDir").AsString());
}

TEST(json_handles_chinese_and_escapes) {
  JsonValue root = JsonValue::MakeObject();
  root.Set("prefix", JsonValue::MakeString("截图 \"特别\" 版"));
  root.Set("tab", JsonValue::MakeString("a\tb"));

  std::string error;
  const JsonValue parsed = JsonValue::Parse(root.Dump(), &error);
  EXPECT_TRUE(error.empty());
  EXPECT_EQ(std::string("截图 \"特别\" 版"), parsed.Get("prefix").AsString());
  EXPECT_EQ(std::string("a\tb"), parsed.Get("tab").AsString());
}

TEST(json_parses_nested_arrays_and_objects) {
  const std::string text = R"({"list":[1,2,3],"deep":{"name":"x","on":false}})";
  std::string error;
  const JsonValue root = JsonValue::Parse(text, &error);
  EXPECT_TRUE(error.empty());
  ASSERT_TRUE(root.IsObject());
  EXPECT_EQ(3u, (unsigned)root.Get("list").AsArray().size());
  EXPECT_EQ(3.0, root.Get("list").AsArray()[2].AsNumber());
  EXPECT_EQ(std::string("x"), root.Get("deep").Get("name").AsString());
  EXPECT_FALSE(root.Get("deep").Get("on").AsBool());
}

TEST(json_invalid_input_reports_error_without_crash) {
  const char* bad[] = {
      "",                    // 空
      "{",                   // 未闭合对象
      "{\"a\":1,}",          // 多余逗号
      "{\"a\" 1}",           // 缺冒号
      "[1,2",                // 未闭合数组
      "nonsense",            // 非 JSON
      "{\"a\":\"unclosed}",  // 字符串未闭合
  };
  for (const char* text : bad) {
    std::string error;
    const JsonValue value = JsonValue::Parse(text, &error);
    EXPECT_TRUE(value.IsNull());
    EXPECT_FALSE(error.empty());
  }
}

TEST(json_missing_key_returns_null) {
  std::string error;
  const JsonValue root = JsonValue::Parse(R"({"a":1})", &error);
  EXPECT_TRUE(root.Get("missing").IsNull());
  EXPECT_EQ(std::string(""), root.Get("missing").AsString());
}

TEST(json_integer_formatting) {
  // 整数值不能输出成 2.000000，配置文件要人手可读
  JsonValue root = JsonValue::MakeObject();
  root.Set("segment", JsonValue::MakeNumber(2));
  const std::string dumped = root.Dump();
  EXPECT_TRUE(dumped.find("2") != std::string::npos);
  EXPECT_TRUE(dumped.find("2.0") == std::string::npos);
}

TEST(json_unicode_escape_decoding) {
  std::string error;
  const JsonValue root = JsonValue::Parse(R"({"k":"\u622a\u56fe"})", &error);
  EXPECT_TRUE(error.empty());
  EXPECT_EQ(std::string("截图"), root.Get("k").AsString());
}
