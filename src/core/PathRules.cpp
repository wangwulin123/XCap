#include "PathRules.h"

#include <vector>

namespace xcap {
namespace {

bool IsDriveSeparator(char ch) { return ch == '\\' || ch == '/'; }

bool HasControlCharacter(std::string_view path) {
  for (char ch : path) {
    const unsigned char byte = static_cast<unsigned char>(ch);
    if (byte < 0x20) {
      return true;
    }
  }
  return false;
}

// 拆分路径为段，用于检测 ".." 穿越
std::vector<std::string_view> SplitSegments(std::string_view path) {
  std::vector<std::string_view> segments;
  size_t start = 0;
  for (size_t i = 0; i <= path.size(); ++i) {
    if (i == path.size() || IsDriveSeparator(path[i])) {
      if (i > start) {
        segments.push_back(path.substr(start, i - start));
      }
      start = i + 1;
    }
  }
  return segments;
}

bool ContainsParentTraversal(std::string_view path) {
  for (std::string_view segment : SplitSegments(path)) {
    if (segment == "..") {
      return true;
    }
  }
  return false;
}

bool IsDriveAbsolute(std::string_view path) {
  if (path.size() < 3) {
    return false;
  }
  const char letter = path[0];
  const bool isLetter = (letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z');
  return isLetter && path[1] == ':' && IsDriveSeparator(path[2]);
}

}  // namespace

bool IsSafeLocalAbsolutePath(std::string_view path) {
  if (path.empty() || HasControlCharacter(path)) {
    return false;
  }

  if (path.rfind("\\\\", 0) == 0 || path.rfind("//", 0) == 0) {
    // 只允许 \\?\C:\ 形式；\\?\UNC\、\\host\share 一律拒绝
    const std::string_view rest = path.substr(2);
    if (rest.rfind("?\\", 0) != 0 && rest.rfind("?/", 0) != 0) {
      return false;
    }
    const std::string_view afterPrefix = rest.substr(2);
    const std::string lower = [&afterPrefix] {
      std::string copy(afterPrefix);
      for (char& ch : copy) {
        if (ch >= 'A' && ch <= 'Z') {
          ch = static_cast<char>(ch - 'A' + 'a');
        }
      }
      return copy;
    }();
    if (lower.rfind("unc\\", 0) == 0 || lower.rfind("unc/", 0) == 0) {
      return false;
    }
    if (!IsDriveAbsolute(afterPrefix)) {
      return false;
    }
    return !ContainsParentTraversal(afterPrefix);
  }

  if (!IsDriveAbsolute(path)) {
    return false;
  }
  return !ContainsParentTraversal(path);
}

const char* DefaultScreenshotSubdirName() { return "Screenshots"; }

std::string ResolveScreenshotDir(std::string_view picturesDir,
                                 const std::function<bool(const std::string&)>& ensureDir) {
  if (!IsSafeLocalAbsolutePath(picturesDir)) {
    return std::string();
  }
  std::string base(picturesDir);
  if (!base.empty() && !IsDriveSeparator(base.back())) {
    base.push_back('\\');
  }
  const std::string target = base + DefaultScreenshotSubdirName();
  if (ensureDir && ensureDir(target)) {
    return target;
  }
  // 创建失败（只读/权限）时退回「图片」根目录，至少能保存
  return base.substr(0, base.size() - 1);
}

std::string PickSaveDirectory(std::string_view rememberedDir, std::string_view defaultDir,
                              const std::function<bool(const std::string&)>& dirExists) {
  if (IsSafeLocalAbsolutePath(rememberedDir) && (!dirExists || dirExists(std::string(rememberedDir)))) {
    return std::string(rememberedDir);
  }
  return std::string(defaultDir);
}

std::string ResolveOpenFolderTarget(std::string_view rememberedDir, std::string_view picturesDir,
                                    const std::function<bool(const std::string&)>& dirExists) {
  if (IsSafeLocalAbsolutePath(rememberedDir) && dirExists && dirExists(std::string(rememberedDir))) {
    return std::string(rememberedDir);
  }
  if (!IsSafeLocalAbsolutePath(picturesDir)) {
    return std::string();
  }
  std::string base(picturesDir);
  while (!base.empty() && IsDriveSeparator(base.back())) {
    base.pop_back();
  }
  if (base.empty()) {
    return std::string();
  }
  return base + "\\" + DefaultScreenshotSubdirName();
}

}  // namespace xcap
