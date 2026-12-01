#include "ConfigModel.h"

#include "Json.h"
#include "Utf8.h"

namespace xcap {
namespace {

constexpr const char* kIllegalPrefixChars = "\\/:*?\"<>|";

bool ContainsIllegalPrefixChar(std::string_view text) {
  for (char ch : text) {
    for (const char* illegal = kIllegalPrefixChars; *illegal != '\0'; ++illegal) {
      if (ch == *illegal) {
        return true;
      }
    }
  }
  return false;
}

bool IsBlank(std::string_view text) {
  for (char ch : text) {
    if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') {
      return false;
    }
  }
  return true;
}

}  // namespace

Config ConfigDefaults() { return Config{}; }

Config ResetConfigToDefaults(const Config& current) {
  Config defaults = ConfigDefaults();
  defaults.lastSaveDir = current.lastSaveDir;
  return defaults;
}

std::string ConfigToJson(const Config& config) {
  JsonValue root = JsonValue::MakeObject();
  root.Set("hotkey", JsonValue::MakeString(config.hotkey));
  root.Set("autoStart", JsonValue::MakeBool(config.autoStart));
  root.Set("format", JsonValue::MakeString(SaveFormatExtension(config.format)));
  root.Set("hotkeyMode", JsonValue::MakeString(HotkeyModeName(config.hotkeyMode)));
  root.Set("namePrefix", JsonValue::MakeString(config.namePrefix));
  root.Set("suffix", JsonValue::MakeString(SuffixModeName(config.suffix)));
  root.Set("lastSaveDir", JsonValue::MakeString(config.lastSaveDir));
  return root.Dump() + "\n";
}

Result<Config> ConfigFromJson(std::string_view json) {
  std::string error;
  const JsonValue root = JsonValue::Parse(json, &error);
  if (!error.empty() || !root.IsObject()) {
    return Err<Config>(ErrorCode::ConfigInvalid);
  }

  Config config = ConfigDefaults();
  // 未知字段直接忽略（向前兼容）
  const JsonValue& hotkey = root.Get("hotkey");
  if (hotkey.IsString() && !IsBlank(hotkey.AsString())) {
    config.hotkey = hotkey.AsString();
  }

  const JsonValue& autoStart = root.Get("autoStart");
  if (autoStart.IsBool()) {
    config.autoStart = autoStart.AsBool();
  }

  SaveFormat format = SaveFormat::Png;
  if (ParseSaveFormat(root.Get("format").AsString(), &format)) {
    config.format = format;
  }

  HotkeyMode hotkeyMode = HotkeyMode::Capture;
  if (ParseHotkeyMode(root.Get("hotkeyMode").AsString(), &hotkeyMode)) {
    config.hotkeyMode = hotkeyMode;
  }

  SuffixMode suffix = SuffixMode::Date;
  if (ParseSuffixMode(root.Get("suffix").AsString(), &suffix)) {
    config.suffix = suffix;
  }

  if (root.Get("namePrefix").IsString()) {
    config.namePrefix = SanitizeNamePrefix(root.Get("namePrefix").AsString());
  }

  if (root.Get("lastSaveDir").IsString()) {
    config.lastSaveDir = root.Get("lastSaveDir").AsString();
  }

  return Ok(config);
}

Config ConfigSanitize(Config config) {
  if (IsBlank(config.hotkey)) {
    config.hotkey = kDefaultHotkey;
  }
  config.namePrefix = SanitizeNamePrefix(config.namePrefix);
  return config;
}

std::string SanitizeNamePrefix(std::string_view prefix) {
  const std::string trimmed = TrimAsciiSpace(prefix);
  if (trimmed.empty() || ContainsIllegalPrefixChar(trimmed)) {
    return kDefaultNamePrefix;
  }
  return Utf8Truncate(trimmed, kMaxNamePrefixChars);
}

const char* SaveFormatExtension(SaveFormat format) {
  return format == SaveFormat::Jpg ? "jpg" : "png";
}

bool ParseSaveFormat(std::string_view text, SaveFormat* out) {
  if (text == "png" || text == "PNG") {
    *out = SaveFormat::Png;
    return true;
  }
  if (text == "jpg" || text == "jpeg" || text == "JPG" || text == "JPEG") {
    *out = SaveFormat::Jpg;
    return true;
  }
  return false;
}

const char* SuffixModeName(SuffixMode mode) { return mode == SuffixMode::Sequence ? "seq" : "date"; }

const char* HotkeyModeName(HotkeyMode mode) {
  return mode == HotkeyMode::LongShot ? "longshot" : "capture";
}

bool ParseHotkeyMode(std::string_view text, HotkeyMode* out) {
  if (text == "capture") {
    *out = HotkeyMode::Capture;
    return true;
  }
  if (text == "longshot") {
    *out = HotkeyMode::LongShot;
    return true;
  }
  return false;
}

bool ParseSuffixMode(std::string_view text, SuffixMode* out) {
  if (text == "date") {
    *out = SuffixMode::Date;
    return true;
  }
  if (text == "seq" || text == "sequence") {
    *out = SuffixMode::Sequence;
    return true;
  }
  return false;
}

}  // namespace xcap
