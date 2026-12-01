#include "output/SaveService.h"

#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <algorithm>
#include <string>

#include "PathRules.h"
#include "infra/ConfigStoreWin.h"
#include "infra/Log.h"
#include "infra/PathsWin.h"
#include "output/ImageCodecWic.h"

using Microsoft::WRL::ComPtr;

namespace xcap {
namespace {

// 截图存档用 0.9：肉眼看不出压缩痕迹，体积又比 1.0 小一半
constexpr int kDefaultJpegQuality = 90;

// RAII：声明在函数最前面，保证比所有 COM 智能指针更晚销毁，
// 避免"COM 对象还活着就 CoUninitialize"导致访问冲突。
class ComScope {
 public:
  ComScope() {
    const HRESULT result = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    initialized_ = SUCCEEDED(result) || result == S_FALSE;
  }
  ~ComScope() {
    if (initialized_) {
      ::CoUninitialize();
    }
  }
  ComScope(const ComScope&) = delete;
  ComScope& operator=(const ComScope&) = delete;

 private:
  bool initialized_ = false;
};

std::string WideToUtf8(const std::wstring& text) {
  if (text.empty()) {
    return std::string();
  }
  const int size = ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
  if (size <= 0) {
    return std::string();
  }
  std::string out(static_cast<size_t>(size), '\0');
  ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
  return out;
}

std::wstring Utf8ToWide(const std::string& text) {
  if (text.empty()) {
    return std::wstring();
  }
  const int size = ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0);
  if (size <= 0) {
    return std::wstring();
  }
  std::wstring out(static_cast<size_t>(size), L'\0');
  ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
  return out;
}

bool DirectoryExistsUtf8(const std::string& dir) {
  if (dir.empty()) {
    return false;
  }
  const DWORD attributes = ::GetFileAttributesW(Utf8ToWide(dir).c_str());
  return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

// 图片目录\Screenshots；图片目录非法时返回空串（与 PathRules 的默认目录口径一致）
std::string DefaultScreenshotDir(const std::string& picturesDir) {
  if (!IsSafeLocalAbsolutePath(picturesDir)) {
    return std::string();
  }
  std::string base = picturesDir;
  while (!base.empty() && (base.back() == '\\' || base.back() == '/')) {
    base.pop_back();
  }
  if (base.empty()) {
    return std::string();
  }
  return base + "\\" + DefaultScreenshotSubdirName();
}

std::wstring LowerAscii(std::wstring_view text) {
  std::wstring out(text);
  for (wchar_t& ch : out) {
    if (ch >= L'A' && ch <= L'Z') {
      ch = static_cast<wchar_t>(ch - L'A' + L'a');
    }
  }
  return out;
}

// 取扩展名（含点）；目录名里的点、开头就是点的隐藏文件都不算扩展名
std::wstring_view ExtensionOf(std::wstring_view path) {
  const size_t dot = path.find_last_of(L'.');
  if (dot == std::wstring_view::npos || dot == 0) {
    return std::wstring_view();
  }
  const size_t slash = path.find_last_of(L"\\/");
  if (slash != std::wstring_view::npos && dot < slash) {
    return std::wstring_view();
  }
  return path.substr(dot);
}

// 只认截图相关的扩展名：其它扩展名视为用户显式选择，不去覆盖
bool IsScreenshotExtension(std::wstring_view extensionLower) {
  return extensionLower == L".png" || extensionLower == L".jpg" || extensionLower == L".jpeg";
}

bool WriteFileBytes(const std::wstring& path, const std::vector<uint8_t>& bytes) {
  HANDLE handle = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    return false;
  }
  size_t offset = 0;
  bool ok = true;
  while (offset < bytes.size()) {
    const DWORD chunk =
        static_cast<DWORD>(std::min<size_t>(bytes.size() - offset, static_cast<size_t>(1) << 20));
    DWORD written = 0;
    if (!::WriteFile(handle, bytes.data() + offset, chunk, &written, nullptr) || written == 0) {
      ok = false;
      break;
    }
    offset += written;
  }
  if (ok) {
    // 落盘后再改名，否则断电时可能换上一个空壳文件
    ok = ::FlushFileBuffers(handle) != 0;
  }
  ::CloseHandle(handle);
  return ok && offset == bytes.size();
}

}  // namespace

