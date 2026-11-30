#include "LogFile.h"

#include <cstdio>

namespace xcap {
namespace {

std::string Pad(int value, int width) {
  char buffer[16] = {};
  std::snprintf(buffer, sizeof(buffer), "%0*d", width, value);
  return std::string(buffer);
}

}  // namespace

std::string MakeLogFileName(const DateTime& now, uint32_t processId) {
  std::string name = "xcap-";
  name += Pad(now.year, 4);
  name += Pad(now.month, 2);
  name += Pad(now.day, 2);
  name += '-';
  name += Pad(now.hour, 2);
  name += Pad(now.minute, 2);
  name += Pad(now.second, 2);
  name += "-p";
  name += std::to_string(processId);
  name += ".log";
  return name;
}

}  // namespace xcap
