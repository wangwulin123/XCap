#include "TestRunner.h"
#include "output/SaveService.h"

#include <windows.h>

#include <set>
#include <string>
#include <vector>

using xcap::Config;
using xcap::DateTime;
using xcap::SaveFormat;
using xcap::SuffixMode;

namespace {

// 只认"集合里列出的目录存在"，让目录回退判定完全不碰磁盘，结果与机器状态无关
xcap::DirectoryExistsFn ExistsOnly(const std::set<std::string>& dirs) {
  return [dirs](const std::string& dir) { return dirs.count(dir) > 0; };
}

Config MakeConfig(SuffixMode suffix, SaveFormat format) {
  Config config = xcap::ConfigDefaults();
  config.suffix = suffix;
  config.format = format;
  return config;
}

std::wstring MakeTempDir(const wchar_t* tag) {
  wchar_t buffer[MAX_PATH] = {};
  ::GetTempPathW(MAX_PATH, buffer);
  std::wstring dir = std::wstring(buffer) + L"xcap-save-" + tag + L"-";
  dir += std::to_wstring(::GetCurrentProcessId());
  ::CreateDirectoryW(dir.c_str(), nullptr);
  return dir;
}

void RemoveDirQuietly(const std::wstring& dir) {
  WIN32_FIND_DATAW data{};
  HANDLE handle = ::FindFirstFileW((dir + L"\\*").c_str(), &data);
  if (handle != INVALID_HANDLE_VALUE) {
    do {
      if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) {
        continue;
      }
      const std::wstring entry = dir + L"\\" + data.cFileName;
      ::SetFileAttributesW(entry.c_str(), FILE_ATTRIBUTE_NORMAL);
      if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        RemoveDirQuietly(entry);
      } else {
        ::DeleteFileW(entry.c_str());
      }
    } while (::FindNextFileW(handle, &data));
    ::FindClose(handle);
  }
  ::RemoveDirectoryW(dir.c_str());
}

std::string Utf8Of(const std::wstring& text) {
  if (text.empty()) {
    return {};
  }
  const int size = ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
  std::string out(static_cast<size_t>(size), '\0');
  ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
  return out;
}

std::wstring WideOf(const std::string& text) {
  if (text.empty()) {
    return {};
  }
  const int size = ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0);
  std::wstring out(static_cast<size_t>(size), L'\0');
  ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
  return out;
}

bool TouchFile(const std::wstring& path) {
  HANDLE handle = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    return false;
  }
  ::CloseHandle(handle);
  return true;
}

}  // namespace

TEST(保存目录_优先使用记忆目录) {
  const std::string remembered = "D:\\截图";
  EXPECT_EQ(remembered, xcap::ResolveSaveDirectory(remembered, "C:\\Users\\me\\Pictures",
                                                   ExistsOnly({remembered})));
}

TEST(保存目录_空记忆回退到图片下的截图目录) {
  // lastSaveDir 尚未写入（用户还没保存过）→ 用 图片\Screenshots
  EXPECT_EQ(std::string("C:\\Users\\me\\Pictures\\Screenshots"),
            xcap::ResolveSaveDirectory("", "C:\\Users\\me\\Pictures", ExistsOnly({})));
  // 图片目录末尾带分隔符时不能拼出双斜杠
  EXPECT_EQ(std::string("C:\\Users\\me\\Pictures\\Screenshots"),
            xcap::ResolveSaveDirectory("", "C:\\Users\\me\\Pictures\\", ExistsOnly({})));
}

TEST(保存目录_记忆目录不存在时回退) {
  // 用户把上次的目录删了/改名了：不能预填一个不存在的目录
  EXPECT_EQ(std::string("C:\\Users\\me\\Pictures\\Screenshots"),
            xcap::ResolveSaveDirectory("D:\\旧截图", "C:\\Users\\me\\Pictures", ExistsOnly({})));
}

TEST(保存目录_不安全路径即使存在也不采纳) {
  const std::string pictures = "C:\\Users\\me\\Pictures";
  const std::string expected = "C:\\Users\\me\\Pictures\\Screenshots";
  // 网络共享：一旦被采纳，保存就会变成出站写入（零联网约束）
  EXPECT_EQ(expected, xcap::ResolveSaveDirectory("\\\\evil\\share", pictures,
                                                 [](const std::string&) { return true; }));
  // 目录穿越与相对路径同样拒绝
  EXPECT_EQ(expected, xcap::ResolveSaveDirectory("..\\Windows", pictures,
                                                 [](const std::string&) { return true; }));
  EXPECT_EQ(expected, xcap::ResolveSaveDirectory("截图", pictures,
                                                 [](const std::string&) { return true; }));
}