std::string ResolveSaveDirectory(const std::string& lastSaveDir, const std::string& picturesDir,
                                 const DirectoryExistsFn& dirExists) {
  const std::string fallback = DefaultScreenshotDir(picturesDir);
  if (lastSaveDir.empty() || !IsSafeLocalAbsolutePath(lastSaveDir)) {
    return fallback;
  }
  // 记忆目录可能已被用户删除或改名：预填一个不存在的目录会让对话框直接报错
  if (dirExists && !dirExists(lastSaveDir)) {
    return fallback;
  }
  return lastSaveDir;
}

std::string MakeDefaultSaveFileName(const Config& config, const DateTime& now,
                                    const std::vector<std::string>& existingNames) {
  if (config.suffix == SuffixMode::Sequence) {
    const int next = NextSequenceNumber(existingNames, config.namePrefix, config.format);
    if (next > 0) {  // 0 表示序号已用尽，回退日期命名
      return MakeSequenceFileName(config.namePrefix, next, config.format);
    }
  }
  return MakeDateFileName(config.namePrefix, now, config.format);
}

std::string ResolveInitialSaveDirectory(const Config& config) {
  const std::string pictures = WideToUtf8(PicturesKnownFolderOrFallback());
  std::string dir =
      ResolveSaveDirectory(config.lastSaveDir, pictures, &DirectoryExistsUtf8);
  if (dir.empty()) {
    return dir;
  }
  // 默认目录首次保存前并不存在，这里补建；建不出来（只读/权限）就退回「图片」根目录
  if (!EnsureDirectoryExists(Utf8ToWide(dir))) {
    const std::string picturesFallback = WideToUtf8(PicturesKnownFolderOrFallback());
    dir = DirectoryExistsUtf8(picturesFallback) ? picturesFallback : std::string();
  }
  return dir;
}

std::vector<std::string> ListFileNamesUtf8(const std::wstring& directory) {
  std::vector<std::string> names;
  if (directory.empty()) {
    return names;
  }
  WIN32_FIND_DATAW data{};
  HANDLE handle = ::FindFirstFileW((directory + L"\\*").c_str(), &data);
  if (handle == INVALID_HANDLE_VALUE) {
    return names;  // 目录不可读按空目录处理：序号从 0001 重新开始，不阻断保存
  }
  do {
    if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
      names.push_back(WideToUtf8(data.cFileName));
    }
  } while (::FindNextFileW(handle, &data));
  ::FindClose(handle);
  return names;
}

std::wstring EnsureExtension(const std::wstring& path, SaveFormat format) {
  const std::wstring target = Utf8ToWide(SaveFormatExtension(format));  // "png" / "jpg"
  const std::wstring_view extension = ExtensionOf(path);
  if (extension.empty()) {
    return path + L"." + target;
  }
  const std::wstring lower = LowerAscii(extension);
  if (lower == L"." + target) {
    return path;  // 已经一致（保留用户写的大小写）
  }
  if (!IsScreenshotExtension(lower)) {
    return path;
  }
  return path.substr(0, path.size() - extension.size()) + L"." + target;
}

