// 极简 JSON：只覆盖配置文件需要的子集（对象/数组/字符串/数字/布尔/null）。
// 值语义、保序、UTF-8 透传；解析失败返回 Null 并给出错误描述，绝不抛异常。
#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace xcap {

class JsonValue {
 public:
  enum class Type { Null, Bool, Number, String, Array, Object };

  using Array = std::vector<JsonValue>;
  using Member = std::pair<std::string, JsonValue>;
  using Object = std::vector<Member>;

  JsonValue() = default;

  static JsonValue MakeNull() { return JsonValue(); }
  static JsonValue MakeBool(bool value);
  static JsonValue MakeNumber(double value);
  static JsonValue MakeString(std::string value);
  static JsonValue MakeArray();
  static JsonValue MakeObject();

  // 解析；失败时返回 Null 并写入 error（若 error 非空）
  static JsonValue Parse(std::string_view text, std::string* error = nullptr);

  std::string Dump() const;

  Type type() const { return type_; }
  bool IsNull() const { return type_ == Type::Null; }
  bool IsBool() const { return type_ == Type::Bool; }
  bool IsNumber() const { return type_ == Type::Number; }
  bool IsString() const { return type_ == Type::String; }
  bool IsArray() const { return type_ == Type::Array; }
  bool IsObject() const { return type_ == Type::Object; }

  bool AsBool() const { return type_ == Type::Bool && boolValue_; }
  double AsNumber() const { return type_ == Type::Number ? numberValue_ : 0.0; }
  int AsInt() const;
  const std::string& AsString() const;
  const Array& AsArray() const;
  Array& AsArray();
  const Object& AsObject() const;

  // 对象成员访问：不存在返回 Null（引用保持稳定，内部静态空值）
  const JsonValue& Get(std::string_view key) const;
  // 写入对象成员：已存在则覆盖，保持首次插入顺序
  void Set(std::string key, JsonValue value);
  // 数组追加
  void Push(JsonValue value);

 private:
  Type type_ = Type::Null;
  bool boolValue_ = false;
  double numberValue_ = 0.0;
  std::string stringValue_;
  Array arrayValue_;
  Object objectValue_;
};

}  // namespace xcap
