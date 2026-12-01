#include "TestRunner.h"
#include "infra/ConfigStoreWin.h"
#include "output/ImageCodecWic.h"
#include "output/SaveService.h"

#include <windows.h>

#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using xcap::SaveFormat;

namespace {

xcap::CapturedBitmap MakeGradientBitmap(int width, int height) {
  xcap::CapturedBitmap bitmap;
  bitmap.width = width;
  bitmap.height = height;
  bitmap.pixels.resize(static_cast<size_t>(width) * height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const uint32_t b = static_cast<uint32_t>((x * 255) / (width > 1 ? width - 1 : 1));
      const uint32_t g = static_cast<uint32_t>((y * 255) / (height > 1 ? height - 1 : 1));
      const uint32_t r = static_cast<uint32_t>((x + y) & 0xFF);
      bitmap.pixels[static_cast<size_t>(y) * width + x] = 0xFF000000u | (r << 16) | (g << 8) | b;
    }
  }
  return bitmap;
}

std::wstring MakeTempDir(const wchar_t* tag) {
  wchar_t buffer[MAX_PATH] = {};
  ::GetTempPathW(MAX_PATH, buffer);
  std::wstring dir = std::wstring(buffer) + L"xcap-atomic-" + tag + L"-";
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

int CountEntries(const std::wstring& dir) {
  int count = 0;
  WIN32_FIND_DATAW data{};
  HANDLE handle = ::FindFirstFileW((dir + L"\\*").c_str(), &data);
  if (handle == INVALID_HANDLE_VALUE) {
    return 0;
  }
  do {
    if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) {
      continue;
    }
    ++count;
  } while (::FindNextFileW(handle, &data));
  ::FindClose(handle);
  return count;
}

// 保存失败最丑陋的后果就是用户目录里多出一个 0 字节文件，单独计数断言
int CountZeroByteFiles(const std::wstring& dir) {
  int count = 0;
  WIN32_FIND_DATAW data{};
  HANDLE handle = ::FindFirstFileW((dir + L"\\*").c_str(), &data);
  if (handle == INVALID_HANDLE_VALUE) {
    return 0;
  }
  do {
    if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) {
      continue;
    }
    if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
      continue;
    }
    if ((static_cast<uint64_t>(data.nFileSizeHigh) << 32) + data.nFileSizeLow == 0) {
      ++count;
    }
  } while (::FindNextFileW(handle, &data));
  ::FindClose(handle);
  return count;
}

std::vector<uint8_t> ReadAllBytes(const std::wstring& path) {
  std::vector<uint8_t> bytes;
  HANDLE handle = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    return bytes;
  }
  uint8_t buffer[8192];
  DWORD read = 0;
  while (::ReadFile(handle, buffer, sizeof(buffer), &read, nullptr) && read > 0) {
    bytes.insert(bytes.end(), buffer, buffer + read);
  }
  ::CloseHandle(handle);
  return bytes;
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

}  // namespace

TEST(原子保存_PNG可解码且不留临时文件) {
  const std::wstring dir = MakeTempDir(L"png");
  const std::wstring target = dir + L"\\截图_0001.png";
  const xcap::CapturedBitmap source = MakeGradientBitmap(48, 32);

  // 不传配置也要能存：保存本身不能被"记忆目录"绑架
  ASSERT_TRUE(xcap::SaveScreenshot(source, target, SaveFormat::Png).IsOk());

  const std::vector<uint8_t> bytes = ReadAllBytes(target);
  ASSERT_TRUE(bytes.size() > 8);
  const xcap::Result<xcap::CapturedBitmap> decoded = xcap::DecodePng(bytes);
  ASSERT_TRUE(decoded.IsOk());
  EXPECT_EQ(source.width, decoded.value().width);
  EXPECT_EQ(source.height, decoded.value().height);
  EXPECT_EQ(source.pixels[0], decoded.value().pixels[0]);

  // 目录里只剩目标文件：.tmp 必须已经被改名掉
  EXPECT_EQ(1, CountEntries(dir));
  EXPECT_EQ(0, CountZeroByteFiles(dir));
  RemoveDirQuietly(dir);
}

