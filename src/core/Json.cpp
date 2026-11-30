#include "Json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace xcap {
namespace {

const JsonValue& NullValue() {
  static const JsonValue kNull;
  return kNull;
}

void AppendUtf8(std::string& out, unsigned int codePoint) {
  if (codePoint <= 0x7F) {
    out.push_back(static_cast<char>(codePoint));
  } else if (codePoint <= 0x7FF) {
    out.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
    out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
  } else if (codePoint <= 0xFFFF) {
    out.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
    out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
    out.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
  }
}

void DumpString(std::string& out, const std::string& text) {
  out.push_back('"');
  for (char ch : text) {
    const unsigned char byte = static_cast<unsigned char>(ch);
    switch (ch) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (byte < 0x20) {
          char buffer[8] = {};
          std::snprintf(buffer, sizeof(buffer), "\\u%04X", byte);
          out += buffer;
        } else {
          out.push_back(ch);
        }
        break;
    }
  }
  out.push_back('"');
}

void DumpValue(std::string& out, const JsonValue& value, int indent) {
  const std::string pad(static_cast<size_t>(indent) * 2, ' ');
  const std::string padInner(static_cast<size_t>(indent + 1) * 2, ' ');
  switch (value.type()) {
    case JsonValue::Type::Null:
      out += "null";
      break;
    case JsonValue::Type::Bool:
      out += value.AsBool() ? "true" : "false";
      break;
    case JsonValue::Type::Number: {
      const double number = value.AsNumber();
      if (number == static_cast<double>(static_cast<long long>(number)) &&
          std::fabs(number) < 1e15) {
        out += std::to_string(static_cast<long long>(number));
      } else {
        char buffer[40] = {};
        std::snprintf(buffer, sizeof(buffer), "%.6g", number);
        out += buffer;
      }
      break;
    }
    case JsonValue::Type::String:
      DumpString(out, value.AsString());
      break;
    case JsonValue::Type::Array: {
      const auto& items = value.AsArray();
      if (items.empty()) {
        out += "[]";
        break;
      }
      out += "[\n";
      for (size_t i = 0; i < items.size(); ++i) {
        out += padInner;
        DumpValue(out, items[i], indent + 1);
        if (i + 1 < items.size()) {
          out += ',';
        }
        out += '\n';
      }
      out += pad;
      out += ']';
      break;
    }
    case JsonValue::Type::Object: {
      const auto& members = value.AsObject();
      if (members.empty()) {
        out += "{}";
        break;
      }
      out += "{\n";
      for (size_t i = 0; i < members.size(); ++i) {
        out += padInner;
        DumpString(out, members[i].first);
        out += ": ";
        DumpValue(out, members[i].second, indent + 1);
        if (i + 1 < members.size()) {
          out += ',';
        }
        out += '\n';
      }
      out += pad;
      out += '}';
      break;
    }
  }
}

class Parser {
 public:
  Parser(std::string_view text, std::string* error) : text_(text), error_(error) {}

  JsonValue ParseDocument() {
    SkipWhitespace();
    JsonValue value = ParseValue(0);
    if (failed_) {
      return JsonValue();
    }
    SkipWhitespace();
    if (pos_ != text_.size()) {
      Fail("末尾存在多余内容");
      return JsonValue();
    }
    return value;
  }

 private:
  static constexpr int kMaxDepth = 32;

  void Fail(const char* message) {
    if (!failed_) {
      failed_ = true;
      if (error_ != nullptr) {
        *error_ = std::string(message) + "（位置 " + std::to_string(pos_) + "）";
      }
    }
  }

  bool Eof() const { return pos_ >= text_.size(); }
  char Peek() const { return text_[pos_]; }

