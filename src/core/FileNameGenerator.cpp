#include "FileNameGenerator.h"

#include <cstdio>

namespace xcap {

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

}  // namespace xcap
