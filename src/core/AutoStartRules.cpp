#include "AutoStartRules.h"

namespace xcap {
namespace {

char LowerAscii(char ch) {
  return (ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch - 'A' + 'a') : ch;
}

bool EqualsIgnoreCase(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (size_t i = 0; i < a.size(); ++i) {
    if (LowerAscii(a[i]) != LowerAscii(b[i])) {
      return false;
    }
  }
  return true;
}

bool ContainsIgnoreCase(std::string_view text, std::string_view needle) {
  if (needle.empty() || needle.size() > text.size()) {
    return false;
  }
  for (size_t i = 0; i + needle.size() <= text.size(); ++i) {
    if (EqualsIgnoreCase(text.substr(i, needle.size()), needle)) {
      return true;
    }
  }
  return false;
}

}  // namespace

std::string BuildAutoStartCommand(std::string_view exePath) {
  if (exePath.empty()) {
    return std::string();
  }
  return std::string("\"") + std::string(exePath) + "\" " + kAutoStartMinimizedFlag;
}

bool ParseAutoStartCommand(std::string_view command, std::string* exePath) {
  if (exePath != nullptr) {
    exePath->clear();
  }
  // 去掉首尾空白
  const size_t first = command.find_first_not_of(" \t");
  if (first == std::string_view::npos) {
    return false;
  }
  const size_t last = command.find_last_not_of(" \t");
  command = command.substr(first, last - first + 1);

  std::string_view path;
  if (command.front() == '"') {
    const size_t close = command.find('"', 1);
    if (close == std::string_view::npos) {
      return false;  // 引号没闭合：宁可当作无记录
    }
    path = command.substr(1, close - 1);
  } else {
    const size_t space = command.find(' ');
    path = space == std::string_view::npos ? command : command.substr(0, space);
  }
  if (path.empty()) {
    return false;
  }
  // 不带引号时第一个 token 是 "--minimized" 这类参数：说明根本没有可执行文件
  if (path.size() >= 2 && path[0] == '-' && path[1] == '-') {
    return false;
  }
  if (exePath != nullptr) {
    *exePath = std::string(path);
  }
  return true;
}

bool AutoStartCommandHasMinimizedFlag(std::string_view command) {
  return ContainsIgnoreCase(command, kAutoStartMinimizedFlag);
}

bool AutoStartCommandMatches(std::string_view command, std::string_view exePath) {
  std::string parsed;
  if (!ParseAutoStartCommand(command, &parsed)) {
    return false;
  }
  return EqualsIgnoreCase(parsed, exePath) && AutoStartCommandHasMinimizedFlag(command);
}

}  // namespace xcap
