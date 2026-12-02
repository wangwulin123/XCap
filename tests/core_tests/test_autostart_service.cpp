// 开机自启服务（T3.4b/T3.4c）：用临时注册表键跑真实读写，不碰用户真实的 Run 项
#include "TestRunner.h"

#include <windows.h>

#include <string>

#include "shell/AutoStartService.h"

namespace {

std::wstring TestKeyPath() {
  return L"Software\\XCap\\Tests\\Run-" + std::to_wstring(::GetCurrentProcessId());
}

constexpr const wchar_t* kTestValueName = L"XCapTest";

void RemoveTestKey() { ::RegDeleteTreeW(HKEY_CURRENT_USER, TestKeyPath().c_str()); }

int ValueCount(const std::wstring& keyPath) {
  HKEY key = nullptr;
  if (::RegOpenKeyExW(HKEY_CURRENT_USER, keyPath.c_str(), 0, KEY_QUERY_VALUE, &key) !=
      ERROR_SUCCESS) {
    return 0;
  }
  DWORD values = 0;
  ::RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &values, nullptr,
                     nullptr, nullptr, nullptr);
  ::RegCloseKey(key);
  return static_cast<int>(values);
}

void WriteRawValue(const std::wstring& keyPath, const std::wstring& value) {
  HKEY key = nullptr;
  ::RegCreateKeyExW(HKEY_CURRENT_USER, keyPath.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                    nullptr);
  ::RegSetValueExW(key, kTestValueName, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                   static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
  ::RegCloseKey(key);
}

}  // namespace

TEST(autostart_service_enable_and_disable_roundtrip) {
  RemoveTestKey();
  xcap::AutoStartService service(TestKeyPath(), kTestValueName);
  const std::wstring exe = L"C:\\Program Files\\XCap\\XCap.exe";

  EXPECT_FALSE(service.IsEnabledFor(exe));
  ASSERT_TRUE(service.Enable(exe).IsOk());
  EXPECT_TRUE(service.IsEnabledFor(exe));
  // 值里必须带 --minimized，并保留引号
  EXPECT_TRUE(service.CurrentCommand().find(L"--minimized") != std::wstring::npos);

  ASSERT_TRUE(service.Disable().IsOk());
  EXPECT_FALSE(service.IsEnabledFor(exe));
  EXPECT_TRUE(service.CurrentCommand().empty());
  // 再删一次也算成功（幂等）
  EXPECT_TRUE(service.Disable().IsOk());
  RemoveTestKey();
}

TEST(autostart_service_repeated_enable_keeps_single_value) {
  RemoveTestKey();
  xcap::AutoStartService service(TestKeyPath(), kTestValueName);
  const std::wstring exe = L"C:\\XCap\\XCap.exe";
  ASSERT_TRUE(service.Enable(exe).IsOk());
  ASSERT_TRUE(service.Enable(exe).IsOk());
  EXPECT_EQ(1, ValueCount(TestKeyPath()));
  RemoveTestKey();
}

TEST(autostart_service_reports_foreign_or_broken_value_as_disabled) {
  RemoveTestKey();
  xcap::AutoStartService service(TestKeyPath(), kTestValueName);
  const std::wstring exe = L"C:\\XCap\\XCap.exe";

  // 别的程序写了同名值：不能显示成本程序已开启
  WriteRawValue(TestKeyPath(), L"\"C:\\Other\\Tool.exe\" --minimized");
  EXPECT_FALSE(service.IsEnabledFor(exe));

  // 本程序但没带 --minimized：不是本程序写入的形态，同样不算开启
  WriteRawValue(TestKeyPath(), L"\"C:\\XCap\\XCap.exe\"");
  EXPECT_FALSE(service.IsEnabledFor(exe));

  // 大小写不同仍算同一程序
  WriteRawValue(TestKeyPath(), L"\"c:\\xcap\\xcap.exe\" --minimized");
  EXPECT_TRUE(service.IsEnabledFor(exe));
  RemoveTestKey();
}

TEST(autostart_service_write_failure_returns_error) {
  // 键名超过 255 字符：系统拒绝创建，用来验证"写入失败"分支
  const std::wstring tooLong(300, L'x');
  xcap::AutoStartService service(L"Software\\XCap\\Tests\\" + tooLong, kTestValueName);
  const xcap::Result<void> result = service.Enable(L"C:\\XCap\\XCap.exe");
  EXPECT_TRUE(result.IsErr());
  EXPECT_TRUE(result.error() == xcap::ErrorCode::AutoStartWriteFailed);
}
