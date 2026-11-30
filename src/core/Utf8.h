// UTF-8 字符串工具：按"字符"（码点）计数与截断，按"字节"截断会把中文切坏。
#pragma once

#include <string>
#include <string_view>

namespace xcap {

inline size_t Utf8CharCount(std::string_view text) {
  size_t count = 0;
  for (unsigned char ch : text) {
    if ((ch & 0xC0) != 0x80) {  // 非续字节即一个字符的开始
      ++count;
    }
  }
  return count;
}

inline size_t Utf8ByteOffsetOfChar(std::string_view text, size_t charIndex) {
  size_t count = 0;
  for (size_t i = 0; i < text.size(); ++i) {
    if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) {
      if (count == charIndex) {
        return i;
      }
      ++count;
    }
  }
  return text.size();
}

inline std::string Utf8Truncate(std::string_view text, size_t maxChars) {
  if (Utf8CharCount(text) <= maxChars) {
    return std::string(text);
  }
  return std::string(text.substr(0, Utf8ByteOffsetOfChar(text, maxChars)));
}

// 去掉首尾空白（含全角空格），不改动中间内容
inline std::string TrimAsciiSpace(std::string_view text) {
  auto isSpace = [](char ch) { return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n'; };
  size_t begin = 0;
  size_t end = text.size();
  while (begin < end && isSpace(text[begin])) {
    ++begin;
  }
  while (end > begin && isSpace(text[end - 1])) {
    --end;
  }
  return std::string(text.substr(begin, end - begin));
}

}  // namespace xcap
