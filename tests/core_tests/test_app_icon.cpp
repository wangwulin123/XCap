// 托盘/窗口图标必须真的是应用图标（实施计划 T0.6/T3.1 回归）
//
// 背景：res/version.rc 里若把图标 ID 写成标识符（如 IDI_XCAP）而不是数字，
// rc 编译时会把它当成**字符串资源名**存进资源表，而代码取的是数字 101。
// 两边对不上时 LoadImage 返回空，程序静默退回 IDI_APPLICATION —— 用户看到的就是
// "托盘图标没换成应用图标"，且与"忘了做图标"在肉眼上完全无法区分。
#include "TestRunner.h"

#include <windows.h>

#include <string>

namespace {

// 测试进程与 XCap.exe 同在 build/bin，按同级目录找被测程序
std::wstring TestedExePath() {
  wchar_t path[MAX_PATH] = {};
  const DWORD length = ::GetModuleFileNameW(nullptr, path, MAX_PATH);
  if (length == 0) {
    return std::wstring();
  }
  std::wstring file(path, length);
  const size_t slash = file.find_last_of(L'\\');
  if (slash == std::wstring::npos) {
    return std::wstring();
  }
  return file.substr(0, slash + 1) + L"XCap.exe";
}

}  // namespace

// 资源表里必须有数字 ID 101 的图标组，且能按该 ID 取出小图标句柄
TEST(app_icon_resource_uses_numeric_id) {
  const std::wstring exe = TestedExePath();
  ASSERT_TRUE(::GetFileAttributesW(exe.c_str()) != INVALID_FILE_ATTRIBUTES);

  // 以数据模块方式装载 exe，才能按资源 ID 读它内嵌的图标
  HMODULE module = ::LoadLibraryExW(
      exe.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
  ASSERT_TRUE(module != nullptr);

  EXPECT_TRUE(::FindResourceW(module, MAKEINTRESOURCEW(101), RT_GROUP_ICON) != nullptr);

  const int cx = ::GetSystemMetrics(SM_CXSMICON);
  const int cy = ::GetSystemMetrics(SM_CYSMICON);
  HICON icon = static_cast<HICON>(
      ::LoadImageW(module, MAKEINTRESOURCEW(101), IMAGE_ICON, cx, cy, LR_DEFAULTCOLOR));
  EXPECT_TRUE(icon != nullptr);
  if (icon != nullptr) {
    ::DestroyIcon(icon);
  }

  // 同一文件里不应再出现字符串名的图标资源（那是 ID 写错留下的坑）
  EXPECT_TRUE(::FindResourceW(module, L"IDI_XCAP", RT_GROUP_ICON) == nullptr);

  ::FreeLibrary(module);
}