Result<SaveDialogResult> ShowSaveDialog(const SaveDialogOptions& options) {
  // 测试注入优先：模态对话框会把测试进程挂住，所以必须在创建任何窗口之前返回
  if (options.simulateCancelForTest) {
    return Err<SaveDialogResult>(ErrorCode::SaveCanceled);
  }
  if (!options.presetPathForTest.empty()) {
    SaveDialogResult injected;
    injected.format = options.format;
    injected.path = EnsureExtension(options.presetPathForTest, options.format);
    return Ok(std::move(injected));
  }

  ComScope com;
  ComPtr<IFileSaveDialog> dialog;
  HRESULT hr = ::CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&dialog));
  if (FAILED(hr) || !dialog) {
    SPDLOG_ERROR("另存为对话框创建失败 hr=0x{:08X}", static_cast<unsigned>(hr));
    return Err<SaveDialogResult>(ErrorCode::SaveFailed);
  }

  constexpr UINT kFilterCount = 2;
  const COMDLG_FILTERSPEC filters[kFilterCount] = {
      {L"PNG 图片", L"*.png"},
      {L"JPEG 图片", L"*.jpg;*.jpeg"},
  };
  const UINT filterIndex = options.format == SaveFormat::Jpg ? 2u : 1u;
  dialog->SetFileTypes(kFilterCount, filters);
  dialog->SetFileTypeIndex(filterIndex);
  const std::wstring extension = Utf8ToWide(SaveFormatExtension(options.format));
  dialog->SetDefaultExtension(extension.c_str());
  if (!options.defaultFileName.empty()) {
    // 预填名按当前类型规整一次：否则列表里选 JPG、文件名却还是 .png
    dialog->SetFileName(EnsureExtension(options.defaultFileName, options.format).c_str());
  }
  if (!options.initialDirectory.empty()) {
    ComPtr<IShellItem> folder;
    if (SUCCEEDED(::SHCreateItemFromParsingName(options.initialDirectory.c_str(), nullptr,
                                                IID_PPV_ARGS(&folder)))) {
      dialog->SetFolder(folder.Get());
    }
  }
  dialog->SetOptions(FOS_OVERWRITEPROMPT | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST |
                     FOS_NOCHANGEDIR);

  hr = dialog->Show(static_cast<HWND>(options.ownerWindow));
  if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
    return Err<SaveDialogResult>(ErrorCode::SaveCanceled);
  }
  if (FAILED(hr)) {
    SPDLOG_ERROR("另存为对话框打开失败 hr=0x{:08X}", static_cast<unsigned>(hr));
    return Err<SaveDialogResult>(ErrorCode::SaveFailed);
  }

  // 用户最终选中的类型以对话框为准（他可能在列表里切换过）
  UINT chosenType = filterIndex;
  dialog->GetFileTypeIndex(&chosenType);
  SaveDialogResult result;
  result.format = chosenType == 2u ? SaveFormat::Jpg : SaveFormat::Png;

  ComPtr<IShellItem> item;
  hr = dialog->GetResult(&item);
  if (FAILED(hr) || !item) {
    SPDLOG_ERROR("另存为对话框取结果失败 hr=0x{:08X}", static_cast<unsigned>(hr));
    return Err<SaveDialogResult>(ErrorCode::SaveFailed);
  }
  PWSTR raw = nullptr;
  hr = item->GetDisplayName(SIGDN_FILESYSPATH, &raw);
  if (FAILED(hr) || raw == nullptr) {
    SPDLOG_ERROR("另存为结果无法解析成文件路径 hr=0x{:08X}", static_cast<unsigned>(hr));
    ::CoTaskMemFree(raw);
    return Err<SaveDialogResult>(ErrorCode::SaveFailed);
  }
  // 系统在切换类型时已经改过扩展名，这里再兜一次（用户手动删掉后缀的情况）
  result.path = EnsureExtension(std::wstring(raw), result.format);
  ::CoTaskMemFree(raw);
  return Ok(std::move(result));
}

