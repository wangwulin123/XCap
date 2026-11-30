#include "FileNameGenerator.h"

#include <cctype>
#include <cstdio>

namespace xcap {
namespace {

std::string LowerAscii(std::string_view text) {
  std::string out(text);
  for (char& ch : out) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return out;
}

// 判断 name 是否为「prefix_数字.ext」中的某一条，返回其数字；不匹配返回 -1
int ParseSequenceOf(const std::string& name, const std::string& prefixLower, const std::string& extLower) {
  const std::string lower = LowerAscii(name);
  const std::string head = prefixLower + "_";
  const std::string tail = "." + extLower;
  if (lower.size() <= head.size() + tail.size() || lower.compare(0, head.size(), head) != 0 ||
      lower.compare(lower.size() - tail.size(), tail.size(), tail) != 0) {
    return -1;
  }
  const std::string digits =
      lower.substr(head.size(), lower.size() - head.size() - tail.size());
  if (digits.empty()) {
    return -1;
  }
  int value = 0;
  for (char ch : digits) {
    if (ch < '0' || ch > '9') {
      return -1;
    }
    value = value * 10 + (ch - '0');
    if (value > 9999) {
      return -1;
    }
  }
  return value <= 0 ? -1 : value;
}

}  // namespace

std::string FormatDateSuffix(const DateTime& time) {
  char buffer[32] = {};
  std::snprintf(buffer, sizeof(buffer), "%04d%02d%02d_%02d%02d%02d", time.year, time.month, time.day,
                time.hour, time.minute, time.second);
  return std::string(buffer);
}

std::string MakeDateFileName(std::string_view prefix, const DateTime& time, SaveFormat format) {
  const std::string clean = SanitizeNamePrefix(prefix);
  return clean + "_" + FormatDateSuffix(time) + "." + SaveFormatExtension(format);
}

std::string FormatSequenceSuffix(int number) {
  char buffer[16] = {};
  std::snprintf(buffer, sizeof(buffer), "%04d", number);
  return std::string(buffer);
}

std::string MakeSequenceFileName(std::string_view prefix, int number, SaveFormat format) {
  const std::string clean = SanitizeNamePrefix(prefix);
  return clean + "_" + FormatSequenceSuffix(number) + "." + SaveFormatExtension(format);
}

int NextSequenceNumber(const std::vector<std::string>& existingNames, std::string_view prefix,
                       SaveFormat format) {
  const std::string prefixLower = LowerAscii(SanitizeNamePrefix(prefix));
  const std::string extLower = SaveFormatExtension(format);
  int maxUsed = 0;
  for (const std::string& name : existingNames) {
    const int value = ParseSequenceOf(name, prefixLower, extLower);
    if (value > maxUsed) {
      maxUsed = value;
    }
  }
  if (maxUsed >= 9999) {
    return 0;  // 序号用尽，调用方回退日期命名
  }
  return maxUsed + 1;
}

}  // namespace xcap