TEST(保存目录_图片目录非法时返回空串) {
  // 调用方拿到空串后自己决定回退（生产路径用 PicturesKnownFolderOrFallback，几乎不会为空）
  EXPECT_TRUE(xcap::ResolveSaveDirectory("", "", ExistsOnly({})).empty());
  EXPECT_TRUE(xcap::ResolveSaveDirectory("", "Screenshots", ExistsOnly({})).empty());
  EXPECT_TRUE(xcap::ResolveSaveDirectory("", "\\\\evil\\share", ExistsOnly({})).empty());
}

TEST(默认文件名_日期模式) {
  const DateTime now{2026, 11, 30, 9, 8, 7};
  const Config config = MakeConfig(SuffixMode::Date, SaveFormat::Png);
  EXPECT_EQ(std::string("截图_20261130_090807.png"),
            xcap::MakeDefaultSaveFileName(config, now, {"截图_0001.png"}));
}

TEST(默认文件名_自增模式取下一个序号) {
  const DateTime now{2026, 11, 30, 9, 8, 7};
  const Config config = MakeConfig(SuffixMode::Sequence, SaveFormat::Png);
  // 目录里已有 0006、0007 与非本前缀文件 → 下一个是 0008
  EXPECT_EQ(std::string("截图_0008.png"), xcap::MakeDefaultSaveFileName(
                                               config, now, {"截图_0006.png", "截图_0007.png", "其它.txt"}));
  // 空目录从 0001 开始
  EXPECT_EQ(std::string("截图_0001.png"), xcap::MakeDefaultSaveFileName(config, now, {}));
}

TEST(默认文件名_序号用尽回退日期) {
  const DateTime now{2026, 11, 30, 9, 8, 7};
  const Config config = MakeConfig(SuffixMode::Sequence, SaveFormat::Png);
  EXPECT_EQ(std::string("截图_20261130_090807.png"),
            xcap::MakeDefaultSaveFileName(config, now, {"截图_9999.png"}));
}

TEST(默认文件名_扩展名跟随保存格式) {
  const DateTime now{2026, 11, 30, 9, 8, 7};
  EXPECT_EQ(std::string("截图_20261130_090807.jpg"),
            xcap::MakeDefaultSaveFileName(MakeConfig(SuffixMode::Date, SaveFormat::Jpg), now, {}));
  EXPECT_EQ(std::string("截图_0003.jpg"),
            xcap::MakeDefaultSaveFileName(MakeConfig(SuffixMode::Sequence, SaveFormat::Jpg), now,
                                          {"截图_0002.jpg"}));
}

TEST(默认文件名_非法前缀回退默认前缀) {
  const DateTime now{2026, 11, 30, 9, 8, 7};
  Config config = MakeConfig(SuffixMode::Date, SaveFormat::Png);
  config.namePrefix = "a/b";
  EXPECT_EQ(std::string("截图_20261130_090807.png"), xcap::MakeDefaultSaveFileName(config, now, {}));
}

TEST(初始目录_真实环境返回可用目录) {
  Config config = xcap::ConfigDefaults();
  const std::string defaults = xcap::ResolveInitialSaveDirectory(config);
  ASSERT_TRUE(!defaults.empty());
  // 默认落在系统「图片」下的 Screenshots，并且已经建好，对话框不会因 PATHMUSTEXIST 打开失败
  EXPECT_TRUE(defaults.find("Screenshots") != std::string::npos);
  EXPECT_TRUE(::GetFileAttributesW(WideOf(defaults).c_str()) != INVALID_FILE_ATTRIBUTES);

  // 记忆目录存在时优先用它
  const std::wstring remembered = MakeTempDir(L"remembered");
  config.lastSaveDir = Utf8Of(remembered);
  EXPECT_EQ(config.lastSaveDir, xcap::ResolveInitialSaveDirectory(config));
  RemoveDirQuietly(remembered);
}