TEST(原子保存_JPG可解码且尺寸一致) {
  const std::wstring dir = MakeTempDir(L"jpg");
  const std::wstring target = dir + L"\\截图_0001.jpg";
  const xcap::CapturedBitmap source = MakeGradientBitmap(40, 24);

  ASSERT_TRUE(xcap::SaveScreenshot(source, target, SaveFormat::Jpg).IsOk());
  const std::vector<uint8_t> bytes = ReadAllBytes(target);
  ASSERT_TRUE(bytes.size() > 4);
  // JPEG 起始标记 SOI(FFD8) + APP0/APP1 标记，证明真的走了 JPEG 容器而不是改了后缀的 PNG
  EXPECT_EQ(0xFF, bytes[0]);
  EXPECT_EQ(0xD8, bytes[1]);

  const xcap::Result<xcap::CapturedBitmap> decoded = xcap::DecodePng(bytes);  // WIC 通用解码
  ASSERT_TRUE(decoded.IsOk());
  EXPECT_EQ(source.width, decoded.value().width);
  EXPECT_EQ(source.height, decoded.value().height);
  EXPECT_EQ(1, CountEntries(dir));
  RemoveDirQuietly(dir);
}

TEST(原子保存_覆盖失败时不留临时文件) {
  const std::wstring dir = MakeTempDir(L"movefail");
  // 目标路径被同名目录占住：MoveFileEx 不可能用文件替换目录，保存必须失败
  const std::wstring target = dir + L"\\blocked.png";
  ASSERT_TRUE(::CreateDirectoryW(target.c_str(), nullptr) != 0);

  const xcap::Result<void> saved =
      xcap::SaveScreenshot(MakeGradientBitmap(16, 16), target, SaveFormat::Png);
  EXPECT_TRUE(saved.IsErr());

  // 目录里只剩那个占位目录：临时文件必须已清理，且没有 0 字节垃圾
  EXPECT_EQ(1, CountEntries(dir));
  EXPECT_EQ(0, CountZeroByteFiles(dir));
  RemoveDirQuietly(dir);
}

TEST(原子保存_编码失败时不产生文件) {
  const std::wstring dir = MakeTempDir(L"encodefail");
  const std::wstring target = dir + L"\\bad.png";
  // 枚举越界的格式：编码阶段就该拒绝，不能先建出 0 字节目标文件
  const xcap::Result<void> saved = xcap::SaveScreenshot(
      MakeGradientBitmap(16, 16), target, static_cast<SaveFormat>(99));
  EXPECT_TRUE(saved.IsErr());
  EXPECT_EQ(0, CountEntries(dir));
  RemoveDirQuietly(dir);
}

TEST(原子保存_空位图直接失败) {
  const std::wstring dir = MakeTempDir(L"empty");
  const std::wstring target = dir + L"\\empty.png";
  const xcap::Result<void> saved =
      xcap::SaveScreenshot(xcap::CapturedBitmap(), target, SaveFormat::Png);
  EXPECT_TRUE(saved.IsErr());
  EXPECT_EQ(0, CountEntries(dir));
  RemoveDirQuietly(dir);
}