Result<void> SaveScreenshot(const CapturedBitmap& bitmap, const std::wstring& targetPath,
                            SaveFormat format, Config* config,
                            const std::wstring& configFilePath) {
  if (!bitmap.IsValid() || targetPath.empty()) {
    SPDLOG_ERROR("保存失败：位图或路径无效 尺寸={}x{} 路径={}", bitmap.width, bitmap.height,
                 xcap::ToUtf8(targetPath));
    return Err(ErrorCode::SaveFailed);
  }
  if (format != SaveFormat::Png && format != SaveFormat::Jpg) {
    SPDLOG_ERROR("保存失败：不支持的格式 {}", static_cast<int>(format));
    return Err(ErrorCode::SaveFailed);  // 枚举越界直接拒绝，别在磁盘上留半成品
  }

  // 先编码再落盘：编码失败时磁盘上连临时文件都不会出现
  const Result<std::vector<uint8_t>> encoded =
      format == SaveFormat::Jpg ? EncodeJpeg(bitmap, kDefaultJpegQuality) : EncodePng(bitmap);
  if (encoded.IsErr()) {
    SPDLOG_ERROR("保存失败：编码 {} 失败 尺寸={}x{}", SaveFormatExtension(format), bitmap.width,
                 bitmap.height);
    return Err(ErrorCode::SaveFailed);
  }

  // 临时文件必须和目标同目录：跨卷移动会退化成"复制+删除"，拿不到原子替换
  const std::wstring tempPath = targetPath + L".tmp";
  if (!WriteFileBytes(tempPath, encoded.value())) {
    SPDLOG_ERROR("保存失败：写临时文件失败 路径={} error={}", xcap::ToUtf8(tempPath),
                 ::GetLastError());
    ::DeleteFileW(tempPath.c_str());  // 写了一半也是垃圾，用户目录里不能留
    return Err(ErrorCode::SaveFailed);
  }
  if (!::MoveFileExW(tempPath.c_str(), targetPath.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    SPDLOG_ERROR("保存失败：替换目标文件失败 路径={} error={}", xcap::ToUtf8(targetPath),
                 ::GetLastError());
    ::DeleteFileW(tempPath.c_str());
    return Err(ErrorCode::SaveFailed);
  }

  if (config != nullptr) {
    const size_t slash = targetPath.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
      config->lastSaveDir = WideToUtf8(targetPath.substr(0, slash));
      const std::wstring path = configFilePath.empty() ? DefaultConfigPath() : configFilePath;
      // 记忆目录失败不回滚保存结果：图已经在用户手里了
      SaveConfigToFile(path, *config);
    }
  }
  return Ok();
}

Result<void> SaveScreenshotStreaming(int width, int height, const std::wstring& targetPath,
                                     SaveFormat format, const StreamRowSource& rows, Config* config,
                                     const std::wstring& configFilePath) {
  if (width <= 0 || height <= 0 || targetPath.empty() || !rows) {
    SPDLOG_ERROR("流式保存失败：尺寸或路径无效 尺寸={}x{}", width, height);
    return Err(ErrorCode::SaveFailed);
  }
  if (format != SaveFormat::Png && format != SaveFormat::Jpg) {
    SPDLOG_ERROR("流式保存失败：不支持的格式 {}", static_cast<int>(format));
    return Err(ErrorCode::SaveFailed);
  }

  // 与内存保存同样的原子策略：先写同目录 .tmp，成功后再替换目标
  const std::wstring tempPath = targetPath + L".tmp";
  const Result<void> encoded =
      EncodeFileStreaming(tempPath, format, width, height, rows, kDefaultJpegQuality);
  if (encoded.IsErr()) {
    SPDLOG_ERROR("流式保存失败：编码失败 尺寸={}x{} 格式={}", width, height,
                 SaveFormatExtension(format));
    ::DeleteFileW(tempPath.c_str());
    return Err(ErrorCode::SaveFailed);
  }
  if (!::MoveFileExW(tempPath.c_str(), targetPath.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    SPDLOG_ERROR("流式保存失败：替换目标文件失败 路径={} error={}", xcap::ToUtf8(targetPath),
                 ::GetLastError());
    ::DeleteFileW(tempPath.c_str());
    return Err(ErrorCode::SaveFailed);
  }

  if (config != nullptr) {
    const size_t slash = targetPath.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
      config->lastSaveDir = WideToUtf8(targetPath.substr(0, slash));
      const std::wstring path = configFilePath.empty() ? DefaultConfigPath() : configFilePath;
      SaveConfigToFile(path, *config);
    }
  }
  return Ok();
}

}  // namespace xcap
