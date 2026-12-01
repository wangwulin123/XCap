// 配置模型：设置页 5 项 + 上次保存目录（实施计划 T0.4b）
// 校验策略：非法值一律回退到默认，不让用户因为手改配置而无法启动。
#pragma once

#include <string>
#include <string_view>

#include "result.h"

namespace xcap {

enum class SaveFormat {
  Png = 0,
  Jpg = 1,
};

// 快捷键唤起状态：按热键（含启动即进遮罩）后直接进入哪种模式
enum class HotkeyMode {
  Capture = 0,   // 普通截图
  LongShot = 1,  // 长截图（选好区域直接开始拼接）
};

enum class SuffixMode {
  Date = 0,      // 截图_20260101_120000
  Sequence = 1,  // 截图_0001
};

struct Config {
  std::string hotkey = "Ctrl+Shift+A";
  bool autoStart = false;
  SaveFormat format = SaveFormat::Png;
  HotkeyMode hotkeyMode = HotkeyMode::Capture;
  std::string namePrefix = "截图";
  SuffixMode suffix = SuffixMode::Date;
  std::string lastSaveDir;  // 最近一次成功保存的目录，空表示尚未保存过
};

inline constexpr const char* kDefaultNamePrefix = "截图";
inline constexpr size_t kMaxNamePrefixChars = 20;
inline constexpr const char* kDefaultHotkey = "Ctrl+Shift+A";

Config ConfigDefaults();

// 恢复默认（设置页页脚按钮）：五项回默认，保留上次保存目录——
// 用户点「恢复默认」不该顺带忘掉刚刚存过截图的文件夹
Config ResetConfigToDefaults(const Config& current);

// 序列化为人类可读 JSON（固定键序，便于 diff）
std::string ConfigToJson(const Config& config);

// 解析并校验；JSON 语法错误返回 ConfigInvalid，其余非法字段按默认值回退
Result<Config> ConfigFromJson(std::string_view json);

// 逐字段校验（供运行时修改设置后调用）
Config ConfigSanitize(Config config);

// 前缀清洗：去首尾空白 → 含 9 个非法字符或为空则回退默认 → 超 20 字符按字符截断
std::string SanitizeNamePrefix(std::string_view prefix);

const char* SaveFormatExtension(SaveFormat format);  // "png" / "jpg"
bool ParseSaveFormat(std::string_view text, SaveFormat* out);
const char* SuffixModeName(SuffixMode mode);  // "date" / "seq"
bool ParseSuffixMode(std::string_view text, SuffixMode* out);
const char* HotkeyModeName(HotkeyMode mode);  // "capture" / "longshot"
bool ParseHotkeyMode(std::string_view text, HotkeyMode* out);

}  // namespace xcap