  void SkipWhitespace() {
    while (!Eof()) {
      const char ch = Peek();
      if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') {
        ++pos_;
      } else {
        break;
      }
    }
  }

  JsonValue ParseValue(int depth) {
    if (depth > kMaxDepth) {
      Fail("嵌套层数过深");
      return JsonValue();
    }
    SkipWhitespace();
    if (Eof()) {
      Fail("内容不完整");
      return JsonValue();
    }
    switch (Peek()) {
      case '{':
        return ParseObject(depth);
      case '[':
        return ParseArray(depth);
      case '"': {
        std::string text;
        if (!ParseString(&text)) {
          return JsonValue();
        }
        return JsonValue::MakeString(std::move(text));
      }
      case 't':
        return ParseLiteral("true", JsonValue::MakeBool(true));
      case 'f':
        return ParseLiteral("false", JsonValue::MakeBool(false));
      case 'n':
        return ParseLiteral("null", JsonValue::MakeNull());
      default:
        return ParseNumber();
    }
  }

  JsonValue ParseLiteral(std::string_view literal, JsonValue value) {
    if (text_.compare(pos_, literal.size(), literal) == 0) {
      pos_ += literal.size();
      return value;
    }
    Fail("无法识别的字面量");
    return JsonValue();
  }

  JsonValue ParseObject(int depth) {
    ++pos_;  // '{'
    JsonValue object = JsonValue::MakeObject();
    SkipWhitespace();
    if (!Eof() && Peek() == '}') {
      ++pos_;
      return object;
    }
    while (true) {
      SkipWhitespace();
      if (Eof() || Peek() != '"') {
        Fail("对象缺少键名");
        return JsonValue();
      }
      std::string key;
      if (!ParseString(&key)) {
        return JsonValue();
      }
      SkipWhitespace();
      if (Eof() || Peek() != ':') {
        Fail("键名后缺少冒号");
        return JsonValue();
      }
      ++pos_;
      JsonValue member = ParseValue(depth + 1);
      if (failed_) {
        return JsonValue();
      }
      object.Set(std::move(key), std::move(member));
      SkipWhitespace();
      if (Eof()) {
        Fail("对象未闭合");
        return JsonValue();
      }
      if (Peek() == ',') {
        ++pos_;
        continue;
      }
      if (Peek() == '}') {
        ++pos_;
        return object;
      }
      Fail("对象中存在非法字符");
      return JsonValue();
    }
  }

  JsonValue ParseArray(int depth) {
    ++pos_;  // '['
    JsonValue array = JsonValue::MakeArray();
    SkipWhitespace();
    if (!Eof() && Peek() == ']') {
      ++pos_;
      return array;
    }
    while (true) {
      JsonValue item = ParseValue(depth + 1);
      if (failed_) {
        return JsonValue();
      }
      array.Push(std::move(item));
      SkipWhitespace();
      if (Eof()) {
        Fail("数组未闭合");
        return JsonValue();
      }
      if (Peek() == ',') {
        ++pos_;
        continue;
      }
      if (Peek() == ']') {
        ++pos_;
        return array;
      }
      Fail("数组中存在非法字符");
      return JsonValue();
    }
  }

  bool ParseString(std::string* out) {
    ++pos_;  // '"'
    out->clear();
    while (!Eof()) {
      const char ch = Peek();
      if (ch == '"') {
        ++pos_;
        return true;
      }
      if (ch == '\\') {
        ++pos_;
        if (Eof()) {
          break;
        }
        const char escape = Peek();
        ++pos_;
        switch (escape) {
          case '"':
            out->push_back('"');
            break;
          case '\\':
            out->push_back('\\');
            break;
          case '/':
            out->push_back('/');
            break;
          case 'b':
            out->push_back('\b');
            break;
          case 'f':
            out->push_back('\f');
            break;
          case 'n':
            out->push_back('\n');
            break;
          case 'r':
            out->push_back('\r');
            break;
          case 't':
            out->push_back('\t');
            break;
          case 'u': {
            unsigned int code = 0;
            if (!ParseHex4(&code)) {
              Fail("\\u 转义不完整");
              return false;
            }
            // 代理对：高代理 + 低代理合并为一个码点
            if (code >= 0xD800 && code <= 0xDBFF && text_.compare(pos_, 2, "\\u") == 0) {
              pos_ += 2;
              unsigned int low = 0;
              if (!ParseHex4(&low)) {
                Fail("\\u 代理对不完整");
                return false;
              }
              if (low >= 0xDC00 && low <= 0xDFFF) {
                code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
              } else {
                AppendUtf8(*out, code);
                code = low;
              }
            }
            AppendUtf8(*out, code);
            break;
          }
          default:
            Fail("非法转义字符");
            return false;
        }
        continue;
      }
      if (static_cast<unsigned char>(ch) < 0x20) {
        Fail("字符串中存在未转义控制字符");
        return false;
      }
      out->push_back(ch);
      ++pos_;
    }
    Fail("字符串未闭合");
    return false;
  }

  bool ParseHex4(unsigned int* out) {
    if (pos_ + 4 > text_.size()) {
      return false;
    }
    unsigned int value = 0;
    for (int i = 0; i < 4; ++i) {
      const char ch = text_[pos_ + static_cast<size_t>(i)];
      unsigned int digit = 0;
      if (ch >= '0' && ch <= '9') {
        digit = static_cast<unsigned int>(ch - '0');
      } else if (ch >= 'a' && ch <= 'f') {
        digit = static_cast<unsigned int>(ch - 'a') + 10;
      } else if (ch >= 'A' && ch <= 'F') {
        digit = static_cast<unsigned int>(ch - 'A') + 10;
      } else {
        return false;
      }
      value = value * 16 + digit;
    }
    pos_ += 4;
    *out = value;
    return true;
  }

  JsonValue ParseNumber() {
    const size_t start = pos_;
    if (!Eof() && (Peek() == '-' || Peek() == '+')) {
      ++pos_;
    }
    bool sawDigit = false;
    while (!Eof() && Peek() >= '0' && Peek() <= '9') {
      ++pos_;
      sawDigit = true;
    }
    if (!Eof() && Peek() == '.') {
      ++pos_;
      while (!Eof() && Peek() >= '0' && Peek() <= '9') {
        ++pos_;
        sawDigit = true;
      }
    }
    if (!Eof() && (Peek() == 'e' || Peek() == 'E')) {
      ++pos_;
      if (!Eof() && (Peek() == '-' || Peek() == '+')) {
        ++pos_;
      }
      while (!Eof() && Peek() >= '0' && Peek() <= '9') {
        ++pos_;
      }
    }
    if (!sawDigit) {
      Fail("无法识别的值");
      return JsonValue();
    }
    const std::string token(text_.substr(start, pos_ - start));
    return JsonValue::MakeNumber(std::strtod(token.c_str(), nullptr));
  }

  std::string_view text_;
  std::string* error_ = nullptr;
  size_t pos_ = 0;
  bool failed_ = false;
};

}  // namespace

