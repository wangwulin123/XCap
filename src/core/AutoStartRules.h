// 开机自启规则（纯逻辑）：HKCU\Run 值的构造与解析（实施计划 T3.4a）
//
// 值形如 `"C:\Program Files\XCap\XCap.exe" --minimized`：
// - 路径必须加引号（安装目录可能含空格）
// - 必须带 --minimized：登录时不弹快捷键冲突提示，也是"这一项由本程序写入"的标识（C-79）
#pragma once

#include <string>
#include <string_view>

namespace xcap {

inline constexpr const char* kAutoStartMinimizedFlag = "--minimized";

// 由 exe 路径构造 Run 值；空路径返回空串（调用方视为不可写）
std::string BuildAutoStartCommand(std::string_view exePath);

// 解析 Run 值里的 exe 路径：支持带引号与不带引号，忽略后面的参数；
// 空值或只有参数（没有可执行文件）返回 false
bool ParseAutoStartCommand(std::string_view command, std::string* exePath);

// 该值是否带 --minimized 参数（大小写不敏感）
bool AutoStartCommandHasMinimizedFlag(std::string_view command);

// 该值是否就是「本程序的路径（大小写不敏感）+ --minimized」：
// 用户手改成别的程序或去掉参数，界面都不应该继续显示"已开启"
bool AutoStartCommandMatches(std::string_view command, std::string_view exePath);

}  // namespace xcap
