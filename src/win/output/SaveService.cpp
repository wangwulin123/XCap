#include "output/SaveService.h"

#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <string>

#include "PathRules.h"
#include "infra/PathsWin.h"

using Microsoft::WRL::ComPtr;

namespace xcap {
namespace {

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

  hr = dialog->Show(nullptr);
  if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
    return Err<SaveDialogResult>(ErrorCode::SaveCanceled);
  }
  if (FAILED(hr)) {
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
    return Err<SaveDialogResult>(ErrorCode::SaveFailed);
  }
  PWSTR raw = nullptr;
  hr = item->GetDisplayName(SIGDN_FILESYSPATH, &raw);
  if (FAILED(hr) || raw == nullptr) {
    ::CoTaskMemFree(raw);
    return Err<SaveDialogResult>(ErrorCode::SaveFailed);
  }
  // 系统在切换类型时已经改过扩展名，这里再兜一次（用户手动删掉后缀的情况）
  result.path = EnsureExtension(std::wstring(raw), result.format);
  ::CoTaskMemFree(raw);
  return Ok(std::move(result));
}

}  // namespace xcap