JsonValue JsonValue::MakeBool(bool value) {
  JsonValue json;
  json.type_ = Type::Bool;
  json.boolValue_ = value;
  return json;
}

JsonValue JsonValue::MakeNumber(double value) {
  JsonValue json;
  json.type_ = Type::Number;
  json.numberValue_ = value;
  return json;
}

JsonValue JsonValue::MakeString(std::string value) {
  JsonValue json;
  json.type_ = Type::String;
  json.stringValue_ = std::move(value);
  return json;
}

JsonValue JsonValue::MakeArray() {
  JsonValue json;
  json.type_ = Type::Array;
  return json;
}

JsonValue JsonValue::MakeObject() {
  JsonValue json;
  json.type_ = Type::Object;
  return json;
}

JsonValue JsonValue::Parse(std::string_view text, std::string* error) {
  if (error != nullptr) {
    error->clear();
  }
  Parser parser(text, error);
  return parser.ParseDocument();
}

std::string JsonValue::Dump() const {
  std::string out;
  DumpValue(out, *this, 0);
  return out;
}

int JsonValue::AsInt() const {
  if (type_ != Type::Number) {
    return 0;
  }
  return static_cast<int>(numberValue_ < 0 ? numberValue_ - 0.5 : numberValue_ + 0.5);
}

const std::string& JsonValue::AsString() const {
  static const std::string kEmpty;
  return type_ == Type::String ? stringValue_ : kEmpty;
}

const JsonValue::Array& JsonValue::AsArray() const {
  static const Array kEmpty;
  return type_ == Type::Array ? arrayValue_ : kEmpty;
}

JsonValue::Array& JsonValue::AsArray() { return arrayValue_; }

const JsonValue::Object& JsonValue::AsObject() const {
  static const Object kEmpty;
  return type_ == Type::Object ? objectValue_ : kEmpty;
}

const JsonValue& JsonValue::Get(std::string_view key) const {
  if (type_ == Type::Object) {
    for (const Member& member : objectValue_) {
      if (member.first == key) {
        return member.second;
      }
    }
  }
  return NullValue();
}

void JsonValue::Set(std::string key, JsonValue value) {
  if (type_ != Type::Object) {
    type_ = Type::Object;
    objectValue_.clear();
  }
  for (Member& member : objectValue_) {
    if (member.first == key) {
      member.second = std::move(value);
      return;
    }
  }
  objectValue_.emplace_back(std::move(key), std::move(value));
}

void JsonValue::Push(JsonValue value) {
  if (type_ != Type::Array) {
    type_ = Type::Array;
    arrayValue_.clear();
  }
  arrayValue_.push_back(std::move(value));
}

}  // namespace xcap