TEST(原子保存_记住保存目录并写入配置) {
  const std::wstring root = MakeTempDir(L"memory");
  const std::wstring pictures = root + L"\\Pictures";
  ASSERT_TRUE(::CreateDirectoryW(pictures.c_str(), nullptr) != 0);
  const std::wstring configPath = root + L"\\config.json";

  xcap::Config config = xcap::ConfigDefaults();
  const xcap::Result<void> saved = xcap::SaveScreenshot(
      MakeGradientBitmap(8, 8), pictures + L"\\截图_0001.png", SaveFormat::Png, &config, configPath);
  ASSERT_TRUE(saved.IsOk());
  EXPECT_EQ(Utf8Of(pictures), config.lastSaveDir);

  // 重新从文件加载＝模拟下次启动的跨进程读取
  const xcap::Result<xcap::Config> loaded = xcap::LoadConfigFromFile(configPath);
  ASSERT_TRUE(loaded.IsOk());
  EXPECT_EQ(Utf8Of(pictures), loaded.value().lastSaveDir);

  // 记忆目录立即可用于下一次保存的初始目录
  xcap::Config reloaded = loaded.value();
  EXPECT_EQ(reloaded.lastSaveDir, xcap::ResolveInitialSaveDirectory(reloaded));
  RemoveDirQuietly(root);
}

namespace {

// 从位图按行取数，模拟「FrameBuffer 分片流式读」的数据源
xcap::StreamRowSource RowSourceOf(const xcap::CapturedBitmap& source) {
  return [&source](int y0, int rows, std::vector<uint32_t>* out) {
    if (y0 < 0 || rows <= 0 || y0 + rows > source.height) {
      return false;
    }
    const auto begin = source.pixels.begin() + static_cast<std::ptrdiff_t>(y0) * source.width;
    out->assign(begin, begin + static_cast<std::ptrdiff_t>(rows) * source.width);
    return true;
  };
}

std::vector<uint8_t> ReadFileBytes(const std::wstring& path) {
  std::vector<uint8_t> bytes;
  std::ifstream in(path, std::ios::binary);
  bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return bytes;
}

}  // namespace

// 流式保存：跨多个 256 行分带写出，PNG 解码回来必须逐像素一致
TEST(save_streaming_png_roundtrips_all_rows) {
  const int width = 64;
  const int height = 1500;
  const xcap::CapturedBitmap source = MakeGradientBitmap(width, height);
  const std::wstring dir = MakeTempDir(L"stream");
  const std::wstring target = dir + L"\\stream.png";

  const xcap::Result<void> saved =
      xcap::SaveScreenshotStreaming(width, height, target, SaveFormat::Png, RowSourceOf(source));
  ASSERT_TRUE(saved.IsOk());
  EXPECT_FALSE(::GetFileAttributesW((target + L".tmp").c_str()) != INVALID_FILE_ATTRIBUTES);

  const auto decoded = xcap::DecodePng(ReadFileBytes(target));
  ASSERT_TRUE(decoded.IsOk());
  EXPECT_EQ(width, decoded.value().width);
  EXPECT_EQ(height, decoded.value().height);
  int mismatched = 0;
  for (size_t i = 0; i < source.pixels.size() && i < decoded.value().pixels.size(); ++i) {
    if (source.pixels[i] != decoded.value().pixels[i]) {
      ++mismatched;
    }
  }
  EXPECT_EQ(0, mismatched);
  RemoveDirQuietly(dir);
}

// 数据源中途失败：不能留下半张图，也不能留下 .tmp
TEST(save_streaming_failure_leaves_no_files) {
  const std::wstring dir = MakeTempDir(L"streamfail");
  const std::wstring target = dir + L"\\broken.png";
  int calls = 0;
  const xcap::Result<void> saved = xcap::SaveScreenshotStreaming(
      16, 600, target, SaveFormat::Png,
      [&calls](int, int rows, std::vector<uint32_t>* out) {
        ++calls;
        if (calls > 1) {
          return false;
        }
        out->assign(static_cast<size_t>(16) * rows, 0xFF102030u);
        return true;
      });
  EXPECT_TRUE(saved.IsErr());
  EXPECT_TRUE(::GetFileAttributesW(target.c_str()) == INVALID_FILE_ATTRIBUTES);
  EXPECT_TRUE(::GetFileAttributesW((target + L".tmp").c_str()) == INVALID_FILE_ATTRIBUTES);
  RemoveDirQuietly(dir);
}