TEST(文件名列表_读回目录内文件) {
  const std::wstring dir = MakeTempDir(L"list");
  ASSERT_TRUE(TouchFile(dir + L"\\截图_0007.png"));
  ASSERT_TRUE(TouchFile(dir + L"\\截图_0008.png"));

  const std::vector<std::string> names = xcap::ListFileNamesUtf8(dir);
  EXPECT_EQ(static_cast<size_t>(2), names.size());
  // 列表能直接喂给 MakeDefaultSaveFileName 算出下一个序号
  const DateTime now{2026, 11, 30, 9, 8, 7};
  EXPECT_EQ(std::string("截图_0009.png"),
            xcap::MakeDefaultSaveFileName(MakeConfig(SuffixMode::Sequence, SaveFormat::Png), now,
                                          names));

  // 目录不存在 → 空列表（序号扫描退化为 0001，而不是抛异常）
  EXPECT_TRUE(xcap::ListFileNamesUtf8(L"").empty());
  EXPECT_TRUE(xcap::ListFileNamesUtf8(dir + L"\\not-exists").empty());
  RemoveDirQuietly(dir);
}

TEST(扩展名_没有扩展名时追加) {
  EXPECT_EQ(std::wstring(L"C:\\tmp\\截图_0001.png"),
            xcap::EnsureExtension(L"C:\\tmp\\截图_0001", SaveFormat::Png));
  EXPECT_EQ(std::wstring(L"C:\\tmp\\shot.jpg"), xcap::EnsureExtension(L"C:\\tmp\\shot", SaveFormat::Jpg));
}

TEST(扩展名_切换类型时联动替换) {
  const std::wstring png = L"截图_0001.png";
  const std::wstring jpg = L"截图_0001.jpg";
  // 对话框里把类型从 PNG 切到 JPG（或反过来），名字里的扩展名要跟着变
  EXPECT_EQ(jpg, xcap::EnsureExtension(png, SaveFormat::Jpg));
  EXPECT_EQ(png, xcap::EnsureExtension(L"截图_0001.JPG", SaveFormat::Png));
  EXPECT_EQ(jpg, xcap::EnsureExtension(L"截图_0001.jpeg", SaveFormat::Jpg));
}

TEST(扩展名_已经匹配时保持原样) {
  EXPECT_EQ(std::wstring(L"shot.png"), xcap::EnsureExtension(L"shot.png", SaveFormat::Png));
  EXPECT_EQ(std::wstring(L"shot.PNG"), xcap::EnsureExtension(L"shot.PNG", SaveFormat::Png));
  EXPECT_EQ(std::wstring(L"shot.jpg"), xcap::EnsureExtension(L"shot.jpg", SaveFormat::Jpg));
}

TEST(扩展名_用户自定义扩展名不改写) {
  // 用户显式写了别的扩展名，说明他知道自己想要什么，不去覆盖
  EXPECT_EQ(std::wstring(L"shot.txt"), xcap::EnsureExtension(L"shot.txt", SaveFormat::Png));
  EXPECT_EQ(std::wstring(L"shot.tar.gz"), xcap::EnsureExtension(L"shot.tar.gz", SaveFormat::Png));
}

TEST(扩展名_目录名里的点不算扩展名) {
  EXPECT_EQ(std::wstring(L"C:\\my.docs\\shot.png"),
            xcap::EnsureExtension(L"C:\\my.docs\\shot", SaveFormat::Png));
}

TEST(另存为对话框_注入预置路径时不弹窗) {
  // 测试里不能真弹模态对话框：注入预置路径后必须直接返回
  xcap::SaveDialogOptions options;
  options.format = SaveFormat::Png;
  options.presetPathForTest = L"C:\\tmp\\shot";
  const xcap::Result<xcap::SaveDialogResult> result = xcap::ShowSaveDialog(options);
  ASSERT_TRUE(result.IsOk());
  EXPECT_EQ(std::wstring(L"C:\\tmp\\shot.png"), result.value().path);
  EXPECT_TRUE(result.value().format == SaveFormat::Png);
}

TEST(另存为对话框_类型切换扩展到返回路径) {
  xcap::SaveDialogOptions options;
  options.format = SaveFormat::Jpg;
  options.presetPathForTest = L"C:\\tmp\\shot.png";
  const xcap::Result<xcap::SaveDialogResult> result = xcap::ShowSaveDialog(options);
  ASSERT_TRUE(result.IsOk());
  EXPECT_EQ(std::wstring(L"C:\\tmp\\shot.jpg"), result.value().path);
  EXPECT_TRUE(result.value().format == SaveFormat::Jpg);
}

TEST(另存为对话框_用户取消返回取消错误码) {
  xcap::SaveDialogOptions options;
  options.simulateCancelForTest = true;
  const xcap::Result<xcap::SaveDialogResult> result = xcap::ShowSaveDialog(options);
  EXPECT_TRUE(result.IsErr());
  EXPECT_TRUE(result.error() == xcap::ErrorCode::SaveCanceled);
}
